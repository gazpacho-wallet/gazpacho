/* The exit engine's tree half (spec/exit.md 6.8; Slice 1.5 plan item P3),
 * over trees built from T1 at depths 1, 2 and 3 (3, 4 and 16 members) and a
 * 256-member tree, driven through the real runner (save before send)
 * against a pretend chain and a pretend chain view that follow action.h's
 * watch contract.
 *
 * The pretend chain: a transaction enters the mempool if its inputs exist and
 * are not spent, its lock time is final at the next block (BIP 65 finality:
 * only when some input's sequence is not final), its relative locks are met
 * (BIP 68, version 2 or more), and, with a relay floor set, its fee rate meets
 * the floor, or the next broadcast is its child and the two together do (a
 * package, as P4 will send adjacent parent and child broadcasts). A block
 * mines every mempool transaction whose inputs were confirmed in an earlier
 * block (one tree level per block, as TRUC makes it) and whose locks are met
 * at its height. Every broadcast gets a result event.
 *
 * THE KEYS ARE TEST KEYS. The signatures are fixed bytes; the verifier the
 * tests hand the plan functions accepts them unless a test says otherwise. */
#include "../tree/tree_test.h"
#include "gazpacho/command.h"
#include "gazpacho/envelope.h"
#include "gazpacho/exit_bundle.h"
#include "gazpacho/exit_engine.h"
#include "gazpacho/feecap.h"
#include "gazpacho/runner.h"
#include "gazpacho/tree_import.h"

#define TIP0 290000u
#define END  (TIP0 + 180u)
#define BUR  3u

static const uint8_t SCOPE[32] = { 0x5c, 0x0e, 0x01 };
static const uint8_t OTHER_SCOPE[32] = { 0x5c, 0x0e, 0x02 };

/* ---- the tree ----------------------------------------------------------- */

static gz_tree_t TREE;
static gz_tree_params_t P;
static uint8_t SIGS[GZ_TREE_MAX_NODES][64];
static gz_tree_crypto_t CR;
static uint8_t HOSTK[33], MEM[GZ_TREE_MAX_MEMBERS][33];
static uint32_t NMEM;
static gz_outpoint_t FUND;
static uint64_t FUND_AMT;
static int VERIFY_OK = 1;
static const uint8_t NO_OWED[GZ_TREE_MAX_MEMBERS / 8];   /* the snapshot of "no channels" */
#define RATE 100u                                         /* the host's sweep rate, sat/kvB */
static unsigned VERIFY_CALLS;

static int fake_verify(void *ctx, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    (void)ctx; (void)tx; (void)len; (void)amount;
    VERIFY_CALLS++;
    return script[0] == 0x51 && script[1] == 0x20 && VERIFY_OK;
}

/* Shapes past 16 members for the 256-member tree: the first interior list
 * the split rule takes. */
static int big_terms(gz_terms_outer_t *t, uint32_t n)
{
    static const uint8_t cand[][4] = { { 4, 4, 4, 0 }, { 4, 4, 4, 4 }, { 8, 8, 0, 0 }, { 16, 16, 0, 0 } };
    gz_tree_params_t q;
    for (size_t c = 0; c < sizeof cand / sizeof cand[0]; c++) {
        t->n_shapes = 3;
        t->shapes[2].max_members = 256;
        t->shapes[2].n_interior = 0;
        for (int k = 0; k < 4 && cand[c][k]; k++) t->shapes[2].interior[t->shapes[2].n_interior++] = cand[c][k];
        t->shapes[2].leaf_kind = 3;
        if (gz_tree_params(t, n, &q) == GZ_TREE_P_OK) return 1;
    }
    return 0;
}

static void build(uint32_t n)
{
    gz_terms_outer_t t;
    gz_tree_build_in_t in;
    uint8_t internal[32], okey[32];
    char label[64];
    t1_terms(&t);
    t.target = 16;
    if (n > 16) {
        t.target = (uint16_t)n;
        if (!big_terms(&t, n)) { printf("no shape for %u members\n", n); abort(); }
    }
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
    in.funding_vout = 0;
    in.funding_amount = P.funding_amount;
    if (!CR.agg_tweak(CR.ctx, HOSTK, (const uint8_t(*)[33])MEM, n, NULL, internal, okey)) abort();
    in.funding_script[0] = 0x51; in.funding_script[1] = 0x20;
    memcpy(in.funding_script + 2, okey, 32);
    if (gz_tree_build(&in, &CR, &TREE) != GZ_TREE_B_OK) abort();
    for (uint32_t i = 0; i < TREE.n_nodes; i++)
        for (int j = 0; j < 64; j++) SIGS[i][j] = (uint8_t)(i * 7 + j + 1);
    memcpy(FUND.txid, in.funding_txid, 32);
    FUND.vout = 0;
    FUND_AMT = in.funding_amount;
    NMEM = n;
}

static gz_xe_tree_in_t tin(void)
{
    gz_xe_tree_in_t r;
    memset(&r, 0, sizeof r);
    memcpy(r.scope, SCOPE, 32);
    r.tree = &TREE;
    r.sigs = (const uint8_t(*)[64])SIGS;
    r.member_keys = (const uint8_t(*)[33])MEM;
    r.host_key = HOSTK;
    r.n_members = NMEM;
    r.end_height = END;
    r.c = gz_exit_signet();
    r.verify = fake_verify;
    return r;
}

/* The first member whose leaf is at depth d, or -1. */
static int member_at(uint8_t d)
{
    for (uint32_t i = 0; i < NMEM; i++)
        if (P.depth[i] == d) return (int)i;
    return -1;
}

/* ---- the pretend chain --------------------------------------------------- */

typedef struct {
    uint8_t txid[32];
    size_t n_in;
    uint8_t in[GZ_XE_MAX_SWEEP_IN + 1][36];
    uint32_t seq[GZ_XE_MAX_SWEEP_IN + 1];
    uint32_t n_out, locktime, version, height;   /* height 0: in the mempool */
    uint64_t outv[16];
    uint64_t fee, vs;                            /* as accepted (chain_try) */
    int live;
} ctx_t;

static ctx_t T[1024];
static size_t NT;
static uint32_t TIP, HASHSEQ, FORCED;
static uint64_t FLOOR;                       /* relay floor, sat/kvB; 0 none */
/* Package RBF (BIP 125 rules 3 and 4 as Bitcoin Core 28+ applies them to a
 * one-parent-one-child package; B0-1 fix round, RD2-15f): with RBF_ON, a
 * package whose parent spends an output a mempool transaction spends replaces
 * it if the package pays at least its fee, plus PIN_FEE (the fee of the TRUC
 * child of PIN_VS vB it carries, a pin; 0 none), plus 1 sat/vB on the
 * package, at a higher rate; else both are refused, class fee. */
static int RBF_ON;
static uint64_t PIN_FEE, PIN_VS;
/* B0-1 fix round 5 (revkp5b M1's probe): with SPIN_ON, the P2A anchor of the transaction SPIN_TXID carries a pin,
 * a 1,000-vB TRUC child paying SPIN_FEE: a package of it is taken only if its child evicts the pin (sibling
 * eviction: at least SPIN_FEE plus 1 sat/vB on its own size, at a higher rate); else both are refused, class fee. */
static int SPIN_ON;
/* With CHILD_RBF, a transaction that spends what one mempool transaction
 * spends replaces it if it pays at least its fee plus 1 sat/vB on its own
 * size, at a higher rate (BIP 125 rules 3 and 4), as a node takes a wallet
 * child's replacement; else it is refused, class fee. Off: the first stays. */
static int CHILD_RBF;
static uint64_t SPIN_FEE;
static uint8_t SPIN_TXID[32];
/* B0-1 fix round 2 (revkp2b M1's probe): every package refused with class REFUSE_PKG_CLASS while TIP is
 * below REFUSE_PKG_UNTIL (a node or server that refuses packages, for its fee or for anything else). */
static uint32_t REFUSE_PKG_UNTIL;
static uint8_t REFUSE_PKG_CLASS;
/* B0-1 fix round 3: from tip REFUSE_AT_BASE, at tip REFUSE_AT_BASE + k, every package's parent refused with class
 * REFUSE_AT_P[k] (0: taken) and its child with REFUSE_AT_C[k] (or the parent's); neither set: not refused by this; and the next
 * REFUSE_N packages, both refused with REFUSE_N_CLASS. */
static uint32_t REFUSE_AT_BASE;
static uint8_t REFUSE_AT_P[64], REFUSE_AT_C[64];
static int REFUSE_N;
static uint8_t REFUSE_N_CLASS;
static int REJECT_SWEEPS;                    /* refuse every sweep the port made (by txid) */
static uint8_t SWEEP_TXID[256][32];          /* the txids of the sweeps the port made */
static size_t N_SWEEP_TXID;
static uint32_t SWEEP_V = 3;                 /* the port's sweep version: 3 (6.8), or 2 (still recognised) */
static uint8_t REJECT_CLASS = GZ_REFUSAL_OTHER;   /* the class REJECT_SWEEPS refuses with */
static uint8_t LAST_CLASS;                   /* the class of chain_try's last refusal */
static uint8_t HOLD[32];                     /* a transaction no block takes */
static int HOLD_ON;
/* B0-1 fix round 4: a market of MARKET sat/kvB for the transactions in MKT[0..NMKT): a block takes one only with
 * a child in the mempool that brings the pair to that rate (an anchor-only child, 253 sat over 189 vB, does not at
 * 10 sat/vB); MARKET 0: none. */
static uint64_t MARKET;
static uint8_t MKT[4][32];
static size_t NMKT;
static int SILENT_VANISH;                    /* a chain source that never reports a vanished spender */

static void op36(const gz_outpoint_t *o, uint8_t b[36])
{
    memcpy(b, o->txid, 32);
    b[32] = (uint8_t)o->vout; b[33] = (uint8_t)(o->vout >> 8); b[34] = (uint8_t)(o->vout >> 16); b[35] = (uint8_t)(o->vout >> 24);
}

static uint32_t vout_of(const uint8_t b[36])
{
    return (uint32_t)b[32] | (uint32_t)b[33] << 8 | (uint32_t)b[34] << 16 | (uint32_t)b[35] << 24;
}

static int tx_find(const uint8_t txid[32])
{
    for (size_t i = 0; i < NT; i++)
        if (T[i].live && memcmp(T[i].txid, txid, 32) == 0) return (int)i;
    return -1;
}

/* The height an output was confirmed at (the funding: below TIP0), 0 in a
 * mempool, -1 if it does not exist. */
static int64_t out_height(const uint8_t b[36])
{
    uint32_t vout = vout_of(b);
    if (memcmp(b, FUND.txid, 32) == 0) return vout == FUND.vout ? (int64_t)TIP0 - 10 : -1;
    int i = tx_find(b);
    if (i < 0 || vout >= T[i].n_out) return -1;
    return T[i].height;
}

static uint64_t out_value(const uint8_t b[36])
{
    uint32_t vout = vout_of(b);
    if (memcmp(b, FUND.txid, 32) == 0) return FUND_AMT;
    int i = tx_find(b);
    if (i < 0 || vout >= 16) return 0;
    return T[i].outv[vout];
}

static int spender(const uint8_t b[36])
{
    int best = -1;
    for (size_t i = 0; i < NT; i++) {
        if (!T[i].live) continue;
        for (size_t k = 0; k < T[i].n_in; k++)
            if (memcmp(T[i].in[k], b, 36) == 0 && (best < 0 || T[i].height)) best = (int)i;
    }
    return best;
}

static void evict(int i)
{
    uint8_t b[36];
    T[i].live = 0;
    for (uint32_t v = 0; v < T[i].n_out; v++) {
        gz_outpoint_t o;
        memcpy(o.txid, T[i].txid, 32);
        o.vout = v;
        op36(&o, b);
        int s = spender(b);
        if (s >= 0) evict(s);
    }
}

/* BIP 65 and BIP 68 at block height h (h = TIP + 1 for the mempool). */
static int locks_met(const ctx_t *t, uint32_t h)
{
    int any_open = 0;
    for (size_t k = 0; k < t->n_in; k++) {
        uint32_t s = t->seq[k];
        if (s != 0xffffffffu) any_open = 1;
        if (t->version >= 2 && !(s & 0x80000000u) && !(s & 0x00400000u)) {
            int64_t ch = out_height(t->in[k]);
            if (ch <= 0 || (int64_t)h < ch + (int64_t)(s & 0xffffu)) return 0;
        }
    }
    if (t->locktime && any_open && t->locktime < 500000000u && t->locktime >= h) return 0;
    return 1;
}

/* 1 accepted; 0 refused; 2 refused below the floor only. */
static int chain_try(const uint8_t *raw, size_t len, int ignore_floor, uint64_t *fee, uint64_t *vs)
{
    uint8_t bare[GZ_XE_MAX_SWEEP], txid[32];
    size_t bl;
    int wit;
    gz_tx_info_t info;
    uint64_t in_sum = 0, out_sum = 0;
    int conf = -1;
    if (!gz_xe_strip_witness(raw, len, bare, sizeof bare, &bl, &wit)) return 0;
    if (!gz_tx_parse(bare, bl, &info) || info.n_in > GZ_XE_MAX_SWEEP_IN + 1) return 0;
    gz_tx_txid(bare, bl, txid);
    if (tx_find(txid) >= 0) return 1;
    LAST_CLASS = GZ_REFUSAL_OTHER;
    if (REJECT_SWEEPS)
        for (size_t k = 0; k < N_SWEEP_TXID; k++)
            if (memcmp(SWEEP_TXID[k], txid, 32) == 0) { LAST_CLASS = REJECT_CLASS; return 0; }
    if (NT + 1 >= sizeof T / sizeof T[0]) abort();
    ctx_t *t = &T[NT];
    memset(t, 0, sizeof *t);
    t->version = info.version;
    t->locktime = info.locktime;
    for (size_t k = 0; k < info.n_in; k++) {
        const uint8_t *op;
        size_t sl;
        if (!gz_tx_input(bare, bl, &info, k, &op, &sl, &t->seq[k])) return 0;
        if (out_height(op) < 0) { LAST_CLASS = GZ_REFUSAL_MISSING_INPUTS; return 0; }
        if (spender(op) >= 0) {
            int c = spender(op);
            if (!CHILD_RBF || T[c].height != 0 || (conf >= 0 && conf != c)) { LAST_CLASS = GZ_REFUSAL_MISSING_INPUTS; return 0; }
            conf = c;
        }
        memcpy(t->in[k], op, 36);
        in_sum += out_value(op);
    }
    t->n_in = info.n_in;
    t->n_out = (uint32_t)info.n_out;
    for (size_t k = 0; k < info.n_out; k++) {
        const uint8_t *sc;
        size_t sl;
        uint64_t v = 0;
        if (!gz_tx_output(bare, bl, &info, k, &v, &sc, &sl)) return 0;
        if (k < 16) t->outv[k] = v;
        out_sum += v;
    }
    if (!locks_met(t, TIP + 1)) { LAST_CLASS = GZ_REFUSAL_NON_FINAL; return 0; }
    *fee = in_sum > out_sum ? in_sum - out_sum : 0;
    *vs = (3 * bl + len + 3) / 4;
    if (!ignore_floor && FLOOR && *fee * 1000 < FLOOR * *vs) return 2;
    if (conf >= 0) {
        if (*fee < T[conf].fee + *vs || *fee * T[conf].vs <= T[conf].fee * *vs) { LAST_CLASS = GZ_REFUSAL_FEE; return 0; }
        evict(conf);
    }
    t->fee = *fee;
    t->vs = *vs;
    memcpy(t->txid, txid, 32);
    t->live = 1;
    NT++;
    return 1;
}

/* Someone else's transaction spending `o`, evicting a mempool rival. */
static void chain_force(const gz_outpoint_t *o)
{
    uint8_t b[36], label[16] = "forced spend";
    op36(o, b);
    int s = spender(b);
    if (s >= 0) evict(s);
    ctx_t *t = &T[NT++];
    memset(t, 0, sizeof *t);
    label[13] = (uint8_t)++FORCED;
    tr_sha256(label, sizeof label, t->txid);
    t->n_in = 1;
    t->seq[0] = 0xffffffffu;
    memcpy(t->in[0], b, 36);
    t->n_out = 1;
    t->version = 2;
    t->live = 1;
}

/* A transaction of MKT whose best mempool child does not bring the pair to MARKET. */
static int below_market(const ctx_t *t)
{
    int listed = 0;
    for (size_t k = 0; k < NMKT; k++) listed |= memcmp(MKT[k], t->txid, 32) == 0;
    if (!listed) return 0;
    for (size_t i = 0; i < NT; i++) {
        const ctx_t *c = &T[i];
        if (!c->live || c->height != 0) continue;
        for (size_t k = 0; k < c->n_in; k++)
            if (memcmp(c->in[k], t->txid, 32) == 0 && (t->fee + c->fee) * 1000u >= MARKET * (t->vs + c->vs)) return 0;
    }
    return 1;
}

static void chain_mine(void)
{
    TIP++;
    HASHSEQ++;
    for (size_t i = 0; i < NT; i++) {
        ctx_t *t = &T[i];
        int ok = t->live && t->height == 0 && locks_met(t, TIP);
        if (HOLD_ON && memcmp(t->txid, HOLD, 32) == 0) ok = 0;
        if (ok && MARKET && below_market(t)) ok = 0;
        for (size_t k = 0; ok && k < t->n_in; k++) {
            int64_t h = out_height(t->in[k]);
            ok = h > 0 && h < (int64_t)TIP;
        }
        if (ok) t->height = TIP;
    }
}

/* A reorganisation at the same height that leaves `txid` and what came at
 * or after its block out (back to the mempool). */
static void chain_unconfirm(const uint8_t txid[32])
{
    int i = tx_find(txid);
    if (i < 0) abort();
    uint32_t h = T[i].height;
    for (size_t k = 0; k < NT; k++)
        if (T[k].live && T[k].height >= h) T[k].height = 0;
    HASHSEQ++;
}

static void chain_vanish(const uint8_t txid[32])
{
    int i = tx_find(txid);
    if (i >= 0) evict(i);
}

/* ---- the program around the engine --------------------------------------- */

static gz_xe_t X;
static gz_xe_plan_t PLAN;
static gz_runner_t RUN;
static gz_runner_slot_t RSLOTS[8192];
static uint8_t RBYTES[2u << 20];
static gz_action_t LSLOTS[GZ_XE_MAX_STEP_ACTIONS];
static uint8_t LBYTES[1u << 20];
static gz_action_list_t L;
static uint64_t INC;

typedef struct { uint32_t type; size_t off, len; gz_batch_id_t batch; } jrec_t;
static uint8_t JPOOL[8u << 20];
static size_t JUSED, NJ;
static jrec_t J[8192];
static gz_batch_id_t PEND[64];
static size_t NPEND;

static uint8_t BC[8192][32];
static uint8_t BC_CHILD[8192];                     /* 1: a package's child */
static uint32_t BC_TIP[8192];
static size_t NBC;
static int DROP_BCAST;
static size_t NPKG, NPLAIN;               /* packages and plain broadcasts carried out */
static char LOGS[512][96];
static size_t NLOG;
static uint64_t DIGEST;

/* Broadcast results, delivered after each step. */
static struct { uint8_t txid[32]; int outcome; uint8_t cls; } RES[256];
static size_t NRES;
/* A parent refused below the floor alone, waiting for its child. */
static uint8_t PPAR[GZ_XE_MAX_SIGNED];
static size_t PPAR_LEN;
static uint8_t PPAR_TXID[32];

typedef struct {
    int is_tx;
    gz_outpoint_t op;           /* is_tx: op.txid is the txid */
    uint32_t depth;
    int used, fresh, known, failed, pending;
    uint8_t last[32];
    uint32_t last_conf;
} watch_t;
static watch_t W[4096];
static size_t NW;

/* Watches the view answers with FAILED (spent deeper than it follows), or
 * holds with PENDING. */
static gz_outpoint_t FAIL_OP[4];
static size_t N_FAIL_OP;
static uint8_t FAIL_TX[4][32];
static size_t N_FAIL_TX;
static gz_outpoint_t PEND_OP;
static int PEND_ON;
static int HASH_SKEW;                         /* TIP_SYNCED names another block */

static void mix(const void *p, size_t n)
{
    const uint8_t *b = p;
    for (size_t i = 0; i < n; i++) { DIGEST ^= b[i]; DIGEST *= 1099511628211ull; }
}

static int same_op(const gz_outpoint_t *a, const gz_outpoint_t *b)
{
    return a->vout == b->vout && memcmp(a->txid, b->txid, 32) == 0;
}

static watch_t *watch_find(int is_tx, const gz_outpoint_t *o)
{
    for (size_t i = 0; i < NW; i++)
        if (W[i].used && W[i].is_tx == is_tx && memcmp(W[i].op.txid, o->txid, 32) == 0
            && (is_tx || W[i].op.vout == o->vout))
            return &W[i];
    return NULL;
}

static size_t n_watches(void)
{
    size_t n = 0;
    for (size_t i = 0; i < NW; i++) n += W[i].used != 0;
    return n;
}

static void result_c(const uint8_t txid[32], int outcome, uint8_t cls)
{
    if (NRES < 256) { memcpy(RES[NRES].txid, txid, 32); RES[NRES].outcome = outcome; RES[NRES].cls = cls; NRES++; }
}

/* Accepted, or refused below the floor (class fee). */
static void result(const uint8_t txid[32], int outcome)
{
    result_c(txid, outcome, outcome == GZ_BROADCAST_REFUSED ? GZ_REFUSAL_FEE : 0);
}

static void txid_of(const uint8_t *raw, size_t len, uint8_t txid[32])
{
    uint8_t bare[GZ_XE_MAX_SWEEP];
    size_t bl;
    int wit;
    if (!gz_xe_strip_witness(raw, len, bare, sizeof bare, &bl, &wit)) abort();
    gz_tx_txid(bare, bl, txid);
}

/* A parent left waiting with no child after it: refused. */
static void flush_parent(void)
{
    if (PPAR_LEN) result(PPAR_TXID, GZ_BROADCAST_REFUSED);
    PPAR_LEN = 0;
}

static void chain_broadcast(const uint8_t *raw, size_t len)
{
    uint64_t fee, vs, pfee, pvs;
    uint8_t txid[32];
    int r;
    txid_of(raw, len, txid);
    if (PPAR_LEN) {                                /* the child of a parent below the floor? */
        int ok = chain_try(PPAR, PPAR_LEN, 1, &pfee, &pvs) == 1;
        int c = ok ? chain_try(raw, len, 1, &fee, &vs) : 0;
        if (ok && c == 1 && (pfee + fee) * 1000 >= FLOOR * (pvs + vs)) {
            result(PPAR_TXID, GZ_BROADCAST_ACCEPTED);
            result(txid, GZ_BROADCAST_ACCEPTED);
            PPAR_LEN = 0;
            return;
        }
        if (c == 1) chain_vanish(txid);
        if (ok) chain_vanish(PPAR_TXID);
        flush_parent();
    }
    r = chain_try(raw, len, 0, &fee, &vs);
    if (r == 2 && len <= sizeof PPAR) {
        memcpy(PPAR, raw, len);
        PPAR_LEN = len;
        memcpy(PPAR_TXID, txid, 32);
        return;
    }
    result_c(txid, r == 1 ? GZ_BROADCAST_ACCEPTED : GZ_BROADCAST_REFUSED, r == 1 ? 0 : LAST_CLASS);
}

/* The fee and vsize of `raw`, its inputs' values from `in_of` (the parent's
 * outputs for a child) or the chain; 0 if it does not parse. */
static int fee_vs(const uint8_t *raw, size_t len, const uint8_t *par, size_t plen, uint64_t *fee, uint64_t *vs)
{
    uint8_t bare[GZ_XE_MAX_SWEEP], pbare[GZ_XE_MAX_SWEEP], ptxid[32];
    size_t bl, pbl = 0;
    int wit;
    gz_tx_info_t info, pinfo;
    uint64_t in = 0, outs = 0, v;
    const uint8_t *op, *sc;
    size_t sl;
    uint32_t seq;
    if (!gz_xe_strip_witness(raw, len, bare, sizeof bare, &bl, &wit) || !gz_tx_parse(bare, bl, &info)) return 0;
    if (par && (!gz_xe_strip_witness(par, plen, pbare, sizeof pbare, &pbl, &wit) || !gz_tx_parse(pbare, pbl, &pinfo)))
        return 0;
    if (par) gz_tx_txid(pbare, pbl, ptxid);
    for (size_t k = 0; k < info.n_in; k++) {
        if (!gz_tx_input(bare, bl, &info, k, &op, &sl, &seq)) return 0;
        if (par && memcmp(op, ptxid, 32) == 0) {
            if (!gz_tx_output(pbare, pbl, &pinfo, vout_of(op), &v, &sc, &sl)) return 0;
            in += v;
        } else {
            in += out_value(op);
        }
    }
    for (size_t k = 0; k < info.n_out; k++) {
        if (!gz_tx_output(bare, bl, &info, k, &v, &sc, &sl)) return 0;
        outs += v;
    }
    *fee = in > outs ? in - outs : 0;
    *vs = (3 * bl + len + 3) / 4;
    return 1;
}

/* RBF_ON: 1 the package may go on (no conflict, or it replaced it), 0 refused. */
static int rbf_package(const uint8_t *p, size_t pl, const uint8_t *c, size_t cl)
{
    uint8_t bare[GZ_XE_MAX_SWEEP];
    size_t bl, sl;
    int wit, s = -1;
    gz_tx_info_t info;
    const uint8_t *op;
    uint32_t seq;
    uint64_t pf, pv, cf, cv, of, ov;
    if (!gz_xe_strip_witness(p, pl, bare, sizeof bare, &bl, &wit) || !gz_tx_parse(bare, bl, &info)) return 1;
    for (size_t k = 0; k < info.n_in && s < 0; k++) {
        if (!gz_tx_input(bare, bl, &info, k, &op, &sl, &seq)) return 1;
        s = spender(op);
        if (s >= 0 && T[s].height != 0) s = -1;
    }
    if (s < 0) return 1;
    if (!fee_vs(p, pl, NULL, 0, &pf, &pv) || !fee_vs(c, cl, p, pl, &cf, &cv)) return 0;
    of = T[s].fee + PIN_FEE;
    ov = T[s].vs + PIN_VS;
    if (pf + cf < of + (pv + cv) || (pf + cf) * ov <= of * (pv + cv)) return 0;
    evict(s);
    return 1;
}

static void exec(void *ctx, const gz_action_t *a)
{
    (void)ctx;
    mix(&a->kind, sizeof a->kind);
    switch (a->kind) {
    case GZ_ACTION_SAVE:
        for (size_t i = 0; i < a->u.save.n_records; i++) {
            const gz_record_t *r = &a->u.save.records[i];
            if (JUSED + r->bytes.len > sizeof JPOOL || NJ == sizeof J / sizeof J[0]) abort();
            memcpy(JPOOL + JUSED, r->bytes.data, r->bytes.len);
            J[NJ].type = r->type; J[NJ].off = JUSED; J[NJ].len = r->bytes.len; J[NJ].batch = a->u.save.batch;
            JUSED += r->bytes.len;
            NJ++;
            mix(&r->type, 4);
            mix(r->bytes.data, r->bytes.len);
        }
        PEND[NPEND++] = a->u.save.batch;
        break;
    case GZ_ACTION_BROADCAST:
        NPLAIN++;
        mix(a->u.broadcast.tx.data, a->u.broadcast.tx.len);
        if (DROP_BCAST) break;
        if (NBC == sizeof BC / sizeof BC[0]) abort();
        txid_of(a->u.broadcast.tx.data, a->u.broadcast.tx.len, BC[NBC]);
        BC_CHILD[NBC] = 0;
        BC_TIP[NBC++] = TIP;
        chain_broadcast(a->u.broadcast.tx.data, a->u.broadcast.tx.len);
        break;
    case GZ_ACTION_BROADCAST_PACKAGE: {   /* the parent, then its child (action.h, PACKAGES) */
        const uint8_t *t = a->u.broadcast_package.txs.data;
        size_t pl = a->u.broadcast_package.parent_len, cl = a->u.broadcast_package.txs.len - pl;
        NPKG++;
        mix(&pl, sizeof pl);
        mix(t, pl + cl);
        if (DROP_BCAST) break;
        if (NBC + 2 > sizeof BC / sizeof BC[0]) abort();
        txid_of(t, pl, BC[NBC]);
        BC_CHILD[NBC] = 0;
        BC_TIP[NBC++] = TIP;
        txid_of(t + pl, cl, BC[NBC]);
        BC_CHILD[NBC] = 1;
        BC_TIP[NBC++] = TIP;
        if (REFUSE_AT_BASE && TIP >= REFUSE_AT_BASE && TIP - REFUSE_AT_BASE < 64
            && (REFUSE_AT_P[TIP - REFUSE_AT_BASE] || REFUSE_AT_C[TIP - REFUSE_AT_BASE])) {
            uint32_t k = TIP - REFUSE_AT_BASE;
            if (REFUSE_AT_P[k]) result_c(BC[NBC - 2], GZ_BROADCAST_REFUSED, REFUSE_AT_P[k]);
            else chain_broadcast(t, pl);                                    /* the parent taken, its child not */
            result_c(BC[NBC - 1], GZ_BROADCAST_REFUSED, REFUSE_AT_C[k] ? REFUSE_AT_C[k] : REFUSE_AT_P[k]);
            break;
        }
        if (REFUSE_N > 0) {
            REFUSE_N--;
            result_c(BC[NBC - 2], GZ_BROADCAST_REFUSED, REFUSE_N_CLASS);
            result_c(BC[NBC - 1], GZ_BROADCAST_REFUSED, REFUSE_N_CLASS);
            break;
        }
        if (REFUSE_PKG_UNTIL && TIP < REFUSE_PKG_UNTIL) {           /* the probe's node */
            result_c(BC[NBC - 2], GZ_BROADCAST_REFUSED, REFUSE_PKG_CLASS);
            result_c(BC[NBC - 1], GZ_BROADCAST_REFUSED, REFUSE_PKG_CLASS);
            break;
        }
        if (SPIN_ON && memcmp(BC[NBC - 2], SPIN_TXID, 32) == 0) {
            uint64_t cf = 0, cv = 0;
            if (!fee_vs(t + pl, cl, t, pl, &cf, &cv) || cf < SPIN_FEE + cv || cf * 1000u <= SPIN_FEE * cv) {
                result_c(BC[NBC - 2], GZ_BROADCAST_REFUSED, GZ_REFUSAL_FEE);
                result_c(BC[NBC - 1], GZ_BROADCAST_REFUSED, GZ_REFUSAL_FEE);
                break;
            }
        }
        if (RBF_ON && !rbf_package(t, pl, t + pl, cl)) {             /* a replacement paying too little */
            result_c(BC[NBC - 2], GZ_BROADCAST_REFUSED, GZ_REFUSAL_FEE);
            result_c(BC[NBC - 1], GZ_BROADCAST_REFUSED, GZ_REFUSAL_FEE);
            break;
        }
        chain_broadcast(t, pl);
        chain_broadcast(t + pl, cl);
        break;
    }
    case GZ_ACTION_WATCH_OUTPOINT:
    case GZ_ACTION_WATCH_TX: {
        int is_tx = a->kind == GZ_ACTION_WATCH_TX;
        gz_outpoint_t o;
        memset(&o, 0, sizeof o);
        if (is_tx) memcpy(o.txid, a->u.watch_tx.txid, 32);
        else o = a->u.watch_outpoint.outpoint;
        watch_t *w = watch_find(is_tx, &o);
        mix(&o, sizeof o);
        if (!w) { w = &W[NW++]; memset(w, 0, sizeof *w); w->op = o; w->is_tx = is_tx; w->used = 1; }
        w->depth = is_tx ? a->u.watch_tx.depth : a->u.watch_outpoint.depth;
        w->fresh = 1;
        w->known = 0;
        w->failed = 0;
        w->pending = 0;
        break;
    }
    case GZ_ACTION_UNWATCH: {
        gz_outpoint_t o = a->u.unwatch.what;
        if (a->u.unwatch.is_tx) o.vout = 0;
        watch_t *w = watch_find(a->u.unwatch.is_tx, &o);
        if (w) w->used = 0;
        break;
    }
    case GZ_ACTION_NOTIFY: {
        gz_bytes_t v;
        mix(a->u.notify.bytes.data, a->u.notify.bytes.len);
        if (a->u.notify.code == GZ_NOTIFY_LOG && gz_rec_find(a->u.notify.bytes, 0, &v) == 1 && NLOG < 512) {
            size_t n = v.len < 95 ? v.len : 95;
            memcpy(LOGS[NLOG], v.data, n);
            LOGS[NLOG++][n] = 0;
        }
        break;
    }
    default:
        break;
    }
}

static void deliver_results(void);

static void submit(void)
{
    CHECK(gz_runner_submit(&RUN, &L) == GZ_OK);
    for (size_t i = 0; i < NPEND; i++) CHECK(gz_runner_confirm(&RUN, PEND[i]) == GZ_OK);
    NPEND = 0;
    flush_parent();
}

static void feed(const gz_event_t *ev)
{
    gz_action_list_reset(&L);
    CHECK(gz_xe_handle(&X, ev, &L) == GZ_OK);
    submit();
    deliver_results();
}

static int DELIVERING;
static void deliver_results(void)
{
    if (DELIVERING) return;
    DELIVERING = 1;
    for (size_t i = 0; i < NRES; i++) {
        gz_event_t ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_CHAIN;
        ev.u.chain.kind = GZ_CHAIN_BROADCAST_RESULT;
        memcpy(ev.u.chain.txid, RES[i].txid, 32);
        ev.u.chain.outcome = (gz_broadcast_outcome_t)RES[i].outcome;
        if (RES[i].outcome == GZ_BROADCAST_REFUSED) {
            ev.u.chain.reason.data = (const uint8_t *)"min relay fee not met";
            ev.u.chain.reason.len = 21;
            ev.u.chain.refusal = RES[i].cls;
        }
        gz_action_list_reset(&L);
        CHECK(gz_xe_handle(&X, &ev, &L) == GZ_OK);
        CHECK(gz_runner_submit(&RUN, &L) == GZ_OK);
        for (size_t k = 0; k < NPEND; k++) CHECK(gz_runner_confirm(&RUN, PEND[k]) == GZ_OK);
        NPEND = 0;
    }
    NRES = 0;
    DELIVERING = 0;
}

static void chain_ev_full(gz_chain_kind_t k, uint32_t height, const gz_outpoint_t *o, const uint8_t *txid, uint32_t conf,
                          int is_tx)
{
    gz_event_t ev;
    uint32_t h = HASHSEQ + (k == GZ_CHAIN_TIP_SYNCED ? (uint32_t)HASH_SKEW : 0u);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = k;
    ev.u.chain.height = height;
    if (o) ev.u.chain.outpoint = *o;
    if (txid) memcpy(ev.u.chain.txid, txid, 32);
    ev.u.chain.confirmations = conf;
    ev.u.chain.is_tx = is_tx;
    ev.u.chain.block_hash[0] = (uint8_t)h; ev.u.chain.block_hash[1] = (uint8_t)(h >> 8);
    ev.u.chain.block_hash[31] = 1;
    feed(&ev);
}

static void chain_ev(gz_chain_kind_t k, uint32_t height, const gz_outpoint_t *o, const uint8_t *txid, uint32_t conf)
{
    chain_ev_full(k, height, o, txid, conf, 0);
}

static int is_failed(const watch_t *w)
{
    if (w->is_tx) {
        for (size_t i = 0; i < N_FAIL_TX; i++) if (memcmp(FAIL_TX[i], w->op.txid, 32) == 0) return 1;
        return 0;
    }
    for (size_t i = 0; i < N_FAIL_OP; i++) if (same_op(&FAIL_OP[i], &w->op)) return 1;
    return 0;
}

/* What the chain view says about one watch now (action.h's rules). */
static void report(watch_t *w, int first)
{
    if (w->failed || w->pending) return;
    if (w->is_tx) {
        int i = tx_find(w->op.txid);
        uint32_t conf = i >= 0 && T[i].height ? TIP - T[i].height + 1 : 0;
        uint8_t txid[32];
        memcpy(txid, w->op.txid, 32);
        if (conf && (first || (conf != w->last_conf && conf <= w->depth) || !w->known)) {
            w->known = 1;
            w->last_conf = conf;
            chain_ev_full(GZ_CHAIN_TX_CONFIRMED, T[i].height, NULL, txid, conf, 1);
        } else if (!conf && w->known) {
            w->known = 0;
            w->last_conf = 0;
            chain_ev_full(GZ_CHAIN_TX_UNCONFIRMED, 0, NULL, txid, 0, 1);
        }
        return;
    }
    uint8_t b[36];
    op36(&w->op, b);
    int s = spender(b);
    if (s < 0) {   /* a spender told before that vanished: reported, as the program does (review rev2nd191 F1) */
        if (w->known && !SILENT_VANISH) {
            gz_outpoint_t o = w->op;
            uint8_t was[32];
            memcpy(was, w->last, 32);
            w->known = 0;
            w->last_conf = 0;
            chain_ev(GZ_CHAIN_OUTPOINT_UNSPENT, 0, &o, was, 0);
        }
        return;
    }
    uint32_t conf = T[s].height ? TIP - T[s].height + 1 : 0;
    int same = w->known && memcmp(w->last, T[s].txid, 32) == 0;
    int tell = first || !same || (conf != w->last_conf && (conf == 0 || conf <= w->depth));
    if (!tell) return;
    w->known = 1;
    memcpy(w->last, T[s].txid, 32);
    w->last_conf = conf;
    gz_outpoint_t o = w->op;
    uint8_t txid[32];
    memcpy(txid, T[s].txid, 32);
    chain_ev(GZ_CHAIN_OUTPOINT_SPENT, T[s].height, &o, txid, conf);
}

static void synced_ev(watch_t *w, gz_chain_kind_t k)
{
    gz_outpoint_t o = w->op;
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = k;
    ev.u.chain.is_tx = w->is_tx;
    if (w->is_tx) memcpy(ev.u.chain.txid, o.txid, 32);
    else ev.u.chain.outpoint = o;
    feed(&ev);
}

/* Answer every watch set since the last answer: its state, then SYNCED
 * (or FAILED, or PENDING). */
static void settle(void)
{
    for (int again = 1; again;) {
        again = 0;
        for (size_t i = 0; i < NW; i++) {
            if (!W[i].used || !W[i].fresh) continue;
            W[i].fresh = 0;
            again = 1;
            if (is_failed(&W[i])) { W[i].failed = 1; synced_ev(&W[i], GZ_CHAIN_WATCH_FAILED); continue; }
            if (PEND_ON && !W[i].is_tx && same_op(&PEND_OP, &W[i].op)) {
                W[i].pending = 1;
                synced_ev(&W[i], GZ_CHAIN_WATCH_PENDING);
                continue;
            }
            report(&W[i], 1);
            synced_ev(&W[i], GZ_CHAIN_WATCH_SYNCED);
        }
    }
}

static void release_pending(void)
{
    PEND_ON = 0;
    for (size_t i = 0; i < NW; i++)
        if (W[i].used && W[i].pending) {
            W[i].pending = 0;
            report(&W[i], 1);
            synced_ev(&W[i], GZ_CHAIN_WATCH_SYNCED);
        }
}

static void tip_events(void)
{
    chain_ev(GZ_CHAIN_NEW_TIP, TIP, NULL, NULL, 0);
    for (size_t i = 0; i < NW; i++)
        if (W[i].used && !W[i].fresh) report(&W[i], 0);
    settle();
    chain_ev(GZ_CHAIN_TIP_SYNCED, TIP, NULL, NULL, 0);
    settle();
}

static void block(void)
{
    chain_mine();
    tip_events();
}

static int ended(uint8_t *how)
{
    uint8_t h = 0;
    int e = gz_xe_has_ended(&X, &h);
    if (how) *how = h;
    return e;
}

static void run_until_end(unsigned limit)
{
    for (unsigned i = 0; i < limit && !ended(NULL); i++) block();
}

/* ---- the sweep port ------------------------------------------------------ */

typedef struct {
    uint32_t tip, locktime, rate;
    size_t n;
    gz_xe_sweep_in_t in[GZ_XE_MAX_SWEEP_IN];
} call_t;
static call_t CALLS[256];
static size_t NCALL;
/* Port faults (T2): 0 none; 1 fails; 2 input 0's txid altered; 3 lock time
 * + 1; 4 every non-CSV sequence final; 5 an extra input; 6 the last input
 * missing; 7 the first two swapped; 8 the last input's witness empty; 9
 * version 1; 10 a scriptSig on input 0; 11 no witness at all; 12 the last
 * input's txid altered; 13 every CSV sequence one short; 14 every non-CSV
 * sequence with bit 31 clear (a relative lock of one block). Version and
 * non-CSV sequence: SWEEP_V 3 with 0xfffffffd (6.8), or 2 with 0xfffffffe. */
static int MODE;
static uint32_t WALLET_RATE;                  /* what the port's fee_rate answers; 0 none */
static uint32_t port_rate(void *ctx) { (void)ctx; return WALLET_RATE; }

static void le32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

static int SWEEP_SAME_ADDR;   /* B0-10: the same inputs make the same sweep (a real port's), not a fresh address */
static int fake_sweep(void *ctx, const uint8_t scope[32], const gz_xe_sweep_in_t *in, size_t n, uint32_t locktime,
                      uint32_t rate, uint8_t *tx, size_t cap, size_t *tx_len)
{
    gz_xe_sweep_in_t ins[GZ_XE_MAX_SWEEP_IN + 1];
    size_t at = 0, ni = n;
    uint64_t sum = 0;
    (void)ctx;
    if (memcmp(scope, SCOPE, 32) != 0 || n == 0 || n > GZ_XE_MAX_SWEEP_IN || NCALL >= 256) return 0;
    CALLS[NCALL].tip = TIP;
    CALLS[NCALL].locktime = locktime;
    CALLS[NCALL].rate = rate;
    CALLS[NCALL].n = n;
    memcpy(CALLS[NCALL].in, in, n * sizeof *in);
    NCALL++;
    if (MODE == 1 || cap < 128 + (n + 1) * 120) return 0;
    memcpy(ins, in, n * sizeof *in);
    for (size_t i = 0; i < n; i++) sum += in[i].amount;
    if (MODE == 2) ins[0].outpoint.txid[0] ^= 1;
    if (MODE == 12) ins[n - 1].outpoint.txid[0] ^= 1;
    if (MODE == 5) { memset(&ins[ni], 0, sizeof ins[ni]); ins[ni].outpoint = FUND; ni++; }
    if (MODE == 6 && ni > 1) ni--;
    if (MODE == 7 && ni > 1) { gz_xe_sweep_in_t t = ins[0]; ins[0] = ins[1]; ins[1] = t; }
    le32(tx + at, MODE == 9 ? 1 : SWEEP_V); at += 4;
    if (MODE != 11) { tx[at++] = 0; tx[at++] = 1; }
    tx[at++] = (uint8_t)ni;
    for (size_t i = 0; i < ni; i++) {
        uint32_t seq = ins[i].csv ? (MODE == 13 ? ins[i].csv - 1 : ins[i].csv) : (MODE == 4 ? 0xffffffffu : MODE == 14 ? 0x00000001u : SWEEP_V == 3 ? 0xfffffffdu : 0xfffffffeu);
        op36(&ins[i].outpoint, tx + at); at += 36;
        if (MODE == 10 && i == 0) { tx[at++] = 1; tx[at++] = 0x51; }
        else tx[at++] = 0;
        le32(tx + at, seq); at += 4;
    }
    tx[at++] = 1;
    for (int i = 0; i < 8; i++) tx[at++] = (uint8_t)((sum - 500) >> (8 * i));
    tx[at++] = 34; tx[at++] = 0x51; tx[at++] = 0x20;
    memset(tx + at, 0xab, 32);                                  /* a fresh address per call: */
    tx[at] = SWEEP_SAME_ADDR ? 0 : (uint8_t)NCALL; at += 32;    /* each sweep its own txid (B0-10: or the same) */
    if (MODE != 11)
        for (size_t i = 0; i < ni; i++) {
            if (MODE == 8 && i == ni - 1) { tx[at++] = 0; continue; }
            tx[at++] = 1; tx[at++] = 64; memset(tx + at, 0x77, 64); at += 64;
        }
    le32(tx + at, MODE == 3 ? locktime + 1 : locktime); at += 4;
    *tx_len = at;
    {
        static uint8_t bare[1u << 16];
        size_t bl;
        int w;
        if (N_SWEEP_TXID < 256 && gz_xe_strip_witness(tx, at, bare, sizeof bare, &bl, &w))
            gz_tx_txid(bare, bl, SWEEP_TXID[N_SWEEP_TXID++]);
    }
    return 1;
}

/* ---- set-up --------------------------------------------------------------- */

static void reset_chain(void)
{
    NT = 0;
    TIP = TIP0;
    HASHSEQ = 1;
    FORCED = 0;
    FLOOR = 0;
    REJECT_SWEEPS = 0;
    REJECT_CLASS = GZ_REFUSAL_OTHER;
    HOLD_ON = 0;
    MARKET = 0;
    NMKT = 0;
    SILENT_VANISH = 0;
    N_FAIL_OP = 0;
    N_FAIL_TX = 0;
    PEND_ON = 0;
    HASH_SKEW = 0;
    PPAR_LEN = 0;
    RBF_ON = 0;
    PIN_FEE = 0;
    PIN_VS = 0;
    SPIN_ON = 0;
    SPIN_FEE = 0;
    REFUSE_PKG_UNTIL = 0;
    REFUSE_PKG_CLASS = GZ_REFUSAL_OTHER;
    REFUSE_AT_BASE = 0;
    memset(REFUSE_AT_P, 0, sizeof REFUSE_AT_P);
    memset(REFUSE_AT_C, 0, sizeof REFUSE_AT_C);
    REFUSE_N = 0;
    REFUSE_N_CLASS = GZ_REFUSAL_FEE;
}

static void reset_engine(void)
{
    gz_xe_port_t port = { fake_sweep, port_rate, NULL, NULL, NULL, NULL, NULL };
    NJ = 0; JUSED = 0; NPEND = 0; NBC = 0; NLOG = 0; NW = 0; NCALL = 0; NRES = 0; NPKG = 0; NPLAIN = 0;
    DIGEST = 14695981039346656037ull;
    DROP_BCAST = 0; MODE = 0; VERIFY_OK = 1; WALLET_RATE = 0; SWEEP_V = 3; N_SWEEP_TXID = 0;
    CHECK(gz_xe_init(&X, SCOPE, &port) == GZ_OK);
    CHECK(gz_runner_init(&RUN, RSLOTS, sizeof RSLOTS / sizeof RSLOTS[0], RBYTES, sizeof RBYTES, ++INC, exec, NULL) == GZ_OK);
    gz_action_list_init(&L, LSLOTS, sizeof LSLOTS / sizeof LSLOTS[0], LBYTES, sizeof LBYTES);
}

static void begin(uint8_t why)
{
    int refused = -1;
    gz_action_list_reset(&L);
    CHECK(gz_xe_begin(&X, &PLAN, why, PLAN.host ? RATE : 0, &L, &refused) == GZ_OK);
    CHECK(refused == 0);
    submit();
    deliver_results();
    settle();
}

/* A crash and a start from the journal (the runner, the watches and the
 * engine's memory are gone; the journal and the chain stay). Returns the
 * kinds of the first two actions of the start step, and the first
 * broadcast's txid. */
static uint8_t FIRST_TXID[32], FIRST_CHILD_TXID[32];
static uint64_t RESTART_CAP;                       /* B0-10: the fee cap set again at the start; 0 the default */
static void (*RESTART_HOOK)(void);                 /* B0-14: what the program tells the engine again at a start */
static int RESTART_BUMP;                           /* B0-1 fix round 2: the start has the bump port (unlocked) */
static int fake_bump(void *ctx, const uint8_t scope[32], const uint8_t txid[32], uint32_t vout, uint64_t amount,
                     uint64_t fee, uint8_t *tx, size_t cap, size_t *tx_len);
static int fake_child_verify(void *ctx, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34]);
static void restart(gz_action_kind_t first[2])
{
    gz_xe_port_t port = { fake_sweep, port_rate, NULL, RESTART_BUMP ? fake_bump : NULL, fake_child_verify, NULL, NULL };
    int more = 1;
    DROP_BCAST = 0;
    NW = 0;
    NPEND = 0;
    CHECK(gz_xe_init(&X, SCOPE, &port) == GZ_OK);
    if (RESTART_CAP) gz_xe_set_fee_cap(&X, RESTART_CAP);
    CHECK(gz_runner_init(&RUN, RSLOTS, sizeof RSLOTS / sizeof RSLOTS[0], RBYTES, sizeof RBYTES, ++INC, exec, NULL) == GZ_OK);
    for (size_t i = 0; i < NJ; i++) {
        gz_record_t r;
        gz_batch_id_t at = J[i].batch;                 /* the batch it was saved in */
        r.type = J[i].type;
        r.bytes.data = JPOOL + J[i].off;
        r.bytes.len = J[i].len;
        CHECK(gz_xe_load(&X, &r, at) == GZ_OK);
    }
    if (RESTART_HOOK) RESTART_HOOK();
    gz_action_list_reset(&L);
    CHECK(gz_xe_resume(&X, &L, &more) == GZ_OK);
    CHECK(more == 0);
    first[0] = L.count > 0 ? L.slots[0].kind : (gz_action_kind_t)0;
    first[1] = L.count > 1 ? L.slots[1].kind : (gz_action_kind_t)0;
    memset(FIRST_TXID, 0, 32);
    memset(FIRST_CHILD_TXID, 0, 32);
    if (L.count > 0 && L.slots[0].kind == GZ_ACTION_BROADCAST_PACKAGE)
        txid_of(L.slots[0].u.broadcast_package.txs.data + L.slots[0].u.broadcast_package.parent_len,
                L.slots[0].u.broadcast_package.txs.len - L.slots[0].u.broadcast_package.parent_len, FIRST_CHILD_TXID);
    if (L.count > 0 && L.slots[0].kind == GZ_ACTION_BROADCAST)
        txid_of(L.slots[0].u.broadcast.tx.data, L.slots[0].u.broadcast.tx.len, FIRST_TXID);
    if (L.count > 0 && L.slots[0].kind == GZ_ACTION_BROADCAST_PACKAGE)
        txid_of(L.slots[0].u.broadcast_package.txs.data, L.slots[0].u.broadcast_package.parent_len, FIRST_TXID);
    submit();
    deliver_results();
    tip_events();
}

static const uint8_t *step_txid(size_t i) { return PLAN.node[PLAN.step[i].node].txid; }

static int first_bcast(const uint8_t txid[32])
{
    for (size_t i = 0; i < NBC; i++)
        if (memcmp(BC[i], txid, 32) == 0) return (int)i;
    return -1;
}

static size_t count_bcast_after(const uint8_t txid[32], size_t from)
{
    size_t n = 0;
    for (size_t i = from; i < NBC; i++) n += memcmp(BC[i], txid, 32) == 0;
    return n;
}

static int has_log(const char *what)
{
    size_t n = strlen(what);
    for (size_t i = 0; i < NLOG; i++)
        if (strncmp(LOGS[i], what, n) == 0) return 1;
    return 0;
}

static size_t count_log(const char *what)
{
    size_t n = strlen(what), c = 0;
    for (size_t i = 0; i < NLOG; i++) c += strncmp(LOGS[i], what, n) == 0;
    return c;
}

/* The last journaled exit_step state of step i, 0 if none. */
static int journal_step(size_t i)
{
    int st = 0;
    for (size_t k = 0; k < NJ; k++) {
        gz_bytes_t s = { JPOOL + J[k].off, J[k].len }, v;
        if (J[k].type != GZ_XE_REC_STEP) continue;
        if (gz_rec_find(s, 2, &v) != 1 || v.len != 2 || gz_get_u16(v.data) != i) continue;
        if (gz_rec_find(s, 6, &v) == 1 && v.len == 1) st = v.data[0];
    }
    return st;
}

/* exit_step records of step i in state `state`, from journal record `from` on. */
static size_t journal_step_count(size_t i, int state, size_t from)
{
    size_t n = 0;
    for (size_t k = from; k < NJ; k++) {
        gz_bytes_t s = { JPOOL + J[k].off, J[k].len }, v;
        if (J[k].type != GZ_XE_REC_STEP) continue;
        if (gz_rec_find(s, 2, &v) != 1 || v.len != 2 || gz_get_u16(v.data) != i) continue;
        n += gz_rec_find(s, 6, &v) == 1 && v.len == 1 && v.data[0] == state;
    }
    return n;
}

static size_t journal_count(uint32_t type)
{
    size_t n = 0;
    for (size_t k = 0; k < NJ; k++) n += J[k].type == type;
    return n;
}

static size_t journal_done(uint8_t how)
{
    size_t n = 0;
    for (size_t k = 0; k < NJ; k++) {
        gz_bytes_t s = { JPOOL + J[k].off, J[k].len }, v;
        if (J[k].type == GZ_XE_REC_SWEEP_DONE && gz_rec_find(s, 4, &v) == 1 && v.len == 1 && v.data[0] == how) n++;
    }
    return n;
}

static int journal_class(const gz_outpoint_t *o, uint8_t cls)
{
    for (size_t k = 0; k < NJ; k++) {
        gz_bytes_t s = { JPOOL + J[k].off, J[k].len }, v, c;
        if (J[k].type != GZ_XE_REC_SEEN) continue;
        if (gz_rec_find(s, 2, &v) != 1 || v.len != 36) continue;
        /* the outpoint as saved: txid, then the index as a big-endian u32 */
        if (memcmp(v.data, o->txid, 32) != 0 || gz_get_u32(v.data + 32) != o->vout) continue;
        if (gz_rec_find(s, 6, &c) == 1 && c.len == 1 && c.data[0] == cls) return 1;
    }
    return 0;
}

static void fresh_member(uint32_t n, uint8_t d, int *member)
{
    gz_xe_tree_in_t in;
    uint8_t own[33];
    build(n);
    *member = member_at(d);
    CHECK(*member >= 0);
    if (*member < 0) abort();
    in = tin();
    memcpy(own, MEM[*member], 33);
    CHECK(gz_xe_plan_member(&in, (uint32_t)*member, own, &PLAN) == GZ_XE_PLAN_OK);
    CHECK(PLAN.n_steps == (uint16_t)(d + 2));
    reset_chain();
    reset_engine();
    tip_events();
}

/* Put the first k steps of `p` on chain, as a sibling would, one a block. */
static void confirm_steps(const gz_xe_plan_t *p, size_t k)
{
    uint64_t fee, vs;
    for (size_t i = 0; i < k; i++) {
        CHECK(chain_try(p->step[i].tx, p->step[i].len, 1, &fee, &vs) == 1);
        chain_mine();
    }
}

static void confirm_prefix(size_t k) { confirm_steps(&PLAN, k); }

static void host_plan(uint32_t n, const uint8_t *owed)
{
    gz_xe_tree_in_t in;
    build(n);
    in = tin();
    CHECK(gz_xe_plan_host(&in, owed ? owed : NO_OWED, &PLAN) == GZ_XE_PLAN_OK);
    reset_chain();
    reset_engine();
    tip_events();
}

static int is_child_of(uint16_t c, uint16_t p) { return PLAN.node[c].parent == p; }

static int host_index(const uint8_t txid[32])
{
    for (uint16_t i = 0; i < PLAN.n_nodes; i++)
        if (memcmp(PLAN.node[i].txid, txid, 32) == 0) return i;
    return -1;
}

static int offered(const gz_outpoint_t *o)
{
    for (size_t c = 0; c < NCALL; c++)
        for (size_t i = 0; i < CALLS[c].n; i++)
            if (same_op(&CALLS[c].in[i].outpoint, o)) return 1;
    return 0;
}

static void input_op(const gz_xe_plan_t *p, uint16_t i, gz_outpoint_t *o)
{
    if (p->node[i].parent == GZ_XE_FUNDING) { *o = p->funding; return; }
    memcpy(o->txid, p->node[p->node[i].parent].txid, 32);
    o->vout = p->node[i].parent_vout;
}

/* ---- 1. plans, and starting ------------------------------------------------- */

static void test_plans(void)
{
    gz_xe_tree_in_t in;
    uint8_t own[33];
    static gz_tree_t SAVED;
    int refused;
    build(4);
    in = tin();
    memcpy(own, MEM[1], 33);
    CHECK(gz_xe_plan_member(&in, 1, own, &PLAN) == GZ_XE_PLAN_OK);
    CHECK(gz_xe_plan_member(&in, 2, own, &PLAN) == GZ_XE_PLAN_NOT_OURS);     /* another member's leaf */
    CHECK(gz_xe_plan_member(&in, 4, own, &PLAN) == GZ_XE_PLAN_NOT_OURS);     /* past the members */
    memcpy(own, HOSTK, 33);
    CHECK(gz_xe_plan_member(&in, 0, own, &PLAN) == GZ_XE_PLAN_NOT_OURS);     /* the host's key */
    CHECK(gz_xe_plan_member(NULL, 0, own, &PLAN) == GZ_XE_PLAN_ARGUMENT);
    CHECK(gz_xe_plan_host(&in, NO_OWED, &PLAN) == GZ_XE_PLAN_OK);
    CHECK(PLAN.host && PLAN.n_steps == 1 && PLAN.n_nodes == TREE.n_nodes);

    /* The verifier: required, and asked about every step (M7). */
    memcpy(own, MEM[1], 33);
    VERIFY_CALLS = 0;
    CHECK(gz_xe_plan_member(&in, 1, own, &PLAN) == GZ_XE_PLAN_OK && VERIFY_CALLS == PLAN.n_steps);
    VERIFY_OK = 0;
    CHECK(gz_xe_plan_member(&in, 1, own, &PLAN) == GZ_XE_PLAN_BAD_SIGNATURE);
    memset(&PLAN, 0x5a, sizeof PLAN);
    CHECK(gz_xe_plan_host(&in, NO_OWED, &PLAN) == GZ_XE_PLAN_BAD_SIGNATURE);
    CHECK(PLAN.n_nodes == 0 && PLAN.host == 0 && PLAN.profile == 0);       /* no partial plan claims INTERIM */
    VERIFY_OK = 1;
    in.verify = NULL;
    CHECK(gz_xe_plan_member(&in, 1, own, &PLAN) == GZ_XE_PLAN_ARGUMENT);
    in = tin();
    /* A member with a channel or a balance is not the tree half (M5). */
    in.has_channel = 1;
    CHECK(gz_xe_plan_member(&in, 1, own, &PLAN) == GZ_XE_PLAN_NOT_TREE_HALF);
    in.has_channel = 0;
    in.balance_sat = 1;
    CHECK(gz_xe_plan_member(&in, 1, own, &PLAN) == GZ_XE_PLAN_NOT_TREE_HALF);
    in = tin();

    /* A tree whose transactions do not chain, or are not what the tree says. */
    memcpy(&SAVED, &TREE, sizeof TREE);
    {
        gz_tree_node_t *lf = &TREE.node[TREE.leaf_state[1]];
        lf->tx[10] ^= 1;                                       /* the leaf's input altered */
        gz_tx_txid(lf->tx, lf->tx_len, lf->txid);
        CHECK(gz_xe_plan_member(&in, 1, own, &PLAN) == GZ_XE_PLAN_BAD_TREE);
        memcpy(&TREE, &SAVED, sizeof TREE);
        lf->tx[0] = 2;                                         /* version 2, not TRUC */
        gz_tx_txid(lf->tx, lf->tx_len, lf->txid);
        CHECK(gz_xe_plan_member(&in, 1, own, &PLAN) == GZ_XE_PLAN_BAD_TREE);
        memcpy(&TREE, &SAVED, sizeof TREE);
        lf->tx[lf->tx_len - 4 - 4 - 1 - 8] ^= 1;               /* the anchor's value (low byte) */
        gz_tx_txid(lf->tx, lf->tx_len, lf->txid);
        CHECK(gz_xe_plan_member(&in, 1, own, &PLAN) == GZ_XE_PLAN_BAD_TREE);
        memcpy(&TREE, &SAVED, sizeof TREE);
        TREE.node[0].tx[0] = 2;                                /* the root, for the host */
        gz_tx_txid(TREE.node[0].tx, TREE.node[0].tx_len, TREE.node[0].txid);
        memset(&PLAN, 0x5a, sizeof PLAN);
        CHECK(gz_xe_plan_host(&in, NO_OWED, &PLAN) == GZ_XE_PLAN_BAD_TREE);
        CHECK(PLAN.n_nodes == 0 && PLAN.host == 0 && PLAN.profile == 0);
    }
    memcpy(&TREE, &SAVED, sizeof TREE);
    CHECK(gz_xe_plan_member(&in, 1, own, &PLAN) == GZ_XE_PLAN_OK);

    /* begin: no tip yet (L5); another factory's plan; twice. */
    reset_chain();
    reset_engine();
    gz_action_list_reset(&L);
    CHECK(gz_xe_begin(&X, &PLAN, GZ_XE_WHY_USER, 0, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_NO_TIP && L.count == 0);
    tip_events();
    gz_action_list_reset(&L);
    CHECK(gz_xe_begin(&X, NULL, GZ_XE_WHY_USER, 0, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_NO_PLAN && L.count == 0);
    memcpy(PLAN.scope, OTHER_SCOPE, 32);
    gz_action_list_reset(&L);
    CHECK(gz_xe_begin(&X, &PLAN, GZ_XE_WHY_USER, 0, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_SCOPE && L.count == 0);
    memcpy(PLAN.scope, SCOPE, 32);
    begin(GZ_XE_WHY_USER);
    gz_action_list_reset(&L);
    CHECK(gz_xe_begin(&X, &PLAN, GZ_XE_WHY_USER, 0, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_STARTED && L.count == 0);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_plan(&X, &PLAN, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_STARTED && L.count == 0);

    /* The plan saved when live, replaced, then started with the plan held (M4). */
    {
        static gz_xe_plan_t FIRST;
        gz_action_kind_t first[2];
        gz_xe_tree_in_t hin = tin();
        uint8_t owed[GZ_TREE_MAX_MEMBERS / 8];
        memset(owed, 0, sizeof owed);
        owed[0] = 2;                                           /* member 1 owed */
        CHECK(gz_xe_plan_host(&hin, NO_OWED, &FIRST) == GZ_XE_PLAN_OK);
        CHECK(gz_xe_plan_host(&hin, owed, &PLAN) == GZ_XE_PLAN_OK);
        reset_chain();
        reset_engine();
        tip_events();
        gz_action_list_reset(&L);
        CHECK(gz_xe_set_plan(&X, &FIRST, &L, &refused) == GZ_OK && refused == 0);
        submit();
        gz_action_list_reset(&L);
        CHECK(gz_xe_set_plan(&X, &PLAN, &L, &refused) == GZ_OK && refused == 0);   /* the owed list changed */
        submit();
        CHECK(journal_count(GZ_XE_REC_PLAN) == 2 && journal_count(GZ_XE_REC_STARTED) == 0);
        /* Not started: nothing sent, and the planned engine's one watch, on
         * the funding outpoint (6.8, "The automatic start"). */
        CHECK(n_watches() == 1 && watch_find(0, &FUND) != NULL && NBC == 0 && NPKG == 0);
        restart(first);                                                             /* both plans load */
        CHECK(n_watches() == 1 && watch_find(0, &FUND) != NULL && !X.started);
        gz_action_list_reset(&L);
        CHECK(gz_xe_begin(&X, NULL, GZ_XE_WHY_HOST_RECOVER, RATE, &L, &refused) == GZ_OK && refused == 0);
        submit();
        settle();
        CHECK(journal_count(GZ_XE_REC_PLAN) == 2 && journal_count(GZ_XE_REC_STARTED) == 1);
        CHECK(X.plan.owed[0] == 2);                                                 /* the later plan */
        restart(first);
        CHECK(X.plan.owed[0] == 2);

        /* A plan after the start is a corrupt journal; so is a host plan
         * without its owed list (M3). */
        {
            gz_xe_port_t port = { fake_sweep, port_rate, NULL, NULL, NULL, NULL, NULL };
            gz_record_t r;
            gz_batch_id_t at = { 1, 1 };
            size_t plan_at = 0;
            for (size_t k = 0; k < NJ; k++) if (J[k].type == GZ_XE_REC_PLAN) plan_at = k;
            CHECK(gz_xe_init(&X, SCOPE, &port) == GZ_OK);
            for (size_t k = 0; k < NJ; k++) {
                r.type = J[k].type; r.bytes.data = JPOOL + J[k].off; r.bytes.len = J[k].len;
                CHECK(gz_xe_load(&X, &r, at) == GZ_OK);
            }
            r.type = GZ_XE_REC_PLAN; r.bytes.data = JPOOL + J[plan_at].off; r.bytes.len = J[plan_at].len;
            CHECK(gz_xe_load(&X, &r, at) == GZ_ERR_CORRUPT);
            /* Field 16 (the owed list), 18 (the profile) or 20 (the channel
             * heights) left out of a host plan: corrupt; the record whole: fine. */
            {
                static const uint64_t drop[] = { 16, 18, 20, 99 };
                static uint8_t cut[GZ_XE_MAX_STEP_BYTES];
                for (size_t d = 0; d < 4; d++) {
                    size_t at2 = 0, n2 = 0;
                    gz_bytes_t src = { JPOOL + J[plan_at].off, J[plan_at].len };
                    while (at2 < src.len) {
                        uint64_t type, len;
                        size_t k1 = gz_bigsize_get(src.data + at2, src.len - at2, &type), k2;
                        k2 = gz_bigsize_get(src.data + at2 + k1, src.len - at2 - k1, &len);
                        if (type != drop[d]) { memcpy(cut + n2, src.data + at2, k1 + k2 + (size_t)len); n2 += k1 + k2 + (size_t)len; }
                        at2 += k1 + k2 + (size_t)len;
                    }
                    CHECK(gz_xe_init(&X, SCOPE, &port) == GZ_OK);
                    r.bytes.data = cut;
                    r.bytes.len = n2;
                    CHECK(gz_xe_load(&X, &r, at) == (d < 3 ? GZ_ERR_CORRUPT : GZ_OK));
                }
            }
        }
    }

    /* Records that are not ones: a corrupt journal; a spend_seen the plan
     * does not name: ignored (L3). */
    {
        gz_xe_port_t port = { fake_sweep, port_rate, NULL, NULL, NULL, NULL, NULL };
        static const uint8_t junk[] = { 0x00, 0x20, 0x01 };
        gz_record_t r = { GZ_XE_REC_PLAN, { junk, sizeof junk } };
        gz_batch_id_t at = { 1, 1 };
        uint8_t step[192], zero[36];
        size_t n = 0;
        CHECK(gz_xe_init(&X, SCOPE, &port) == GZ_OK);
        CHECK(gz_xe_load(&X, &r, at) == GZ_ERR_CORRUPT);
        CHECK(gz_xe_init(&X, SCOPE, &port) == GZ_OK);
        CHECK(gz_rec_put(step, sizeof step, &n, 0, SCOPE, 32) == GZ_OK);
        r.type = GZ_XE_REC_STEP;
        r.bytes.data = step;
        r.bytes.len = n;
        CHECK(gz_xe_load(&X, &r, at) == GZ_ERR_CORRUPT);            /* a step before the plan */
        r.type = 0x00010018u;                                       /* another engine's record */
        CHECK(gz_xe_load(&X, &r, at) == GZ_OK);
        /* a plan, then a spend_seen of an outpoint not in it */
        for (size_t k = 0; k < NJ; k++)
            if (J[k].type == GZ_XE_REC_PLAN) {
                r.type = GZ_XE_REC_PLAN; r.bytes.data = JPOOL + J[k].off; r.bytes.len = J[k].len;
                CHECK(gz_xe_load(&X, &r, at) == GZ_OK);
                break;
            }
        memset(zero, 0x99, sizeof zero);
        CHECK(gz_rec_put(step, sizeof step, &n, 2, zero, 36) == GZ_OK);
        CHECK(gz_rec_put(step, sizeof step, &n, 4, zero, 32) == GZ_OK);
        zero[0] = GZ_XE_S8;
        CHECK(gz_rec_put(step, sizeof step, &n, 6, zero, 1) == GZ_OK);
        CHECK(gz_rec_put(step, sizeof step, &n, 8, zero + 1, 4) == GZ_OK);
        r.type = GZ_XE_REC_SEEN;
        r.bytes.data = step;
        r.bytes.len = n;
        CHECK(gz_xe_load(&X, &r, at) == GZ_OK);
    }
}

/* ---- 2. a member's path: the order ---------------------------------------- */

static void test_member_path(uint32_t n, uint8_t d)
{
    int m;
    uint8_t how = 0;
    fresh_member(n, d, &m);
    begin(GZ_XE_WHY_USER);
    run_until_end(4 * (d + 2) + 10);
    CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);
    int last = -1;
    for (size_t i = 0; i < PLAN.n_steps; i++) {
        int b = first_bcast(step_txid(i));
        CHECK(b > last);                                            /* in path order */
        CHECK(b >= 0 && (size_t)b + 1 < NBC);
        if (b >= 0) {
            CHECK(memcmp(BC[b + 1], PLAN.step[i].child_txid, 32) == 0);   /* its child right after */
            CHECK(BC_TIP[b] == TIP0 + (uint32_t)i);                 /* one level per block */
            int t = tx_find(step_txid(i));
            CHECK(t >= 0 && T[t].height == TIP0 + (uint32_t)i + 1);
            last = b;
        }
        CHECK(journal_step(i) == GZ_XE_ST_BURIED);
    }
    CHECK(n_watches() == 0);                                        /* every watch dropped */
    CHECK(NPLAIN == 0 && NPKG >= PLAN.n_steps);                     /* each step with its child as one package (M6) */
    CHECK(journal_class(&FUND, GZ_XE_S1));
    CHECK(!has_log("exit_step_late") && !has_log("exit_step_held_back"));
    {
        gz_outpoint_t a;
        memcpy(a.txid, step_txid(0), 32);
        a.vout = PLAN.node[PLAN.step[0].node].n_out - 1u;
        CHECK(journal_class(&a, GZ_XE_S9A));                       /* its own child on the anchor */
    }
}

/* ---- 3. skipping what is confirmed (U-2) ---------------------------------- */

static void test_skip(uint32_t n, uint8_t d)
{
    int m;
    for (size_t k = 0; k <= (size_t)d + 2; k++) {
        uint8_t how = 0;
        fresh_member(n, d, &m);
        confirm_prefix(k);
        tip_events();
        begin(GZ_XE_WHY_USER);
        run_until_end(4 * (d + 2) + 10);
        CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);
        for (size_t i = 0; i < PLAN.n_steps; i++) {
            if (i < k) CHECK(first_bcast(step_txid(i)) < 0);       /* never sent */
            else CHECK(first_bcast(step_txid(i)) >= 0);
        }
    }
    /* Two members: the second publishes only what the first did not (U-2). */
    {
        uint8_t own[33], how = 0;
        gz_xe_tree_in_t in;
        int a = -1, b = -1;
        static gz_xe_plan_t FIRST;
        build(n);
        a = member_at(d);                                           /* the second at any depth: 3 members have one at depth 1 */
        for (uint32_t i = 0; i < NMEM && b < 0; i++)
            if ((int)i != a) b = (int)i;
        CHECK(a >= 0 && b >= 0);
        if (a < 0 || b < 0) return;
        in = tin();
        reset_chain();
        reset_engine();
        tip_events();
        memcpy(own, MEM[a], 33);
        CHECK(gz_xe_plan_member(&in, (uint32_t)a, own, &PLAN) == GZ_XE_PLAN_OK);
        memcpy(&FIRST, &PLAN, sizeof PLAN);
        begin(GZ_XE_WHY_USER);
        run_until_end(40);
        CHECK(ended(&how));
        reset_engine();
        tip_events();
        memcpy(own, MEM[b], 33);
        CHECK(gz_xe_plan_member(&in, (uint32_t)b, own, &PLAN) == GZ_XE_PLAN_OK);
        begin(GZ_XE_WHY_USER);
        run_until_end(40);
        CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);
        size_t shared = 0;
        for (size_t i = 0; i < PLAN.n_steps && i < FIRST.n_steps; i++)
            if (memcmp(step_txid(i), FIRST.node[FIRST.step[i].node].txid, 32) == 0) shared = i + 1;
        CHECK(shared >= 1 && shared < PLAN.n_steps);
        for (size_t i = 0; i < PLAN.n_steps; i++)
            CHECK((first_bcast(step_txid(i)) < 0) == (i < shared));
    }
}

/* ---- 4. a restart with part of the path confirmed -------------------------- */

static void test_restart(uint32_t n, uint8_t d)
{
    int m;
    uint8_t how = 0;
    gz_action_kind_t first[2];

    /* a: crash after step 2 is sent; step 2 confirms while the program is down. */
    fresh_member(n, d, &m);
    begin(GZ_XE_WHY_USER);
    while (journal_step(2) != GZ_XE_ST_SENT && TIP < TIP0 + 20) block();
    CHECK(journal_step(2) == GZ_XE_ST_SENT);
    chain_mine();                                                   /* while down */
    size_t mark = NBC;
    restart(first);
    CHECK(first[0] == GZ_ACTION_BROADCAST_PACKAGE);                 /* the sent step and its child first, as one package */
    CHECK(memcmp(FIRST_TXID, step_txid(2), 32) == 0);
    CHECK(count_bcast_after(step_txid(0), mark) == 0 && count_bcast_after(step_txid(1), mark) == 0);
    run_until_end(40);
    CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);

    /* b: the broadcast of step 1 lost in the crash (saved, never sent). */
    fresh_member(n, d, &m);
    begin(GZ_XE_WHY_USER);
    DROP_BCAST = 1;
    block();                                                        /* the root confirms; step 1 saved, its broadcast lost */
    CHECK(journal_step(0) >= GZ_XE_ST_CONFIRMED);
    CHECK(journal_step(1) == GZ_XE_ST_SENT && tx_find(step_txid(1)) < 0);
    restart(first);
    CHECK(tx_find(step_txid(1)) >= 0);                              /* sent at the start */
    run_until_end(40);
    CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);

    /* c: a sibling confirms steps 1 and 2 while the program is down. */
    fresh_member(n, d, &m);
    begin(GZ_XE_WHY_USER);
    block();                                                        /* the root confirmed, step 1 sent */
    CHECK(journal_step(1) == GZ_XE_ST_SENT);
    chain_mine();                                                   /* step 1 confirms */
    {
        uint64_t fee, vs;
        CHECK(chain_try(PLAN.step[2].tx, PLAN.step[2].len, 1, &fee, &vs) == 1);
    }
    chain_mine();                                                   /* step 2 confirms */
    mark = NBC;
    restart(first);
    run_until_end(40);
    CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);
    CHECK(count_bcast_after(step_txid(2), mark) == 0);              /* never sent by this member */
    CHECK(count_bcast_after(step_txid(0), mark) == 0);
    for (size_t i = 3; i < PLAN.n_steps; i++) CHECK(count_bcast_after(step_txid(i), mark) >= 1);
}

/* ---- 5. the host: the root, then the timeouts (S1) ------------------------- */

static void test_host_s1(uint32_t n)
{
    uint8_t how = 0;
    host_plan(n, NULL);
    begin(GZ_XE_WHY_HOST_RECOVER);
    CHECK(first_bcast(PLAN.node[0].txid) == 0);                     /* the root kickoff at once */
    while (TIP < END - 6) block();
    CHECK(NCALL == 0);                                              /* nothing before E - 5 */
    block();                                                        /* tip E - 5 */
    CHECK(NCALL == 1);
    if (NCALL != 1) return;
    CHECK(CALLS[0].tip == END - 5 && CALLS[0].locktime == END - 5);
    size_t kids = 0;
    uint64_t sum = 0, outs = 0;
    for (uint16_t c = 0; c < PLAN.n_nodes; c++)
        if (is_child_of(c, 0)) { kids++; outs += PLAN.node[c].in_amount; }
    CHECK(CALLS[0].n == kids);
    for (size_t i = 0; i < CALLS[0].n; i++) {
        const gz_xe_sweep_in_t *s = &CALLS[0].in[i];
        CHECK(s->what == GZ_XE_OUT_INPUT && is_child_of(s->node, 0) && s->lock == END - 5 && s->csv == 0);
        CHECK(memcmp(s->outpoint.txid, PLAN.node[0].txid, 32) == 0 && s->amount == PLAN.node[s->node].in_amount);
        CHECK(journal_class(&s->outpoint, GZ_XE_S1) == 0);
        sum += s->amount;
    }
    CHECK(sum == outs);
    run_until_end(20);
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
    CHECK(NCALL == 1);
    CHECK(n_watches() == 0);
    CHECK(journal_class(&FUND, GZ_XE_S1));
    CHECK(journal_class(&CALLS[0].in[0].outpoint, GZ_XE_S2));          /* host-side classes (T6) */
    CHECK(journal_done(GZ_XE_SWEEP_SETTLED) == 1);
}

/* ---- 6. the host after a member's path: untouched subtrees (S4, R5, T1) ---- */

static void test_host_s4(uint32_t n, uint8_t d, int owe)
{
    uint8_t own[33], how = 0, owed[GZ_TREE_MAX_MEMBERS / 8];
    static gz_xe_plan_t MPLAN;
    gz_xe_tree_in_t in;
    gz_action_kind_t first[2];
    int m;
    build(n);
    m = member_at(d);
    CHECK(m >= 0);
    if (m < 0) return;
    in = tin();
    memcpy(own, MEM[m], 33);
    CHECK(gz_xe_plan_member(&in, (uint32_t)m, own, &MPLAN) == GZ_XE_PLAN_OK);
    memset(owed, 0, sizeof owed);
    int other = m == 0 ? (int)NMEM - 1 : 0;                     /* a member whose subtree stays untouched */
    if (owe) {
        owed[m / 8] |= (uint8_t)(1u << (m % 8));               /* T1: the member whose leaf is on chain */
        owed[other / 8] |= (uint8_t)(1u << (other % 8));
    }
    host_plan(n, owe ? owed : NULL);
    confirm_steps(&MPLAN, MPLAN.n_steps);                       /* the member's path on chain first */
    tip_events();
    begin(GZ_XE_WHY_HOST_RECOVER);
    uint16_t leaf = MPLAN.step[MPLAN.n_steps - 1].node;
    const uint8_t *leaf_txid = MPLAN.node[leaf].txid;
    uint32_t h_leaf = (uint32_t)gz_exit_h_leaf(END, d);
    if (owe) {
        while (TIP < h_leaf - 5) block();
        restart(first);                                         /* the owed list survives a start */
        while (TIP < h_leaf + 200) block();
    } else {
        while (!ended(NULL) && TIP < END + 200) block();
    }
    CHECK(first_bcast(PLAN.node[0].txid) < 0);                      /* the root was already there */

    /* Every output offered once, at the first tip it may be spent, never one with an owed member below. */
    uint64_t swept = 0;
    size_t n_offered = 0;
    int lt = tx_find(leaf_txid);
    CHECK(lt >= 0);
    for (size_t c = 0; c < NCALL; c++) {
        uint32_t lock = 0;
        for (size_t i = 0; i < CALLS[c].n; i++) {
            const gz_xe_sweep_in_t *s = &CALLS[c].in[i];
            const gz_xe_node_t *nd = &PLAN.node[s->node];
            n_offered++;
            swept += s->amount;
            if (s->lock > lock) lock = s->lock;
            if (s->what == GZ_XE_OUT_INPUT) {
                CHECK(s->lock == nd->cltv && CALLS[c].tip == nd->cltv);
                CHECK(!(owe && (uint32_t)m >= nd->first && (uint32_t)m < (uint32_t)nd->first + nd->count));
                CHECK(!(owe && (uint32_t)other >= nd->first && (uint32_t)other < (uint32_t)nd->first + nd->count));
            } else if (s->what == GZ_XE_OUT_CHANNEL) {
                CHECK(!owe);                                         /* T1: never, even after H_leaf + 200 */
                CHECK(memcmp(s->outpoint.txid, leaf_txid, 32) == 0 && s->outpoint.vout == 0);
                CHECK(s->lock == nd->cltv && CALLS[c].tip == nd->cltv);             /* H_leaf, not H_leaf - 1 */
                CHECK(nd->cltv == h_leaf);
            } else {
                CHECK(s->what == GZ_XE_OUT_SPARE && s->outpoint.vout == 1 && s->csv == 144);
                CHECK(lt >= 0 && CALLS[c].tip == T[lt].height + 143);                /* 144 confirmations, not 143 */
            }
            for (size_t c2 = 0; c2 < NCALL; c2++)
                for (size_t i2 = 0; i2 < CALLS[c2].n; i2++)
                    if ((c2 != c || i2 != i) && same_op(&CALLS[c2].in[i2].outpoint, &s->outpoint))
                        CHECK(0);                                    /* offered twice */
        }
        CHECK(CALLS[c].locktime == lock);
    }
    if (owe) {
        CHECK(!ended(NULL));                                        /* the owed member's channel stays */
        return;
    }
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
    /* The member's path as the host classed it (S1), its sweeps (S2, S3). */
    for (size_t i = 0; i < MPLAN.n_steps; i++) {
        gz_outpoint_t o;
        input_op(&MPLAN, (uint16_t)i, &o);
        CHECK(journal_class(&o, GZ_XE_S1));
    }
    {
        gz_outpoint_t o;
        memcpy(o.txid, leaf_txid, 32);
        o.vout = 0;
        CHECK(journal_class(&o, GZ_XE_S2));
        o.vout = 1;
        CHECK(journal_class(&o, GZ_XE_S3));
    }
    /* The coins: the funding = what was swept + each published transaction's fee and anchor. */
    uint64_t kept = 0;
    for (size_t i = 0; i < MPLAN.n_steps; i++) {
        const gz_xe_node_t *nd = &MPLAN.node[MPLAN.step[i].node];
        uint64_t out = nd->chan_amount + nd->spare_amount;
        for (uint16_t c = 0; c < PLAN.n_nodes; c++) {
            const gz_xe_node_t *hp = &PLAN.node[c];
            if (hp->parent != GZ_XE_FUNDING && memcmp(PLAN.node[hp->parent].txid, nd->txid, 32) == 0) out += hp->in_amount;
        }
        kept += nd->in_amount - out;
    }
    CHECK(FUND_AMT == swept + kept);
    CHECK(n_offered >= 2);
}

/* ---- 7. what a spend means ------------------------------------------------- */

static void test_classes(void)
{
    int m;
    uint8_t how = 0;

    /* S9b: a stranger's child on the root's anchor; the exit goes on. */
    fresh_member(4, 2, &m);
    begin(GZ_XE_WHY_USER);
    {
        gz_outpoint_t a;
        memcpy(a.txid, step_txid(0), 32);
        a.vout = PLAN.node[PLAN.step[0].node].n_out - 1u;
        block();                                                    /* the root confirms */
        chain_force(&a);                                            /* evicts our child */
        run_until_end(40);
        CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);
        CHECK(journal_class(&a, GZ_XE_S9B) && !journal_class(&a, GZ_XE_S9A));
        CHECK(!has_log("unexplained_spend"));
    }

    /* S2: step 1's input taken above its timeout height (the host's leaf),
     * buried: the end. */
    fresh_member(4, 2, &m);
    confirm_prefix(1);
    {
        gz_outpoint_t o;
        const gz_xe_node_t *s1 = &PLAN.node[PLAN.step[1].node];
        memcpy(o.txid, step_txid(0), 32);
        o.vout = s1->parent_vout;
        while (TIP < s1->cltv) chain_mine();
        chain_force(&o);
        chain_mine();                                               /* in block cltv + 1 */
        chain_mine();
        chain_mine();
        tip_events();
        begin(GZ_XE_WHY_USER);
        CHECK(ended(&how) && how == GZ_XE_END_HOST_TIMEOUT);
        CHECK(journal_class(&o, GZ_XE_S2));
        CHECK(NBC == 0);
    }

    /* S8: the same spend at exactly its timeout height (T6). */
    fresh_member(4, 2, &m);
    confirm_prefix(1);
    {
        gz_outpoint_t o;
        const gz_xe_node_t *s1 = &PLAN.node[PLAN.step[1].node];
        memcpy(o.txid, step_txid(0), 32);
        o.vout = s1->parent_vout;
        while (TIP < s1->cltv - 1) chain_mine();
        chain_force(&o);
        chain_mine();                                               /* in block cltv */
        chain_mine();
        chain_mine();
        tip_events();
        begin(GZ_XE_WHY_USER);
        /* Audit A, M1: an unknown spend marks the member at risk, once, and
         * the exit goes on rebroadcasting its step: rebroadcasting a double
         * spend is free and harmless, and wins if the view was wrong. */
        CHECK(!ended(&how));
        CHECK(journal_class(&o, GZ_XE_S8) && !journal_class(&o, GZ_XE_S2));
        CHECK(count_log("unexplained_spend") == 1);
        size_t mark = NBC;
        block();
        block();
        CHECK(count_bcast_after(step_txid(1), mark) >= 2);
        CHECK(!ended(&how) && count_log("unexplained_spend") == 1);
    }

    /* S8 at one confirmation, then gone in a reorganisation: classified, but
     * no end before B (M1); the path goes on. */
    fresh_member(4, 2, &m);
    confirm_prefix(1);
    tip_events();
    begin(GZ_XE_WHY_USER);                                          /* step 1 sent */
    {
        gz_outpoint_t o;
        uint8_t forced[32];
        memcpy(o.txid, step_txid(0), 32);
        o.vout = PLAN.node[PLAN.step[1].node].parent_vout;
        chain_force(&o);                                            /* evicts step 1 */
        memcpy(forced, T[NT - 1].txid, 32);
        block();                                                    /* the stranger at 1 confirmation */
        CHECK(journal_class(&o, GZ_XE_S8));
        CHECK(!ended(NULL));
        CHECK(count_log("unexplained_spend") == 0);                /* no alarm before B (M1) */
        chain_unconfirm(forced);
        tip_events();                                               /* the same height, another block */
        chain_vanish(forced);
        run_until_end(40);
        CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);
    }
}

/* ---- 8. reorganisations (R3, T4) ------------------------------------------- */

static void test_reorg(void)
{
    int m;
    uint8_t how = 0;
    /* A confirmed step taken out. */
    fresh_member(4, 2, &m);
    begin(GZ_XE_WHY_USER);
    block();
    block();
    CHECK(journal_step(1) == GZ_XE_ST_CONFIRMED);
    size_t mark = NBC;
    chain_unconfirm(step_txid(1));
    tip_events();                                                   /* the same height, another block */
    CHECK(journal_step(1) == GZ_XE_ST_SENT);                        /* missing again */
    block();
    CHECK(count_bcast_after(step_txid(1), mark) >= 1);              /* and sent again */
    run_until_end(40);
    CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);

    /* A confirmed step taken out and gone from every mempool too (review
     * rev2nd191 F1): reported unspent, it is missing again all the same. */
    fresh_member(4, 2, &m);
    begin(GZ_XE_WHY_USER);
    block();
    block();
    CHECK(journal_step(1) == GZ_XE_ST_CONFIRMED);
    mark = NBC;
    chain_unconfirm(step_txid(1));
    chain_vanish(step_txid(1));
    tip_events();
    CHECK(journal_step(1) == GZ_XE_ST_SENT);
    CHECK(count_bcast_after(step_txid(1), mark) >= 1);              /* sent again at that block */
    run_until_end(40);
    CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);

    /* A buried step taken out. */
    fresh_member(4, 2, &m);
    begin(GZ_XE_WHY_USER);
    for (int i = 0; i < 4; i++) block();
    CHECK(journal_step(0) == GZ_XE_ST_BURIED);
    chain_unconfirm(step_txid(0));
    tip_events();
    CHECK(journal_step(0) == GZ_XE_ST_SENT);
    run_until_end(40);
    CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);
}

/* ---- 9. no decision on an unsynced view ----------------------------------- */

static void test_unsynced(void)
{
    int refused = -1;
    build(4);
    {
        gz_xe_tree_in_t in = tin();
        uint8_t own[33];
        memcpy(own, MEM[0], 33);
        CHECK(gz_xe_plan_member(&in, 0, own, &PLAN) == GZ_XE_PLAN_OK);
    }
    reset_chain();
    reset_engine();
    chain_ev(GZ_CHAIN_NEW_TIP, TIP, NULL, NULL, 0);                 /* no TIP_SYNCED yet */
    gz_action_list_reset(&L);
    CHECK(gz_xe_begin(&X, &PLAN, GZ_XE_WHY_USER, 0, &L, &refused) == GZ_OK && refused == 0);
    submit();
    CHECK(NBC == 0);
    settle();                                                       /* every watch synced */
    CHECK(NBC == 0);                                                /* still no tip synced */
    chain_ev(GZ_CHAIN_TIP_SYNCED, TIP, NULL, NULL, 0);
    CHECK(NBC == 2 && first_bcast(step_txid(0)) == 0);              /* the root and its child */
    /* A TIP_SYNCED for another block at the same height decides nothing. */
    chain_mine();
    chain_ev(GZ_CHAIN_NEW_TIP, TIP, NULL, NULL, 0);
    size_t before = NBC;
    for (size_t i = 0; i < NW; i++) if (W[i].used) report(&W[i], 0);
    CHECK(NBC == before);
    HASH_SKEW = 7;
    chain_ev(GZ_CHAIN_TIP_SYNCED, TIP, NULL, NULL, 0);
    HASH_SKEW = 0;
    CHECK(first_bcast(step_txid(1)) < 0);
    chain_ev(GZ_CHAIN_TIP_SYNCED, TIP, NULL, NULL, 0);
    settle();
    CHECK(first_bcast(step_txid(1)) >= 0);

    /* A watch told pending holds the factory until it syncs (T3). */
    reset_chain();
    reset_engine();
    tip_events();
    PEND_OP = FUND;
    PEND_ON = 1;
    begin(GZ_XE_WHY_USER);
    CHECK(NBC == 0);
    tip_events();
    CHECK(NBC == 0);
    release_pending();
    CHECK(first_bcast(step_txid(0)) == 0);

    /* The host too (T3). */
    host_plan(4, NULL);
    reset_engine();
    chain_ev(GZ_CHAIN_NEW_TIP, TIP, NULL, NULL, 0);
    gz_action_list_reset(&L);
    CHECK(gz_xe_begin(&X, &PLAN, GZ_XE_WHY_HOST_RECOVER, RATE, &L, &refused) == GZ_OK && refused == 0);
    submit();
    settle();
    CHECK(NBC == 0);
    chain_ev(GZ_CHAIN_TIP_SYNCED, TIP, NULL, NULL, 0);
    CHECK(first_bcast(PLAN.node[0].txid) == 0);
}

/* ---- 10. failed watches: spent deeper than the view follows (H1, T3) ------- */

static void test_failed(void)
{
    int m;
    uint8_t how = 0;
    gz_action_kind_t first[2];

    /* The member's root buried long ago: a start must not take it for missing. */
    fresh_member(4, 2, &m);
    begin(GZ_XE_WHY_USER);
    for (int i = 0; i < 4; i++) block();
    CHECK(journal_step(0) == GZ_XE_ST_BURIED);
    FAIL_OP[N_FAIL_OP++] = FUND;
    memcpy(FAIL_TX[N_FAIL_TX++], step_txid(0), 32);
    size_t mark = NBC, steps_before = journal_count(GZ_XE_REC_STEP), jmark = NJ;
    restart(first);
    CHECK(count_bcast_after(step_txid(0), mark) == 0);              /* never sent again */
    CHECK(journal_step(0) == GZ_XE_ST_BURIED);
    CHECK(journal_step_count(0, GZ_XE_ST_SENT, jmark) == 0);        /* no false "left the chain" */
    CHECK(has_log("exit_watch_failed"));
    run_until_end(40);
    CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);
    CHECK(count_bcast_after(step_txid(0), mark) == 0);
    CHECK(journal_step_count(0, GZ_XE_ST_SENT, jmark) == 0);
    CHECK(journal_count(GZ_XE_REC_STEP) > steps_before);

    /* The funding spent long ago by something else: at risk, and the exit goes on. */
    fresh_member(4, 2, &m);
    chain_force(&FUND);
    for (int i = 0; i < 3; i++) chain_mine();
    FAIL_OP[N_FAIL_OP++] = FUND;
    tip_events();
    begin(GZ_XE_WHY_USER);
    /* M1: the funding has no host path, so its spend is unknown (S8): at
     * risk, and the root is still sent, every tip. */
    CHECK(!ended(&how));
    CHECK(has_log("exit_watch_failed") && count_log("unexplained_spend") == 1);
    {
        size_t mark = NBC;
        block();
        CHECK(count_bcast_after(step_txid(0), mark) >= 1);
    }

    /* M1, at or below the timeout (reviews of P4, M1): step 1's input spent
     * long ago by something other than step 1 (its input watch and step 1's
     * txid watch both say so, with no height) while the host's timeout leaf
     * cannot yet have been mined: not the host's sweep. At risk, not ended,
     * and step 1 is still sent, every tip (it wins if the view was wrong). */
    fresh_member(4, 2, &m);
    confirm_prefix(1);
    {
        gz_outpoint_t o;
        input_op(&PLAN, 1, &o);
        chain_force(&o);
        for (int i = 0; i < 3; i++) chain_mine();
        FAIL_OP[N_FAIL_OP++] = o;
        tip_events();
        CHECK(PLAN.node[PLAN.step[1].node].cltv != 0 && TIP <= PLAN.node[PLAN.step[1].node].cltv);
        begin(GZ_XE_WHY_USER);
        CHECK(!ended(&how));
        CHECK(has_log("exit_watch_failed") && count_log("unexplained_spend") == 1);
        size_t mark = NBC;
        block();
        block();
        CHECK(!ended(&how) && count_bcast_after(step_txid(1), mark) >= 2);
    }

    /* M1, above the timeout: the same answers once the tip has passed step
     * 1's input's timeout height. The only other spend the member signed for
     * is the host's timeout leaf, now valid: the host's lawful sweep (S2), the
     * end, and no alarm. */
    fresh_member(4, 2, &m);
    confirm_prefix(1);
    {
        gz_outpoint_t o;
        input_op(&PLAN, 1, &o);
        chain_force(&o);
        while (TIP <= PLAN.node[PLAN.step[1].node].cltv + 3) chain_mine();
        FAIL_OP[N_FAIL_OP++] = o;
        tip_events();
        begin(GZ_XE_WHY_USER);
        CHECK(ended(&how) && how == GZ_XE_END_HOST_TIMEOUT);
        CHECK(!has_log("unexplained_spend") && first_bcast(step_txid(1)) < 0);
    }

    /* The host: a root output spent long ago by something else is never swept. */
    host_plan(4, NULL);
    {
        gz_outpoint_t o;
        uint16_t c = 0;
        while (c < PLAN.n_nodes && !is_child_of(c, 0)) c++;
        input_op(&PLAN, c, &o);
        FAIL_OP[N_FAIL_OP++] = o;
        begin(GZ_XE_WHY_HOST_RECOVER);
        block();                                                    /* the root confirms */
        chain_force(&o);
        while (!ended(NULL) && TIP < END + 20) block();
        CHECK(!offered(&o));
        CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
        CHECK(has_log("exit_watch_failed"));
    }

    /* The host: a member's kickoff confirmed long ago (its input's watch and
     * its txid's both failed): the frontier goes on below it. */
    {
        static gz_xe_plan_t MPLAN;
        gz_xe_tree_in_t in;
        uint8_t own[33];
        gz_outpoint_t o;
        build(4);
        m = member_at(2);
        in = tin();
        memcpy(own, MEM[m], 33);
        CHECK(gz_xe_plan_member(&in, (uint32_t)m, own, &MPLAN) == GZ_XE_PLAN_OK);
        host_plan(4, NULL);
        confirm_steps(&MPLAN, 2);
        tip_events();
        input_op(&MPLAN, 1, &o);
        FAIL_OP[N_FAIL_OP++] = o;
        memcpy(FAIL_TX[N_FAIL_TX++], MPLAN.node[MPLAN.step[1].node].txid, 32);
        begin(GZ_XE_WHY_HOST_RECOVER);
        while (!ended(NULL) && TIP < END + 20) block();
        int k = host_index(MPLAN.node[MPLAN.step[1].node].txid);
        int below = 0;
        CHECK(k >= 0);
        for (size_t c = 0; c < NCALL; c++)
            for (size_t i = 0; i < CALLS[c].n; i++)
                if (k >= 0 && PLAN.node[CALLS[c].in[i].node].parent == (uint16_t)k) below = 1;
        CHECK(below);
        CHECK(!offered(&o));
        CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
    }
}

/* ---- 11. the sweep port: every fault is an outcome (M2, T2) ---------------- */

static void test_port(void)
{
    uint8_t how = 0;
    for (int vi = 0; vi < 2; vi++)                                  /* each fault in both recognised shapes */
    for (int mode = 1; mode <= 14; mode++) {
        if (mode == 13) continue;                                   /* a spare's delay: below */
        host_plan(4, NULL);
        SWEEP_V = vi == 0 ? 3u : 2u;
        begin(GZ_XE_WHY_HOST_RECOVER);
        MODE = mode;
        while (TIP < END - 5) block();
        chain_ev(GZ_CHAIN_TIP_SYNCED, TIP, NULL, NULL, 0);          /* another decision, the same tip */
        CHECK(NCALL == 1 && CALLS[0].n >= 2);
        CHECK(X.port_refused == 1);
        if (X.port_refused != 1) printf("port mode %d not refused\n", mode);
        CHECK(journal_count(GZ_XE_REC_SWEEP) == 0);
        CHECK(NBC == 2);                                            /* the root and its child only */
        block();                                                    /* once per tip */
        CHECK(NCALL == 2);
        MODE = 0;
        block();
        CHECK(NCALL == 3 && journal_count(GZ_XE_REC_SWEEP) == 1);
        run_until_end(20);
        CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
    }

    /* A spare sweep with a sequence one short of its delay: refused. */
    {
        static gz_xe_plan_t MPLAN;
        gz_xe_tree_in_t in;
        uint8_t own[33];
        gz_outpoint_t sp;
        int m;
        build(4);
        m = member_at(2);
        in = tin();
        memcpy(own, MEM[m], 33);
        CHECK(gz_xe_plan_member(&in, (uint32_t)m, own, &MPLAN) == GZ_XE_PLAN_OK);
        host_plan(4, NULL);
        confirm_steps(&MPLAN, MPLAN.n_steps);
        tip_events();
        MODE = 13;
        begin(GZ_XE_WHY_HOST_RECOVER);
        memcpy(sp.txid, MPLAN.node[MPLAN.step[MPLAN.n_steps - 1].node].txid, 32);
        sp.vout = 1;
        int lt = tx_find(sp.txid);
        while (lt >= 0 && TIP < T[lt].height + 150) block();
        CHECK(offered(&sp));
        CHECK(X.port_refused >= 1);
        uint8_t b[36];
        op36(&sp, b);
        CHECK(spender(b) < 0);
    }

    /* A sweep the chain refuses: seen nowhere, retired after its life, its
     * inputs offered again (M2, item 3). */
    host_plan(4, NULL);
    begin(GZ_XE_WHY_HOST_RECOVER);
    REJECT_SWEEPS = 1;
    while (TIP < END - 5) block();
    CHECK(NCALL == 1 && journal_count(GZ_XE_REC_SWEEP) == 1);
    while (TIP < END - 5 + GZ_XE_SWEEP_LIFE - 1) block();
    CHECK(journal_done(GZ_XE_SWEEP_RETIRED) == 0);
    block();
    CHECK(journal_done(GZ_XE_SWEEP_RETIRED) == 1 && has_log("host_sweep_retired"));
    CHECK(has_log("host_sweep_refused"));
    CHECK(NCALL == 2);                                              /* offered again at once */
    REJECT_SWEEPS = 0;
    run_until_end(20);
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
}

/* ---- 12. a sweep losing an input; the own-transaction exclusion ------------ */

static void test_dead_sweep(void)
{
    uint8_t how = 0;
    host_plan(4, NULL);
    begin(GZ_XE_WHY_HOST_RECOVER);
    while (TIP < END - 5) block();
    CHECK(NCALL == 1);
    gz_outpoint_t o = CALLS[0].in[0].outpoint;
    size_t n0 = CALLS[0].n;
    chain_force(&o);                                                /* evicts the sweep */
    block();
    block();
    CHECK(NCALL == 1 && journal_done(GZ_XE_SWEEP_DEAD) == 0);      /* not dead before B */
    block();                                                        /* the stranger buried */
    CHECK(journal_done(GZ_XE_SWEEP_DEAD) == 1);
    CHECK(NCALL == 2 && CALLS[1].n == n0 - 1);
    for (size_t i = 0; i < CALLS[1].n; i++) CHECK(!same_op(&CALLS[1].in[i].outpoint, &o));
    run_until_end(20);
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
    CHECK(journal_class(&o, GZ_XE_S8));

    /* A root output whose own tree transaction sits in a mempool is not swept. */
    {
        static gz_xe_plan_t MPLAN;
        gz_xe_tree_in_t in;
        uint8_t own[33];
        gz_outpoint_t k1;
        uint64_t fee, vs;
        int m;
        build(4);
        m = member_at(2);
        in = tin();
        memcpy(own, MEM[m], 33);
        CHECK(gz_xe_plan_member(&in, (uint32_t)m, own, &MPLAN) == GZ_XE_PLAN_OK);
        host_plan(4, NULL);
        begin(GZ_XE_WHY_HOST_RECOVER);
        while (TIP < END - 6) block();
        memcpy(HOLD, MPLAN.node[MPLAN.step[1].node].txid, 32);
        HOLD_ON = 1;
        CHECK(chain_try(MPLAN.step[1].tx, MPLAN.step[1].len, 1, &fee, &vs) == 1);
        block();                                                    /* E - 5 */
        input_op(&MPLAN, 1, &k1);
        CHECK(NCALL == 1);
        CHECK(!offered(&k1));
        /* It vanishes unreported (a chain source that never says so): not swept on absence alone, then
         * asked about again after its stale tips, and swept (L2). */
        SILENT_VANISH = 1;
        chain_vanish(HOLD);
        HOLD_ON = 0;
        block();
        CHECK(NCALL == 1 && !offered(&k1));
        for (unsigned i = 0; i < GZ_XE_STALE_TIPS + 1; i++) block();
        CHECK(offered(&k1));
        SILENT_VANISH = 0;
    }
}

/* ---- 13. the sweep reorganised out; the funding spent elsewhere ----------- */

static void test_host_chain(void)
{
    uint8_t how = 0;
    host_plan(4, NULL);
    begin(GZ_XE_WHY_HOST_RECOVER);
    while (TIP < END - 4) block();                                  /* the sweep at 1 confirmation */
    CHECK(NCALL == 1);
    uint8_t sw[32];
    {
        uint8_t b[36];
        op36(&CALLS[0].in[0].outpoint, b);
        int s = spender(b);
        CHECK(s >= 0 && T[s].height == END - 4);
        if (s < 0) return;
        memcpy(sw, T[s].txid, 32);
    }
    CHECK(journal_done(GZ_XE_SWEEP_SETTLED) == 0);
    chain_unconfirm(sw);
    tip_events();                                                   /* reported at 0 confirmations */
    chain_vanish(sw);                                               /* then gone, unreported */
    size_t mark = NBC;
    block();
    CHECK(count_bcast_after(sw, mark) >= 1);                        /* the same sweep again */
    run_until_end(20);
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
    CHECK(NCALL == 1);

    /* The funding spent by something else and buried: the end (L4). */
    host_plan(4, NULL);
    chain_force(&FUND);
    chain_mine();
    tip_events();
    begin(GZ_XE_WHY_HOST_RECOVER);
    CHECK(!ended(NULL));                                            /* not before B */
    block();
    block();
    CHECK(ended(&how) && how == GZ_XE_END_FUNDING_SPENT);
    CHECK(has_log("funding_spent_elsewhere"));
    CHECK(first_bcast(PLAN.node[0].txid) < 0);
}

/* ---- 14. host restarts (T5) ------------------------------------------------ */

/* The signed bytes of the n-th exit_sweep record (0-based). */
static size_t journal_sweep(size_t nth, uint8_t *tx, size_t cap)
{
    for (size_t k = 0; k < NJ; k++) {
        gz_bytes_t s = { JPOOL + J[k].off, J[k].len }, v;
        if (J[k].type != GZ_XE_REC_SWEEP || nth--) continue;
        if (gz_rec_find(s, 4, &v) != 1 || v.len > cap) return 0;
        memcpy(tx, v.data, v.len);
        return v.len;
    }
    return 0;
}

/* ---- the follow-up of the reviews of #104 ---------------------------------- */

/* M-1: a sweep seen in a mempool, then evicted unreported, retires
 * GZ_XE_SWEEP_LIFE tips after it was last seen, and its inputs are offered
 * again. */
static void test_sweep_evicted(void)
{
    uint8_t how = 0, sw[32];
    host_plan(4, NULL);
    begin(GZ_XE_WHY_HOST_RECOVER);
    while (TIP < END - 5) block();
    CHECK(NCALL == 1);
    memcpy(sw, BC[NBC - 1], 32);
    memcpy(HOLD, sw, 32);
    HOLD_ON = 1;
    block();                                                        /* seen in the mempool at E - 4 */
    block();
    chain_vanish(sw);                                               /* evicted, unreported */
    REJECT_SWEEPS = 1;
    while (TIP < END + 1) block();
    CHECK(journal_done(GZ_XE_SWEEP_RETIRED) == 0 && NCALL == 1);    /* not before E - 4 + 6 */
    block();                                                        /* E + 2 */
    CHECK(journal_done(GZ_XE_SWEEP_RETIRED) == 1);
    CHECK(NCALL == 2);                                              /* its inputs offered again */
    REJECT_SWEEPS = 0;
    HOLD_ON = 0;
    run_until_end(30);
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
}

/* S1 step 6 (program_slice15_s1 on regtest): a reorganisation takes the
 * block holding a sent sweep away, and the sweep with it, and gives another
 * block at the same height. The sweep is sent again at that block, the same
 * bytes and not signed again; before, it was sent once a height, so the new
 * block at the height it was last sent at passed without it. */
static void test_sweep_reorg(void)
{
    uint8_t how = 0, sw[32];
    host_plan(4, NULL);
    begin(GZ_XE_WHY_HOST_RECOVER);
    while (TIP < END - 5) block();
    CHECK(NCALL == 1);
    memcpy(sw, BC[NBC - 1], 32);
    block();                                                        /* mined at E - 4, sent again there */
    CHECK(tx_find(sw) >= 0 && T[tx_find(sw)].height == END - 4);
    chain_unconfirm(sw);                                            /* its block taken away */
    chain_vanish(sw);                                               /* and the sweep out of the mempool */
    size_t mark = NBC;
    tip_events();                                                   /* another block at E - 4 */
    CHECK(count_bcast_after(sw, mark) == 1);                        /* sent again at once */
    CHECK(NCALL == 1);                                              /* the same sweep, not signed again */
    run_until_end(30);
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
    CHECK(NCALL == 1 && journal_done(GZ_XE_SWEEP_SETTLED) == 1);
}

/* Review rev2nd191 F1: a reorganisation takes the sweep's block away and the
 * sweep with it, and no server takes it again (refused, unreachable). The
 * chain view reports nothing for a spender that left (the program only logs
 * chain-unspent), so the engine must not count the old block's
 * confirmations: no output is spent, the sweep must not be settled and the
 * recovery must not end. */
static void test_sweep_reorg_not_back(void)
{
    uint8_t how = 0, sw[32];
    host_plan(4, NULL);
    begin(GZ_XE_WHY_HOST_RECOVER);
    while (TIP < END - 5) block();
    memcpy(sw, BC[NBC - 1], 32);
    block();                                                        /* mined at E - 4 */
    CHECK(tx_find(sw) >= 0 && T[tx_find(sw)].height == END - 4);
    chain_unconfirm(sw);
    chain_vanish(sw);
    REJECT_SWEEPS = 1;                                              /* nobody takes it again */
    for (int k = 0; k < 8; k++) block();
    CHECK(tx_find(sw) < 0 || T[tx_find(sw)].height == 0 || !T[tx_find(sw)].live);   /* not on chain */
    CHECK(journal_done(GZ_XE_SWEEP_SETTLED) == 0);                  /* so not settled */
    CHECK(!(ended(&how) && how == GZ_XE_END_HOST_RECOVERED));       /* and not recovered */
    REJECT_SWEEPS = 0;
}

/* L-1, N2: a sweep the host made and retired is still the host's. Seen in
 * a mempool it is not a stranger to race; confirmed, its spends are S2. */
static void test_old_sweep(void)
{
    uint8_t how = 0, old[GZ_XE_MAX_SWEEP], oid[32];
    size_t olen;
    uint64_t fee, vs;
    host_plan(4, NULL);
    begin(GZ_XE_WHY_HOST_RECOVER);
    while (TIP < END - 6) block();
    DROP_BCAST = 1;                                                 /* every broadcast lost */
    block();                                                        /* the first sweep, at E - 5 */
    CHECK(NCALL == 1);
    while (TIP < END + 1) block();                                  /* never seen: retired at E + 1 */
    CHECK(journal_done(GZ_XE_SWEEP_RETIRED) == 1 && NCALL == 2);
    olen = journal_sweep(0, old, sizeof old);
    CHECK(olen > 0);
    if (!olen) return;
    CHECK(chain_try(old, olen, 1, &fee, &vs) == 1);                 /* the first one turns up after all */
    txid_of(old, olen, oid);
    memcpy(HOLD, oid, 32);
    HOLD_ON = 1;
    DROP_BCAST = 0;
    while (TIP < END + 12) block();                                 /* the second retires; nothing new made */
    CHECK(journal_done(GZ_XE_SWEEP_RETIRED) == 2);
    CHECK(NCALL == 2);
    HOLD_ON = 0;
    run_until_end(20);
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
    CHECK(journal_class(&CALLS[0].in[0].outpoint, GZ_XE_S2));
    CHECK(!journal_class(&CALLS[0].in[0].outpoint, GZ_XE_S8));
}

/* Owner row 105: the engine recognises its own version-3 sweep (6.8: version
 * 3, 0xfffffffd on every CLTV-leaf input), and a version-2 one with
 * 0xfffffffe still. The sweep as broadcast, its settlement, its spends
 * classed as the host's own across a restart at one confirmation, and the
 * old-sweep ring across a restart. The faults (lock time, 0xffffffff, bit 31
 * clear, a missing witness, an extra or a missing input) are test_port's,
 * run in both shapes. */
static void test_sweep_version(uint32_t v)
{
    uint8_t how = 0, old[GZ_XE_MAX_SWEEP], oid[32], sw[32], b[36];
    size_t olen;
    uint64_t fee, vs;
    gz_action_kind_t first[2];
    int i;
    host_plan(4, NULL);
    SWEEP_V = v;
    begin(GZ_XE_WHY_HOST_RECOVER);
    while (TIP < END - 5) block();                                  /* the sweep, at E - 5 */
    CHECK(NCALL == 1 && N_SWEEP_TXID == 1);
    if (NCALL != 1 || N_SWEEP_TXID != 1) return;
    memcpy(sw, SWEEP_TXID[0], 32);
    i = tx_find(sw);
    CHECK(i >= 0 && T[i].height == 0);                              /* broadcast, in the mempool */
    if (i < 0) return;
    CHECK(T[i].version == v && T[i].locktime == END - 5 && T[i].n_in == CALLS[0].n);
    for (size_t k = 0; k < T[i].n_in; k++) {
        CHECK(CALLS[0].in[k].csv == 0);
        CHECK(T[i].seq[k] == (v == 3 ? 0xfffffffdu : 0xfffffffeu));
    }
    block();                                                        /* mined: one confirmation */
    CHECK(T[i].height == TIP);
    restart(first);                                                 /* recognised from the journal */
    run_until_end(20);
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
    CHECK(NCALL == 1 && journal_done(GZ_XE_SWEEP_SETTLED) == 1 && journal_done(GZ_XE_SWEEP_RETIRED) == 0);
    for (size_t k = 0; k < CALLS[0].n; k++) {
        const gz_outpoint_t *o = &CALLS[0].in[k].outpoint;
        op36(o, b);
        CHECK(spender(b) == i && T[i].height != 0);                 /* spent by that sweep, buried */
        CHECK(journal_class(o, GZ_XE_S2) && !journal_class(o, GZ_XE_S8));
    }

    /* The old-sweep ring: a retired sweep of this shape turns up after a
     * restart and is still the host's own. */
    host_plan(4, NULL);
    SWEEP_V = v;
    begin(GZ_XE_WHY_HOST_RECOVER);
    while (TIP < END - 6) block();
    DROP_BCAST = 1;
    block();
    CHECK(NCALL == 1);
    while (TIP < END + 1) block();
    CHECK(journal_done(GZ_XE_SWEEP_RETIRED) == 1 && NCALL == 2);
    olen = journal_sweep(0, old, sizeof old);
    CHECK(olen > 0);
    if (!olen) return;
    CHECK(old[0] == v && old[1] == 0 && old[2] == 0 && old[3] == 0);   /* the journal keeps the shape */
    CHECK(chain_try(old, olen, 1, &fee, &vs) == 1);                 /* the retired one turns up after all */
    txid_of(old, olen, oid);
    memcpy(HOLD, oid, 32);
    HOLD_ON = 1;
    restart(first);                                                 /* and the ring comes back from the journal */
    while (TIP < END + 12) block();
    CHECK(journal_done(GZ_XE_SWEEP_RETIRED) == 2 && NCALL == 2);
    HOLD_ON = 0;
    run_until_end(20);
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
    op36(&CALLS[0].in[0].outpoint, b);
    CHECK(spender(b) >= 0 && memcmp(T[spender(b)].txid, oid, 32) == 0 && T[spender(b)].height != 0);
    CHECK(journal_class(&CALLS[0].in[0].outpoint, GZ_XE_S2) && !journal_class(&CALLS[0].in[0].outpoint, GZ_XE_S8));
}

/* L-2: an anchor's watch told pending does not hold the path. */
static void test_pending_anchor(void)
{
    int m;
    uint8_t how = 0;
    fresh_member(4, 2, &m);
    memcpy(PEND_OP.txid, step_txid(0), 32);
    PEND_OP.vout = PLAN.node[PLAN.step[0].node].n_out - 1u;
    PEND_ON = 1;
    begin(GZ_XE_WHY_USER);
    CHECK(first_bcast(step_txid(0)) == 0);
    run_until_end(40);
    CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);
    PEND_ON = 0;
}

static void test_host_restart(void)
{
    uint8_t how = 0;
    gz_action_kind_t first[2];

    /* A live sweep sent again first. */
    host_plan(4, NULL);
    begin(GZ_XE_WHY_HOST_RECOVER);
    while (TIP < END - 5) block();
    CHECK(NCALL == 1);
    uint8_t sw[32];
    memcpy(sw, BC[NBC - 1], 32);
    restart(first);
    CHECK(first[0] == GZ_ACTION_BROADCAST && memcmp(FIRST_TXID, sw, 32) == 0);
    run_until_end(20);
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED && NCALL == 1);

    /* A sweep saved, its broadcast lost in the crash. */
    host_plan(4, NULL);
    begin(GZ_XE_WHY_HOST_RECOVER);
    while (TIP < END - 6) block();
    DROP_BCAST = 1;
    block();
    CHECK(NCALL == 1 && journal_count(GZ_XE_REC_SWEEP) == 1);
    restart(first);
    CHECK(first[0] == GZ_ACTION_BROADCAST);
    run_until_end(20);
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED && NCALL == 1);

    /* More than 16 sweeps over a life, every one retired but the last. */
    host_plan(4, NULL);
    begin(GZ_XE_WHY_HOST_RECOVER);
    REJECT_SWEEPS = 1;
    while (NCALL < 18 && TIP < END + 200) block();
    CHECK(NCALL >= 18 && journal_count(GZ_XE_REC_SWEEP) >= 17);
    restart(first);                                                 /* loads, no slot short */
    CHECK(first[0] == GZ_ACTION_BROADCAST);
    REJECT_SWEEPS = 0;
    run_until_end(30);
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
}

/* ---- 15. relay floors: packages, and a step held back (B5, B7) ------------- */

static void test_floor(void)
{
    int m;
    uint8_t how = 0;
    /* At 1 sat/vB each step goes only with its child, which follows it. */
    fresh_member(4, 2, &m);
    FLOOR = 1000;
    begin(GZ_XE_WHY_USER);
    run_until_end(40);
    CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);
    /* At 10 sat/vB not even the package: refused every block, held back. */
    fresh_member(4, 2, &m);
    FLOOR = 10000;
    begin(GZ_XE_WHY_USER);                                          /* the first send, at tip T0 */
    /* The parent and its child are both refused at every tip: one refusal
     * a tip counts, so held back after A tips' sends, not A/2 (L-1 of the
     * review of #130). */
    for (uint32_t i = 0; i + 2 < PLAN.c.A; i++) block();           /* sends at T0 .. T0 + A - 2 */
    CHECK(count_log("exit_step_held_back") == 0);
    block();                                                        /* the A-th */
    CHECK(count_log("exit_step_held_back") == 1);
    for (int i = 0; i < 3; i++) block();
    CHECK(tx_find(step_txid(0)) < 0);
    CHECK(count_log("exit_step_held_back") == 1);
    FLOOR = 0;
    run_until_end(40);
    CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);
}

/* L-a of the review of #130: a stranger's child holds the root's anchor and
 * the root stays in the mempool; our child is refused at every tip while the
 * root itself is accepted (already there). Those refusals count too (5.4,
 * held back). */
static void test_child_held_back(void)
{
    int m;
    gz_outpoint_t a;
    fresh_member(4, 2, &m);
    memcpy(HOLD, step_txid(0), 32);
    HOLD_ON = 1;                                                    /* the root is not mined */
    begin(GZ_XE_WHY_USER);
    memcpy(a.txid, step_txid(0), 32);
    a.vout = PLAN.node[PLAN.step[0].node].n_out - 1u;
    chain_force(&a);                                                /* evicts our child */
    for (int i = 0; i < 8; i++) block();
    CHECK(count_log("exit_step_held_back") == 1);
    HOLD_ON = 0;
}

/* ---- 16. a late step ------------------------------------------------------- */

static void test_late(void)
{
    int m;
    fresh_member(4, 2, &m);
    int64_t due = gz_exit_step_due((int64_t)END, 2, 0, 5, &PLAN.c);
    while ((int64_t)TIP <= due) chain_mine();
    tip_events();
    begin(GZ_XE_WHY_USER);
    CHECK(has_log("exit_step_late"));
}

/* ---- 17. 256 members (T7) -------------------------------------------------- */

static void test_256(void)
{
    gz_xe_tree_in_t in;
    uint8_t own[33], how = 0;
    gz_action_kind_t first[2];
    build(256);
    in = tin();
    CHECK(gz_xe_plan_host(&in, NO_OWED, &PLAN) == GZ_XE_PLAN_OK);
    CHECK(PLAN.n_nodes == TREE.n_nodes);
    reset_chain();
    reset_engine();
    tip_events();
    begin(GZ_XE_WHY_HOST_RECOVER);                                  /* the plan record fits one step */
    CHECK(journal_count(GZ_XE_REC_PLAN) == 1);
    restart(first);                                                 /* and loads back */
    CHECK(X.plan.n_nodes == TREE.n_nodes);
    memcpy(own, MEM[255], 33);
    CHECK(gz_xe_plan_member(&in, 255, own, &PLAN) == GZ_XE_PLAN_OK);
    reset_chain();
    reset_engine();
    tip_events();
    begin(GZ_XE_WHY_USER);
    run_until_end(4u * PLAN.n_steps + 10u);
    CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);
}

/* ---- 19. P5: helpers ---------------------------------------------------------- */

/* Hold the plan without starting (the batch that makes the factory live). */
static void set_plan_only(void)
{
    int refused = -1;
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_plan(&X, &PLAN, &L, &refused) == GZ_OK && refused == 0);
    submit();
    deliver_results();
    settle();
}

static void planned_host(uint32_t n, const uint8_t *owed)
{
    host_plan(n, owed);
    set_plan_only();
}

/* The first journal record of `type` from `from` on, or -1. */
static int rec_at(uint32_t type, size_t from)
{
    for (size_t k = from; k < NJ; k++)
        if (J[k].type == type) return (int)k;
    return -1;
}

static int rec_u(size_t k, uint64_t field, uint32_t *v)
{
    gz_bytes_t s = { JPOOL + J[k].off, J[k].len }, f;
    if (gz_rec_find(s, field, &f) != 1) return 0;
    if (f.len == 1) *v = f.data[0];
    else if (f.len == 4) *v = gz_get_u32(f.data);
    else return 0;
    return 1;
}

static int same_batch(size_t a, size_t b)
{
    return J[a].batch.incarnation == J[b].batch.incarnation && J[a].batch.sequence == J[b].batch.sequence;
}

/* Load records into a fresh engine, as a start does: the first failure. */
typedef struct { uint32_t type; const uint8_t *data; size_t len; gz_batch_id_t at; } lrec_t;
static gz_status_t load_recs(const lrec_t *r, size_t n)
{
    gz_xe_port_t port = { fake_sweep, port_rate, NULL, NULL, NULL, NULL, NULL };
    CHECK(gz_xe_init(&X, SCOPE, &port) == GZ_OK);
    for (size_t i = 0; i < n; i++) {
        gz_record_t rec;
        gz_status_t st;
        rec.type = r[i].type;
        rec.bytes.data = r[i].data;
        rec.bytes.len = r[i].len;
        if ((st = gz_xe_load(&X, &rec, r[i].at)) != GZ_OK) return st;
    }
    return GZ_OK;
}

static lrec_t jrec(size_t k)
{
    lrec_t r;
    r.type = J[k].type; r.data = JPOOL + J[k].off; r.len = J[k].len; r.at = J[k].batch;
    return r;
}

static size_t count_offered(const gz_outpoint_t *o)
{
    size_t n = 0;
    for (size_t c = 0; c < NCALL; c++)
        for (size_t i = 0; i < CALLS[c].n; i++) n += same_op(&CALLS[c].in[i].outpoint, o);
    return n;
}

static int call_has(size_t c, const gz_outpoint_t *o)
{
    for (size_t i = 0; i < CALLS[c].n; i++)
        if (same_op(&CALLS[c].in[i].outpoint, o)) return 1;
    return 0;
}

static void leaf_out(uint16_t leaf, uint32_t vout, gz_outpoint_t *o)
{
    memcpy(o->txid, PLAN.node[leaf].txid, 32);
    o->vout = vout;
}

/* ---- 20. P5: the host's profile check (D32) and the channel leaf (D35) -------- */

static gz_tree_t TREE2;

static void test_profile(void)
{
    gz_xe_tree_in_t in;
    uint8_t other[33], leaf_hash[32];
    build(4);
    in = tin();
    CHECK(gz_xe_profile_host(&TREE, HOSTK) == GZ_XE_PROFILE_INTERIM);
    CHECK(gz_xe_profile_host(NULL, HOSTK) == 0 && gz_xe_profile_host(&TREE, NULL) == 0);
    CHECK(gz_xe_plan_host(&in, NO_OWED, &PLAN) == GZ_XE_PLAN_OK && PLAN.profile == GZ_XE_PROFILE_INTERIM);
    /* The pseudo-Spilman leaf's channel output copies the leaf's script: its
     * own host leaf is the leaf's height (D35); nothing else has one. */
    for (uint16_t n = 0; n < PLAN.n_nodes; n++) {
        if (PLAN.node[n].kind == GZ_NODE_LEAF_STATE)
            CHECK(PLAN.node[n].chan_cltv != 0 && PLAN.node[n].chan_cltv == PLAN.node[n].cltv);
        else
            CHECK(PLAN.node[n].chan_cltv == 0);
        if (n > 0) {                                                    /* the leaf rebuilt from the height */
            gz_tree_timeout_leaf(TREE.node[n].cltv, HOSTK, leaf_hash);
            CHECK(memcmp(leaf_hash, TREE.node[n].merkle, 32) == 0);
        }
    }
    /* The owed snapshot is required: NULL is never "nobody owed" (D2). */
    CHECK(gz_xe_plan_host(&in, NULL, &PLAN) == GZ_XE_PLAN_ARGUMENT);
    in.host_key = NULL;
    CHECK(gz_xe_plan_host(&in, NO_OWED, &PLAN) == GZ_XE_PLAN_ARGUMENT);
    /* Another key's leaf is not the host's. */
    test_pub("not the host", other);
    in.host_key = other;
    memset(&PLAN, 0x5a, sizeof PLAN);
    CHECK(gz_xe_plan_host(&in, NO_OWED, &PLAN) == GZ_XE_PLAN_PAYOUT_TREE && PLAN.n_nodes == 0 && PLAN.profile == 0);
    in.host_key = HOSTK;
    /* Trees that are not INTERIM: refused, and no plan is made. */
    for (int c = 0; c < 11; c++) {
        uint16_t leaf = TREE.leaf_state[0], last = (uint16_t)(TREE.n_nodes - 1u);
        uint8_t pv = TREE.node[1].parent_vout;
        memcpy(&TREE2, &TREE, sizeof TREE);
        switch (c) {
        case 0: TREE2.node[1].cltv = 0; TREE2.node[1].has_merkle = 0; break;      /* an input without the host leaf */
        case 1: TREE2.node[1].merkle[0] ^= 1; break;                              /* its Merkle root is another leaf's */
        case 2: TREE2.node[1].cltv += 1; break;                                   /* a height the leaf does not carry */
        case 3: TREE2.node[leaf].out_kind[1] = 9; break;                          /* an output an INTERIM tree has not */
        case 4:                                                                   /* the root spending with a host leaf */
            TREE2.node[0].cltv = END;
            TREE2.node[0].has_merkle = 1;
            gz_tree_timeout_leaf(END, HOSTK, TREE2.node[0].merkle);
            break;
        case 5: TREE2.node[last].has_merkle = 0; break;                           /* the leaf's input, height kept */
        case 6: TREE2.node[last].cltv = 0; break;                                 /* the leaf's input, no height */
        case 7: TREE2.node[1].spent_script[5] ^= 1; break;                        /* not the script its parent pays */
        case 8:                                                                   /* both fields moved, the bytes not */
            TREE2.node[0].out_script[pv][5] ^= 1;
            TREE2.node[1].spent_script[5] ^= 1;
            break;
        case 9: TREE2.node[1].parent = (int16_t)TREE.n_nodes; break;              /* no such parent */
        default: TREE2.node[leaf].n_out--; break;                                 /* an output count the bytes have not */
        }
        in.tree = &TREE2;
        CHECK(gz_xe_profile_host(&TREE2, HOSTK) == 0);
        memset(&PLAN, 0x5a, sizeof PLAN);
        CHECK(gz_xe_plan_host(&in, NO_OWED, &PLAN) == GZ_XE_PLAN_PAYOUT_TREE);
        CHECK(PLAN.n_nodes == 0 && PLAN.n_steps == 0 && PLAN.profile == 0 && PLAN.host == 0);
    }
}

/* The owed snapshot fails closed (D2): no hook, or any answer but NO, owes. */
static int owed_hook(void *ctx, uint32_t m)
{
    (void)ctx;
    return m == 2 ? GZ_XE_OWED_UNKNOWN : m == 3 ? GZ_XE_OWED_YES : m == 5 ? 77 : GZ_XE_OWED_NO;
}

static void test_owed_snapshot(void)
{
    uint8_t o[GZ_TREE_MAX_MEMBERS / 8];
    memset(o, 0xff, sizeof o);
    gz_xe_owed_snapshot(owed_hook, NULL, 8, o);
    CHECK(o[0] == ((1u << 2) | (1u << 3) | (1u << 5)));
    for (size_t i = 1; i < sizeof o; i++) CHECK(o[i] == 0);                     /* members past n clear */
    gz_xe_owed_snapshot(NULL, NULL, 10, o);                                     /* no hook: everyone owed */
    CHECK(o[0] == 0xff && o[1] == 0x03 && o[2] == 0);
    gz_xe_owed_snapshot(gz_xe_owed_no_channels, NULL, 256, o);                  /* Slice 1.5: nobody */
    for (size_t i = 0; i < sizeof o; i++) CHECK(o[i] == 0);
    /* Outcome: a snapshot with member 0 unknown holds its root output for good. */
    {
        uint8_t ow[GZ_TREE_MAX_MEMBERS / 8];
        gz_outpoint_t held;
        build(4);
        gz_xe_owed_snapshot(owed_hook, NULL, 4, ow);                            /* members 2 and 3 */
        host_plan(4, ow);
        begin(GZ_XE_WHY_HOST_RECOVER);
        while (TIP < END + 30) block();
        for (uint16_t c = 1; c < PLAN.n_nodes; c++) {
            if (!is_child_of(c, 0)) continue;
            input_op(&PLAN, c, &held);
            if (PLAN.node[c].first + PLAN.node[c].count > 2) CHECK(!offered(&held));
            else CHECK(offered(&held));
        }
        CHECK(!ended(NULL));                                                    /* the owed output stays */
    }
}

/* D35: a leaf whose channel output carries a caller's script has no host
 * leaf; the engine never offers it, and still sweeps the spare. */
static void test_chan_leaf(void)
{
    static gz_xe_plan_t MPLAN;
    gz_xe_tree_in_t in;
    uint8_t own[33];
    gz_outpoint_t chan, spare;
    int m;
    build(4);
    m = member_at(2);
    CHECK(m >= 0);
    if (m < 0) return;
    in = tin();
    memcpy(own, MEM[m], 33);
    CHECK(gz_xe_plan_member(&in, (uint32_t)m, own, &MPLAN) == GZ_XE_PLAN_OK);
    memcpy(&TREE2, &TREE, sizeof TREE);
    uint16_t leaf = TREE.leaf_state[m];
    TREE2.node[leaf].out_script[0][5] ^= 1;                                     /* a channel script set by a caller */
    in.tree = &TREE2;
    CHECK(gz_xe_plan_host(&in, NO_OWED, &PLAN) == GZ_XE_PLAN_OK);
    CHECK(PLAN.node[leaf].chan_cltv == 0 && PLAN.node[leaf].cltv != 0);
    for (uint16_t n = 0; n < PLAN.n_nodes; n++)
        if (n != leaf && PLAN.node[n].kind == GZ_NODE_LEAF_STATE) CHECK(PLAN.node[n].chan_cltv == PLAN.node[n].cltv);
    reset_chain();
    reset_engine();
    tip_events();
    confirm_steps(&MPLAN, MPLAN.n_steps);
    tip_events();
    begin(GZ_XE_WHY_HOST_RECOVER);
    while (TIP < END + 200) block();
    leaf_out(leaf, 0, &chan);
    leaf_out(leaf, 1, &spare);
    CHECK(!offered(&chan));                                                     /* never, even past E + 200 */
    CHECK(count_offered(&spare) == 1);
    {
        uint8_t b[36];
        op36(&chan, b);
        CHECK(spender(b) < 0);                                                  /* still unspent on chain */
        op36(&spare, b);
        CHECK(spender(b) >= 0 && T[spender(b)].height != 0);
    }
    /* A plan record with such a channel height loads back with it. */
    {
        gz_action_kind_t first[2];
        restart(first);
        CHECK(X.plan.node[leaf].chan_cltv == 0 && X.have_plan);
    }
}

/* ---- 21. P5: the automatic start (D1, D23) ------------------------------------ */

static void started_fields(uint32_t *why, uint32_t *tip, uint32_t *rate)
{
    int k = rec_at(GZ_XE_REC_STARTED, 0);
    *why = *tip = *rate = 0;
    CHECK(k >= 0);
    if (k < 0) return;
    CHECK(rec_u((size_t)k, 2, why) && rec_u((size_t)k, 4, tip) && rec_u((size_t)k, 8, rate));
}

static void test_auto_first(void)
{
    for (int v = 0; v < 2; v++) {
        uint32_t why, tip, rate, ab;
        uint8_t how = 0;
        int i;
        planned_host(4, NULL);
        WALLET_RATE = v ? 123u : 0u;                                            /* the wallet's setting, or none */
        ab = gz_xe_auto_begin(&PLAN);
        CHECK(ab == END - 5u - PLAN.c.A && ab == END - 11u);
        CHECK(watch_find(0, &FUND) != NULL);                                    /* the planned engine's one watch */
        CHECK(n_watches() == 1);
        while (TIP < ab - 1u) block();
        CHECK(rec_at(GZ_XE_REC_STARTED, 0) < 0 && NBC == 0 && NPKG == 0);       /* not at E - 12 */
        block();                                                                /* tip E - 11 */
        started_fields(&why, &tip, &rate);
        CHECK(why == GZ_XE_WHY_HOST_AUTO && tip == ab && rate == (v ? 123u : GZ_XE_RATE_DEFAULT));
        i = first_bcast(PLAN.node[0].txid);
        CHECK(i >= 0 && BC_TIP[i] == ab);                                       /* the kickoff at once */
        if (v) {                                                                /* the rate comes back from exit_started */
            gz_action_kind_t first[2];
            WALLET_RATE = 0;
            restart(first);
        }
        run_until_end(40);
        CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
        CHECK(NCALL == 1 && CALLS[0].tip == END - 5 && CALLS[0].rate == rate);
        CHECK(T[tx_find(PLAN.node[0].txid)].height == ab + 1);
        CHECK(journal_count(GZ_XE_REC_STARTED) == 1);
    }
}

/* The second rule: a member's publication starts the engine at the first
 * synced tip at which the root kickoff is counted confirmed, so a published
 * branch's H_leaf sweep is not delayed to E - 11. */
static void test_auto_second(void)
{
    static gz_xe_plan_t MPLAN;
    gz_xe_tree_in_t in;
    uint8_t own[33], how = 0;
    uint32_t why, tip, rate;
    uint64_t fee, vs;
    int m;
    build(4);
    m = member_at(2);
    CHECK(m >= 0);
    if (m < 0) return;
    in = tin();
    memcpy(own, MEM[m], 33);
    CHECK(gz_xe_plan_member(&in, (uint32_t)m, own, &MPLAN) == GZ_XE_PLAN_OK);
    planned_host(4, NULL);
    for (int i = 0; i < 7; i++) block();
    CHECK(chain_try(MPLAN.step[0].tx, MPLAN.step[0].len, 1, &fee, &vs) == 1);
    tip_events();                                                               /* in the mempool only */
    CHECK(rec_at(GZ_XE_REC_STARTED, 0) < 0);
    block();                                                                    /* one confirmation */
    started_fields(&why, &tip, &rate);
    CHECK(why == GZ_XE_WHY_HOST_AUTO && tip == TIP && tip == TIP0 + 8 && rate == GZ_XE_RATE_DEFAULT);
    CHECK(journal_class(&FUND, GZ_XE_S1));                                      /* classified before acting */
    for (size_t i = 1; i < MPLAN.n_steps; i++) {
        CHECK(chain_try(MPLAN.step[i].tx, MPLAN.step[i].len, 1, &fee, &vs) == 1);
        block();
    }
    run_until_end(400);
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
    CHECK(first_bcast(PLAN.node[0].txid) < 0);                                  /* the member's kickoff, not ours */
    {
        uint16_t leaf = MPLAN.step[MPLAN.n_steps - 1].node;
        gz_outpoint_t chan;
        int hl = host_index(MPLAN.node[leaf].txid);
        CHECK(hl >= 0);
        if (hl < 0) return;
        leaf_out((uint16_t)hl, 0, &chan);
        for (size_t c = 0; c < NCALL; c++)
            if (call_has(c, &chan)) CHECK(CALLS[c].tip == (uint32_t)gz_exit_h_leaf(END, 2) && CALLS[c].tip < END - 11);
        CHECK(count_offered(&chan) == 1);
    }
}

/* The profile first: a plan whose profile is not INTERIM is never saved or
 * started, and never starts or sweeps by itself (a field reused at #508). */
static void test_auto_profile(void)
{
    int refused = -1;
    uint64_t fee, vs;
    planned_host(4, NULL);
    PLAN.profile = 0;
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_plan(&X, &PLAN, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_PROFILE && L.count == 0);
    CHECK(gz_xe_begin(&X, &PLAN, GZ_XE_WHY_HOST_RECOVER, RATE, &L, &refused) == GZ_OK
          && refused == GZ_XE_REFUSED_PROFILE && L.count == 0);
    CHECK(gz_xe_begin(&X, NULL, GZ_XE_WHY_HOST_RECOVER, 0, &L, &refused) == GZ_ERR_ARGUMENT);   /* no rate */
    X.plan.profile = 0;                                                         /* the held plan's field reused */
    CHECK(gz_xe_begin(&X, NULL, GZ_XE_WHY_HOST_RECOVER, RATE, &L, &refused) == GZ_OK
          && refused == GZ_XE_REFUSED_PROFILE && L.count == 0);
    CHECK(chain_try(PLAN.step[0].tx, PLAN.step[0].len, 1, &fee, &vs) == 1);  /* a member publishes the root */
    while (TIP < END + 20) block();
    CHECK(rec_at(GZ_XE_REC_STARTED, 0) < 0 && NBC == 0 && NCALL == 0 && !ended(NULL));
    CHECK(journal_count(GZ_XE_REC_PLAN) == 1);

    /* Started, then the field reused: no output is offered, the spare included. */
    {
        static gz_xe_plan_t MPLAN;
        gz_xe_tree_in_t in;
        uint8_t own[33];
        int m;
        build(4);
        m = member_at(2);
        in = tin();
        memcpy(own, MEM[m], 33);
        CHECK(gz_xe_plan_member(&in, (uint32_t)m, own, &MPLAN) == GZ_XE_PLAN_OK);
        host_plan(4, NULL);
        confirm_steps(&MPLAN, MPLAN.n_steps);
        tip_events();
        begin(GZ_XE_WHY_HOST_RECOVER);
        X.plan.profile = 0;
        while (TIP < END + 200) block();
        CHECK(NCALL == 0);
    }
}

/* A planned engine restarted keeps its one watch and still starts by itself. */
static void test_auto_restart(void)
{
    gz_action_kind_t first[2];
    uint32_t why, tip, rate;
    planned_host(4, NULL);
    for (int i = 0; i < 5; i++) block();
    restart(first);
    CHECK(first[0] == GZ_ACTION_WATCH_OUTPOINT && X.have_plan && !X.started);
    CHECK(watch_find(0, &FUND) != NULL);
    while (TIP < gz_xe_auto_begin(&PLAN)) block();
    started_fields(&why, &tip, &rate);
    CHECK(why == GZ_XE_WHY_HOST_AUTO && tip == gz_xe_auto_begin(&PLAN));
    CHECK(first_bcast(PLAN.node[0].txid) >= 0);
}

/* Loaded but not resumed: no funding watch yet, so no start on absence,
 * even past E - 11; resumed, the watch answers and it starts. */
static void test_auto_unwatched(void)
{
    int kp;
    lrec_t r[1];
    uint32_t why, tip, rate;
    planned_host(4, NULL);
    kp = rec_at(GZ_XE_REC_PLAN, 0);
    CHECK(kp >= 0);
    if (kp < 0) return;
    r[0] = jrec((size_t)kp);
    CHECK(load_recs(r, 1) == GZ_OK && X.have_plan && !X.started);
    while (TIP < gz_xe_auto_begin(&PLAN) + 2u) chain_mine();
    NW = 0;
    chain_ev(GZ_CHAIN_NEW_TIP, TIP, NULL, NULL, 0);
    chain_ev(GZ_CHAIN_TIP_SYNCED, TIP, NULL, NULL, 0);
    CHECK(rec_at(GZ_XE_REC_STARTED, 0) < 0 && NBC == 0 && NW == 0);
    {
        int more = 1;
        gz_action_list_reset(&L);
        CHECK(gz_xe_resume(&X, &L, &more) == GZ_OK && more == 0);
        submit();
        settle();
    }
    started_fields(&why, &tip, &rate);
    CHECK(why == GZ_XE_WHY_HOST_AUTO && tip == TIP);
}

/* ---- 22. P5: the planned engine's funding watch (D36), a plan that never
 *          started (D37) ---------------------------------------------------- */

/* The end without a start: exit_started (host_auto) and exit_ended
 * (funding_spent_elsewhere) in one batch, nothing sent, every watch dropped. */
static void check_planned_end(uint32_t at_tip)
{
    int ks = rec_at(GZ_XE_REC_STARTED, 0), ke = rec_at(GZ_XE_REC_ENDED, 0);
    uint32_t why = 0, how = 0, h = 0, rate = 0;
    uint8_t eh = 0;
    CHECK(ks >= 0 && ke == ks + 1);
    if (ks < 0 || ke != ks + 1) return;
    CHECK(same_batch((size_t)ks, (size_t)ke));
    CHECK(rec_u((size_t)ks, 2, &why) && why == GZ_XE_WHY_HOST_AUTO && rec_u((size_t)ks, 8, &rate) && rate != 0);
    CHECK(rec_u((size_t)ke, 2, &how) && how == GZ_XE_END_FUNDING_SPENT && rec_u((size_t)ke, 4, &h) && h == at_tip);
    CHECK(ended(&eh) && eh == GZ_XE_END_FUNDING_SPENT);
    CHECK(NBC == 0 && NPKG == 0 && NPLAIN == 0 && NCALL == 0);                  /* nothing ever sent */
    CHECK(n_watches() == 0);
    CHECK(journal_count(GZ_XE_REC_STARTED) == 1 && journal_count(GZ_XE_REC_ENDED) == 1);
}

static void test_funding_elsewhere(void)
{
    gz_action_kind_t first[2];
    uint32_t ab;
    planned_host(4, NULL);
    ab = gz_xe_auto_begin(&PLAN);
    while (TIP < ab - 2u) block();
    chain_force(&FUND);                                                         /* a stranger's spend */
    block();                                                                    /* 1 confirmation, tip E - 12 */
    CHECK(journal_class(&FUND, GZ_XE_S8));                                      /* classified at once */
    for (uint32_t c = 1; c < PLAN.c.B; c++) {
        CHECK(rec_at(GZ_XE_REC_ENDED, 0) < 0 && rec_at(GZ_XE_REC_STARTED, 0) < 0);   /* not before B */
        CHECK(NBC == 0);                                                        /* no start at E - 11 either */
        if (c + 1 < PLAN.c.B) block();
    }
    block();                                                                    /* B confirmations */
    check_planned_end(TIP);
    /* The pair loads back (6.8, "A start"), and the start sends nothing. */
    restart(first);
    CHECK(first[0] == 0);
    CHECK(ended(NULL) && X.started);
    for (int i = 0; i < 10; i++) block();
    CHECK(NBC == 0 && NCALL == 0);
}

/* A failed funding watch is never unspent (D36): the root kickoff's txid says. */
static void test_funding_failed(void)
{
    for (int c = 0; c < 3; c++) {
        uint64_t fee, vs;
        uint32_t why, tip, rate;
        uint8_t how = 0;
        host_plan(4, NULL);
        if (c == 1) chain_force(&FUND);                                         /* another spender, long ago */
        else CHECK(chain_try(PLAN.step[0].tx, PLAN.step[0].len, 1, &fee, &vs) == 1);   /* the kickoff, long ago */
        for (int i = 0; i < 20; i++) chain_mine();
        tip_events();
        FAIL_OP[0] = FUND;
        N_FAIL_OP = 1;
        if (c == 2) { memcpy(FAIL_TX[0], PLAN.node[0].txid, 32); N_FAIL_TX = 1; }   /* deeper still */
        gz_action_list_reset(&L);
        {
            int refused = -1;
            CHECK(gz_xe_set_plan(&X, &PLAN, &L, &refused) == GZ_OK && refused == 0);
        }
        submit();
        deliver_results();
        /* Answer the funding watch alone first: FAILED, then the txid watch is set. */
        for (size_t i = 0; i < NW; i++)
            if (W[i].used && W[i].fresh && !W[i].is_tx) { W[i].fresh = 0; W[i].failed = 1; synced_ev(&W[i], GZ_CHAIN_WATCH_FAILED); }
        {
            gz_outpoint_t k;
            memset(&k, 0, sizeof k);
            memcpy(k.txid, PLAN.node[0].txid, 32);
            CHECK(watch_find(1, &k) != NULL);                                   /* asked by txid */
        }
        CHECK(rec_at(GZ_XE_REC_STARTED, 0) < 0 && rec_at(GZ_XE_REC_ENDED, 0) < 0);   /* waits for the answer */
        settle();
        if (c == 1) {
            check_planned_end(TIP);                                             /* at once: B deep at least */
            CHECK(has_log("exit_watch_failed"));
            for (int i = 0; i < 40; i++) block();                               /* past E - 11 */
            CHECK(NBC == 0 && NCALL == 0);
            continue;
        }
        started_fields(&why, &tip, &rate);
        CHECK(why == GZ_XE_WHY_HOST_AUTO && tip == TIP && rec_at(GZ_XE_REC_ENDED, 0) < 0);
        run_until_end(400);
        CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
        CHECK(first_bcast(PLAN.node[0].txid) < 0 && NCALL == 1);
    }
}

/* The loader: never an end without a start; one batch only for this pair. */
static void test_end_load(void)
{
    static uint8_t buf[4][256];
    lrec_t r[3];
    int kp, ks, ke;
    planned_host(4, NULL);
    chain_force(&FUND);
    for (uint32_t i = 0; i < PLAN.c.B; i++) block();
    kp = rec_at(GZ_XE_REC_PLAN, 0);
    ks = rec_at(GZ_XE_REC_STARTED, 0);
    ke = rec_at(GZ_XE_REC_ENDED, 0);
    CHECK(kp >= 0 && ks >= 0 && ke >= 0);
    if (kp < 0 || ks < 0 || ke < 0) return;
    r[0] = jrec((size_t)kp); r[1] = jrec((size_t)ks); r[2] = jrec((size_t)ke);
    CHECK(load_recs(r, 3) == GZ_OK && ended(NULL));
    CHECK(load_recs((lrec_t[]){ r[0], r[2] }, 2) == GZ_ERR_CORRUPT);            /* an end without a start */
    /* The same batch with another end: corrupt; in a later batch: a started engine's end. */
    memcpy(buf[0], r[2].data, r[2].len);
    {
        gz_bytes_t s = { buf[0], r[2].len }, v;
        CHECK(gz_rec_find(s, 2, &v) == 1 && v.len == 1);
        buf[0][v.data - buf[0]] = GZ_XE_END_HOST_RECOVERED;
    }
    {
        lrec_t q[3] = { r[0], r[1], r[2] };
        q[2].data = buf[0];
        CHECK(load_recs(q, 3) == GZ_ERR_CORRUPT);
        q[2].at.sequence++;
        CHECK(load_recs(q, 3) == GZ_OK);
    }
    /* A host's exit_started without its rate, or with 0: corrupt. */
    {
        size_t at = 0;
        uint8_t b4[4];
        lrec_t q[2] = { r[0], r[1] };
        CHECK(gz_rec_put(buf[1], sizeof buf[1], &at, 0, SCOPE, 32) == GZ_OK);
        CHECK(gz_rec_put(buf[1], sizeof buf[1], &at, 2, (const uint8_t *)"\x04", 1) == GZ_OK);
        gz_put_u32(b4, TIP);
        CHECK(gz_rec_put(buf[1], sizeof buf[1], &at, 4, b4, 4) == GZ_OK);
        q[1].data = buf[1];
        q[1].len = at;
        CHECK(load_recs(q, 2) == GZ_ERR_CORRUPT);
        memset(b4, 0, 4);
        CHECK(gz_rec_put(buf[1], sizeof buf[1], &at, 8, b4, 4) == GZ_OK);
        q[1].len = at;
        CHECK(load_recs(q, 2) == GZ_ERR_CORRUPT);
    }
    /* A host plan whose profile field says anything but INTERIM, or lacks it. */
    {
        lrec_t q[1] = { r[0] };
        gz_bytes_t s;
        gz_bytes_t v;
        CHECK(r[0].len <= sizeof JPOOL - JUSED);
        uint8_t *copy = JPOOL + JUSED;                                          /* scratch past the journal */
        memcpy(copy, r[0].data, r[0].len);
        s.data = copy; s.len = r[0].len;
        CHECK(gz_rec_find(s, 18, &v) == 1 && v.len == 1 && v.data[0] == GZ_XE_PROFILE_INTERIM);
        copy[v.data - copy] = 2;
        q[0].data = copy;
        CHECK(load_recs(q, 1) == GZ_ERR_CORRUPT);
        copy[v.data - copy] = GZ_XE_PROFILE_INTERIM;
        CHECK(load_recs(q, 1) == GZ_OK && X.plan.profile == GZ_XE_PROFILE_INTERIM);
        /* A channel height that is not its leaf's own, or on another node. */
        CHECK(gz_rec_find(s, 20, &v) == 1 && v.len == (size_t)PLAN.n_nodes * 4u);
        {
            uint16_t lf = TREE.leaf_state[0];
            uint8_t *c4 = copy + (v.data - copy) + 4u * lf;
            CHECK(gz_get_u32(c4) == PLAN.node[lf].cltv);
            gz_put_u32(c4, PLAN.node[lf].cltv + 1u);
            CHECK(load_recs(q, 1) == GZ_ERR_CORRUPT);
            gz_put_u32(c4, PLAN.node[lf].cltv);
            gz_put_u32(copy + (v.data - copy), PLAN.node[0].cltv + 7u);         /* the root has no channel */
            CHECK(load_recs(q, 1) == GZ_ERR_CORRUPT);
            gz_put_u32(copy + (v.data - copy), 0);
            {                                                                   /* an inner node's own cltv: no channel either */
                uint16_t in_n = 0;
                for (uint16_t n = 1; n < PLAN.n_nodes && !in_n; n++)
                    if (PLAN.node[n].kind != GZ_NODE_LEAF_STATE && PLAN.node[n].cltv != 0) in_n = n;
                CHECK(in_n != 0);
                uint8_t *ci = copy + (v.data - copy) + 4u * in_n;
                CHECK(gz_get_u32(ci) == 0);
                gz_put_u32(ci, PLAN.node[in_n].cltv);
                CHECK(load_recs(q, 1) == GZ_ERR_CORRUPT);
                gz_put_u32(ci, 0);
            }
            CHECK(load_recs(q, 1) == GZ_OK && X.plan.node[lf].chan_cltv == PLAN.node[lf].cltv);
        }
    }
}

/* ---- 23. P5: the fee hold and its release (D10) -------------------------------- */

static size_t done_with_fee(uint32_t fee)
{
    size_t n = 0;
    for (size_t k = 0; k < NJ; k++) {
        uint32_t v;
        if (J[k].type == GZ_XE_REC_SWEEP_DONE && rec_u(k, 8, &v) && v == fee) n++;
    }
    return n;
}

static void test_fee_hold(void)
{
    static gz_xe_plan_t MPLAN;
    static gz_xe_schedule_t PV;
    gz_xe_tree_in_t in;
    gz_action_kind_t first[2];
    uint8_t own[33], how = 0;
    gz_outpoint_t chan, spare;
    int m, refused = -1;
    uint32_t hl = (uint32_t)gz_exit_h_leaf(END, 2);
    build(4);
    m = member_at(2);
    CHECK(m >= 0);
    if (m < 0) return;
    in = tin();
    memcpy(own, MEM[m], 33);
    CHECK(gz_xe_plan_member(&in, (uint32_t)m, own, &MPLAN) == GZ_XE_PLAN_OK);
    host_plan(4, NULL);
    /* The leaf is mined so that its spare falls due (144 confirmations) at
     * the tip its channel output's first sweep retires: H_leaf + 6. */
    while (TIP < hl - 137u - (uint32_t)MPLAN.n_steps) block();
    confirm_steps(&MPLAN, MPLAN.n_steps);
    tip_events();
    begin(GZ_XE_WHY_HOST_RECOVER);
    uint16_t leaf = (uint16_t)host_index(MPLAN.node[MPLAN.step[MPLAN.n_steps - 1].node].txid);
    leaf_out(leaf, 0, &chan);
    leaf_out(leaf, 1, &spare);
    CHECK(T[tx_find(PLAN.node[leaf].txid)].height == hl - 137u);
    FLOOR = 1000000;                                                            /* every server's floor above the sweeps */
    while (TIP < hl + 7u) block();                                              /* the first fee retirement */
    CHECK(count_offered(&chan) == 2 && count_offered(&spare) == 1);
    restart(first);                                                             /* the counts come back from the journal */
    while (TIP < END + 60) block();
    /* The channel output: two fee-retired sweeps, the second with another
     * input set ({chan}, then {chan, spare}): held, never offered again. */
    CHECK(count_offered(&chan) == 2);
    for (size_t c = 0, seen = 0; c < NCALL; c++) {
        if (!call_has(c, &chan)) continue;
        if (seen++ == 0) CHECK(CALLS[c].tip == hl && !call_has(c, &spare));
        else CHECK(CALLS[c].tip == hl + 6u && call_has(c, &spare));
    }
    /* The spare: then once more without it, and held too. */
    CHECK(count_offered(&spare) == 2);
    for (size_t c = 0; c < NCALL; c++)
        if (call_has(c, &spare) && !call_has(c, &chan)) CHECK(CALLS[c].tip == hl + 12u);
    CHECK(journal_done(GZ_XE_SWEEP_HELD) >= 2 && has_log("host_sweep_below_floor"));
    CHECK(done_with_fee(0) == 0);                                               /* every retirement was a fee one */
    {
        uint8_t b[36];
        op36(&chan, b);
        CHECK(spender(b) < 0);                                                  /* nothing on chain */
    }
    /* The preview lists both as held below the floor. */
    CHECK(gz_xe_preview_host(&X, TIP, 0, &PV) == GZ_XE_PV_OK);
    {
        int fc = 0, fs = 0;
        for (size_t i = 0; i < PV.n_held; i++) {
            if (same_op(&PV.held[i].outpoint, &chan)) fc = PV.held[i].why == GZ_XE_HELD_FLOOR;
            if (same_op(&PV.held[i].outpoint, &spare)) fs = PV.held[i].why == GZ_XE_HELD_FLOOR;
        }
        CHECK(fc && fs);
    }
    /* Refused releases save nothing. */
    {
        gz_outpoint_t bad[2];
        size_t nj = NJ;
        bad[0] = chan; bad[1] = chan;
        gz_action_list_reset(&L);
        CHECK(gz_xe_release(&X, bad, 2, 5000, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_NOT_HELD);
        CHECK(gz_xe_release(&X, &FUND, 1, 5000, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_NOT_HELD);
        input_op(&PLAN, 1, &bad[0]);
        CHECK(gz_xe_release(&X, bad, 1, 5000, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_NOT_HELD);
        CHECK(gz_xe_release(&X, &chan, 1, 0, &L, &refused) == GZ_ERR_ARGUMENT);
        CHECK(L.count == 0 && NJ == nj);
    }
    /* Release the channel output at a typed rate and every other held
     * outpoint (the spare among them) at another; a restart before their
     * sweeps are made rebuilds each at its own release rate, never the
     * start's, and never two rates in one sweep. */
    FLOOR = 0;
    gz_action_list_reset(&L);
    CHECK(gz_xe_release(&X, &chan, 1, 5000, &L, &refused) == GZ_OK && refused == 0);
    submit();
    {
        int k = rec_at(GZ_XE_REC_RELEASE, 0);
        uint32_t r = 0;
        CHECK(k >= 0 && rec_u((size_t)k, 2, &r) && r == 5000);
    }
    {
        static gz_outpoint_t rel[GZ_XE_PV_MAX_IN];
        size_t nr = 0;
        for (size_t i = 0; i < PV.n_held; i++)
            if (PV.held[i].why == GZ_XE_HELD_FLOOR && !same_op(&PV.held[i].outpoint, &chan)) rel[nr++] = PV.held[i].outpoint;
        CHECK(nr >= 2);
        gz_action_list_reset(&L);
        CHECK(gz_xe_release(&X, rel, nr, 200, &L, &refused) == GZ_OK && refused == 0);
        submit();
    }
    size_t nc = NCALL;
    restart(first);                                                             /* the tree inputs first, at 200 */
    CHECK(NCALL == nc + 1 && !call_has(nc, &chan) && call_has(nc, &spare) && CALLS[nc].rate == 200);
    block();                                                                    /* then the channel output, at 5000 */
    CHECK(NCALL == nc + 2 && CALLS[nc + 1].n == 1 && call_has(nc + 1, &chan) && CALLS[nc + 1].rate == 5000);
    run_until_end(40);
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
    {
        uint8_t b[36];
        op36(&chan, b);
        CHECK(spender(b) >= 0 && T[spender(b)].height != 0);
        op36(&spare, b);
        CHECK(spender(b) >= 0 && T[spender(b)].height != 0);
    }
}

/* A sweep refused for its fee, then accepted, then gone (each rebroadcast
 * accepted and evicted before the next tip): its retirement is judged by
 * its last broadcast, so the old fee refusal counts nothing. And a release seen
 * at once, with no restart, resets the count and takes the rate. */
static void test_fee_then_accepted(void)
{
    gz_outpoint_t o;
    int refused = -1;
    host_plan(4, NULL);
    begin(GZ_XE_WHY_HOST_RECOVER);
    while (TIP < END - 6) block();
    FLOOR = 1000000;
    block();                                                                    /* E - 5: made, refused */
    block();
    CHECK(NCALL == 1);
    FLOOR = 0;
    for (size_t k = 0; k < GZ_XE_MAX_SWEEPS; k++)
        if (X.sweep[k].used) { memcpy(HOLD, X.sweep[k].txid, 32); HOLD_ON = 1; }
    block();                                                                    /* accepted, never mined */
    chain_vanish(HOLD);                                                         /* and gone from every mempool */
    while (NCALL == 1 && TIP < END + 20) {                                      /* each rebroadcast accepted, then gone */
        for (size_t k = 0; k < GZ_XE_MAX_SWEEPS; k++)                           /* at the retiring tip, the sweeps made */
            if (X.sweep[k].used && TIP + 1 >= X.sweep[k].last_seen + GZ_XE_SWEEP_LIFE)   /* again meet the floor */
                FLOOR = 1000000;
        block();
        chain_vanish(HOLD);
    }
    CHECK(NCALL == 2 && journal_done(GZ_XE_SWEEP_RETIRED) == 1 && done_with_fee(1) == 0);
    {
        size_t live = 0, fee = 0;                                               /* the new sweep refused for its fee */
        for (size_t k = 0; k < GZ_XE_MAX_SWEEPS; k++)
            if (X.sweep[k].used) { live++; fee += X.sweep[k].fee_refused != 0; }
        CHECK(live == 1 && fee == 1);
    }
    HOLD_ON = 0;
    /* Two fee retirements hold the root's outputs; a release with no restart. */
    while (journal_done(GZ_XE_SWEEP_HELD) == 0 && TIP < END + 60) block();
    CHECK(journal_done(GZ_XE_SWEEP_HELD) == 1);
    input_op(&PLAN, 1, &o);
    size_t n1 = count_offered(&o), nc;
    for (int i = 0; i < 8; i++) block();
    CHECK(count_offered(&o) == n1);                                             /* held */
    FLOOR = 0;
    gz_action_list_reset(&L);
    CHECK(gz_xe_release(&X, &o, 1, 300, &L, &refused) == GZ_OK && refused == 0);
    submit();
    nc = NCALL;
    block();
    CHECK(NCALL == nc + 1 && call_has(nc, &o) && CALLS[nc].rate == 300 && CALLS[nc].n == 1);
}

/* Only fee refusals count: non_final, missing inputs, any other class and
 * none given never hold an outpoint. */
static void test_fee_classes(void)
{
    static const uint8_t cls[] = { GZ_REFUSAL_NON_FINAL, GZ_REFUSAL_MISSING_INPUTS, GZ_REFUSAL_OTHER, GZ_REFUSAL_UNKNOWN };
    for (size_t c = 0; c < sizeof cls; c++) {
        uint8_t how = 0;
        gz_outpoint_t o;
        host_plan(4, NULL);
        begin(GZ_XE_WHY_HOST_RECOVER);
        REJECT_SWEEPS = 1;
        REJECT_CLASS = cls[c];
        while (TIP < END + 40) block();
        input_op(&PLAN, 1, &o);
        CHECK(count_offered(&o) >= 7);                                          /* retired and made again, every 6 tips */
        CHECK(journal_done(GZ_XE_SWEEP_HELD) == 0 && !has_log("host_sweep_below_floor"));
        CHECK(journal_done(GZ_XE_SWEEP_RETIRED) >= 6 && done_with_fee(1) == 0);
        REJECT_SWEEPS = 0;
        run_until_end(30);
        CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
    }
}

/* ---- 24. P5: the preview (D6) ---------------------------------------------------- */

static gz_xe_schedule_t PV;
static gz_xe_t XCOPY;

static gz_xe_pv_err_t preview(int start_now)
{
    gz_xe_pv_err_t e;
    memcpy(&XCOPY, &X, sizeof X);
    e = gz_xe_preview_host(&X, TIP, start_now, &PV);
    CHECK(memcmp(&XCOPY, &X, sizeof X) == 0);                                  /* pure: the engine is untouched */
    return e;
}

/* The engine's port calls from `from` on are exactly the preview's sweeps,
 * in order: the tip, the inputs and their order, the lock time, the rate. */
static void same_as_preview(size_t from)
{
    size_t k = 0;
    for (size_t t = 0; t < PV.n_tx; t++) {
        const gz_xe_pv_tx_t *e = &PV.tx[t];
        const call_t *c;
        if (e->kind != GZ_XE_PV_SWEEP) continue;
        CHECK(from + k < NCALL);
        if (from + k >= NCALL) return;
        c = &CALLS[from + k++];
        CHECK(c->tip == e->tip && c->locktime == e->locktime && c->rate == e->rate && c->n == e->n_in);
        if (c->n != e->n_in) continue;
        uint64_t sum = 0;
        for (size_t i = 0; i < c->n; i++) {
            const gz_xe_sweep_in_t *a = &c->in[i], *b = &PV.in[e->first_in + i];
            CHECK(same_op(&a->outpoint, &b->outpoint) && a->what == b->what && a->lock == b->lock && a->csv == b->csv
                  && a->amount == b->amount && a->node == b->node);
            sum += a->amount;
        }
        CHECK(sum == e->amount_in);
    }
    CHECK(from + k == NCALL);                                                   /* nothing the preview did not show */
    for (size_t h = 0; h < PV.n_held; h++) CHECK(!offered(&PV.held[h].outpoint) || PV.held[h].why == GZ_XE_HELD_FLOOR);
}

static void test_preview_basic(void)
{
    uint32_t ab;
    gz_xe_pv_err_t e;
    uint8_t how = 0;
    for (int now = 0; now < 2; now++) {
        size_t kids = 0;
        uint64_t outs = 0;
        planned_host(4, NULL);
        ab = gz_xe_auto_begin(&PLAN);
        CHECK(preview(now) == GZ_XE_PV_OK);
        CHECK(!PV.started && PV.tip == TIP && PV.n_tx == 2 && PV.n_held == 0);
        CHECK(PV.tx[0].kind == GZ_XE_PV_TREE && PV.tx[0].tip == (now ? TIP : ab) && PV.first_valid == PV.tx[0].tip);
        CHECK(PV.tx[0].amount_in == FUND_AMT);
        for (uint16_t c = 0; c < PLAN.n_nodes; c++)
            if (is_child_of(c, 0)) { kids++; outs += PLAN.node[c].in_amount; }
        CHECK(PV.tx[1].kind == GZ_XE_PV_SWEEP && PV.tx[1].tip == END - 5 && PV.tx[1].locktime == END - 5);
        CHECK(PV.tx[1].n_in == kids && PV.tx[1].amount_in == outs && PV.tx[1].rate == GZ_XE_RATE_DEFAULT);
        if (now) begin(GZ_XE_WHY_HOST_RECOVER);
        run_until_end(400);
        CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
        CHECK(BC_TIP[first_bcast(PLAN.node[0].txid)] == PV.tx[0].tip);
        same_as_preview(0);
    }
    /* Owed: the output above the owed member is held, and never swept. */
    {
        uint8_t ow[GZ_TREE_MAX_MEMBERS / 8];
        memset(ow, 0, sizeof ow);
        ow[0] = 1;                                                              /* member 0 */
        build(4);
        planned_host(4, ow);
        CHECK(preview(1) == GZ_XE_PV_OK && PV.n_held == 1 && PV.held[0].why == GZ_XE_HELD_OWED);
        CHECK(PV.held[0].what == GZ_XE_OUT_INPUT && PLAN.node[PV.held[0].node].first == 0);
        begin(GZ_XE_WHY_HOST_RECOVER);
        while (TIP < END + 20) block();
        same_as_preview(0);
        CHECK(!offered(&PV.held[0].outpoint));
    }
    /* The kickoff not mined until past E - 5: the root's outputs go at the
     * tip after the kickoff's block. */
    host_plan(4, NULL);
    begin(GZ_XE_WHY_HOST_RECOVER);
    memcpy(HOLD, PLAN.node[0].txid, 32);
    HOLD_ON = 1;
    while (TIP < END - 3) block();
    HOLD_ON = 0;
    CHECK(NCALL == 0);
    CHECK(preview(0) == GZ_XE_PV_OK && PV.started && PV.n_tx == 2 && PV.tx[0].kind == GZ_XE_PV_TREE);
    CHECK(PV.tx[0].tip == TIP && PV.tx[1].tip == TIP + 1 && PV.tx[1].locktime == END - 5);
    run_until_end(40);
    same_as_preview(0);
    /* The port already asked at this tip (it failed): the next sweep is at the next tip. */
    host_plan(4, NULL);
    begin(GZ_XE_WHY_HOST_RECOVER);
    while (TIP < END - 6) block();
    MODE = 1;
    block();                                                                    /* E - 5: asked, failed */
    CHECK(NCALL == 1);
    MODE = 0;
    CHECK(preview(0) == GZ_XE_PV_OK && PV.started && PV.n_tx == 1 && PV.tx[0].tip == END - 4);
    block();
    same_as_preview(1);

    /* The error states. */
    build(4);
    host_plan(4, NULL);
    CHECK(preview(1) == GZ_XE_PV_NO_PLAN);                                      /* no_recovery_plan */
    set_plan_only();
    CHECK(gz_xe_preview_host(&X, TIP + 1, 1, &PV) == GZ_XE_PV_IN_DOUBT);       /* not the engine's tip */
    TIP++;
    chain_ev(GZ_CHAIN_NEW_TIP, TIP, NULL, NULL, 0);
    CHECK(preview(1) == GZ_XE_PV_IN_DOUBT);                                     /* not synced yet */
    chain_ev(GZ_CHAIN_TIP_SYNCED, TIP, NULL, NULL, 0);
    CHECK(preview(1) == GZ_XE_PV_OK);
    X.plan.profile = 0;
    CHECK(preview(1) == GZ_XE_PV_PAYOUT);                                       /* payout_tree */
    X.plan.profile = GZ_XE_PROFILE_INTERIM;
    chain_force(&FUND);
    block();                                                                    /* its end is due at B */
    CHECK(preview(1) == GZ_XE_PV_IN_DOUBT);
    for (uint32_t i = 1; i < PLAN.c.B; i++) block();
    e = preview(1);
    CHECK(e == GZ_XE_PV_ENDED);                                                 /* nothing_to_recover */
    CHECK(gz_xe_preview_host(NULL, TIP, 1, &PV) == GZ_XE_PV_ARGUMENT);
    /* The tip synced while one of the engine's own watches (the funding's) is told pending, as after a restart
     * with link_step (review B of #274, L-b1): still in doubt; once it answers, the preview. */
    build(4);
    host_plan(4, NULL);
    PEND_OP = FUND;
    PEND_ON = 1;
    set_plan_only();
    TIP++;
    chain_ev(GZ_CHAIN_NEW_TIP, TIP, NULL, NULL, 0);
    chain_ev(GZ_CHAIN_TIP_SYNCED, TIP, NULL, NULL, 0);
    CHECK(X.tip_synced && X.n_unsynced == 1 && preview(1) == GZ_XE_PV_IN_DOUBT);
    release_pending();
    CHECK(X.n_unsynced == 0 && preview(1) == GZ_XE_PV_OK);
}

/* The preview against the engine over random trees and random member
 * publications (D6): the schedule is exactly what the engine does when the
 * chain does what it assumed. */
static uint64_t RNG = 0x9e3779b97f4a7c15ull;
static uint32_t rnd(uint32_t n)
{
    RNG ^= RNG << 13; RNG ^= RNG >> 7; RNG ^= RNG << 17;
    return n ? (uint32_t)(RNG % n) : 0;
}

static void test_preview_random(uint32_t n, unsigned trials)
{
    static gz_xe_plan_t MP[GZ_TREE_MAX_MEMBERS];
    build(n);
    gz_xe_tree_in_t in = tin();
    for (uint32_t m = 0; m < n; m++) CHECK(gz_xe_plan_member(&in, m, MEM[m], &MP[m]) == GZ_XE_PLAN_OK);
    for (unsigned t = 0; t < trials; t++) {
        uint8_t ow[GZ_TREE_MAX_MEMBERS / 8];
        unsigned pubs = rnd(4);
        int mode = pubs ? 0 : (int)rnd(3);                                      /* 0 begin, then preview; 1 preview, begin; 2 automatic */
        size_t from = 0;
        memset(ow, 0, sizeof ow);
        for (uint32_t m = 0; m < n; m++)
            if (rnd(6) == 0) ow[m / 8] |= (uint8_t)(1u << (m % 8));
        host_plan(n, ow);
        for (uint32_t i = rnd(40); i > 0; i--) block();
        for (unsigned k = 0; k < pubs; k++) {                                   /* members publish part of their paths */
            uint32_t m = rnd(n);
            confirm_steps(&MP[m], 1 + rnd(MP[m].n_steps));
            for (uint32_t i = rnd(30); i > 0; i--) chain_mine();
        }
        tip_events();
        if (mode == 0) {
            begin(GZ_XE_WHY_HOST_RECOVER);
            from = NCALL;
            CHECK(preview(0) == GZ_XE_PV_OK && PV.started);
        } else {
            set_plan_only();
            CHECK(preview(mode == 1) == GZ_XE_PV_OK && !PV.started);
            if (mode == 1) begin(GZ_XE_WHY_HOST_RECOVER);
        }
        {
            size_t kick = PV.n_tx && PV.tx[0].kind == GZ_XE_PV_TREE;
            uint32_t pv_kick_tip = kick ? PV.tx[0].tip : 0;
            while (!ended(NULL) && TIP < END + 300) block();
            same_as_preview(from);
            if (kick) {
                int i = tx_find(PLAN.node[0].txid);
                CHECK(i >= 0 && T[i].height == pv_kick_tip + 1);                /* mined when the preview said */
                if (mode) CHECK(BC_TIP[first_bcast(PLAN.node[0].txid)] == pv_kick_tip);
            }
        }
    }
}

/* ---- 18. the same events, the same actions -------------------------------- */

static uint64_t one_run(void)
{
    int m;
    fresh_member(16, 3, &m);
    begin(GZ_XE_WHY_USER);
    run_until_end(40);
    return DIGEST;
}

/* The cooperative close buried (close.md 8): exit_ended with ended_how 6 joins the close_status batch,
 * with no exit_started, once; the load takes it alone, never twice; every watch of a started exit drops. */
static void test_end_closed(void)
{
    int m, refused = -1;
    uint8_t how = 0;
    static const uint8_t cs[3] = {0x02, 0x01, 0x05};
    gz_record_t close_status = {0x00070028u, {cs, sizeof cs}};
    gz_action_t a;
    fresh_member(3, 1, &m);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_plan(&X, &PLAN, &L, &refused) == GZ_OK && refused == 0);
    submit();
    gz_action_list_reset(&L);
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_SAVE; a.u.save.records = &close_status; a.u.save.n_records = 1;
    CHECK(gz_action_list_add(&L, &a) == GZ_OK);
    CHECK(gz_xe_end_closed(&X, &L, 0, &refused) == GZ_OK && refused == 0);
    CHECK(L.slots[0].u.save.n_records == 2 && L.slots[0].u.save.records[1].type == GZ_XE_REC_ENDED);
    {
        gz_bytes_t v;
        CHECK(gz_rec_find(L.slots[0].u.save.records[1].bytes, 2, &v) == 1 && v.len == 1 && v.data[0] == GZ_XE_END_ALL_SIGNED_CLOSE);
    }
    CHECK(gz_xe_has_ended(&X, &how) && how == GZ_XE_END_ALL_SIGNED_CLOSE);
    submit();
    size_t n_started = 0, n_ended = 0;
    for (size_t k = 0; k < NJ; k++) { n_started += J[k].type == GZ_XE_REC_STARTED; n_ended += J[k].type == GZ_XE_REC_ENDED; }
    CHECK(n_started == 0 && n_ended == 1);
    gz_action_list_reset(&L);
    CHECK(gz_xe_end_closed(&X, &L, SIZE_MAX, &refused) == GZ_OK && refused == GZ_XE_REFUSED_STARTED && L.count == 0);
    /* the journal loads: the plan, then the end alone */
    {
        lrec_t r[3];
        size_t n = 0;
        for (size_t k = 0; k < NJ && n < 2; k++)
            if (J[k].type == GZ_XE_REC_PLAN || J[k].type == GZ_XE_REC_ENDED) r[n++] = jrec(k);
        CHECK(n == 2 && load_recs(r, 2) == GZ_OK && gz_xe_has_ended(&X, &how) && how == GZ_XE_END_ALL_SIGNED_CLOSE);
        r[2] = r[1];
        CHECK(load_recs(r, 3) == GZ_ERR_CORRUPT);                     /* never two ends */
        /* any other ended_how still needs a start */
        uint8_t other[64];
        memcpy(other, r[1].data, r[1].len);
        for (size_t i = 0; i + 2 < r[1].len; i++)
            if (other[i] == 2 && other[i + 1] == 1 && other[i + 2] == GZ_XE_END_ALL_SIGNED_CLOSE) { other[i + 2] = GZ_XE_END_FUNDING_SPENT; break; }
        r[1].data = other;
        CHECK(load_recs(r, 2) == GZ_ERR_CORRUPT);
    }
    /* after a start (a member that began to leave alone): the close's end drops every watch */
    fresh_member(3, 1, &m);
    begin(GZ_XE_WHY_USER);
    CHECK(n_watches() > 0);
    gz_action_list_reset(&L);
    CHECK(gz_xe_end_closed(&X, &L, SIZE_MAX, &refused) == GZ_OK && refused == 0);
    size_t unw = 0;
    for (size_t i = 0; i < L.count; i++) unw += L.slots[i].kind == GZ_ACTION_UNWATCH;
    CHECK(unw > 0 && L.slots[0].kind == GZ_ACTION_SAVE && L.slots[0].u.save.records[0].type == GZ_XE_REC_ENDED);
    submit();
    CHECK(n_watches() == 0);
}

/* void_funding (spec/exit.md C-9 step 2; register row 232): the funding double-spent ends the exit with
 * ended_how 14 and no exit_started, once; the load takes that end alone; a started exit drops its watches. */
static void test_end_void(void)
{
    int m, refused = -1;
    uint8_t how = 0;
    fresh_member(3, 1, &m);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_plan(&X, &PLAN, &L, &refused) == GZ_OK && refused == 0);
    submit();
    gz_action_list_reset(&L);
    CHECK(gz_xe_end_void(&X, &L, &refused) == GZ_OK && refused == 0);
    CHECK(L.count >= 1 && L.slots[0].kind == GZ_ACTION_SAVE && L.slots[0].u.save.n_records == 1 &&
          L.slots[0].u.save.records[0].type == GZ_XE_REC_ENDED);
    {
        gz_bytes_t v;
        CHECK(gz_rec_find(L.slots[0].u.save.records[0].bytes, 2, &v) == 1 && v.len == 1 && v.data[0] == GZ_XE_END_VOID_FUNDING);
    }
    CHECK(gz_xe_has_ended(&X, &how) && how == GZ_XE_END_VOID_FUNDING);
    submit();
    size_t n_started = 0, n_ended = 0;
    for (size_t k = 0; k < NJ; k++) { n_started += J[k].type == GZ_XE_REC_STARTED; n_ended += J[k].type == GZ_XE_REC_ENDED; }
    CHECK(n_started == 0 && n_ended == 1);
    gz_action_list_reset(&L);
    CHECK(gz_xe_end_void(&X, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_STARTED && L.count == 0);   /* RULE-EXIT:VOID_END_ONCE */
    CHECK(gz_xe_end_void(NULL, &L, &refused) == GZ_ERR_ARGUMENT);
    /* the journal loads: the plan, then the void end alone (a restart after the void) */
    {
        lrec_t r[3];
        size_t n = 0;
        for (size_t k = 0; k < NJ && n < 2; k++)
            if (J[k].type == GZ_XE_REC_PLAN || J[k].type == GZ_XE_REC_ENDED) r[n++] = jrec(k);
        CHECK(n == 2 && load_recs(r, 2) == GZ_OK && gz_xe_has_ended(&X, &how) && how == GZ_XE_END_VOID_FUNDING);   /* RULE-EXIT:CLOSE_END_ALONE */
        r[2] = r[1];
        CHECK(load_recs(r, 3) == GZ_ERR_CORRUPT);                     /* never two ends */
        gz_action_list_reset(&L);
        CHECK(gz_xe_end_void(&X, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_STARTED && L.count == 0);
    }
    /* after a start: the void end drops every watch */
    fresh_member(3, 1, &m);
    begin(GZ_XE_WHY_USER);
    CHECK(n_watches() > 0);
    gz_action_list_reset(&L);
    CHECK(gz_xe_end_void(&X, &L, &refused) == GZ_OK && refused == 0);
    size_t unw = 0;
    for (size_t i = 0; i < L.count; i++) unw += L.slots[i].kind == GZ_ACTION_UNWATCH;
    CHECK(unw > 0 && L.slots[0].kind == GZ_ACTION_SAVE && L.slots[0].u.save.records[0].type == GZ_XE_REC_ENDED);
    submit();
    CHECK(n_watches() == 0 && gz_xe_has_ended(&X, &how) && how == GZ_XE_END_VOID_FUNDING);
}

/* ---- J1 (DESIGN-2-BUILD.md 4.1; journal.md 9.1 and exit.md 6.8, S4 2026-12-08) ---- */

/* exit_ended's ended_how: 1 to 15 load and are reported; 0 and 16 are corrupt; field 6 (per output
 * received, how 6 to 14) only with design 2's values, whole 45-byte entries. */
static void j1_end_with(const lrec_t *r, uint8_t how, const uint8_t *outs, size_t outs_len, gz_status_t want, int line)
{
    static uint8_t b[512];
    size_t at = 0;
    uint8_t h4[4], got = 0;
    lrec_t q[3] = { r[0], r[1], r[2] };
    CHECK(gz_rec_put(b, sizeof b, &at, 0, SCOPE, 32) == GZ_OK);
    CHECK(gz_rec_put(b, sizeof b, &at, 2, &how, 1) == GZ_OK);
    gz_put_u32(h4, TIP);
    CHECK(gz_rec_put(b, sizeof b, &at, 4, h4, 4) == GZ_OK);
    if (outs) CHECK(gz_rec_put(b, sizeof b, &at, 6, outs, outs_len) == GZ_OK);
    q[2].data = b; q[2].len = at; q[2].at.sequence = r[1].at.sequence + 1;   /* a later batch than the start */
    gz_status_t st = load_recs(q, 3);
    if (st != want) printf("j1 ended_how %u (%zu bytes of outputs) at line %d: status %d\n", how, outs_len, line, (int)st);
    CHECK(st == want);
    if (want == GZ_OK) CHECK(ended(&got) && got == how);
    else CHECK(!X.ended);
}

static void test_j1_ended_how(void)
{
    uint8_t out[2 * 45];
    lrec_t r[3];
    int kp, ks, ke;
    planned_host(4, NULL);
    chain_force(&FUND);
    for (uint32_t i = 0; i < PLAN.c.B; i++) block();
    kp = rec_at(GZ_XE_REC_PLAN, 0); ks = rec_at(GZ_XE_REC_STARTED, 0); ke = rec_at(GZ_XE_REC_ENDED, 0);
    CHECK(kp >= 0 && ks >= 0 && ke >= 0);
    if (kp < 0 || ks < 0 || ke < 0) return;
    r[0] = jrec((size_t)kp); r[1] = jrec((size_t)ks); r[2] = jrec((size_t)ke);
    for (uint8_t how = 1; how <= GZ_XE_END_MAX; how++) j1_end_with(r, how, NULL, 0, GZ_OK, __LINE__);
    j1_end_with(r, 0, NULL, 0, GZ_ERR_CORRUPT, __LINE__);
    j1_end_with(r, GZ_XE_END_MAX + 1, NULL, 0, GZ_ERR_CORRUPT, __LINE__);
    j1_end_with(r, 255, NULL, 0, GZ_ERR_CORRUPT, __LINE__);
    /* field 6: outpoint, amount, and which value paid it */
    memset(out, 0, sizeof out);
    memcpy(out, FUND.txid, 32); gz_put_u32(out + 32, 0); gz_put_u64(out + 36, 100000); out[44] = GZ_XE_END_PAID_AT_END_DATE;
    memcpy(out + 45, FUND.txid, 32); gz_put_u32(out + 77, 1); gz_put_u64(out + 81, 5000); out[89] = GZ_XE_END_DISTRIBUTION;
    j1_end_with(r, GZ_XE_END_MIXED, out, 90, GZ_OK, __LINE__);
    j1_end_with(r, GZ_XE_END_PAID_AT_END_DATE, out, 45, GZ_OK, __LINE__);
    j1_end_with(r, GZ_XE_END_HOST_RECOVERED, out, 45, GZ_ERR_CORRUPT, __LINE__);   /* an INTERIM end names no outputs */
    j1_end_with(r, GZ_XE_END_MIXED, out, 44, GZ_ERR_CORRUPT, __LINE__);            /* not whole entries */
    out[44] = GZ_XE_END_MIXED;                                                     /* one output paid by "mixed" */
    j1_end_with(r, GZ_XE_END_MIXED, out, 45, GZ_ERR_CORRUPT, __LINE__);
    out[44] = GZ_XE_END_HOST_RECOVERED;                                            /* or by an INTERIM value */
    j1_end_with(r, GZ_XE_END_MIXED, out, 45, GZ_ERR_CORRUPT, __LINE__);
    out[44] = GZ_XE_END_VOID_FUNDING;
    j1_end_with(r, GZ_XE_END_MIXED, out, 45, GZ_OK, __LINE__);
}

/* exit_step's kind (field 10) and spent outpoint (field 12): a tree step's own kind loads; a kind
 * other than its node's, out of range, or design 2's payout and distribution kinds (no step of a
 * tree plan) is corrupt; field 12 is never valid on a tree step. */
static gz_status_t j1_step_with(size_t i, int kind, const gz_outpoint_t *spent, const lrec_t *r)
{
    static uint8_t b[256];
    size_t at = 0;
    uint8_t v[36];
    lrec_t q[3] = { r[0], r[1], r[2] };
    CHECK(gz_rec_put(b, sizeof b, &at, 0, SCOPE, 32) == GZ_OK);
    gz_put_u16(v, (uint16_t)i); CHECK(gz_rec_put(b, sizeof b, &at, 2, v, 2) == GZ_OK);
    CHECK(gz_rec_put(b, sizeof b, &at, 4, step_txid(i), 32) == GZ_OK);
    v[0] = GZ_XE_ST_SENT; CHECK(gz_rec_put(b, sizeof b, &at, 6, v, 1) == GZ_OK);
    gz_put_u32(v, TIP); CHECK(gz_rec_put(b, sizeof b, &at, 8, v, 4) == GZ_OK);
    if (kind >= 0) { v[0] = (uint8_t)kind; CHECK(gz_rec_put(b, sizeof b, &at, 10, v, 1) == GZ_OK); }
    if (spent) {
        memcpy(v, spent->txid, 32); gz_put_u32(v + 32, spent->vout);
        CHECK(gz_rec_put(b, sizeof b, &at, 12, v, 36) == GZ_OK);
    }
    q[2].type = GZ_XE_REC_STEP; q[2].data = b; q[2].len = at;
    return load_recs(q, 3);
}

static void test_j1_step_kind(void)
{
    int m, kp, ks;
    lrec_t r[3];
    fresh_member(4, 2, &m);
    begin(GZ_XE_WHY_USER);
    kp = rec_at(GZ_XE_REC_PLAN, 0); ks = rec_at(GZ_XE_REC_STARTED, 0);
    CHECK(kp >= 0 && ks >= 0);
    if (kp < 0 || ks < 0) return;
    r[0] = jrec((size_t)kp); r[1] = jrec((size_t)ks); r[2] = r[1];
    for (size_t i = 0; i < PLAN.n_steps; i++) {
        uint8_t own = PLAN.node[PLAN.step[i].node].kind;
        CHECK(j1_step_with(i, -1, NULL, r) == GZ_OK && gz_xe_step_state(&X, i) == GZ_XE_ST_SENT);   /* Slice 1.5's record */
        CHECK(j1_step_with(i, own, NULL, r) == GZ_OK && gz_xe_step_state(&X, i) == GZ_XE_ST_SENT);
        for (int k = 0; k <= 6; k++)
            if (k != own) CHECK(j1_step_with(i, k, NULL, r) == GZ_ERR_CORRUPT);
        CHECK(j1_step_with(i, GZ_XE_KIND_PAYOUT, &FUND, r) == GZ_ERR_CORRUPT);   /* a payout: not a step of this plan */
        CHECK(j1_step_with(i, own, &FUND, r) == GZ_ERR_CORRUPT);                 /* an outpoint on a tree step */
        CHECK(j1_step_with(i, -1, &FUND, r) == GZ_ERR_CORRUPT);
    }
    /* the engine's own records still load as they did */
    {
        int k = rec_at(GZ_XE_REC_STEP, 0);
        CHECK(k >= 0);
        if (k >= 0) { lrec_t q[3] = { r[0], r[1], jrec((size_t)k) }; CHECK(load_recs(q, 3) == GZ_OK); }
    }
}

/* payouts_held: the member's payouts and leaf transaction, from a design-2 tree. */
static gz_payouts_t J1PS;
static gz_xe_held_t J1H, J1H2;
static uint8_t J1SIG[GZ_PAYOUT_MAX][64], J1LEAF[64], J1SCR[GZ_TREE_MAX_MEMBERS][34], J1REC[1u << 18], J1WORK[GZ_XE_HELD_MAX_TX];
static unsigned J1_VERIFIED;
/* The verifier: refuses a signature starting 0xEE, and checks what it is told the input spends. */
static int j1_verify(void *ctx, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    (void)ctx;
    J1_VERIFIED++;
    if (len < 72 || amount == 0 || script[0] != 0x51 || script[1] != 0x20) return 0;
    return tx[len - 4 - 64] != 0xEE;
}

static uint32_t D2_RATE;                     /* the tree's fee rate, sat/kvB; 0 the T1 terms' */
static uint64_t D2_CHAN;                     /* B0-1 fix round 4: each channel, sat; 0 the T1 terms' */
static void build_d2(uint32_t n)
{
    gz_terms_outer_t t;
    gz_tree_build_in_t in;
    t1_terms(&t);
    t.target = 16;
    if (D2_RATE) t.tree_feerate = D2_RATE;
    if (D2_CHAN) t.channel_sat = D2_CHAN;
    gz_tree_secp_crypto(test_ctx(), &CR);
    test_pub("host", HOSTK);
    for (uint32_t i = 0; i < n; i++) {
        char label[64];
        snprintf(label, sizeof label, "member %u factory", i + 1);
        test_pub(label, MEM[i]);
    }
    if (gz_tree_params_profile(&t, n, GZ_TREE_PROFILE_D2, &P) != GZ_TREE_P_OK) abort();
    memset(&in, 0, sizeof in);
    in.profile = GZ_TREE_PROFILE_D2;
    in.levels = P.levels; in.n_levels = P.n_levels; in.fixed_levels = P.D; in.n_members = n;
    in.host_key = HOSTK; in.member_keys = (const uint8_t(*)[33])MEM;
    in.end_height = END; in.tree_feerate = P.tree_feerate; in.lstock_csv = 144;
    tr_sha256((const uint8_t *)"gazpacho test funding", 21, in.funding_txid);
    in.funding_amount = P.funding_amount;
    if (gz_tree_build(&in, &CR, &TREE) != GZ_TREE_B_OK) abort();
    if (gz_tree_payouts(&TREE, END, P.tree_feerate, &J1PS) != GZ_PAYOUT_OK) abort();
    for (uint32_t i = 0; i < n; i++) {
        J1SCR[i][0] = 0x51; J1SCR[i][1] = 0x20;
        for (int k = 0; k < 32; k++) J1SCR[i][2 + k] = (uint8_t)(i * 13 + k + 3);
    }
    for (uint32_t j = 0; j < J1PS.n; j++)
        for (int k = 0; k < 64; k++) J1SIG[j][k] = (uint8_t)(j * 5 + k + 1);
    for (int k = 0; k < 64; k++) J1LEAF[k] = (uint8_t)(k + 77);
    NMEM = n;
}

static gz_xe_held_err_t j1_make(uint32_t own)
{
    return gz_xe_held_make(SCOPE, &TREE, &J1PS, (const uint8_t(*)[34])J1SCR, own, (const uint8_t(*)[64])J1SIG, J1LEAF,
                           j1_verify, NULL, &J1H);
}

/* Encode J1H, damage byte `at` of payout k's entry (relative to its start) by xor, and decode. */
static int j1_decode_damaged(size_t k, size_t at, uint8_t x)
{
    size_t n = gz_xe_held_encode(&J1H, J1REC, sizeof J1REC);
    gz_bytes_t s = { J1REC, n }, v;
    size_t off = 0;
    if (!n || gz_rec_find(s, 8, &v) != 1) return -1;
    for (size_t i = 0; i < k; i++) off += 81u + J1H.p[i].len + GZ_XE_CHILD_LEN;
    J1REC[(size_t)(v.data - J1REC) + off + at] ^= x;
    return gz_xe_held_decode(J1REC, n, &J1H2);
}

static void test_j1_payouts_held(void)
{
    build_d2(4);
    for (uint32_t own = 0; own < 4; own++) {
        unsigned kinds[5] = { 0 }, path = 0;
        J1_VERIFIED = 0;
        CHECK(j1_make(own) == GZ_XE_HELD_OK);
        for (uint32_t j = 0; j < J1PS.n; j++) path += own >= J1PS.p[j].first && own < (uint32_t)J1PS.p[j].first + J1PS.p[j].count;
        /* exactly the payouts of its path, each verified, and the leaf transaction */
        CHECK(J1H.n == path && J1_VERIFIED == path + 1u && J1H.member == own && J1H.end_height == END);
        for (size_t k = 0; k < J1H.n; k++) {
            const gz_xe_held_payout_t *h = &J1H.p[k];
            const gz_payout_t *p = NULL;
            uint8_t txid[32], sh[32], child[GZ_XE_CHILD_LEN];
            size_t len, ulen = 0;
            for (uint32_t j = 0; j < J1PS.n; j++) {
                if (gz_payout_tx(&J1PS, &J1PS.p[j], (const uint8_t(*)[34])J1SCR, J1WORK, sizeof J1WORK, &len, txid, sh) != GZ_PAYOUT_OK) continue;
                if (memcmp(txid, h->txid, 32) == 0) { p = &J1PS.p[j]; ulen = len; }
            }
            CHECK(p != NULL);
            if (!p) continue;
            kinds[h->kind]++;
            CHECK(h->kind == p->kind && own >= p->first && own < (uint32_t)p->first + p->count);
            CHECK(h->own_index == own - p->first && h->own_amount == gz_payout_amount(&J1PS, p, own) && h->own_amount > 0);
            CHECK(memcmp(h->spent.txid, p->spent_txid, 32) == 0 && h->spent.vout == p->spent_vout);
            gz_xe_anchor_child(h->txid, p->count, child);
            CHECK(memcmp(child, h->child, GZ_XE_CHILD_LEN) == 0);
            CHECK(h->len == ulen + 68u);                                 /* the unsigned bytes and one 64-byte witness */
        }
        CHECK(kinds[GZ_PAYOUT_DISTRIBUTION] == 1 && kinds[GZ_PAYOUT_CHANNEL] == 1 && kinds[GZ_PAYOUT_SPARE] == 1 &&
              kinds[GZ_PAYOUT_TREE] >= 1);
        CHECK(J1H.p[0].kind == GZ_PAYOUT_DISTRIBUTION && memcmp(J1H.funding.txid, J1PS.p[0].spent_txid, 32) == 0);
        {
            const gz_tree_node_t *lf = &TREE.node[TREE.leaf_state[own]];
            size_t bl;
            int wit;
            CHECK(gz_xe_strip_witness(J1H.leaf, J1H.leaf_len, J1WORK, sizeof J1WORK, &bl, &wit) && wit && bl == lf->tx_len &&
                  memcmp(J1WORK, lf->tx, bl) == 0);
        }
        /* replay: the record reads back to the same contents */
        size_t n = gz_xe_held_encode(&J1H, J1REC, sizeof J1REC);
        CHECK(n > 0 && gz_xe_held_decode(J1REC, n, &J1H2));
        CHECK(J1H2.n == J1H.n && J1H2.member == own && J1H2.end_height == END && J1H2.leaf_len == J1H.leaf_len &&
              memcmp(J1H2.leaf, J1H.leaf, J1H.leaf_len) == 0 && memcmp(J1H2.scope, SCOPE, 32) == 0);
        for (size_t k = 0; k < J1H.n; k++)
            CHECK(J1H2.p[k].kind == J1H.p[k].kind && J1H2.p[k].len == J1H.p[k].len &&
                  memcmp(J1H2.p[k].tx, J1H.p[k].tx, J1H.p[k].len) == 0 && J1H2.p[k].own_amount == J1H.p[k].own_amount &&
                  memcmp(J1H2.p[k].child, J1H.p[k].child, GZ_XE_CHILD_LEN) == 0);
        CHECK(gz_xe_held_encode(&J1H, J1REC, n - 1) == 0);               /* a short buffer */
        /* the exit engine's load leaves it alone (not a record it reads) */
        {
            gz_xe_port_t port = { fake_sweep, port_rate, NULL, NULL, NULL, NULL, NULL };
            gz_record_t rec = { GZ_XE_REC_PAYOUTS_HELD, { J1REC, n } };
            CHECK(gz_xe_init(&X, SCOPE, &port) == GZ_OK && gz_xe_load(&X, &rec, (gz_batch_id_t){ 1, 1 }) == GZ_OK && !X.have_plan);
        }
    }
    /* Corrupt records: each damage refused (each check switched off would pass it). */
    CHECK(j1_make(1) == GZ_XE_HELD_OK);
    CHECK(j1_decode_damaged(0, 0, 0) == 1);                              /* the control */
    CHECK(j1_decode_damaged(0, 0, 0x07) == 0);                           /* the kind: 6, out of range */
    CHECK(j1_decode_damaged(1, 0, J1H.p[1].kind ^ GZ_PAYOUT_CHANNEL) == 0);   /* a second channel payout */
    CHECK(j1_decode_damaged(0, 1, 1) == 0);                              /* the spent outpoint */
    CHECK(j1_decode_damaged(0, 37, 1) == 0);                             /* the txid */
    CHECK(j1_decode_damaged(0, 70, 1) == 0);                             /* the own index */
    CHECK(j1_decode_damaged(0, 78, 1) == 0);                             /* the own amount */
    CHECK(j1_decode_damaged(1, 81 + 10, 1) == 0);                        /* the signed bytes */
    CHECK(j1_decode_damaged(1, 81 + J1H.p[1].len + 5, 1) == 0);         /* the child */
    {   /* the own index pointing at the anchor */
        uint16_t keep = J1H.p[2].own_index;
        J1H.p[2].own_index = (uint16_t)(J1PS.n_members + 9u);
        size_t n = gz_xe_held_encode(&J1H, J1REC, sizeof J1REC);
        CHECK(n && !gz_xe_held_decode(J1REC, n, &J1H2));
        J1H.p[2].own_index = keep;
    }
    {   /* Second review of #189, M1: on payout 1 (not the distribution, whose
         * other checks would catch it), each damage alone, the rest of the
         * record consistent with it, so only the one check can refuse. */
        gz_xe_held_payout_t keep = J1H.p[1];
        uint32_t anchor = 0;
        size_t n, len;
        uint8_t txid[32], sh[32];
        for (uint32_t j = 0; j < J1PS.n; j++)
            if (gz_payout_tx(&J1PS, &J1PS.p[j], (const uint8_t(*)[34])J1SCR, J1WORK, sizeof J1WORK, &len, txid, sh) == GZ_PAYOUT_OK &&
                memcmp(txid, keep.txid, 32) == 0)
                anchor = J1PS.p[j].count;                                  /* the anchor's index: after the members' outputs */
        CHECK(anchor >= 1 && J1H.p[1].kind != GZ_PAYOUT_DISTRIBUTION);
        n = gz_xe_held_encode(&J1H, J1REC, sizeof J1REC);
        CHECK(n && gz_xe_held_decode(J1REC, n, &J1H2));                    /* the control */
        /* the spent outpoint: another output of the same transaction */
        J1H.p[1].spent.vout ^= 1u;
        n = gz_xe_held_encode(&J1H, J1REC, sizeof J1REC);
        CHECK(n && !gz_xe_held_decode(J1REC, n, &J1H2));
        J1H.p[1] = keep;
        /* the txid: another, with the anchor child made for it */
        J1H.p[1].txid[5] ^= 0x40;
        gz_xe_anchor_child(J1H.p[1].txid, anchor, J1H.p[1].child);
        n = gz_xe_held_encode(&J1H, J1REC, sizeof J1REC);
        CHECK(n && !gz_xe_held_decode(J1REC, n, &J1H2));
        J1H.p[1] = keep;
        /* the own output: the anchor itself, with the anchor's amount */
        J1H.p[1].own_index = (uint16_t)anchor;
        J1H.p[1].own_amount = GZ_TREE_ANCHOR_SAT;
        n = gz_xe_held_encode(&J1H, J1REC, sizeof J1REC);
        CHECK(n && !gz_xe_held_decode(J1REC, n, &J1H2));
        J1H.p[1] = keep;
        n = gz_xe_held_encode(&J1H, J1REC, sizeof J1REC);
        CHECK(n && gz_xe_held_decode(J1REC, n, &J1H2));                    /* restored */
    }
    {   /* another E: every lock time differs from it */
        J1H.end_height++;
        size_t n = gz_xe_held_encode(&J1H, J1REC, sizeof J1REC);
        CHECK(n && !gz_xe_held_decode(J1REC, n, &J1H2));
        J1H.end_height--;
    }
    {   /* no distribution; the distribution twice */
        gz_xe_held_payout_t keep = J1H.p[0];
        uint16_t n0 = J1H.n;
        memmove(&J1H.p[0], &J1H.p[1], (size_t)(n0 - 1) * sizeof J1H.p[0]);
        J1H.n = (uint16_t)(n0 - 1);
        size_t n = gz_xe_held_encode(&J1H, J1REC, sizeof J1REC);
        CHECK(n && !gz_xe_held_decode(J1REC, n, &J1H2));
        memmove(&J1H.p[1], &J1H.p[0], (size_t)(n0 - 1) * sizeof J1H.p[0]);
        J1H.p[0] = keep; J1H.n = n0;
        J1H.p[J1H.n] = keep; J1H.n++;
        n = gz_xe_held_encode(&J1H, J1REC, sizeof J1REC);
        CHECK(n && !gz_xe_held_decode(J1REC, n, &J1H2));
        J1H.n = n0;
    }
    {   /* the leaf transaction unsigned, or missing; an unknown even field */
        uint16_t keep = J1H.leaf_len;
        size_t n;
        memcpy(J1WORK, J1H.leaf, keep);
        J1H.leaf_len = (uint16_t)TREE.node[TREE.leaf_state[1]].tx_len;
        memcpy(J1H.leaf, TREE.node[TREE.leaf_state[1]].tx, J1H.leaf_len);
        n = gz_xe_held_encode(&J1H, J1REC, sizeof J1REC);
        CHECK(n && !gz_xe_held_decode(J1REC, n, &J1H2));
        J1H.leaf_len = keep; memcpy(J1H.leaf, J1WORK, keep);
        n = gz_xe_held_encode(&J1H, J1REC, sizeof J1REC);
        size_t at = n;
        CHECK(gz_rec_put(J1REC, sizeof J1REC, &at, 12, (const uint8_t *)"x", 1) == GZ_OK);
        CHECK(!gz_xe_held_decode(J1REC, at, &J1H2));
        at = n;
        CHECK(gz_rec_put(J1REC, sizeof J1REC, &at, 13, (const uint8_t *)"x", 1) == GZ_OK);   /* odd: ignored */
        CHECK(gz_xe_held_decode(J1REC, at, &J1H2));
    }
    /* Making it: a signature the verifier refuses, on one payout or on the leaf; a member out of range. */
    J1SIG[1][0] = 0xEE; CHECK(j1_make(0) == GZ_XE_HELD_BAD_SIGNATURE); J1SIG[1][0] = 0x06;
    J1LEAF[0] = 0xEE; CHECK(j1_make(0) == GZ_XE_HELD_BAD_SIGNATURE); J1LEAF[0] = 77;
    CHECK(j1_make(4) == GZ_XE_HELD_ARGUMENT);
    J1PS.n_members++; CHECK(j1_make(0) == GZ_XE_HELD_ARGUMENT); J1PS.n_members--;
    J1SCR[2][1] = 0x14; CHECK(j1_make(0) == GZ_XE_HELD_BAD_TX); J1SCR[2][1] = 0x20;   /* a script that is no payout script */
    CHECK(j1_make(0) == GZ_XE_HELD_OK);
}

/* The bundle's payout entries (exit.md 6.6): kinds 4 and 5, the payout's shared outpoint, the
 * anchor child; a lock time other than E refused at write and at read. */
static void test_j1_bundle(void)
{
    static uint8_t e[GZ_XE_HELD_MAX_TX + 256];
    build_d2(4);
    CHECK(j1_make(2) == GZ_XE_HELD_OK);
    for (size_t k = 0; k < J1H.n; k++) {
        size_t n = gz_xe_bundle_payout(&J1H, k, e, sizeof e);
        gz_bytes_t s = { e, n }, v;
        CHECK(n > 0 && gz_xe_bundle_payout_check(e, n, END, J1WORK, sizeof J1WORK) == 1);
        CHECK(gz_xe_bundle_payout_check(e, n, END + 1, J1WORK, sizeof J1WORK) == 0);   /* another E: refused at read */
        CHECK(gz_rec_find(s, 4, &v) == 1 && v.data[0] == (J1H.p[k].kind == GZ_PAYOUT_DISTRIBUTION ? GZ_XE_KIND_DISTRIBUTION : GZ_XE_KIND_PAYOUT));
        CHECK(gz_rec_find(s, 14, &v) == (J1H.p[k].kind == GZ_PAYOUT_DISTRIBUTION ? 0 : 1));
        if (J1H.p[k].kind != GZ_PAYOUT_DISTRIBUTION) {
            CHECK(v.len == 36 && memcmp(v.data, J1H.p[k].spent.txid, 32) == 0 && gz_get_u32(v.data + 32) == J1H.p[k].spent.vout);
            e[(size_t)(v.data - e) + 3] ^= 1;                                       /* another shared outpoint */
            CHECK(gz_xe_bundle_payout_check(e, n, END, J1WORK, sizeof J1WORK) == 0);
            e[(size_t)(v.data - e) + 3] ^= 1;
        }
        CHECK(gz_rec_find(s, 10, &v) == 1);
        e[(size_t)(v.data - e) + 7] ^= 1;                                           /* another child */
        CHECK(gz_xe_bundle_payout_check(e, n, END, J1WORK, sizeof J1WORK) == 0);
        e[(size_t)(v.data - e) + 7] ^= 1;
        CHECK(gz_rec_find(s, 4, &v) == 1);
        e[(size_t)(v.data - e)] = J1H.p[k].kind == GZ_PAYOUT_DISTRIBUTION ? GZ_XE_KIND_PAYOUT : GZ_XE_KIND_DISTRIBUTION;
        CHECK(gz_xe_bundle_payout_check(e, n, END, J1WORK, sizeof J1WORK) == 0);  /* the kind and field 14 disagree */
        e[(size_t)(v.data - e)] = GZ_XE_KIND_LEAF;
        CHECK(gz_xe_bundle_payout_check(e, n, END, J1WORK, sizeof J1WORK) == 0);  /* a tree kind */
    }
    J1H.end_height = END + 1;                                                       /* refused at write */
    CHECK(gz_xe_bundle_payout(&J1H, 0, e, sizeof e) == 0);
    J1H.end_height = END;
    CHECK(gz_xe_bundle_payout(&J1H, J1H.n, e, sizeof e) == 0 && gz_xe_bundle_payout(&J1H, 0, e, 10) == 0);
}

/* journal.md 9.1: the exit and design-2 records are kept while their factory is not ended or dead. */
static void test_j1_keep(void)
{
    static const uint32_t kept[] = { GZ_XE_REC_PLAN, GZ_XE_REC_STARTED, GZ_XE_REC_STEP, GZ_XE_REC_ENDED, GZ_XE_REC_SWEEP,
                                     GZ_XE_REC_SWEEP_DONE, GZ_XE_REC_RELEASE, GZ_XE_REC_SEEN, 0x00070008u, 0x0007000au,
                                     0x00080004u, GZ_XE_REC_PAYOUTS_HELD, GZ_XE_REC_FORCE_PLAN, GZ_XE_REC_END_LOSS };
    for (size_t i = 0; i < sizeof kept / sizeof kept[0]; i++)
        CHECK(gz_xe_keep_record(kept[i], 0) == 1 && gz_xe_keep_record(kept[i], 1) == 0);
    CHECK(gz_xe_keep_record(0x00070014u, 1) == 1 && gz_xe_keep_record(0x00070018u, 1) == 1);   /* never compacted */
    CHECK(gz_xe_keep_record(0x00020006u, 0) == 0 && gz_xe_keep_record(GZ_XE_REC_BUNDLE_WRITTEN, 0) == 0);
}


/* ---- W1, W2: the payout procedure (exit.md 6.4; DESIGN-2-BUILD.md 4.1) --------
 * A design-2 member plan with its held payouts, on the pretend chain: the
 * engine starts by itself at E, sends the distribution while the funding
 * output is unspent (never the root kickoff), else the payout of the first
 * shared output the path has not spent, else the leaf transaction and then
 * the channel and spare payouts; each sent again at every tip until it
 * confirms, buried at B, exit_ended naming what was received. W2: a shared
 * output spent only in a mempool by another transaction: the payout and a
 * child on the member's own output, its fee climbing a quarter a tip, never
 * above the gain. */

static int BUMP_MODE;          /* 0 a good child; 1 the port fails; 2 another output spent; 3 a sat short; 4 another script;
                                * 5 a second output, taking half the fee (B0-1 fix round 4); 6 version 2;
                               * 7 a witness of two items, a byte then the signature (fix round 5); B0-1 follow-up
                               * (revkp6a L3): 8 two items of 0 and 63 bytes (66 in all); 9 one item of 66 bytes;
                               * 10 two items of 64 and 0 bytes */
/* B0-1 follow-up (revkp6a L3): fake_child_verify takes any child of the member's script (a port that finds a
 * signature anywhere), so only the engine's own witness-shape check can drop it */
static int VERIFY_ANY;
static size_t NBUMP;
static struct { uint32_t tip, vout; uint64_t amount, fee; uint8_t txid[32], child_txid[32]; } BUMPS[256];

/* The script of output `vout` of the held payout `txid`, in `out` (at most 64 bytes); 0 if none. */
static int held_script(const uint8_t txid[32], uint32_t vout, uint8_t *out, size_t *len)
{
    for (size_t k = 0; k < J1H.n; k++) {
        static uint8_t bare[GZ_XE_MAX_SWEEP];
        size_t bl, sl;
        int wit;
        gz_tx_info_t info;
        const uint8_t *sc;
        uint64_t v;
        if (memcmp(J1H.p[k].txid, txid, 32) != 0) continue;
        if (!gz_xe_strip_witness(J1H.p[k].tx, J1H.p[k].len, bare, sizeof bare, &bl, &wit) || !gz_tx_parse(bare, bl, &info)
            || !gz_tx_output(bare, bl, &info, vout, &v, &sc, &sl) || sl > 64)
            return 0;
        memcpy(out, sc, sl);
        *len = sl;
        return 1;
    }
    return 0;
}

/* The member's bump port: a child of the payout's own output paying `fee`, the rest to the payout's own script,
 * the member's (as a real port; B0-1 fix round 3, revkp3b L4). Its lock time counts the calls, so each call makes
 * a child of its own txid (the engine relies on neither that nor the opposite: its asks go once per cap). */
static int fake_bump(void *ctx, const uint8_t scope[32], const uint8_t txid[32], uint32_t vout, uint64_t amount,
                     uint64_t fee, uint8_t *tx, size_t cap, size_t *tx_len)
{
    size_t at = 0, sl = 0;
    uint8_t sc[64];
    uint64_t v;
    (void)ctx;
    if (memcmp(scope, SCOPE, 32) != 0 || NBUMP >= 256 || cap < 200 || fee >= amount) return 0;
    BUMPS[NBUMP].tip = TIP; BUMPS[NBUMP].vout = vout; BUMPS[NBUMP].amount = amount; BUMPS[NBUMP].fee = fee;
    memcpy(BUMPS[NBUMP].txid, txid, 32);
    memset(BUMPS[NBUMP].child_txid, 0, 32);
    if (BUMP_MODE == 1) { NBUMP++; return 0; }
    le32(tx + at, BUMP_MODE == 6 ? 2u : 3u); at += 4;
    tx[at++] = 0; tx[at++] = 1;
    tx[at++] = 1;
    memcpy(tx + at, txid, 32); at += 32;
    le32(tx + at, BUMP_MODE == 2 ? vout + 1u : vout); at += 4;
    tx[at++] = 0;
    le32(tx + at, 0xfffffffdu); at += 4;
    tx[at++] = BUMP_MODE == 5 ? 2 : 1;
    v = amount - fee - (BUMP_MODE == 3 ? 1u : 0u);
    for (int i = 0; i < 8; i++) tx[at++] = (uint8_t)(v >> (8 * i));
    if (BUMP_MODE != 4 && held_script(txid, vout, sc, &sl)) {
        tx[at++] = (uint8_t)sl;
        memcpy(tx + at, sc, sl);
        at += sl;
    } else {
        tx[at++] = 34; tx[at++] = 0x51; tx[at++] = 0x20;
        memset(tx + at, 0xcd, 32); tx[at] = (uint8_t)NBUMP; at += 32;
    }
    if (BUMP_MODE == 5) {                                       /* half the fee to another script */
        for (int i = 0; i < 8; i++) tx[at++] = (uint8_t)((fee / 2u) >> (8 * i));
        tx[at++] = 34; tx[at++] = 0x51; tx[at++] = 0x20;
        memset(tx + at, 0xee, 32); at += 32;
    }
    if (BUMP_MODE == 8) {
        tx[at++] = 2; tx[at++] = 0; tx[at++] = 63; memset(tx + at, 0x66, 63); at += 63;
    } else if (BUMP_MODE == 9) {
        tx[at++] = 1; tx[at++] = 66; memset(tx + at, 0x66, 66); at += 66;
    } else if (BUMP_MODE == 10) {
        tx[at++] = 2; tx[at++] = 64; memset(tx + at, 0x66, 64); at += 64; tx[at++] = 0;
    } else {
        if (BUMP_MODE == 7) { tx[at++] = 2; tx[at++] = 1; tx[at++] = 0xab; }
        else tx[at++] = 1;
        tx[at++] = 64; memset(tx + at, 0x66, 64); at += 64;
    }
    le32(tx + at, (uint32_t)NBUMP); at += 4;
    *tx_len = at;
    txid_of(tx, at, BUMPS[NBUMP].child_txid);
    NBUMP++;
    return 1;
}

/* The program's signature check of a child read back (B0-1 fix round 4, revkp4b L4): fake_bump's signature is
 * 64 bytes of 0x66, the last witness item before the lock time; any other is not the member's. */
static int fake_child_verify(void *ctx, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    (void)ctx;
    if (len < 72 || amount == 0 || script[0] != 0x51 || script[1] != 0x20) return 0;
    if (VERIFY_ANY) return 1;
    for (size_t i = 0; i < 64; i++)
        if (tx[len - 4 - 64 + i] != 0x66) return 0;
    return 1;
}

/* revfcb M-1: when set, d2_member leaves every member but the distribution's first only this much payout
 * capacity and gives the rest to the distribution's fee: small members in a distribution whose shared fee
 * is large. */
static uint64_t D2_KEEP;
/* B0-1: when set, d2_member holds the member's payouts without its kickoff payout (a set
 * from before it, or a leaf of more than one member): the engine walks the leaf transaction. */
static int D2_NO_KP;
/* B0-1 fix round 4: when set, the plan's B (the depth the chain view reports confirmations to) */
static uint32_t D2_B;

/* Remove the kickoff payout (the tree payout on the leaf transaction's input) from J1H. */
static void j1_drop_kp(void)
{
    gz_outpoint_t o;
    input_op(&PLAN, (uint16_t)(PLAN.n_nodes - 1u), &o);
    for (size_t j = 0; j < J1H.n; j++)
        if (J1H.p[j].kind == GZ_PAYOUT_TREE && same_op(&o, &J1H.p[j].spent)) {
            memmove(&J1H.p[j], &J1H.p[j + 1], (J1H.n - j - 1u) * sizeof J1H.p[0]);
            J1H.n--;
            return;
        }
    CHECK(0);
}

/* A design-2 factory of 4, member `own`'s plan saved (and its payouts, when `held`). */
static void d2_member(uint32_t own, int bump, int held)
{
    gz_xe_tree_in_t in;
    gz_xe_port_t port = { fake_sweep, port_rate, NULL, bump ? fake_bump : NULL, fake_child_verify, NULL, NULL };
    build_d2(4);
    if (D2_KEEP) {
        CHECK(own != J1PS.p[0].first);
        for (uint32_t m = 0; m < NMEM; m++) {
            if (m == J1PS.p[0].first || J1PS.capacity[m] <= D2_KEEP) continue;
            J1PS.p[0].fee += J1PS.capacity[m] - D2_KEEP;
            J1PS.capacity[m] = D2_KEEP;
        }
    }
    for (uint32_t i = 0; i < TREE.n_nodes; i++)
        for (int j = 0; j < 64; j++) SIGS[i][j] = (uint8_t)(i * 7 + j + 1);
    memcpy(SIGS[TREE.leaf_state[own]], J1LEAF, 64);           /* the leaf transaction as held */
    tr_sha256((const uint8_t *)"gazpacho test funding", 21, FUND.txid);
    FUND.vout = 0;
    FUND_AMT = P.funding_amount;
    in = tin();
    in.d2 = 1;
    in.has_channel = 1;                                       /* design 2: planned with a channel and a balance */
    in.balance_sat = 100000;
    if (D2_B) in.c.B = D2_B;
    CHECK(gz_xe_plan_member(&in, own, MEM[own], &PLAN) == GZ_XE_PLAN_OK);
    CHECK(j1_make(own) == GZ_XE_HELD_OK);
    if (D2_NO_KP) j1_drop_kp();
    reset_chain();
    reset_engine();
    BUMP_MODE = 0;
    NBUMP = 0;
    CHECK(gz_xe_init(&X, SCOPE, &port) == GZ_OK);
    tip_events();
    set_plan_only();
    if (held) {
        int refused = -1;
        gz_action_list_reset(&L);
        CHECK(gz_xe_set_payouts(&X, &J1H, &L, &refused) == GZ_OK && refused == 0);
        submit();
        deliver_results();
        settle();
    }
}

/* The held payout of `kind` (a tree payout: the one spending plan node k's input), or -1. */
static int w_pay(uint8_t kind, uint16_t k)
{
    for (size_t j = 0; j < J1H.n; j++) {
        gz_outpoint_t o;
        if (J1H.p[j].kind != kind) continue;
        if (kind == GZ_PAYOUT_TREE) {
            input_op(&PLAN, k, &o);
            if (!same_op(&o, &J1H.p[j].spent)) continue;
        }
        return (int)j;
    }
    return -1;
}

static void w_child_txid(size_t j, uint8_t txid[32]) { gz_tx_txid(J1H.p[j].child, GZ_XE_CHILD_LEN, txid); }

/* exit_step records of held payout j in `state` (kind 4 or 5, its txid); *height the last one's. */
static size_t journal_pay(size_t j, int state, uint32_t *height)
{
    size_t n = 0;
    for (size_t k = 0; k < NJ; k++) {
        gz_bytes_t s = { JPOOL + J[k].off, J[k].len }, v;
        if (J[k].type != GZ_XE_REC_STEP || gz_rec_find(s, 10, &v) != 1 || v.len != 1 || v.data[0] < GZ_XE_KIND_PAYOUT) continue;
        if (gz_rec_find(s, 2, &v) != 1 || v.len != 2 || gz_get_u16(v.data) != j) continue;
        if (gz_rec_find(s, 4, &v) != 1 || v.len != 32 || memcmp(v.data, J1H.p[j].txid, 32) != 0) continue;
        if (gz_rec_find(s, 6, &v) != 1 || v.len != 1 || v.data[0] != state) continue;
        n++;
        if (height && gz_rec_find(s, 8, &v) == 1 && v.len == 4) *height = gz_get_u32(v.data);
    }
    return n;
}

/* exit_ended's field 6 is exactly the payouts js[0..n) received, each with `how`; its height in *h. */
static int ended_outputs(const size_t *js, size_t n, uint8_t how, uint32_t *h)
{
    int k = rec_at(GZ_XE_REC_ENDED, 0);
    gz_bytes_t s, v;
    if (k < 0 || rec_at(GZ_XE_REC_ENDED, (size_t)k + 1) >= 0) return 0;
    s.data = JPOOL + J[k].off;
    s.len = J[k].len;
    if (h && (gz_rec_find(s, 4, &v) != 1 || v.len != 4)) return 0;
    if (h) *h = gz_get_u32(v.data);
    if (n == 0) return gz_rec_find(s, 6, &v) == 0;
    if (gz_rec_find(s, 6, &v) != 1 || v.len != 45u * n) return 0;
    for (size_t i = 0; i < n; i++) {
        const gz_xe_held_payout_t *p = &J1H.p[js[i]];
        const uint8_t *e = v.data + 45u * i;
        if (memcmp(e, p->spent.txid, 32) != 0 || gz_get_u32(e + 32) != p->spent.vout || gz_get_u64(e + 36) != p->own_amount
            || e[44] != how)
            return 0;
    }
    return 1;
}

static int started_why(uint32_t *why, uint32_t *tip)
{
    int k = rec_at(GZ_XE_REC_STARTED, 0);
    gz_bytes_t s, v;
    if (k < 0) return 0;
    s.data = JPOOL + J[k].off;
    s.len = J[k].len;
    return rec_u((size_t)k, 2, why) && rec_u((size_t)k, 4, tip) && gz_rec_find(s, 8, &v) == 0;   /* a member: no rate */
}

/* Payout j's fee and virtual size, as a relay would see them. */
static void w_fee(const uint8_t *tx, size_t len, uint64_t in_amount, uint64_t *fee, uint64_t *vsize)
{
    static uint8_t bare[GZ_XE_HELD_MAX_TX];
    size_t bl;
    int wit;
    gz_tx_info_t info;
    uint64_t sum = 0;
    CHECK(gz_xe_strip_witness(tx, len, bare, sizeof bare, &bl, &wit) && gz_tx_parse(bare, bl, &info));
    for (size_t o = 0; o < info.n_out; o++) {
        const uint8_t *sc;
        size_t sl;
        uint64_t v = 0;
        CHECK(gz_tx_output(bare, bl, &info, o, &v, &sc, &sl));
        sum += v;
    }
    *fee = in_amount - sum;
    *vsize = (3u * bl + len + 3u) / 4u;
}

/* RD2-1's engine half: the host gone, nothing on chain at E: the distribution. */
static void test_w1_distribution(void)
{
    for (uint32_t own = 0; own < 4; own++) {
        uint32_t why = 0, tip = 0, h = 0, hb = 0, he = 0;
        uint8_t how = 0, child[32];
        size_t paid[1] = { 0 };
        int i;
        d2_member(own, 1, 1);
        CHECK(J1H.p[0].kind == GZ_PAYOUT_DISTRIBUTION && w_pay(GZ_PAYOUT_DISTRIBUTION, 0) == 0);
        while (TIP < END - 1) block();
        CHECK(rec_at(GZ_XE_REC_STARTED, 0) < 0 && NBC == 0 && NPKG == 0);   /* nothing before E */
        block();                                                             /* E */
        CHECK(started_why(&why, &tip) && why == GZ_XE_WHY_PAYOUT && tip == END);
        i = first_bcast(J1H.p[0].txid);
        w_child_txid(0, child);
        CHECK(i >= 0 && BC_TIP[i] == END && first_bcast(child) == i + 1);    /* with its anchor-only child */
        CHECK(first_bcast(PLAN.node[0].txid) < 0);                           /* never the root kickoff */
        CHECK(journal_pay(0, GZ_XE_ST_SENT, &h) == 1 && h == END && gz_xe_payout_state(&X, 0) == GZ_XE_ST_SENT);
        /* held in a mempool: sent again at every tip */
        memcpy(HOLD, J1H.p[0].txid, 32);
        HOLD_ON = 1;
        block();
        block();
        CHECK(count_bcast_after(J1H.p[0].txid, 0) == 3);
        HOLD_ON = 0;
        run_until_end(400);
        CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION);
        i = tx_find(J1H.p[0].txid);
        CHECK(i >= 0 && T[i].height == END + 3);
        if (i >= 0) CHECK(T[i].outv[J1H.p[0].own_index] == J1H.p[0].own_amount);
        CHECK(J1H.p[0].own_amount == gz_payout_amount(&J1PS, &J1PS.p[0], own) && J1H.p[0].own_amount > 0);
        CHECK(journal_pay(0, GZ_XE_ST_CONFIRMED, &h) == 1 && h == END + 3);
        CHECK(journal_pay(0, GZ_XE_ST_BURIED, &hb) == 1 && hb == END + 3);
        CHECK(ended_outputs(paid, 1, GZ_XE_END_DISTRIBUTION, &he) && he == END + 3 + PLAN.c.B - 1);
        CHECK(tx_find(PLAN.node[0].txid) < 0);                               /* the tree never published */
        for (size_t j = 1; j < J1H.n; j++) CHECK(first_bcast(J1H.p[j].txid) < 0);
        CHECK(gz_xe_payout_state(&X, 0) == GZ_XE_ST_BURIED && NBUMP == 0);
    }
}

/* RD2-2's engine half: the host published the root kickoff before E: the payout of
 * the output below it, never the distribution or the next tree transaction. */
static void test_w1_tree_payout(void)
{
    uint32_t own = 1, h = 0;
    uint8_t how = 0;
    size_t paid[1];
    int j, i;
    d2_member(own, 1, 1);
    confirm_prefix(1);                                                       /* the root kickoff, confirmed */
    while (TIP < END) block();
    j = w_pay(GZ_PAYOUT_TREE, 1);
    CHECK(j > 0);
    if (j <= 0) return;
    i = first_bcast(J1H.p[j].txid);
    CHECK(i >= 0 && BC_TIP[i] == END);
    CHECK(first_bcast(J1H.p[0].txid) < 0 && first_bcast(PLAN.node[1].txid) < 0);
    run_until_end(400);
    paid[0] = (size_t)j;
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE);
    CHECK(ended_outputs(paid, 1, GZ_XE_END_PAID_AT_END_DATE, &h));
    i = tx_find(J1H.p[j].txid);
    CHECK(i >= 0 && T[i].height > 0);
    if (i >= 0) CHECK(T[i].outv[J1H.p[j].own_index] == J1H.p[j].own_amount && J1H.p[j].own_amount > 0);
    {   /* the tree payout's own amount, from its own entry in the payout set (rev2nd193 L3) */
        int k = -1;
        for (uint32_t q = 0; q < J1PS.n; q++)
            if (J1PS.p[q].kind == GZ_PAYOUT_TREE && J1PS.p[q].spent_vout == J1H.p[j].spent.vout
                && memcmp(J1PS.p[q].spent_txid, J1H.p[j].spent.txid, 32) == 0)
                k = (int)q;
        CHECK(k > 0);
        if (k > 0) CHECK(J1H.p[j].own_amount == gz_payout_amount(&J1PS, &J1PS.p[k], own));
    }
    CHECK(journal_pay((size_t)j, GZ_XE_ST_BURIED, NULL) == 1 && journal_pay(0, GZ_XE_ST_SENT, NULL) == 0);
}

/* RD2-3's engine half, with no kickoff payout held (B0-1: a held set from before it):
 * the path down to the leaf kickoff on chain: the leaf transaction, then the channel
 * and spare payouts (the spare with its anchor-only child), both received. */
static void test_w1_leaf(void)
{
    uint32_t own = 2, h = 0;
    uint8_t how = 0, child[32];
    size_t paid[2];
    uint16_t L;
    int jc, js, i;
    D2_NO_KP = 1;
    d2_member(own, 1, 1);
    D2_NO_KP = 0;
    CHECK(w_pay(GZ_PAYOUT_TREE, (uint16_t)(PLAN.n_nodes - 1u)) < 0);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    confirm_prefix(L);
    while (TIP < END) block();
    i = first_bcast(PLAN.node[L].txid);
    CHECK(i >= 0 && BC_TIP[i] == END);
    jc = w_pay(GZ_PAYOUT_CHANNEL, 0);
    js = w_pay(GZ_PAYOUT_SPARE, 0);
    CHECK(jc >= 0 && js >= 0);
    if (jc < 0 || js < 0) return;
    CHECK(first_bcast(J1H.p[jc].txid) < 0 && first_bcast(J1H.p[js].txid) < 0);   /* not before the leaf */
    for (size_t j = 0; j < J1H.n; j++)
        if (J1H.p[j].kind == GZ_PAYOUT_TREE || J1H.p[j].kind == GZ_PAYOUT_DISTRIBUTION) CHECK(first_bcast(J1H.p[j].txid) < 0);
    run_until_end(400);
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE);
    paid[0] = (size_t)jc;
    paid[1] = (size_t)js;
    CHECK(ended_outputs(paid, 2, GZ_XE_END_PAID_AT_END_DATE, &h));
    w_child_txid((size_t)js, child);
    CHECK(first_bcast(child) >= 0 && NBUMP == 0);                            /* the spare: the anchor-only child */
    for (int k = 0; k < 2; k++) {
        size_t j = paid[k];
        i = tx_find(J1H.p[j].txid);
        CHECK(i >= 0 && T[i].height > 0);
        if (i >= 0) CHECK(T[i].outv[J1H.p[j].own_index] == J1H.p[j].own_amount && J1H.p[j].own_amount > 0);
        CHECK(memcmp(J1H.p[j].spent.txid, PLAN.node[L].txid, 32) == 0 && J1H.p[j].spent.vout == (k == 0 ? 0u : 1u));
    }
}


/* ---- B0-1: the kickoff payout in the walk (exit.md 6.4 step 2, KP; R-B0-1's engine half) ----
 * The host published member 3's path down to its leaf kickoff and stopped (D2-5). From E the
 * engine sends the kickoff payout, never the leaf transaction: 200,510 (T1-4, R = 0.1 sat/vB,
 * spare rule 0's builder). */
static int w_kp(void) { return w_pay(GZ_PAYOUT_TREE, (uint16_t)(PLAN.n_nodes - 1u)); }

static uint64_t w_first_bid(size_t j, uint64_t in_amount, uint64_t cfee, uint64_t gain);
static uint64_t w_next_bid(uint64_t prev, uint64_t gain);

static void test_b01_walk(void)
{
    uint32_t own = 2, h = 0;
    uint8_t how = 0, child[32];
    size_t paid[1];
    uint16_t L;
    int j, i;
    d2_member(own, 1, 1);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    CHECK(J1H.p[j].own_amount == 200510 && J1H.n == 6);          /* the distribution, 2 tree, kickoff, channel, spare */
    confirm_prefix(L);                                                       /* down to the leaf kickoff */
    while (TIP < END - 1) block();
    CHECK(NBC == 0 && rec_at(GZ_XE_REC_STARTED, 0) < 0);                     /* nothing before E */
    block();                                                                 /* E */
    i = first_bcast(J1H.p[j].txid);
    w_child_txid((size_t)j, child);
    CHECK(i >= 0 && BC_TIP[i] == END && first_bcast(child) == i + 1);       /* with its anchor-only child */
    CHECK(first_bcast(PLAN.node[L].txid) < 0);                               /* never the leaf transaction */
    run_until_end(400);
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE);
    paid[0] = (size_t)j;
    CHECK(ended_outputs(paid, 1, GZ_XE_END_PAID_AT_END_DATE, &h));
    i = tx_find(J1H.p[j].txid);
    CHECK(i >= 0 && T[i].height == END + 1 && T[i].outv[J1H.p[j].own_index] == 200510);
    CHECK(tx_find(PLAN.node[L].txid) < 0 && first_bcast(PLAN.node[L].txid) < 0);   /* the leaf transaction never */
    for (size_t k = 0; k < J1H.n; k++)
        if ((int)k != j) CHECK(first_bcast(J1H.p[k].txid) < 0);              /* nor any other payout */
    CHECK(NBUMP == 0 && journal_pay((size_t)j, GZ_XE_ST_BURIED, NULL) == 1);
    /* The host's leaf transaction confirmed first (the host came back): the leaf's payouts. */
    d2_member(own, 1, 1);
    confirm_prefix((size_t)L + 1u);
    run_until_end(400);
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE && first_bcast(J1H.p[j].txid) < 0);
    CHECK(first_bcast(J1H.p[w_pay(GZ_PAYOUT_CHANNEL, 0)].txid) >= 0 && first_bcast(J1H.p[w_pay(GZ_PAYOUT_SPARE, 0)].txid) >= 0);
}

/* R-B0-1, the spike (exit.md 5.3, 5.4; KP 7 RD2-15a's engine half): the coinless member's
 * kickoff payout is not mined at the anchor-only rate; one tip later a child on its own
 * output at exactly ceil(10,000 x (124 + 111) / 1000) - 13 = 2,337 replaces the anchor-only
 * child; no new child while the estimate holds; max(estimate, a quarter more) when it
 * rises; never above a quarter of 200,510 (50,127); mined once the spike ends, the member
 * keeping 200,510 - 2,337 = 198,173. No wallet coin: the only input is the payout's own output. */
static void test_b01_spike(void)
{
    uint32_t own = 2;
    uint8_t how = 0;
    uint16_t L;
    uint64_t pfee, pv;
    int j, i;
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    w_fee(J1H.p[j].tx, J1H.p[j].len, PLAN.node[L].in_amount, &pfee, &pv);
    CHECK(pfee == 13 && pv == 124);
    confirm_prefix(L);
    WALLET_RATE = 10000;                                                     /* 10 sat/vB */
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;                                                             /* below the spike: not mined */
    while (TIP < END) block();
    CHECK(first_bcast(J1H.p[j].txid) >= 0 && NBUMP == 0);                    /* E: the anchor-only child */
    tip_events();                                                            /* E again, seen in the mempool */
    CHECK(NBUMP == 0);                                                       /* CLIMB: not at the tip it was sent */
    block();                                                                 /* E + 1: CLIMB */
    CHECK(NBUMP == 1 && BUMPS[0].tip == END + 1 && BUMPS[0].fee == 2337);
    CHECK(memcmp(BUMPS[0].txid, J1H.p[j].txid, 32) == 0 && BUMPS[0].vout == J1H.p[j].own_index
          && BUMPS[0].amount == 200510);
    i = first_bcast(BUMPS[0].child_txid);
    CHECK(i >= 1 && BC_TIP[i] == END + 1 && memcmp(BC[i - 1], J1H.p[j].txid, 32) == 0);   /* as a package */
    WALLET_RATE = 20000;
    tip_events();
    CHECK(NBUMP == 1);                                                       /* CLIMB: no raise at the same tip */
    WALLET_RATE = 10000;
    block();
    block();
    CHECK(NBUMP == 1);                                                       /* the estimate met: no raise */
    {
        /* each tip the payout goes again with its own-output child, never the anchor-only one (revkpa N2) */
        uint8_t ac[32];
        size_t n_last = 0;
        w_child_txid((size_t)j, ac);
        for (size_t k = 0; k < NBC; k++) {
            CHECK(!(BC_TIP[k] > END && memcmp(BC[k], ac, 32) == 0));
            if (BC_TIP[k] == END + 3 && memcmp(BC[k], BUMPS[0].child_txid, 32) == 0) n_last++;
        }
        CHECK(n_last == 1);
    }
    WALLET_RATE = 20000;
    block();
    CHECK(NBUMP == 2 && BUMPS[1].fee == 4687);                               /* ceil(20 x 235) - 13 */
    WALLET_RATE = 20500;
    block();
    CHECK(NBUMP == 3 && BUMPS[2].fee == 5858);                               /* a quarter more: 4,687 + 1,171 */
    WALLET_RATE = 10000000;
    block();
    CHECK(NBUMP == 4 && BUMPS[3].fee == 50127);                              /* the budget: 200,510 / 4 */
    block();
    CHECK(NBUMP == 4);                                                       /* at the budget: no more */
    for (size_t k = 0; k < NBUMP; k++) CHECK(BUMPS[k].fee <= 50127);
    CHECK(first_bcast(PLAN.node[L].txid) < 0);
    /* The spike ends after the first child: mined with it. */
    d2_member(own, 1, 1);
    confirm_prefix(L);
    WALLET_RATE = 10000;
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    while (TIP < END + 1) block();
    CHECK(NBUMP == 1 && BUMPS[0].fee == 2337);
    HOLD_ON = 0;
    run_until_end(400);
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE);
    i = tx_find(J1H.p[j].txid);
    CHECK(i >= 0 && T[i].height > END + 1 && T[i].outv[J1H.p[j].own_index] == 200510);
    i = tx_find(BUMPS[0].child_txid);
    CHECK(i >= 0 && T[i].height > 0 && T[i].n_in == 1 && T[i].outv[0] == 198173);   /* the member's own output only */
    CHECK(tx_find(PLAN.node[L].txid) < 0);
    WALLET_RATE = 0;
    /* Locked (no bump port), the same spike: the anchor-only package only, never a child, never the leaf. */
    d2_member(own, 0, 1);
    confirm_prefix(L);
    WALLET_RATE = 10000;
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    while (TIP < END + 4) block();
    CHECK(NBUMP == 0 && first_bcast(J1H.p[j].txid) >= 0 && count_bcast_after(J1H.p[j].txid, 0) >= 4);
    CHECK(first_bcast(PLAN.node[L].txid) < 0);
    HOLD_ON = 0;
    WALLET_RATE = 0;
    /* The spare (B0-1 fix round 4; exit.md 6.4 step 3; revkp4a H1, revkp4b L1): held in a mempool, bumped from its
     * own output as any payout, 2,337 at E + 1, but never past a tenth of that output less one sat, 9,999, so the
     * output stays above ten times the child's fee (a quarter, 25,000, is the other payouts' ceiling; mutants
     * b0-1-spare-never-bumped, b0-1-spare-quarter) */
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    confirm_prefix((size_t)L + 1u);
    WALLET_RATE = 10000;
    {
        int js = w_pay(GZ_PAYOUT_SPARE, 0), jc = w_pay(GZ_PAYOUT_CHANNEL, 0);
        uint64_t top = 0;
        size_t ns = 0;
        CHECK(js >= 0 && jc >= 0);
        if (js < 0 || jc < 0) return;
        CHECK(J1H.p[js].own_amount == 100000);
        memcpy(HOLD, J1H.p[js].txid, 32);
        HOLD_ON = 1;
        while (TIP < END + 1) block();
        for (size_t k = 0; k < NBUMP; k++)
            if (memcmp(BUMPS[k].txid, J1H.p[js].txid, 32) == 0) {
                ns++;
                CHECK(BUMPS[k].tip == END + 1 && BUMPS[k].fee == 2337 && BUMPS[k].vout == J1H.p[js].own_index);
            }
        CHECK(ns == 1 && first_bcast(J1H.p[js].txid) >= 0);
        WALLET_RATE = 10000000;
        while (TIP < END + 8) block();
        for (size_t k = 0; k < NBUMP; k++)
            if (memcmp(BUMPS[k].txid, J1H.p[js].txid, 32) == 0 && BUMPS[k].fee > top) top = BUMPS[k].fee;
        CHECK(top == 9999);
    }
    HOLD_ON = 0;
    WALLET_RATE = 0;
}

/* Is `txid` mined, and at which height (0 in a mempool or gone). */
static uint32_t mined_at(const uint8_t txid[32])
{
    int i = tx_find(txid);
    return i >= 0 ? T[i].height : 0;
}

/* R-B0-1 under a relay floor (B0-1 fix round, revkpa M1, revkpb M1): a spike that raises the
 * node's floor to 5 sat/vB, above the anchor-only package (253 sat over 189 vB), so the node
 * refuses the kickoff payout and it is in no mempool. In the same tip E the engine sends the
 * payout as a package with a child on the member's own output at the estimate, exactly
 * ceil(10,000 x 235 / 1000) - 13 = 2,337; it is mined in block E + 1 and the member keeps
 * 200,510 - 2,337 = 198,173, no wallet coin. Before the fix: refused every tip, never paid. */
static void test_b01_floor(void)
{
    uint32_t own = 2;
    uint8_t how = 0;
    size_t paid[1];
    uint16_t L;
    int j, i;
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    confirm_prefix(L);
    WALLET_RATE = 10000;
    FLOOR = 5000;
    while (TIP < END) block();
    CHECK(NBUMP == 1 && BUMPS[0].tip == END && BUMPS[0].fee == 2337);
    CHECK(memcmp(BUMPS[0].txid, J1H.p[j].txid, 32) == 0 && BUMPS[0].amount == 200510);
    i = first_bcast(BUMPS[0].child_txid);
    CHECK(i >= 1 && BC_TIP[i] == END && BC_CHILD[i] && memcmp(BC[i - 1], J1H.p[j].txid, 32) == 0);   /* a package */
    block();
    CHECK(mined_at(J1H.p[j].txid) == END + 1);                               /* the payout, in block E + 1 */
    block();                                                                 /* (the stub mines a child a block later) */
    CHECK(mined_at(BUMPS[0].child_txid) == END + 2);
    i = tx_find(BUMPS[0].child_txid);
    CHECK(i >= 0 && T[i].n_in == 1 && T[i].outv[0] == 198173);
    run_until_end(400);
    paid[0] = (size_t)j;
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE && ended_outputs(paid, 1, how, NULL) && NBUMP == 1);
    CHECK(first_bcast(PLAN.node[L].txid) < 0);
    /* Locked (no bump port) under the same floor: the anchor-only package only, refused; nothing paid
     * while the floor stands (exit.md 6.6), then mined once it falls. */
    d2_member(own, 0, 1);
    confirm_prefix(L);
    WALLET_RATE = 10000;
    FLOOR = 5000;
    while (TIP < END + 3) block();
    CHECK(NBUMP == 0 && tx_find(J1H.p[j].txid) < 0 && first_bcast(J1H.p[j].txid) >= 0);
    FLOOR = 0;
    block();
    block();
    CHECK(mined_at(J1H.p[j].txid) == END + 5);
    FLOOR = 0;
}

/* Raises (revkpa L2): every child the node takes in place of the last out-pays it by at least the
 * incremental relay fee on its 111 vB; a refused child is climbed past, whatever the estimate;
 * an estimate whose child would not out-pay the anchor-only one (351) sends none. */
static void test_b01_raise(void)
{
    uint32_t own = 2;
    uint16_t L;
    int j;
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 1000;                                                      /* ceil(235) - 13 = 222 <= 351 */
    while (TIP < END + 3) block();
    CHECK(NBUMP == 0);
    WALLET_RATE = 1548;                                         /* ceil(363.78) - 13 = 351, the floor itself (fix */
    block();                                                    /* round 4, revkp4b's stuck-floor-lt): none */
    CHECK(NBUMP == 0);
    WALLET_RATE = 1600;                                                      /* ceil(376) - 13 = 363 */
    block();
    CHECK(NBUMP == 1 && BUMPS[0].fee == 363);
    WALLET_RATE = 1700;                                                      /* 400 - 13 = 387: below 363 + 111 */
    block();
    CHECK(NBUMP == 2 && BUMPS[1].fee == 474 && BUMPS[1].fee - BUMPS[0].fee >= 111);
    HOLD_ON = 0;
    /* A floor of 3 sat/vB and an estimate of 2: the child of 457 is refused (2.0 sat/vB), then
     * 457 + 114 = 571 (2.48), then 571 + 142 = 713 (3.09), taken; the member keeps 199,797. */
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    confirm_prefix(L);
    WALLET_RATE = 2000;
    FLOOR = 3000;
    while (TIP < END + 2) block();
    CHECK(NBUMP == 3 && BUMPS[0].fee == 457 && BUMPS[1].fee == 571 && BUMPS[2].fee == 713);
    CHECK(BUMPS[0].tip == END && BUMPS[1].tip == END + 1 && BUMPS[2].tip == END + 2);
    block();
    CHECK(mined_at(J1H.p[j].txid) == END + 3);
    block();
    {
        int i = tx_find(BUMPS[2].child_txid);
        CHECK(i >= 0 && T[i].outv[0] == 199797 && mined_at(BUMPS[2].child_txid) == END + 4);
    }
    FLOOR = 0;
}

/* The default fee cap (revkpa L3; FC-3): a 100 sat/vB estimate needs a child of 23,487, its
 * package 23,500 over the cap of 10,000 and nothing racing it (gain 0): asked once, never
 * sent; the payout goes on every tip with its anchor-only child. Once the person raises the
 * cap, the child at the next tip. */
static void test_b01_ask(void)
{
    uint32_t own = 2;
    uint16_t L;
    uint8_t child[32];
    size_t n_kp = 0, n_child = 0;
    int j;
    d2_member(own, 1, 1);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 100000;
    while (TIP < END + 6) block();
    /* the port made the child once (E + 1); over the cap it was asked, never broadcast, never made again */
    CHECK(NBUMP == 1 && BUMPS[0].tip == END + 1 && BUMPS[0].fee == 23487 && count_log("exit_spend_asked") == 1);
    CHECK(first_bcast(BUMPS[0].child_txid) < 0);
    w_child_txid((size_t)j, child);
    for (size_t k = 0; k < NBC; k++) {
        if (memcmp(BC[k], J1H.p[j].txid, 32) == 0) n_kp++;
        if (memcmp(BC[k], child, 32) == 0) n_child++;
    }
    CHECK(n_kp >= 7 && n_child == n_kp);                                     /* every tip E .. E + 6 */
    gz_xe_set_fee_cap(&X, 1000000);
    block();
    CHECK(NBUMP == 2 && BUMPS[1].fee == 23487 && BUMPS[1].tip == END + 7 && first_bcast(BUMPS[1].child_txid) >= 0);
    HOLD_ON = 0;
}

/* Payout j's broadcast tips (the payout itself), in *tips, at most `max`; how many. */
static size_t pay_tips(int j, uint32_t *tips, size_t max)
{
    size_t n = 0;
    for (size_t k = 0; k < NBC; k++)
        if (memcmp(BC[k], J1H.p[j].txid, 32) == 0 && n < max) tips[n++] = BC_TIP[k];
    return n;
}

/* revkp2b M1's probe (fix round 2, D-b012-15): a node that refuses every package for anything but the fee
 * (class other: no package support, a server or transport fault, a policy refusal) from E to E + 13, in a
 * 10 sat/vB market. Never climbed: the one bid is the estimate's, 2,337, made a tip after the first send (no
 * bid at once on such a refusal); the payout is sent again at the same bid after 1, 2, 4, then 8 tips (E,
 * E + 1, E + 3, E + 7, E + 15); accepted at E + 15, mined at E + 16, and the member keeps 198,173, as if
 * the node had never refused. Before the fix: 50,127 to miners, 150,383 kept. */
static void test_b01_other(void)
{
    uint32_t own = 2, tips[64];
    uint8_t how = 0;
    uint16_t L;
    size_t n;
    int j, i;
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    confirm_prefix(L);
    WALLET_RATE = 10000;
    REFUSE_PKG_UNTIL = END + 14;
    REFUSE_PKG_CLASS = GZ_REFUSAL_OTHER;
    while (TIP < END + 14) block();
    CHECK(NBUMP == 1 && BUMPS[0].tip == END + 1 && BUMPS[0].fee == 2337);   /* the estimate's, never climbed */
    n = pay_tips(j, tips, 64);
    CHECK(n == 4 && tips[0] == END && tips[1] == END + 1 && tips[2] == END + 3 && tips[3] == END + 7);
    CHECK(tx_find(J1H.p[j].txid) < 0);                                       /* refused all along */
    block();                                                                 /* E + 15: the node takes it */
    n = pay_tips(j, tips, 64);
    CHECK(n == 5 && tips[4] == END + 15 && NBUMP == 1);
    i = first_bcast(BUMPS[0].child_txid);
    CHECK(i >= 1 && BC_CHILD[i] && BC_TIP[i] == END + 1);
    CHECK(count_bcast_after(BUMPS[0].child_txid, 0) == 4);                   /* resent with its own child */
    run_until_end(400);
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE && NBUMP == 1);
    CHECK(mined_at(J1H.p[j].txid) == END + 16);
    i = tx_find(BUMPS[0].child_txid);
    CHECK(i >= 0 && T[i].height > 0 && T[i].n_in == 1 && T[i].outv[0] == 198173);   /* 200,510 - 2,337 */
    CHECK(tx_find(PLAN.node[L].txid) < 0);
    REFUSE_PKG_UNTIL = 0;
    WALLET_RATE = 0;
}

/* Fee refusals climb, until the payout is held back (fix round 2, D-b012-15): the same node refusing every
 * package for its fee from E to E + 13. At E the anchor-only package, then 2,337 (the estimate); a quarter
 * more after each fee refusal, 2,921, 3,651, 4,563, 5,703, 7,128 at E + 1 .. E + 5; that tip's refusal is
 * the A-th (6), the payout is held back and climbing stops (the estimate, 2,337, is met): no bid after E + 5,
 * the 7,128 child sent again each tip, mined once the node takes it; the member keeps 193,382. */
static void test_b01_held(void)
{
    static const uint64_t bids[] = { 2337, 2921, 3651, 4563, 5703, 7128 };
    uint32_t own = 2;
    uint8_t how = 0;
    uint16_t L;
    int j, i;
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    CHECK(PLAN.c.A == 6);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    confirm_prefix(L);
    WALLET_RATE = 10000;
    REFUSE_PKG_UNTIL = END + 14;
    REFUSE_PKG_CLASS = GZ_REFUSAL_FEE;
    while (TIP < END + 13) block();
    CHECK(NBUMP == 6 && count_log("exit_step_held_back") == 1);
    for (size_t k = 0; k < 6 && k < NBUMP; k++) CHECK(BUMPS[k].fee == bids[k] && BUMPS[k].tip == END + (uint32_t)k);
    CHECK(count_bcast_after(BUMPS[5].child_txid, 0) == 9);                   /* E + 5 .. E + 13 */
    run_until_end(400);
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE && NBUMP == 6);
    i = tx_find(BUMPS[5].child_txid);
    CHECK(i >= 0 && T[i].height > 0 && T[i].n_in == 1 && T[i].outv[0] == 193382);   /* 200,510 - 7,128 */
    REFUSE_PKG_UNTIL = 0;
    WALLET_RATE = 0;
}

/* A start mid-bid (fix round 2, revkpa L2, revkp2b L2; D-b012-17). The member's own child, 2,337, in a
 * mempool when the program restarts: the start sends the payout again with that child, not its anchor-only
 * one; no new bid while the estimate holds (none past its own child); mined with it, 198,173 kept. And a bid
 * asked over the default cap (23,487, test_b01_ask) is not asked again after a start at the same cap. */
static void test_b01_restart(void)
{
    gz_action_kind_t first[2];
    uint32_t own = 2;
    uint16_t L;
    uint8_t how = 0, anchor[32];
    int j, i;
    d2_member(own, 1, 1);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 10000;
    while (TIP < END + 1) block();
    CHECK(NBUMP == 1 && BUMPS[0].fee == 2337 && tx_find(BUMPS[0].child_txid) >= 0);
    RESTART_BUMP = 1;
    restart(first);
    CHECK(first[0] == GZ_ACTION_BROADCAST_PACKAGE && memcmp(FIRST_TXID, J1H.p[j].txid, 32) == 0);
    CHECK(memcmp(FIRST_CHILD_TXID, BUMPS[0].child_txid, 32) == 0);          /* its own child, read back */
    {
        size_t from = NBC;
        block();
        block();
        block();
        CHECK(NBUMP == 1);                                                   /* no bid past its own child */
        w_child_txid((size_t)j, anchor);
        CHECK(count_bcast_after(anchor, from) == 0 && count_bcast_after(BUMPS[0].child_txid, from) == 3);
    }
    HOLD_ON = 0;
    run_until_end(400);
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE && NBUMP == 1);
    i = tx_find(BUMPS[0].child_txid);
    CHECK(i >= 0 && T[i].height > 0 && T[i].outv[0] == 198173);
    /* asked, then a start at the same cap: not asked again, no new child made */
    d2_member(own, 1, 1);
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 100000;
    while (TIP < END + 2) block();
    CHECK(NBUMP == 1 && BUMPS[0].fee == 23487 && count_log("exit_spend_asked") == 1);
    restart(first);
    CHECK(first[0] == GZ_ACTION_BROADCAST_PACKAGE && memcmp(FIRST_TXID, J1H.p[j].txid, 32) == 0);
    w_child_txid((size_t)j, anchor);
    CHECK(memcmp(FIRST_CHILD_TXID, anchor, 32) == 0);                       /* nothing of its own was sent */
    block();
    block();
    CHECK(NBUMP == 1 && count_log("exit_spend_asked") == 1);
    gz_xe_set_fee_cap(&X, 1000000);                                          /* a new cap: a new question answered */
    block();
    CHECK(NBUMP == 2 && BUMPS[1].fee == 23487 && first_bcast(BUMPS[1].child_txid) >= 0);
    HOLD_ON = 0;
    RESTART_BUMP = 0;
    WALLET_RATE = 0;
}

/* ---- B0-1 fix round 3 (reviews revkp3a and revkp3b of #247) ---- */

/* exit_spend records of fee bumps refused and asked (verdict 2). */
static size_t journal_asks(void)
{
    size_t n = 0;
    for (size_t k = 0; k < NJ; k++) {
        gz_bytes_t b, v;
        b.data = JPOOL + J[k].off;
        b.len = J[k].len;
        if (J[k].type == GZ_XE_REC_SPEND && gz_rec_find(b, 2, &v) == 1 && v.len == 1 && v.data[0] == GZ_XE_SPEND_BUMP
            && gz_rec_find(b, 12, &v) == 1 && v.len == 1 && v.data[0] == GZ_FC_ASK)
            n++;
    }
    return n;
}

/* The last exit_spend of a fee bump sent with its child (field 21), or -1. */
static int bump_rec(void)
{
    for (size_t k = NJ; k-- > 0;) {
        gz_bytes_t b, v;
        b.data = JPOOL + J[k].off;
        b.len = J[k].len;
        if (J[k].type == GZ_XE_REC_SPEND && gz_rec_find(b, 2, &v) == 1 && v.len == 1 && v.data[0] == GZ_XE_SPEND_BUMP
            && gz_rec_find(b, 21, &v) == 1)
            return (int)k;
    }
    return -1;
}

/* Field `type` of journal record k, writable in place (the journal's own bytes), or NULL. */
static uint8_t *rec_field(size_t k, uint64_t type, size_t *len)
{
    gz_bytes_t b, v;
    b.data = JPOOL + J[k].off;
    b.len = J[k].len;
    if (gz_rec_find(b, type, &v) != 1) return NULL;
    *len = v.len;
    return JPOOL + (size_t)(v.data - JPOOL);
}

/* The bid payout j's state holds after a load (0: no child kept), as a start reads it back (fix round 4). */
static uint64_t kept_bid(int j)
{
    return X.pst[j].child_len != 0 ? X.pst[j].bump_fee : 0;
}

/* Every record loaded into a fresh engine: the first status not GZ_OK, or GZ_OK. */
static gz_status_t reload_all(void)
{
    gz_xe_port_t port = { fake_sweep, port_rate, NULL, fake_bump, fake_child_verify, NULL, NULL };
    gz_status_t st = GZ_OK;
    CHECK(gz_xe_init(&X, SCOPE, &port) == GZ_OK);
    for (size_t i = 0; i < NJ && st == GZ_OK; i++) {
        gz_record_t r;
        r.type = J[i].type;
        r.bytes.data = JPOOL + J[i].off;
        r.bytes.len = J[i].len;
        st = gz_xe_load(&X, &r, J[i].batch);
    }
    return st;
}

/* The ask latch (revkp3b M1, L1; D-b012-19): it blocks a second ask at the same cap, never a bid within it.
 * (a) Asked at 100 sat/vB for 23,487 (its package 23,500 over the default cap of 10,000; nothing races it): the
 * market falls to 20 sat/vB and the bid it needs, 4,687 (package 4,700), goes at once; rising again to 100, a
 * bid having been sent since, it is asked anew, once; mined with the 4,687 child, the member keeps 195,823.
 * Before: no bid at all while the cap stood, across restarts. (b) The same across a start: asked, then a start
 * at the same cap (not asked again), then the fall: 4,687 sent at once. Another start after it, then the rise:
 * asked anew (the start read the later bump sent; revkp3b's mutant S3). (c) The cap raised too little, to 20,000:
 * a new question though the child is the same, its own record (L1); at that cap once only; the cap lowered to
 * 5,000: asked again (S4: an ask at a higher cap does not answer a lower one); raised to 1,000,000: sent. (d) A
 * port child paying another script than the payout's own: not sent (revkp3b L4). */
static void test_b01_latch(void)
{
    gz_action_kind_t first[2];
    uint32_t own = 2;
    uint16_t L;
    int j, i;
    d2_member(own, 1, 1);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    /* (a) */
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 100000;
    while (TIP < END + 3) block();
    CHECK(NBUMP == 1 && BUMPS[0].tip == END + 1 && BUMPS[0].fee == 23487 && count_log("exit_spend_asked") == 1);
    CHECK(journal_asks() == 1 && first_bcast(BUMPS[0].child_txid) < 0);
    WALLET_RATE = 20000;                                                     /* the spike passes */
    block();
    CHECK(NBUMP == 2 && BUMPS[1].tip == END + 4 && BUMPS[1].fee == 4687 && first_bcast(BUMPS[1].child_txid) >= 0);
    CHECK(count_log("exit_spend_asked") == 1);
    WALLET_RATE = 100000;                                                    /* and comes back */
    block();
    CHECK(NBUMP == 3 && BUMPS[2].fee == 23487 && count_log("exit_spend_asked") == 2 && journal_asks() == 2);
    CHECK(first_bcast(BUMPS[2].child_txid) < 0);
    block();
    block();
    CHECK(NBUMP == 3 && count_log("exit_spend_asked") == 2);                 /* once at this cap */
    WALLET_RATE = 20000;
    HOLD_ON = 0;
    run_until_end(400);
    i = tx_find(BUMPS[1].child_txid);
    CHECK(i >= 0 && T[i].height > 0 && T[i].n_in == 1 && T[i].outv[0] == 195823 && NBUMP == 3);   /* 200,510 - 4,687 */
    /* (b) */
    d2_member(own, 1, 1);
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 100000;
    RESTART_BUMP = 1;
    while (TIP < END + 2) block();
    CHECK(NBUMP == 1 && count_log("exit_spend_asked") == 1);
    restart(first);
    CHECK(NBUMP == 1 && count_log("exit_spend_asked") == 1);                 /* not asked again */
    WALLET_RATE = 20000;
    block();
    CHECK(NBUMP == 2 && BUMPS[1].tip == END + 3 && BUMPS[1].fee == 4687 && first_bcast(BUMPS[1].child_txid) >= 0);
    restart(first);
    CHECK(memcmp(FIRST_CHILD_TXID, BUMPS[1].child_txid, 32) == 0 && NBUMP == 2);
    WALLET_RATE = 100000;
    block();
    CHECK(NBUMP == 3 && BUMPS[2].fee == 23487 && count_log("exit_spend_asked") == 2);
    HOLD_ON = 0;
    RESTART_BUMP = 0;
    /* (c) */
    d2_member(own, 1, 1);
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 100000;
    while (TIP < END + 2) block();
    CHECK(NBUMP == 1 && count_log("exit_spend_asked") == 1 && journal_asks() == 1);
    gz_xe_set_fee_cap(&X, 20000);                                            /* raised, too little */
    block();
    CHECK(NBUMP == 2 && BUMPS[1].fee == 23487 && count_log("exit_spend_asked") == 2 && journal_asks() == 2);
    CHECK(first_bcast(BUMPS[1].child_txid) < 0);
    block();
    CHECK(NBUMP == 2 && count_log("exit_spend_asked") == 2);
    gz_xe_set_fee_cap(&X, 5000);                                             /* lowered */
    block();
    CHECK(NBUMP == 3 && count_log("exit_spend_asked") == 3 && journal_asks() == 3);
    gz_xe_set_fee_cap(&X, 1000000);
    block();
    CHECK(NBUMP == 4 && BUMPS[3].fee == 23487 && first_bcast(BUMPS[3].child_txid) >= 0 && journal_asks() == 3);
    HOLD_ON = 0;
    /* (d) */
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    BUMP_MODE = 4;
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 10000;
    while (TIP < END + 3) block();
    CHECK(NBUMP >= 1 && BUMPS[0].fee == 2337 && first_bcast(BUMPS[0].child_txid) < 0 && bump_rec() < 0);
    /* (e), (f) fix round 4 (revkp4a L3, revkp4b L3): a port child with a second output (the payout's script still
     * paid the payout less the bid, the other output taking half the bid), or of version 2: not sent, not recorded */
    for (int mode = 5; mode <= 6; mode++) {
        d2_member(own, 1, 1);
        gz_xe_set_fee_cap(&X, 1000000);
        BUMP_MODE = mode;
        confirm_prefix(L);
        memcpy(HOLD, J1H.p[j].txid, 32);
        HOLD_ON = 1;
        WALLET_RATE = 10000;
        while (TIP < END + 3) block();
        CHECK(NBUMP >= 1 && BUMPS[0].fee == 2337 && X.port_refused == NBUMP);
        for (size_t k = 0; k < NBUMP; k++) CHECK(first_bcast(BUMPS[k].child_txid) < 0);
        CHECK(bump_rec() < 0);
        HOLD_ON = 0;
    }
    BUMP_MODE = 0;
    HOLD_ON = 0;
    WALLET_RATE = 0;
}

/* revkp3b M2's probe (D-b012-20): every package refused for its fee from E to E + 39, the cap at 1,000,000 as
 * after the person raised it, and a start every 7 tips (E + 6, E + 13, E + 20, E + 27). The bids 2,337 .. 7,128
 * at E .. E + 5 as test_b01_held; the count of refused bids is journaled with each bid (field 23: 5 with the
 * 7,128 one), so no start climbs again: no bid after E + 5; mined once the node takes it, the member keeps
 * 193,382. Before: 8,910 .. 21,751 after the first start, the budget (50,127, 150,383 kept) by the third. */
static void test_b01_ratchet(void)
{
    static const uint64_t bids[] = { 2337, 2921, 3651, 4563, 5703, 7128 };
    gz_action_kind_t first[2];
    uint32_t own = 2;
    uint8_t how = 0;
    uint16_t L;
    size_t len;
    uint8_t *v;
    int j, i, k;
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    RESTART_CAP = 1000000;
    RESTART_BUMP = 1;
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    confirm_prefix(L);
    WALLET_RATE = 10000;
    REFUSE_PKG_UNTIL = END + 40;
    REFUSE_PKG_CLASS = GZ_REFUSAL_FEE;
    for (int r = 0; r < 4; r++) {
        while (TIP < END + 6u + 7u * (uint32_t)r) block();
        restart(first);
        CHECK(first[0] == GZ_ACTION_BROADCAST_PACKAGE && memcmp(FIRST_CHILD_TXID, BUMPS[5].child_txid, 32) == 0);
    }
    while (TIP < END + 39) block();
    CHECK(NBUMP == 6);
    for (size_t b = 0; b < 6 && b < NBUMP; b++) CHECK(BUMPS[b].fee == bids[b] && BUMPS[b].tip == END + (uint32_t)b);
    k = bump_rec();
    CHECK(k >= 0 && (v = rec_field((size_t)k, 23, &len)) != NULL && len == 4 && gz_get_u32(v) == 5);
    run_until_end(400);
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE && NBUMP == 6);
    i = tx_find(BUMPS[5].child_txid);
    CHECK(i >= 0 && T[i].height > 0 && T[i].n_in == 1 && T[i].outv[0] == 193382);   /* 200,510 - 7,128 */
    {   /* fix round 4 (revkp4b L4): the last bump's child signed by another key, read back after five valid
         * ones: that child and its bid dropped, not the fifth's kept in its place; fix round 5 (revkp5b L1): its
        * count of refused bids with it, so the start climbs anew as a first run would */
        uint8_t *c;
        size_t cl = 0;
        k = bump_rec();
        CHECK(k >= 0 && (c = rec_field((size_t)k, 21, &cl)) != NULL && cl > 72);
        if (k >= 0 && (c = rec_field((size_t)k, 21, &cl)) != NULL && cl > 72) {
            c[cl - 5] ^= 1;
            CHECK(reload_all() == GZ_OK && X.pst[j].child_len == 0 && X.pst[j].bump_fee == 0 && X.pst[j].bids_refused == 0);
            c[cl - 5] ^= 1;
            CHECK(reload_all() == GZ_OK && X.pst[j].child_len != 0 && X.pst[j].bump_fee == 7128);
        }
    }
    REFUSE_PKG_UNTIL = 0;
    WALLET_RATE = 0;
    RESTART_CAP = 0;
    RESTART_BUMP = 0;
}

/* Each bid refused counts once (revkp3a L1, on the stuck payout; D-b012-20): the member's 2,337 child (E + 1) is
 * refused for its fee every tip from E + 1 to E + 12, while the market's 23,487 is asked at the default cap (at
 * E + 2) and the person takes until E + 12 to raise it. Then the 23,487 child is sent and refused (E + 12), and
 * at E + 13 climbed past, 23,487 + 5,871 = 29,358, taken; the member keeps 171,152. Counting every refused tip,
 * the eleven refusals of one bid would have stopped the climb: 23,487 sent again and 177,023 kept. */
static void test_b01_counted(void)
{
    uint32_t own = 2;
    uint16_t L;
    int j, i;
    d2_member(own, 1, 1);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 10000;
    REFUSE_AT_BASE = END + 1;
    for (int k = 0; k < 12; k++) REFUSE_AT_P[k] = GZ_REFUSAL_FEE;           /* E + 1 .. E + 12 */
    while (TIP < END + 1) block();
    CHECK(NBUMP == 1 && BUMPS[0].tip == END + 1 && BUMPS[0].fee == 2337);
    WALLET_RATE = 100000;
    while (TIP < END + 11) block();
    CHECK(NBUMP == 2 && BUMPS[1].tip == END + 2 && BUMPS[1].fee == 23487 && count_log("exit_spend_asked") == 1);
    CHECK(count_log("exit_step_held_back") == 1);                           /* the person is told, as before */
    gz_xe_set_fee_cap(&X, 1000000);
    block();
    CHECK(NBUMP == 3 && BUMPS[2].tip == END + 12 && BUMPS[2].fee == 23487);
    block();
    CHECK(NBUMP == 4 && BUMPS[3].tip == END + 13 && BUMPS[3].fee == 29358);
    HOLD_ON = 0;
    run_until_end(400);
    i = tx_find(BUMPS[3].child_txid);
    CHECK(i >= 0 && T[i].height > 0 && T[i].outv[0] == 171152 && NBUMP == 4);   /* 200,510 - 29,358 */
    WALLET_RATE = 0;
}

/* The backoff after refusals of other classes (revkp3a L2, revkp3b L3 and its mutants S1, S6). No estimate, so
 * no bid: the payout and its anchor-only child only. (a) Refused (other) E .. E + 6: sent at E, E + 1, E + 3,
 * E + 7, taken at E + 7 (into a mempool), which ends the backoff: refused again from E + 8, sent at E + 8, E + 9,
 * E + 11 (before: E + 8, then E + 16). (b) The same with a fee refusal at E + 7 in place of the taking: it ends
 * the backoff too (D-b012-15's own rule; S6). (c) A refusal of the payout as other and of its own child for its
 * fee in one tip (E + 3, the member's 2,337 child of E + 1): the bid past it at once, 2,921 at E + 3, not a tip
 * later (L3). (d) Refused (other) from E; at E + 4 another's copy of the payout is mined, then reorganised out
 * at that height: the payout is sent again at once, at E + 4, not at E + 7 (S1). (e) Refused for a missing
 * input from E; at E + 4 the leaf kickoff, its input, is reorganised out and mined again in block E + 4: the
 * backoff ends and the payout goes at E + 4, not E + 7 (L2). */
static void test_b01_backoff(void)
{
    uint32_t own = 2, tips[64];
    uint16_t L;
    uint64_t fee, vs;
    size_t n;
    int j;
    d2_member(own, 1, 1);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    /* (a) */
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    REFUSE_AT_BASE = END;
    for (int k = 0; k < 7; k++) REFUSE_AT_P[k] = GZ_REFUSAL_OTHER;
    for (int k = 8; k < 20; k++) REFUSE_AT_P[k] = GZ_REFUSAL_OTHER;
    while (TIP < END + 12) block();
    n = pay_tips(j, tips, 64);
    CHECK(n == 7 && tips[0] == END && tips[1] == END + 1 && tips[2] == END + 3 && tips[3] == END + 7);
    CHECK(n == 7 && tips[4] == END + 8 && tips[5] == END + 9 && tips[6] == END + 11 && NBUMP == 0);
    HOLD_ON = 0;
    /* (b) */
    d2_member(own, 1, 1);
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    REFUSE_AT_BASE = END;
    for (int k = 0; k < 20; k++) REFUSE_AT_P[k] = GZ_REFUSAL_OTHER;
    REFUSE_AT_P[7] = GZ_REFUSAL_FEE;
    while (TIP < END + 12) block();
    n = pay_tips(j, tips, 64);
    CHECK(n == 7 && tips[3] == END + 7 && tips[4] == END + 8 && tips[5] == END + 9 && tips[6] == END + 11);
    HOLD_ON = 0;
    /* (c) */
    d2_member(own, 1, 1);
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 10000;
    REFUSE_AT_BASE = END;
    REFUSE_AT_P[3] = GZ_REFUSAL_OTHER;
    REFUSE_AT_C[3] = GZ_REFUSAL_FEE;
    while (TIP < END + 3) block();
    CHECK(NBUMP == 2 && BUMPS[0].tip == END + 1 && BUMPS[0].fee == 2337 && BUMPS[1].tip == END + 3 && BUMPS[1].fee == 2921);
    HOLD_ON = 0;
    WALLET_RATE = 0;
    /* (d) */
    d2_member(own, 1, 1);
    confirm_prefix(L);
    REFUSE_AT_BASE = END;
    for (int k = 0; k < 13; k++) REFUSE_AT_P[k] = GZ_REFUSAL_OTHER;
    while (TIP < END + 3) block();
    CHECK(chain_try(J1H.p[j].tx, J1H.p[j].len, 1, &fee, &vs) == 1);       /* a copy another sent, taken */
    block();
    CHECK(mined_at(J1H.p[j].txid) == END + 4);
    n = pay_tips(j, tips, 64);
    CHECK(n == 3 && tips[2] == END + 3);
    chain_unconfirm(J1H.p[j].txid);                                          /* out of its block, at E + 4 */
    tip_events();
    n = pay_tips(j, tips, 64);
    CHECK(n == 4 && tips[3] == END + 4);
    /* (e) */
    d2_member(own, 1, 1);
    confirm_prefix(L);
    REFUSE_AT_BASE = END;
    for (int k = 0; k < 8; k++) REFUSE_AT_P[k] = GZ_REFUSAL_MISSING_INPUTS;
    while (TIP < END + 3) block();
    n = pay_tips(j, tips, 64);
    CHECK(n == 3 && tips[2] == END + 3);
    chain_unconfirm(PLAN.node[L - 1u].txid);                                 /* the leaf kickoff out of its block */
    block();
    CHECK(mined_at(PLAN.node[L - 1u].txid) == END + 4);
    n = pay_tips(j, tips, 64);
    CHECK(n == 4 && tips[3] == END + 4);
    /* (f) fix round 4 (revkp4a L3, revkp4b L3): the member's own child taken alone (a fallback's lone parent
     * refused as other, its child accepted) ends the backoff too: the 2,337 child of E + 1, then every package
     * refused (other) from E + 2: sent at E + 2, E + 3, E + 5; the child's acceptance heard at E + 5; sent again at
     * E + 6, not E + 9 (mutants b0-1-accept-child-ignored) */
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 10000;
    REFUSE_AT_BASE = END + 2;
    for (int k = 0; k < 12; k++) REFUSE_AT_P[k] = GZ_REFUSAL_OTHER;
    while (TIP < END + 5) block();
    CHECK(NBUMP == 1 && BUMPS[0].tip == END + 1 && BUMPS[0].fee == 2337);
    n = pay_tips(j, tips, 64);
    CHECK(n == 5 && tips[2] == END + 2 && tips[3] == END + 3 && tips[4] == END + 5);
    result_c(BUMPS[0].child_txid, GZ_BROADCAST_ACCEPTED, 0);
    deliver_results();
    block();
    n = pay_tips(j, tips, 64);
    CHECK(n == 6 && tips[5] == END + 6 && NBUMP == 1);
    HOLD_ON = 0;
    WALLET_RATE = 0;
    /* (g) refused for a missing input from E, the leaf kickoff mined in block E - 1 and, at E + 2, found in block
     * E - 2 after a reorganisation (a lower height): the backoff ends and the payout goes at E + 2, not E + 3
     * (mutant b0-1-inheight-up-only). (h) the same, the leaf kickoff out of its block at E + 2 and back in block
     * E - 1, the same height, as a one-block reorganisation re-mines it: the payout at E + 2 too (fix round 4,
     * revkp4a L3: the height alone never changed). Both with B = 6, so the view reports the leaf kickoff's new
     * confirmations (at B = 3 a lower height within the view's depth comes too soon after the input's first
     * confirmation for any backoff to be running) */
    for (int same = 0; same < 2; same++) {
        int lk;
        D2_B = 6;
        d2_member(own, 1, 1);
        D2_B = 0;
        CHECK(PLAN.c.B == 6);
        confirm_prefix(L - 1u);                                              /* down to the leaf kickoff's parent */
        while (TIP < END - 2) block();
        CHECK(chain_try(PLAN.step[L - 1u].tx, PLAN.step[L - 1u].len, 1, &fee, &vs) == 1);
        block();
        CHECK(mined_at(PLAN.node[L - 1u].txid) == END - 1);
        REFUSE_AT_BASE = END;
        for (int k = 0; k < 8; k++) REFUSE_AT_P[k] = GZ_REFUSAL_MISSING_INPUTS;
        while (TIP < END + 2) block();
        n = pay_tips(j, tips, 64);
        CHECK(n == 2 && tips[0] == END && tips[1] == END + 1);
        lk = tx_find(PLAN.node[L - 1u].txid);
        CHECK(lk >= 0);
        if (lk < 0) return;
        if (same) {
            chain_unconfirm(PLAN.node[L - 1u].txid);
            tip_events();                                                    /* seen out of its block */
            T[lk].height = END - 1;
        } else {
            T[lk].height = END - 2;
        }
        HASHSEQ++;
        tip_events();
        CHECK(mined_at(PLAN.node[L - 1u].txid) == (same ? END - 1 : END - 2));
        n = pay_tips(j, tips, 64);
        CHECK(n == 3 && tips[2] == END + 2);
    }
    /* (i) fix round 5 (revkp5a L2): no kickoff payout held, locked; the leaf transaction mined in block E - 1, its
     * channel and spare payouts refused for a missing input from E (sent at E, E + 1; next at E + 3); at E + 2 it is
     * out of its block and back in block E - 1: both sent at E + 2 (mutants b0-1-unconf-no-chan, b0-1-unconf-no-spare).
     * (j) revkp5b L4: the leaf kickoff (block E - 2) and the leaf transaction (E - 1) both out and back at the same
     * heights: the walk meets the leaf kickoff first, and the payouts below it end their backoff too (mutant
     * b0-1-unconf-first-only) */
    for (int deep = 0; deep < 2; deep++) {
        int jc, js, lk, lk2 = -1;
        D2_B = 6;
        D2_NO_KP = 1;
        d2_member(own, 0, 1);
        D2_B = 0;
        D2_NO_KP = 0;
        jc = w_pay(GZ_PAYOUT_CHANNEL, 0);
        js = w_pay(GZ_PAYOUT_SPARE, 0);
        CHECK(jc >= 0 && js >= 0 && w_kp() < 0 && PLAN.c.B == 6);
        if (jc < 0 || js < 0) return;
        confirm_prefix(deep ? L - 1u : L);
        while (TIP < END - (deep ? 3u : 2u)) block();
        if (deep) {
            CHECK(chain_try(PLAN.step[L - 1u].tx, PLAN.step[L - 1u].len, 1, &fee, &vs) == 1);
            block();
            CHECK(mined_at(PLAN.node[L - 1u].txid) == END - 2);
        }
        CHECK(chain_try(PLAN.step[L].tx, PLAN.step[L].len, 1, &fee, &vs) == 1);
        block();
        CHECK(mined_at(PLAN.node[L].txid) == END - 1);
        REFUSE_AT_BASE = END;
        for (int k = 0; k < 8; k++) REFUSE_AT_P[k] = GZ_REFUSAL_MISSING_INPUTS;
        while (TIP < END + 2) block();
        n = pay_tips(jc, tips, 64);
        CHECK(n == 2 && tips[0] == END && tips[1] == END + 1);
        n = pay_tips(js, tips, 64);
        CHECK(n == 2 && tips[0] == END && tips[1] == END + 1);
        lk = tx_find(PLAN.node[L].txid);
        if (deep) lk2 = tx_find(PLAN.node[L - 1u].txid);
        CHECK(lk >= 0 && (!deep || lk2 >= 0));
        if (lk < 0 || (deep && lk2 < 0)) return;
        chain_unconfirm(PLAN.node[L].txid);
        if (deep) chain_unconfirm(PLAN.node[L - 1u].txid);
        tip_events();                                                        /* seen out of their blocks */
        T[lk].height = END - 1;
        if (deep) T[lk2].height = END - 2;
        HASHSEQ++;
        tip_events();
        CHECK(mined_at(PLAN.node[L].txid) == END - 1 && (!deep || mined_at(PLAN.node[L - 1u].txid) == END - 2));
        n = pay_tips(jc, tips, 64);
        CHECK(n == 3 && tips[2] == END + 2);
        n = pay_tips(js, tips, 64);
        CHECK(n == 3 && tips[2] == END + 2);
    }
}

/* An ask after refused bids, then a start (fix round 4, revkp4b L3's ask-no-count): every package refused for its
 * fee E .. E + 4, the cap 7,000: the bids 2,337 .. 5,703 at E .. E + 4, each refused (five counted); at E + 5 the
 * climb to 7,128 is over the cap and asked (its record counts five); the payout goes on with its 5,703 child, taken
 * (held in a mempool). (a) A start at a cap of 1,000,000 (the person's answer), the 5,703 child refused again
 * there: counted already (the ask's count is above the bid's own), so it is not counted twice and the 7,128 bid
 * goes at once (before: six counted, no climb, the answer lost). (b) A start at that cap, the child not refused:
 * no bid until the estimate rises at E + 7 to 40 sat/vB, 9,387, refused (six counted, as in one run); at E + 8 no
 * climb past it (A = 6), where a start that forgot the ask's count climbs to 11,733. */
static void test_b01_askcount(void)
{
    static const uint64_t bids[] = { 2337, 2921, 3651, 4563, 5703, 7128 };
    gz_action_kind_t first[2];
    uint32_t own = 2;
    uint16_t L;
    int j;
    for (int part = 0; part < 2; part++) {
        d2_member(own, 1, 1);
        gz_xe_set_fee_cap(&X, 7000);
        RESTART_CAP = 1000000;
        RESTART_BUMP = 1;
        L = (uint16_t)(PLAN.n_nodes - 1u);
        j = w_kp();
        CHECK(j > 0);
        if (j <= 0) return;
        CHECK(PLAN.c.A == 6);
        confirm_prefix(L);
        memcpy(HOLD, J1H.p[j].txid, 32);
        HOLD_ON = 1;
        WALLET_RATE = 10000;
        REFUSE_AT_BASE = END;
        for (int k = 0; k < 5; k++) REFUSE_AT_P[k] = GZ_REFUSAL_FEE;
        if (part == 0) REFUSE_AT_P[5] = GZ_REFUSAL_FEE;                     /* (a): refused at the start too */
        else REFUSE_AT_P[7] = GZ_REFUSAL_FEE;                               /* (b): the 9,387 bid */
        while (TIP < END + 5) block();
        CHECK(NBUMP == 6 && count_log("exit_spend_asked") == 1 && journal_asks() == 1);
        for (size_t b = 0; b < 6 && b < NBUMP; b++) CHECK(BUMPS[b].fee == bids[b] && BUMPS[b].tip == END + (uint32_t)b);
        CHECK(first_bcast(BUMPS[5].child_txid) < 0);
        restart(first);
        CHECK(first[0] == GZ_ACTION_BROADCAST_PACKAGE && memcmp(FIRST_CHILD_TXID, BUMPS[4].child_txid, 32) == 0);
        if (part == 0) {
            CHECK(NBUMP == 7 && BUMPS[6].fee == 7128 && BUMPS[6].tip == END + 5 && first_bcast(BUMPS[6].child_txid) >= 0);
        } else {
            CHECK(NBUMP == 6);
            block();
            CHECK(NBUMP == 6);                                               /* E + 6: the estimate met */
            WALLET_RATE = 40000;
            block();
            CHECK(NBUMP == 7 && BUMPS[6].tip == END + 7 && BUMPS[6].fee == 9387);
            block();
            CHECK(NBUMP == 7);                                               /* E + 8: no climb past the sixth */
        }
        HOLD_ON = 0;
        WALLET_RATE = 0;
        RESTART_CAP = 0;
        RESTART_BUMP = 0;
    }
}

/* A fee refusal heard before the tip is synced (revkp3b's mutant S5): the anchor-only package went at E, in a
 * mempool; another block at E arrives, and before that tip is synced a late refusal of E's package for its fee:
 * no bid at once for it (it is about a broadcast at a tip the engine no longer stands on); the bid at E + 1, as
 * GZ_XE_CLIMB has it. */
static void test_b01_unsynced(void)
{
    uint32_t own = 2;
    uint16_t L;
    int j;
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 10000;
    while (TIP < END) block();
    CHECK(NBUMP == 0 && first_bcast(J1H.p[j].txid) >= 0);
    HASHSEQ++;
    chain_ev(GZ_CHAIN_NEW_TIP, TIP, NULL, NULL, 0);                         /* another block at E: not synced */
    result_c(J1H.p[j].txid, GZ_BROADCAST_REFUSED, GZ_REFUSAL_FEE);
    deliver_results();
    chain_ev(GZ_CHAIN_TIP_SYNCED, TIP, NULL, NULL, 0);
    settle();
    CHECK(NBUMP == 0);
    block();
    CHECK(NBUMP == 1 && BUMPS[0].tip == END + 1 && BUMPS[0].fee == 2337);
    HOLD_ON = 0;
    WALLET_RATE = 0;
}

/* A refusal of an earlier child heard after a newer bid (fix round 3): E's anchor-only package refused for its
 * fee, both its results; on the parent's the 2,337 bid goes at once and is taken; the anchor-only child's
 * refusal, heard after it, says nothing of the new bid: no climb (three tips, the payout held in a mempool),
 * and the member keeps 198,173. And the anchor-only child's own refusal is heard (it was compared by its bytes,
 * never matched): at E the payout taken and its anchor-only child refused for its fee (a sibling on the P2A):
 * the 2,337 bid at once, at E, not a tip later. */
static void test_b01_stale(void)
{
    uint32_t own = 2;
    uint16_t L;
    int j, i;
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 10000;
    REFUSE_N = 1;
    REFUSE_N_CLASS = GZ_REFUSAL_FEE;
    while (TIP < END) block();
    CHECK(NBUMP == 1 && BUMPS[0].tip == END && BUMPS[0].fee == 2337 && tx_find(BUMPS[0].child_txid) >= 0);
    block();
    block();
    block();
    CHECK(NBUMP == 1);
    HOLD_ON = 0;
    run_until_end(400);
    i = tx_find(BUMPS[0].child_txid);
    CHECK(i >= 0 && T[i].height > 0 && T[i].outv[0] == 198173 && NBUMP == 1);
    /* the anchor-only child refused alone */
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 10000;
    REFUSE_AT_BASE = END;
    REFUSE_AT_C[0] = GZ_REFUSAL_FEE;
    while (TIP < END) block();
    CHECK(tx_find(J1H.p[j].txid) >= 0 && NBUMP == 1 && BUMPS[0].tip == END && BUMPS[0].fee == 2337);
    HOLD_ON = 0;
    WALLET_RATE = 0;
}

/* The child read back at a start must still be the payout's own (revkp3b L4 and its mutant S2): the 2,337 bump's
 * exit_spend loads as saved; changed, the child and its bid are dropped and the journal still loads (fix round 4,
 * revkp4a L2: before, the whole exit engine refused it as corrupt): (a) its txid (field 4) not the child's; (b) the
 * child paying another script, its txid made to agree; (c) the child spending another output of the payout,
 * likewise; (d) field 6 not the child's output; (e) the child of version 2, its txid made to agree (revkp4b's
 * child-any-version); (f) its signature changed, which leaves its txid as it was (revkp4b L4): the port's verify
 * refuses it; (g) no verify port: not trusted. Field 23 holds 0 (no bid refused before it). (f) then, as a start:
 * the payout goes again with its anchor-only child, not the changed one, and the estimate's bid, 2,337, anew. From
 * the B0-1 follow-up (revkp6b L3), (g) is a locked port (no bump, no verify): a port with bump and no verify is
 * refused at gz_xe_init (mutant b0-1-init-bump-no-verify). */
static void test_b01_load_shape(void)
{
    uint32_t own = 2;
    uint16_t L;
    uint8_t keep[GZ_XE_MAX_BUMP], keep_txid[32], ctx2[32], *child, *txid, *amt, *ref;
    size_t cl = 0, tl = 0, al = 0, rl = 0;
    int j, k;
    d2_member(own, 1, 1);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 10000;
    while (TIP < END + 1) block();
    HOLD_ON = 0;
    WALLET_RATE = 0;
    CHECK(NBUMP == 1 && BUMPS[0].fee == 2337);
    k = bump_rec();
    CHECK(k >= 0);
    if (k < 0) return;
    child = rec_field((size_t)k, 21, &cl);
    txid = rec_field((size_t)k, 4, &tl);
    amt = rec_field((size_t)k, 6, &al);
    ref = rec_field((size_t)k, 23, &rl);
    CHECK(child && txid && amt && ref && tl == 32 && al == 8 && rl == 4 && cl > 92 && cl <= sizeof keep);
    if (!child || !txid || !amt || !ref || tl != 32 || al != 8 || cl <= 92 || cl > sizeof keep) return;
    CHECK(gz_get_u32(ref) == 0 && memcmp(txid, BUMPS[0].child_txid, 32) == 0);
    CHECK(reload_all() == GZ_OK && kept_bid(j) == 2337);
    memcpy(keep, child, cl);
    memcpy(keep_txid, txid, 32);
    txid[0] ^= 1;                                                            /* (a) */
    CHECK(reload_all() == GZ_OK && kept_bid(j) == 0);
    memcpy(txid, keep_txid, 32);
    child[63] ^= 1;                                                          /* (b) inside the output's script */
    txid_of(child, cl, txid);
    CHECK(reload_all() == GZ_OK && kept_bid(j) == 0);
    memcpy(child, keep, cl);
    memcpy(txid, keep_txid, 32);
    child[39] ^= 1;                                                          /* (c) the input's vout */
    txid_of(child, cl, txid);
    CHECK(reload_all() == GZ_OK && kept_bid(j) == 0);
    memcpy(child, keep, cl);
    memcpy(txid, keep_txid, 32);
    amt[7] ^= 1;                                                             /* (d) */
    CHECK(reload_all() == GZ_OK && kept_bid(j) == 0);
    amt[7] ^= 1;
    child[0] ^= 1;                                                           /* (e) version 3 to 2 */
    txid_of(child, cl, txid);
    CHECK(reload_all() == GZ_OK && kept_bid(j) == 0);
    memcpy(child, keep, cl);
    memcpy(txid, keep_txid, 32);
    CHECK(reload_all() == GZ_OK && kept_bid(j) == 2337);
    child[cl - 5] ^= 1;                                                      /* (f) the signature's last byte */
    txid_of(child, cl, ctx2);
    CHECK(memcmp(ctx2, keep_txid, 32) == 0 && reload_all() == GZ_OK && kept_bid(j) == 0);
    {
        gz_xe_port_t unverified = { fake_sweep, port_rate, NULL, fake_bump, NULL, NULL, NULL };
        gz_xe_port_t unsigned_port = { fake_sweep, port_rate, NULL, NULL, NULL, NULL, NULL };
        gz_status_t st = GZ_OK;
        memcpy(child, keep, cl);
        CHECK(reload_all() == GZ_OK && kept_bid(j) == 2337);
        CHECK(gz_xe_init(&X, SCOPE, &unverified) == GZ_ERR_ARGUMENT);        /* (g) bump needs verify */
        CHECK(gz_xe_init(&X, SCOPE, &unsigned_port) == GZ_OK);
        for (size_t i = 0; i < NJ && st == GZ_OK; i++) {
            gz_record_t r;
            r.type = J[i].type;
            r.bytes.data = JPOOL + J[i].off;
            r.bytes.len = J[i].len;
            st = gz_xe_load(&X, &r, J[i].batch);
        }
        CHECK(st == GZ_OK && kept_bid(j) == 0);
    }
    /* (f) as a start */
    child[cl - 5] ^= 1;
    {
        gz_action_kind_t first[2];
        uint8_t anchor[32];
        memcpy(HOLD, J1H.p[j].txid, 32);
        HOLD_ON = 1;
        WALLET_RATE = 10000;
        RESTART_BUMP = 1;
        restart(first);
        w_child_txid((size_t)j, anchor);
        CHECK(first[0] == GZ_ACTION_BROADCAST_PACKAGE && memcmp(FIRST_TXID, J1H.p[j].txid, 32) == 0);
        CHECK(memcmp(FIRST_CHILD_TXID, anchor, 32) == 0);                   /* the anchor-only child */
        block();
        CHECK(NBUMP == 2 && BUMPS[1].fee == 2337 && first_bcast(BUMPS[1].child_txid) >= 0);
        HOLD_ON = 0;
        WALLET_RATE = 0;
        RESTART_BUMP = 0;
    }
    /* (h) fix round 5 (revkp5a L4): a child whose witness is two items, a byte then the 64-byte signature (a
     * script-path shape, which consensus refuses for a key-path output), though its last 64 bytes pass the
     * verifier: sent at E + 1 as the port made it, dropped at the load (mutant b0-1-signed-no-witness-shape).
     * B0-1 follow-up (revkp6a L3), each against a verifier that takes any child: (i) two items of 0 and 63 bytes,
     * 66 in all, refused by the count and the item length (mutant b0-1-witness-items-dropped); (j) one item of 66
     * bytes, refused by the total and the item length (b0-1-witness-count-only); (k) two items of 64 and 0 bytes,
     * refused by the total and the count (b0-1-witness-item-only). Any two of the three checks imply the third */
    for (int mode = 7; mode <= 10; mode++) {
        d2_member(own, 1, 1);
        confirm_prefix(L);
        memcpy(HOLD, J1H.p[j].txid, 32);
        HOLD_ON = 1;
        WALLET_RATE = 10000;
        BUMP_MODE = mode;
        while (TIP < END + 1) block();
        HOLD_ON = 0;
        WALLET_RATE = 0;
        BUMP_MODE = 0;
        CHECK(NBUMP == 1 && BUMPS[0].fee == 2337 && first_bcast(BUMPS[0].child_txid) >= 0);
        VERIFY_ANY = mode > 7;
        CHECK(reload_all() == GZ_OK && kept_bid(j) == 0);
        VERIFY_ANY = 0;
    }
    /* the control: a key-path child loads against that verifier */
    d2_member(own, 1, 1);
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 10000;
    while (TIP < END + 1) block();
    HOLD_ON = 0;
    WALLET_RATE = 0;
    VERIFY_ANY = 1;
    CHECK(NBUMP == 1 && reload_all() == GZ_OK && kept_bid(j) == 2337);
    VERIFY_ANY = 0;
}

/* A small channel (revkp4a L1, revkp4b L2; fix round 4): 546 sat at R = 100, the kickoff payout 1,602 (the channel
 * and spare payouts 546 each), so 5.4's budget, 400, is below what round 3 called the risk (510). Pinned below a
 * 10 sat/vB market at a fee cap of 300 (below the 413-sat package): one bid, 400, the budget, sent unasked as it is
 * below the 1,602 waiting could lose (b unknown); never above (mutants b0-1-budget-is-gain: 510; b0-1-leaf-no-budget:
 * 1,272, the dust floor; b0-1-leaf-cap-on-budget: asked). It does not replace the host's package; when the host's
 * leaf transaction confirms, the member gets its channel and spare payouts, 546 each; the spare payout, held in a
 * 10 sat/vB market, is never bumped: a child above 54 sat would leave its output under ten times the fee. */
static void test_b01_small(void)
{
    uint32_t own = 2;
    uint16_t L;
    uint64_t fee, vs;
    uint8_t how = 0;
    size_t paid[2];
    int j, jc, js;
    D2_CHAN = 546;
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 300);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    jc = w_pay(GZ_PAYOUT_CHANNEL, 0);
    js = w_pay(GZ_PAYOUT_SPARE, 0);
    CHECK(j > 0 && jc >= 0 && js >= 0);
    if (j <= 0 || jc < 0 || js < 0) { D2_CHAN = 0; return; }
    CHECK(J1H.p[j].own_amount == 1602 && J1H.p[jc].own_amount == 546 && J1H.p[js].own_amount == 546);
    RBF_ON = 1;
    PIN_FEE = 9500;
    PIN_VS = 1000;
    WALLET_RATE = 10000;
    confirm_prefix(L);
    CHECK(chain_try(PLAN.step[L].tx, PLAN.step[L].len, 1, &fee, &vs) == 1);
    memcpy(HOLD, PLAN.node[L].txid, 32);
    HOLD_ON = 1;
    while (TIP < END + 3) block();
    CHECK(NBUMP == 1 && BUMPS[0].tip == END && BUMPS[0].fee == 400 && count_log("exit_spend_asked") == 0);
    CHECK(first_bcast(BUMPS[0].child_txid) >= 0 && tx_find(PLAN.node[L].txid) >= 0 && tx_find(J1H.p[j].txid) < 0);
    HOLD_ON = 0;                                                             /* the host's leaf transaction confirms */
    PIN_FEE = 0;
    block();
    CHECK(mined_at(PLAN.node[L].txid) == END + 4);
    memcpy(HOLD, J1H.p[js].txid, 32);
    HOLD_ON = 1;
    while (TIP < END + 10) block();
    CHECK(first_bcast(J1H.p[js].txid) >= 0);
    for (size_t k = 0; k < NBUMP; k++) CHECK(memcmp(BUMPS[k].txid, J1H.p[js].txid, 32) != 0);
    HOLD_ON = 0;
    WALLET_RATE = 0;
    run_until_end(400);
    paid[0] = (size_t)jc;
    paid[1] = (size_t)js;
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE && ended_outputs(paid, 2, how, NULL) && NBUMP == 1);
    RBF_ON = 0;
    D2_CHAN = 0;
}

/* The spare payout against the host's CSV (revkp4a H1, revkp4b L1; fix round 4): the host confirms its leaf
 * transaction in block E - 10, so its 144-block CSV path on the spare output opens with block E + 134; the market,
 * 9.9 sat/vB, takes the member's payouts only with a child that brings them to it. At E both go with their
 * anchor-only children (253 sat over 189 vB, 1.34 sat/vB): not mined. At E + 1 each is bumped from its own output,
 * 2,337 (10 sat/vB), mined in block E + 2, the children in E + 3: the member keeps 97,663 + 97,663, and when the
 * host's CSV opens the spare output was spent long before. Locked (no bump port), the same market: the anchor-only
 * packages wait below it, and in block E + 134 the host's sweep takes the spare's 100,000. */
static void test_b01_spare_race(void)
{
    uint32_t own = 2, hl;
    uint16_t L;
    uint64_t fee, vs;
    uint8_t how = 0, b[36];
    size_t paid[2];
    gz_outpoint_t sp;
    int jc, js, i;
    for (int locked = 0; locked < 2; locked++) {
        d2_member(own, !locked, 1);
        gz_xe_set_fee_cap(&X, 1000000);
        L = (uint16_t)(PLAN.n_nodes - 1u);
        jc = w_pay(GZ_PAYOUT_CHANNEL, 0);
        js = w_pay(GZ_PAYOUT_SPARE, 0);
        CHECK(jc >= 0 && js >= 0);
        if (jc < 0 || js < 0) return;
        CHECK(J1H.p[js].own_amount == 100000 && J1H.p[jc].own_amount == 100000);
        confirm_prefix(L);
        while (TIP < END - 11) block();
        CHECK(chain_try(PLAN.step[L].tx, PLAN.step[L].len, 1, &fee, &vs) == 1);
        block();
        hl = mined_at(PLAN.node[L].txid);
        CHECK(hl == END - 10);
        MARKET = 9900;
        WALLET_RATE = 10000;
        memcpy(MKT[0], J1H.p[jc].txid, 32);
        memcpy(MKT[1], J1H.p[js].txid, 32);
        NMKT = 2;
        while (TIP < END + 3) block();
        memcpy(sp.txid, PLAN.node[L].txid, 32);
        sp.vout = 1;
        op36(&sp, b);
        if (!locked) {
            CHECK(NBUMP == 2 && BUMPS[0].tip == END + 1 && BUMPS[1].tip == END + 1);
            CHECK(BUMPS[0].fee == 2337 && BUMPS[1].fee == 2337);
            CHECK(mined_at(J1H.p[jc].txid) == END + 2 && mined_at(J1H.p[js].txid) == END + 2);
            for (size_t k = 0; k < 2; k++) {
                i = tx_find(BUMPS[k].child_txid);
                CHECK(i >= 0 && T[i].height == END + 3 && T[i].n_in == 1 && T[i].outv[0] == 97663);
            }
            run_until_end(400);
            paid[0] = (size_t)jc;
            paid[1] = (size_t)js;
            CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE && ended_outputs(paid, 2, how, NULL) && NBUMP == 2);
            while (TIP < hl + 144) block();                                  /* the host's CSV opens: spent */
            i = spender(b);
            CHECK(i >= 0 && T[i].height == END + 2 && memcmp(T[i].txid, J1H.p[js].txid, 32) == 0);
        } else {
            CHECK(NBUMP == 0 && tx_find(J1H.p[js].txid) >= 0 && mined_at(J1H.p[js].txid) == 0);
            while (TIP < hl + 143) block();
            CHECK(tx_find(J1H.p[js].txid) >= 0 && mined_at(J1H.p[js].txid) == 0);   /* below the market all along */
            chain_force(&sp);                                                /* the host's CSV sweep */
            block();
            i = spender(b);
            CHECK(i >= 0 && T[i].height == hl + 144 && memcmp(T[i].txid, J1H.p[js].txid, 32) != 0);
        }
        MARKET = 0;
        NMKT = 0;
        WALLET_RATE = 0;
    }
}

/* B0-1 fix round 5 (revkp5a L3): the three branches of the refused-bid count at a load. (c) A 2,337 bid sent at
 * E + 1 (count 0); at 40 sat/vB the 9,387 bid is over the cap of 7,000 and asked at E + 2 with the same count (no
 * refusal between); a start at that cap; the 2,337 child refused for its fee at E + 3: counted, 1 (mutant
 * b0-1-ask-ge: the ask marked the bid counted, 0). (d) Five bids refused at E .. E + 4, the sixth (7,128) asked at
 * E + 5 with the count 5; the cap raised to 1,000,000 at E + 6 and 7,128 sent; a start; that bid refused at E + 7:
 * counted, 6 (mutant b0-1-load-keeps-counted: the loaded bump kept the ask's mark, 5). (e) As (d), the 7,128
 * child's signature tampered: at the load that child is dropped with all its bid state, the count, the mark and
 * the ask's latch (revkp5b L1, L2; mutants b0-1-drop-keeps-count, b0-1-drop-keeps-asked, b0-1-drop-keeps-counted);
 * untampered, the 7,128 bid and the count 5 are read back. */
static void test_b01_loadcount(void)
{
    gz_action_kind_t first[2];
    uint32_t own = 2;
    uint16_t L;
    int j;
    /* (c) */
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 7000);
    RESTART_CAP = 7000;
    RESTART_BUMP = 1;
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 10000;
    while (TIP < END + 1) block();
    CHECK(NBUMP == 1 && BUMPS[0].fee == 2337 && BUMPS[0].tip == END + 1);
    WALLET_RATE = 40000;
    block();
    CHECK(NBUMP == 2 && BUMPS[1].fee == 9387 && count_log("exit_spend_asked") == 1 && X.pst[j].bids_refused == 0);
    restart(first);
    CHECK(X.pst[j].bump_fee == 2337 && X.pst[j].bids_refused == 0 && !X.pst[j].bid_counted && X.pst[j].asked);
    REFUSE_AT_BASE = END;
    REFUSE_AT_P[3] = GZ_REFUSAL_FEE;
    block();
    CHECK(TIP == END + 3 && X.pst[j].bids_refused == 1 && count_log("exit_spend_asked") == 1);
    HOLD_ON = 0;
    /* (d), (e) */
    for (int tamper = 0; tamper < 2; tamper++) {
        d2_member(own, 1, 1);
        gz_xe_set_fee_cap(&X, 7000);
        RESTART_CAP = 1000000;
        confirm_prefix(L);
        memcpy(HOLD, J1H.p[j].txid, 32);
        HOLD_ON = 1;
        WALLET_RATE = 10000;
        REFUSE_AT_BASE = END;
        for (int k = 0; k < 5; k++) REFUSE_AT_P[k] = GZ_REFUSAL_FEE;
        while (TIP < END + 5) block();
        CHECK(NBUMP == 6 && count_log("exit_spend_asked") == 1 && X.pst[j].bids_refused == 5);
        gz_xe_set_fee_cap(&X, 1000000);
        block();
        CHECK(NBUMP == 7 && BUMPS[6].fee == 7128 && BUMPS[6].tip == END + 6 && first_bcast(BUMPS[6].child_txid) >= 0);
        if (!tamper) {
            restart(first);
            CHECK(X.pst[j].bump_fee == 7128 && X.pst[j].bids_refused == 5 && !X.pst[j].bid_counted && !X.pst[j].asked);
            REFUSE_AT_P[7] = GZ_REFUSAL_FEE;
            block();
            CHECK(TIP == END + 7 && X.pst[j].bids_refused == 6);
        } else {
            uint8_t *c;
            size_t cl = 0;
            int k = bump_rec();
            CHECK(k >= 0 && (c = rec_field((size_t)k, 21, &cl)) != NULL && cl > 72);
            if (k >= 0 && (c = rec_field((size_t)k, 21, &cl)) != NULL && cl > 72) {
                c[cl - 5] ^= 1;
                CHECK(reload_all() == GZ_OK && X.pst[j].child_len == 0 && X.pst[j].bump_fee == 0);
                CHECK(X.pst[j].bids_refused == 0 && !X.pst[j].bid_counted && !X.pst[j].asked);
                c[cl - 5] ^= 1;
                CHECK(reload_all() == GZ_OK && X.pst[j].child_len != 0 && X.pst[j].bump_fee == 7128);
                CHECK(X.pst[j].bids_refused == 5 && !X.pst[j].bid_counted && !X.pst[j].asked);
            }
        }
        HOLD_ON = 0;
    }
    WALLET_RATE = 0;
    RESTART_CAP = 0;
    RESTART_BUMP = 0;
}

/* B0-1 fix round 5 (revkp5b L1, L2): a start that drops the last child forgets its bid state with it. (a) Every
 * package refused for its fee from E: six bids, 2,337 .. 7,128 at E .. E + 5, then none (A = 6); the sixth's
 * child tampered, a start at E + 8: the payout bids anew from the estimate and climbs again, 2,337 .. 7,128 at
 * E + 8 .. E + 13, then stops at A (before: 2,337 once and never a climb, the old count kept). (b) Asked at 100
 * sat/vB at the default cap (E + 1), then 4,687 sent at 20 sat/vB, its child tampered, a start at 100 sat/vB: the
 * member is asked again (before: the ask's latch outlived the dropped bid, and no ask came). */
static void test_b01_drop_reset(void)
{
    static const uint64_t bids[] = { 2337, 2921, 3651, 4563, 5703, 7128 };
    gz_action_kind_t first[2];
    uint32_t own = 2;
    uint16_t L;
    uint8_t *c;
    size_t cl = 0;
    int j, k;
    /* (a) */
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    RESTART_CAP = 1000000;
    RESTART_BUMP = 1;
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    confirm_prefix(L);
    WALLET_RATE = 10000;
    REFUSE_PKG_UNTIL = END + 40;
    REFUSE_PKG_CLASS = GZ_REFUSAL_FEE;
    while (TIP < END + 8) block();
    CHECK(NBUMP == 6 && X.pst[j].bids_refused == 6);
    for (size_t b = 0; b < 6 && b < NBUMP; b++) CHECK(BUMPS[b].fee == bids[b] && BUMPS[b].tip == END + (uint32_t)b);
    k = bump_rec();
    CHECK(k >= 0 && (c = rec_field((size_t)k, 21, &cl)) != NULL && cl > 72);
    if (k < 0 || (c = rec_field((size_t)k, 21, &cl)) == NULL || cl <= 72) return;
    c[cl - 5] ^= 1;
    restart(first);
    while (TIP < END + 30) block();
    CHECK(NBUMP == 12 && X.pst[j].bids_refused == 6);
    for (size_t b = 6; b < 12 && b < NBUMP; b++)
        CHECK(BUMPS[b].fee == bids[b - 6] && BUMPS[b].tip == END + 2u + (uint32_t)b);
    REFUSE_PKG_UNTIL = 0;
    WALLET_RATE = 0;
    /* (b) */
    d2_member(own, 1, 1);
    RESTART_CAP = 0;
    confirm_prefix(L);
    memcpy(HOLD, J1H.p[j].txid, 32);
    HOLD_ON = 1;
    WALLET_RATE = 100000;
    while (TIP < END + 2) block();
    CHECK(NBUMP == 1 && count_log("exit_spend_asked") == 1);
    WALLET_RATE = 20000;
    block();
    CHECK(NBUMP == 2 && BUMPS[1].fee == 4687 && first_bcast(BUMPS[1].child_txid) >= 0 && !X.pst[j].asked);
    k = bump_rec();
    CHECK(k >= 0 && (c = rec_field((size_t)k, 21, &cl)) != NULL && cl > 72);
    if (k < 0 || (c = rec_field((size_t)k, 21, &cl)) == NULL || cl <= 72) return;
    c[cl - 5] ^= 1;
    WALLET_RATE = 100000;
    restart(first);
    block();
    block();
    CHECK(count_log("exit_spend_asked") == 2);
    HOLD_ON = 0;
    WALLET_RATE = 0;
    RESTART_BUMP = 0;
}

/* The spare payout's P2A anchor pinned (B0-1 fix round 5, revkp5b M1's probe; D-b012-27, D-b012-28): a 1,000-vB
 * TRUC child paying `pin` on it, the harness market at 9.9 sat/vB, the host's leaf transaction confirmed in block
 * E + hl_off (its CSV sweep valid from 144 blocks on), the fee cap `cap` (0 the default). The spare's bids in
 * bids[] (at most 16), how many; *kept the member's own-output child's output if the spare was mined (0 if not),
 * *swept 1 if the host's CSV sweep then took the spare output, *asks the asks logged. */
static size_t spare_pinned(uint64_t pin, uint64_t cap, int hl_off, uint64_t *bids, uint64_t *kept, int *swept,
                           size_t *asks)
{
    uint32_t own = 2, hl, stop;
    uint16_t L;
    uint64_t fee, vs;
    uint8_t b[36];
    int jc, js, i;
    size_t n = 0;
    *kept = 0;
    *swept = 0;
    *asks = 0;
    d2_member(own, 1, 1);
    if (cap) gz_xe_set_fee_cap(&X, cap);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    jc = w_pay(GZ_PAYOUT_CHANNEL, 0);
    js = w_pay(GZ_PAYOUT_SPARE, 0);
    CHECK(jc >= 0 && js >= 0);
    if (jc < 0 || js < 0) return 0;
    CHECK(J1H.p[js].own_amount == 100000 && PLAN.node[L].spare_csv == 144);
    confirm_prefix(L);
    while ((int64_t)TIP < (int64_t)END + hl_off - 1) block();
    CHECK(chain_try(PLAN.step[L].tx, PLAN.step[L].len, 1, &fee, &vs) == 1);
    block();
    hl = mined_at(PLAN.node[L].txid);
    CHECK((int64_t)hl == (int64_t)END + hl_off);
    MARKET = 9900;
    WALLET_RATE = 10000;
    memcpy(MKT[0], J1H.p[jc].txid, 32);
    memcpy(MKT[1], J1H.p[js].txid, 32);
    NMKT = 2;
    SPIN_ON = 1;
    SPIN_FEE = pin;
    memcpy(SPIN_TXID, J1H.p[js].txid, 32);
    stop = hl + 143 > END + 20 ? hl + 143 : END + 20;
    while (TIP < stop) block();
    for (size_t k = 0; k < NBUMP; k++) {
        if (memcmp(BUMPS[k].txid, J1H.p[js].txid, 32) != 0) continue;
        if (n < 16) bids[n++] = BUMPS[k].fee;
        i = tx_find(BUMPS[k].child_txid);
        if (i >= 0 && T[i].height > 0 && T[i].n_in == 1) *kept = T[i].outv[0];
    }
    *asks = count_log("exit_spend_asked");
    CHECK((*kept != 0) == (mined_at(J1H.p[js].txid) != 0));
    if (!mined_at(J1H.p[js].txid)) {
        op36(&J1H.p[js].spent, b);
        chain_force(&J1H.p[js].spent);                                       /* the host's CSV sweep */
        block();
        i = spender(b);
        *swept = i >= 0 && memcmp(T[i].txid, J1H.p[js].txid, 32) != 0;
    }
    SPIN_ON = 0;
    MARKET = 0;
    NMKT = 0;
    WALLET_RATE = 0;
    return n;
}

/* B0-1 fix round 5 (revkp5b M1; D-b012-27): the spare's climb is not stopped at A while the host's CSV is shut.
 * Pins of 7,100 and 8,000: the bids 2,337, 2,921, 3,651, 4,563, 5,703, 7,128 refused (six, A), then 8,910 evicts
 * the pin and the spare is mined: the member keeps 100,000 - 8,910 = 91,090 (round 4 stopped at 7,128 and the host's
 * sweep took 100,000). A pin of 9,500: 8,910 refused, then 9,999, the cap (a tenth of the output less one sat),
 * kept 90,001; the same at the default fee cap, its package 10,012 over it but sent unasked (D-b012-28: judged
 * against the spare the sweep would take). The residual (D-b012-26, D-b012-27): eviction needs the pin plus 111, so
 * a pin of 9,888 is the most 9,999 evicts (kept 90,001), and one of 9,889 needs 10,000, over the cap: 9,999 refused,
 * no more bids, and the host's sweep takes the spare (B0-1 follow-up, revkp6a L4: the exact edge). With the CSV open
 * already (the leaf transaction confirmed at E - 150), A stops the climb at 7,128 again (mutants
 * b0-1-spare-climb-a-stop, b0-1-spare-climb-no-csv). The CSV's edge (B0-1 follow-up, revkp6a L2), a pin of 9,500
 * refusing every bid to 8,910, one bid a tip from E: the leaf transaction at E - 136, the sweep valid from E + 8,
 * so the tip E + 6 still races and its seventh bid, 8,910, goes; E + 7 does not (mutant
 * b0-1-spare-racing-one-long: 9,999 at E + 7, mined; b0-1-spare-racing-one-short: six bids). At E - 137 the sweep
 * is valid from E + 7, and A stops the climb at E + 6 (six bids; b0-1-spare-racing-one-long: seven). */
static void test_b01_spare_pin(void)
{
    static const uint64_t climb[] = { 2337, 2921, 3651, 4563, 5703, 7128, 8910, 9999 };
    static const struct { uint64_t pin, cap; int hl; size_t n; uint64_t kept; } c[] = {
        { 7100, 1000000, -10, 7, 91090 }, { 8000, 1000000, -10, 7, 91090 }, { 9500, 1000000, -10, 8, 90001 },
        { 9500, 0, -10, 8, 90001 },       { 9888, 1000000, -10, 8, 90001 }, { 9889, 1000000, -10, 8, 0 },
        { 7100, 1000000, -150, 6, 0 },    { 9500, 1000000, -136, 7, 0 },    { 9500, 1000000, -137, 6, 0 },
    };
    for (size_t t = 0; t < sizeof c / sizeof c[0]; t++) {
        uint64_t bids[16], kept = 0;
        int swept = 0;
        size_t asks = 0, n = spare_pinned(c[t].pin, c[t].cap, c[t].hl, bids, &kept, &swept, &asks);
        CHECK(n == c[t].n && kept == c[t].kept && swept == (c[t].kept == 0) && asks == 0);
        for (size_t k = 0; k < n && k < 8; k++) CHECK(bids[k] == climb[k]);
    }
}

/* B0-1 fix round 5 (revkp5a L5, revkp5b L3; D-b012-28): the spare's bid over the fee cap. At a cap of 1,000 the
 * channel and spare payouts each need 2,337 (package 2,350): the stuck channel payout races nothing and is asked;
 * the spare races the host's CSV sweep, which would take all 100,000, so its bid goes unasked (FC-2), is mined,
 * and the member keeps 97,663 of it (mutant b0-1-spare-gain-zero: asked, and swept) */
static void test_b01_spare_cap(void)
{
    uint64_t bids[16], kept = 0;
    int swept = 0;
    size_t asks = 0, n = spare_pinned(0, 1000, -10, bids, &kept, &swept, &asks);
    CHECK(n == 1 && bids[0] == 2337 && kept == 97663 && !swept && asks == 1);
}

/* B0-1 follow-up (revkp6a L1, revkp6b L4): while racing the host's CSV the spare climbs only on a refusal for its
 * fee. The leaf transaction at E - 10, the estimate flat at 10 sat/vB, a market of 10.5 sat/vB, no pin: the spare's
 * 2,337 bid (10 sat/vB for the package) is taken at E + 1 and sits unmined; through E + 12 no other bid, none
 * refused. The market gone, it is mined and the member keeps 97,663 (mutant b0-1-spare-climb-no-refusal: 2,921 at
 * E + 2 and on, unasked, though nothing refused the first). */
static void test_b01_spare_slow(void)
{
    uint32_t own = 2;
    uint16_t L;
    uint64_t fee, vs, kept = 0;
    size_t n = 0;
    int jc, js, i;
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    jc = w_pay(GZ_PAYOUT_CHANNEL, 0);
    js = w_pay(GZ_PAYOUT_SPARE, 0);
    CHECK(jc >= 0 && js >= 0);
    if (jc < 0 || js < 0) return;
    CHECK(J1H.p[js].own_amount == 100000 && PLAN.node[L].spare_csv == 144);
    confirm_prefix(L);
    while (TIP < END - 11) block();
    CHECK(chain_try(PLAN.step[L].tx, PLAN.step[L].len, 1, &fee, &vs) == 1);
    block();
    CHECK(mined_at(PLAN.node[L].txid) == END - 10);
    MARKET = 10500;
    WALLET_RATE = 10000;
    memcpy(MKT[0], J1H.p[jc].txid, 32);
    memcpy(MKT[1], J1H.p[js].txid, 32);
    NMKT = 2;
    while (TIP < END + 12) block();
    for (size_t k = 0; k < NBUMP; k++) {
        if (memcmp(BUMPS[k].txid, J1H.p[js].txid, 32) != 0) continue;
        n++;
        CHECK(BUMPS[k].fee == 2337 && BUMPS[k].tip == END + 1 && first_bcast(BUMPS[k].child_txid) >= 0);
    }
    CHECK(n == 1 && mined_at(J1H.p[js].txid) == 0 && X.pst[js].bids_refused == 0 && !X.pst[js].bump_refused);
    MARKET = 0;
    NMKT = 0;
    while (TIP < END + 15) block();
    for (size_t k = 0; k < NBUMP; k++) {
        if (memcmp(BUMPS[k].txid, J1H.p[js].txid, 32) != 0) continue;
        i = tx_find(BUMPS[k].child_txid);
        if (i >= 0 && T[i].height > 0 && T[i].n_in == 1) kept = T[i].outv[0];
    }
    CHECK(mined_at(J1H.p[js].txid) != 0 && kept == 97663 && count_log("exit_spend_asked") == 0);
    WALLET_RATE = 0;
}

/* B0-1 follow-up (revkp6b L4): only the spare escapes A's stop while its CSV is shut. Every package refused for its
 * fee from E to E + 19, the leaf transaction at E - 10, at 10 sat/vB: the channel payout's bids 2,337 .. 7,128, one
 * a tip, stop at A (six); the spare's climb goes on to 9,999 (eight) (mutant b0-1-spare-racing-any-kind: the
 * channel payout climbs on, 8,910 at E + 6). */
static void test_b01_spare_race_chan(void)
{
    static const uint64_t climb[] = { 2337, 2921, 3651, 4563, 5703, 7128, 8910, 9999 };
    uint32_t own = 2;
    uint16_t L;
    uint64_t fee, vs;
    size_t nc = 0, ns = 0;
    int jc, js;
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    jc = w_pay(GZ_PAYOUT_CHANNEL, 0);
    js = w_pay(GZ_PAYOUT_SPARE, 0);
    CHECK(jc >= 0 && js >= 0);
    if (jc < 0 || js < 0) return;
    confirm_prefix(L);
    while (TIP < END - 11) block();
    CHECK(chain_try(PLAN.step[L].tx, PLAN.step[L].len, 1, &fee, &vs) == 1);
    block();
    CHECK(mined_at(PLAN.node[L].txid) == END - 10);
    WALLET_RATE = 10000;
    REFUSE_PKG_UNTIL = END + 20;
    REFUSE_PKG_CLASS = GZ_REFUSAL_FEE;
    while (TIP < END + 19) block();
    for (size_t k = 0; k < NBUMP; k++) {
        if (memcmp(BUMPS[k].txid, J1H.p[jc].txid, 32) == 0) {
            CHECK(nc < 8 && BUMPS[k].fee == climb[nc < 8 ? nc : 7]);
            nc++;
        } else if (memcmp(BUMPS[k].txid, J1H.p[js].txid, 32) == 0) {
            CHECK(ns < 8 && BUMPS[k].fee == climb[ns < 8 ? ns : 7]);
            ns++;
        }
    }
    CHECK(nc == 6 && X.pst[jc].bids_refused == 6 && ns == 8);
    REFUSE_PKG_UNTIL = 0;
    WALLET_RATE = 0;
}

/* The kickoff payout against the host's leaf transaction pinned by a 1,000-vB TRUC child paying `pin`, below a
 * market of `rate` sat/kvB, at fee cap `cap` (0: the default), b told when `owed` is not UINT64_MAX (KP 4 (a); B0-1
 * fix round 4 reverts round 3's D-b012-21, which bid at most 510 and waited). The anchor-only package is refused
 * for its fee at tip E; in that tip the payout with a child pricing the worst pin below the estimate, 17 +
 * ceil(rate x 1,167 / 1000) + 235 - 13, within 5.4's budget (50,127), replaces the host's package, unasked: its
 * package may be over the cap, but it rescues less than waiting could lose (FC-2). The bump's exit_spend records
 * that figure (field 14): 200,510 less b, b at most the channel payout, the spare never counted (`want_risk`). The
 * payout is mined in block E + 1 and the member keeps 200,510 less the bid; the host's leaf transaction can never
 * confirm (its input is spent), so neither its commitment nor the spare's 144-block CSV sweep exists (revkp4a H1's
 * attack: it would have waited, then confirmed its leaf transaction when it chose). */
static void b01_pinned(uint64_t pin, uint32_t rate, uint64_t cap, uint64_t owed, uint64_t want_bid, uint64_t want_risk)
{
    uint32_t own = 2;
    uint16_t L;
    uint64_t fee, vs;
    uint8_t how = 0, *v, b[36];
    size_t paid[1], len = 0;
    gz_outpoint_t o;
    int j, i, k;
    d2_member(own, 1, 1);
    if (cap) gz_xe_set_fee_cap(&X, cap);
    if (owed != UINT64_MAX) gz_xe_set_owed(&X, owed);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    RBF_ON = 1;
    PIN_FEE = pin;
    PIN_VS = 1000;
    WALLET_RATE = rate;
    confirm_prefix(L);
    CHECK(chain_try(PLAN.step[L].tx, PLAN.step[L].len, 1, &fee, &vs) == 1 && fee == 17 && vs == 167);
    CHECK((17 + pin) * 1000 < (uint64_t)rate * (vs + 1000));                  /* a pin below the market */
    memcpy(HOLD, PLAN.node[L].txid, 32);
    HOLD_ON = 1;                                                             /* the host's package: never mined */
    while (TIP < END) block();
    CHECK(want_bid == 17 + ((uint64_t)rate * 1167 + 999) / 1000 + 235 - 13 && want_bid <= 50127);
    CHECK(NBUMP == 1 && BUMPS[0].tip == END && BUMPS[0].fee == want_bid && BUMPS[0].amount == 200510);
    CHECK(memcmp(BUMPS[0].txid, J1H.p[j].txid, 32) == 0);
    CHECK(count_log("exit_spend_asked") == 0 && first_bcast(BUMPS[0].child_txid) >= 0);
    CHECK(tx_find(PLAN.node[L].txid) < 0 && tx_find(J1H.p[j].txid) >= 0);   /* the host's package replaced */
    k = bump_rec();
    CHECK(k >= 0 && (v = rec_field((size_t)k, 14, &len)) != NULL && len == 8 && gz_get_u64(v) == want_risk);
    block();
    CHECK(mined_at(J1H.p[j].txid) == END + 1);
    CHECK(chain_try(PLAN.step[L].tx, PLAN.step[L].len, 1, &fee, &vs) == 0);   /* the host's leaf transaction: never */
    HOLD_ON = 0;
    PIN_FEE = 0;
    run_until_end(400);
    i = tx_find(BUMPS[0].child_txid);
    CHECK(i >= 0 && T[i].height > 0 && T[i].n_in == 1 && T[i].outv[0] == 200510 - want_bid);   /* no wallet coin */
    paid[0] = (size_t)j;
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE && ended_outputs(paid, 1, how, NULL) && NBUMP == 1);
    while (TIP < END + 150) block();                                         /* past any spare CSV */
    memcpy(o.txid, PLAN.node[L].txid, 32);
    for (o.vout = 0; o.vout < 2; o.vout++) {                                 /* no commitment, no sweep: no outputs */
        op36(&o, b);
        CHECK(out_height(b) < 0);
    }
    RBF_ON = 0;
    WALLET_RATE = 0;
}

/* The host's leaf transaction in a mempool at E (KP 4 (a), exit.md 6.4 step 2; RD2-15f's
 * engine half, with the replacement rules of package RBF: B0-1 fix round, revkpb M2,
 * revkpa L4; fix round 4 reverts round 3's D-b012-21). (i) unbumped (17 sat), a mild
 * market: at tip E the kickoff payout with its anchor-only child replaces it, no
 * own-output child; the member ends with 200,510. (ii) pinned by a 1,000-vB TRUC child
 * paying 9,500 below a 10 sat/vB spike: the payout goes at tip E with an own-output child
 * pricing the worst pin, 17 + 11,670 + 235 - 13 = 11,909 (fix round 2, revkp2b L1), which
 * replaces the host's package (11,922 >= 9,517 + 235); the member keeps 188,601; the same
 * at the default fee cap, b = 30,000 told (what waiting could lose: 170,510, so sent
 * unasked); (v) pinned at 11,652, the most a pin below the market can pay, b = 150,000
 * (above the channel payout: 100,510 at risk): replaced by 11,909 at tip E. revkp4a H1's
 * market of 5 sat/vB with b = 30,000: 6,074, 194,436 kept, where round 3 waited and the
 * host could then take 70,000 and race the spare. revkp4b M1's 289-sat pin (0.25 sat/vB,
 * which froze round 3's member at any cap): replaced at tip E at 1 sat/vB (1,406, 199,104
 * kept) and at 20 sat/vB (23,579, 176,931 kept). 8.3 sat/vB: 9,926.
 * Locked (no bump port): its anchor-only package at E; pinned as in (ii), only that
 * package, refused every tip, and never a child (it holds no key). */
static void test_b01_conflict(void)
{
    uint32_t own = 2;
    uint16_t L;
    uint64_t fee, vs;
    uint8_t how = 0, child[32];
    size_t paid[2];
    int j, i;
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    j = w_kp();
    CHECK(j > 0);
    if (j <= 0) return;
    /* (i) */
    RBF_ON = 1;
    WALLET_RATE = 1000;
    confirm_prefix(L);
    CHECK(chain_try(PLAN.step[L].tx, PLAN.step[L].len, 1, &fee, &vs) == 1 && fee == 17);   /* the host's, in a mempool */
    memcpy(HOLD, PLAN.node[L].txid, 32);
    HOLD_ON = 1;                                                             /* not mined in this market */
    while (TIP < END) block();
    i = first_bcast(J1H.p[j].txid);
    w_child_txid((size_t)j, child);
    CHECK(i >= 0 && BC_TIP[i] == END && first_bcast(child) == i + 1 && NBUMP == 0);
    CHECK(tx_find(PLAN.node[L].txid) < 0);                                   /* replaced at tip E */
    run_until_end(400);
    CHECK(mined_at(J1H.p[j].txid) == END + 1 && NBUMP == 0);
    i = tx_find(J1H.p[j].txid);
    CHECK(i >= 0 && T[i].outv[J1H.p[j].own_index] == 200510);
    paid[0] = (size_t)j;
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE && ended_outputs(paid, 1, how, NULL));
    HOLD_ON = 0;
    /* (ii), (ii) at the default cap with b told, (v), revkp4a H1's market, revkp4b M1's pin at 1 and 20 sat/vB, 8.3 */
    b01_pinned(9500, 10000, 1000000, UINT64_MAX, 11909, 200510);
    b01_pinned(9500, 10000, 0, 30000, 11909, 170510);
    b01_pinned(11652, 10000, 0, 150000, 11909, 100510);
    b01_pinned(4000, 5000, 0, 30000, 6074, 170510);
    b01_pinned(272, 1000, 0, UINT64_MAX, 1406, 200510);
    b01_pinned(272, 20000, 0, UINT64_MAX, 23579, 200510);
    b01_pinned(9000, 8300, 0, UINT64_MAX, 9926, 200510);
    /* (iv) pinned at 12,000, above the estimate (12,017 over 1,167 vB, 10.3 sat/vB), at the default cap: at tip E
     * the anchor-only package and then the child of 11,909 are refused for their fee; at E + 1 the bid climbs past
     * the refused one whatever the estimate, 11,909 + 2,977 = 14,886 (its package 14,899 over the cap, sent: FC-2),
     * which replaces the host's (14,899 >= 12,017 + 235); the member keeps 185,624 (mutant b0-1-leaf-no-climb) */
    d2_member(own, 1, 1);
    RBF_ON = 1;
    PIN_FEE = 12000;
    PIN_VS = 1000;
    WALLET_RATE = 10000;
    confirm_prefix(L);
    CHECK(chain_try(PLAN.step[L].tx, PLAN.step[L].len, 1, &fee, &vs) == 1);
    memcpy(HOLD, PLAN.node[L].txid, 32);
    HOLD_ON = 1;
    while (TIP < END) block();
    CHECK(NBUMP == 1 && BUMPS[0].tip == END && BUMPS[0].fee == 11909);
    CHECK(tx_find(PLAN.node[L].txid) >= 0 && tx_find(J1H.p[j].txid) < 0);   /* refused: the host's package stays */
    block();
    CHECK(NBUMP == 2 && BUMPS[1].tip == END + 1 && BUMPS[1].fee == 14886 && count_log("exit_spend_asked") == 0);
    CHECK(tx_find(PLAN.node[L].txid) < 0 && tx_find(J1H.p[j].txid) >= 0);   /* the host's package replaced */
    HOLD_ON = 0;
    run_until_end(400);
    i = tx_find(BUMPS[1].child_txid);
    CHECK(i >= 0 && T[i].height > 0 && T[i].n_in == 1 && T[i].outv[0] == 185624);   /* 200,510 - 14,886 */
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE && NBUMP == 2);
    /* (iii) pinned at 90,000 in a 100 sat/vB spike, at the default cap: the bid stops at 5.4's budget, a quarter of
     * 200,510 (50,127); its package is over the cap and goes all the same, as it rescues less than the 200,510
     * waiting could lose (FC-2; mutant b0-1-leaf-cap-on-budget asks it); refused; nothing of the member's is
     * spent; when the host's leaf transaction confirms, the member is paid its channel and spare payouts, 100,000
     * each (mutant b0-1-leaf-no-budget) */
    d2_member(own, 1, 1);
    RBF_ON = 1;
    PIN_FEE = 90000;
    PIN_VS = 1000;
    WALLET_RATE = 100000;
    confirm_prefix(L);
    CHECK(chain_try(PLAN.step[L].tx, PLAN.step[L].len, 1, &fee, &vs) == 1);
    memcpy(HOLD, PLAN.node[L].txid, 32);
    HOLD_ON = 1;
    while (TIP < END + 5) block();
    CHECK(NBUMP == 1 && BUMPS[0].tip == END && BUMPS[0].fee == 50127 && count_log("exit_spend_asked") == 0);
    CHECK(first_bcast(BUMPS[0].child_txid) >= 0);                            /* sent, and refused */
    CHECK(tx_find(J1H.p[j].txid) < 0 && tx_find(BUMPS[0].child_txid) < 0);  /* nothing of the member's spent */
    CHECK(tx_find(PLAN.node[L].txid) >= 0);
    HOLD_ON = 0;                                                             /* the spike ends */
    PIN_FEE = 0;
    WALLET_RATE = 100;
    run_until_end(400);
    CHECK(mined_at(PLAN.node[L].txid) == END + 6);
    paid[0] = (size_t)w_pay(GZ_PAYOUT_CHANNEL, 0);
    paid[1] = (size_t)w_pay(GZ_PAYOUT_SPARE, 0);
    CHECK(J1H.p[paid[0]].own_amount == 100000 && J1H.p[paid[1]].own_amount == 100000);
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE && ended_outputs(paid, 2, how, NULL));
    CHECK(NBUMP == 1 && tx_find(J1H.p[j].txid) < 0);
    /* (vii) a cheap pin, 250 sat (the host's package 267 over 1,167 vB, 0.229 sat/vB) above a 0.2 sat/vB market:
     * the first bid prices the worst pin, 17 + ceil(200 x 1,167 / 1000) + 235 - 13 = 473 (its package 486 <
     * 267 + 235), refused for its fee at tip E; climbed at E + 1 to 473 + 118 = 591, which replaces the host's
     * package; the member keeps 199,919 (mutants b0-1-leaf-no-climb, b0-1-pin-ignored, b0-1-pin-no-leaf-vsize) */
    d2_member(own, 1, 1);
    RBF_ON = 1;
    PIN_FEE = 250;
    PIN_VS = 1000;
    WALLET_RATE = 200;
    confirm_prefix(L);
    CHECK(chain_try(PLAN.step[L].tx, PLAN.step[L].len, 1, &fee, &vs) == 1);
    memcpy(HOLD, PLAN.node[L].txid, 32);
    HOLD_ON = 1;
    while (TIP < END + 1) block();
    CHECK(NBUMP == 2 && BUMPS[0].tip == END && BUMPS[0].fee == 473 && BUMPS[1].tip == END + 1 && BUMPS[1].fee == 591);
    CHECK(tx_find(PLAN.node[L].txid) < 0 && tx_find(J1H.p[j].txid) >= 0);   /* replaced at E + 1 */
    HOLD_ON = 0;
    run_until_end(400);
    i = tx_find(BUMPS[1].child_txid);
    CHECK(i >= 0 && T[i].height > 0 && T[i].n_in == 1 && T[i].outv[0] == 199919 && NBUMP == 2);
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE);
    /* (viii) a pin of 100 sat (117 over 1,167 vB): the first bid, 473, replaces it at tip E; the member keeps
     * 200,037 */
    d2_member(own, 1, 1);
    RBF_ON = 1;
    PIN_FEE = 100;
    PIN_VS = 1000;
    WALLET_RATE = 200;
    confirm_prefix(L);
    CHECK(chain_try(PLAN.step[L].tx, PLAN.step[L].len, 1, &fee, &vs) == 1);
    memcpy(HOLD, PLAN.node[L].txid, 32);
    HOLD_ON = 1;
    while (TIP < END) block();
    CHECK(NBUMP == 1 && BUMPS[0].tip == END && BUMPS[0].fee == 473);
    CHECK(tx_find(PLAN.node[L].txid) < 0 && tx_find(J1H.p[j].txid) >= 0);
    HOLD_ON = 0;
    run_until_end(400);
    i = tx_find(BUMPS[0].child_txid);
    CHECK(i >= 0 && T[i].height > 0 && T[i].outv[0] == 200037 && NBUMP == 1);
    RBF_ON = 0;
    PIN_FEE = 0;
    WALLET_RATE = 0;
    /* The host's leaf kickoff stuck in a mempool against the member's depth-1 payout:
     * the budget is that payout's gain over the kickoff payout below it, 200,763 -
     * 200,510 = 253, not over the channel and spare payouts (763). */
    d2_member(own, 1, 1);
    gz_xe_set_fee_cap(&X, 1000000);
    {
        int j1 = w_pay(GZ_PAYOUT_TREE, (uint16_t)(L - 1u));
        uint64_t gain;
        CHECK(j1 > 0 && j1 != j);
        if (j1 > 0) {
            gain = J1H.p[j1].own_amount - J1H.p[j].own_amount;
            CHECK(J1H.p[j1].own_amount == 200763 && gain == 253);
            confirm_prefix((size_t)L - 1u);
            CHECK(chain_try(PLAN.step[L - 1].tx, PLAN.step[L - 1].len, 1, &fee, &vs) == 1);   /* the host's leaf kickoff */
            memcpy(HOLD, PLAN.node[L - 1].txid, 32);
            HOLD_ON = 1;
            while (TIP < END + 30) block();
            CHECK(NBUMP >= 1);
            for (size_t k = 0; k < NBUMP; k++)
                CHECK(memcmp(BUMPS[k].txid, J1H.p[j1].txid, 32) == 0 && BUMPS[k].fee <= gain);
            CHECK(NBUMP >= 1 && BUMPS[NBUMP - 1].fee == gain);
            CHECK(first_bcast(J1H.p[j].txid) < 0);                           /* the kickoff payout's input never existed */
            HOLD_ON = 0;
        }
    }
    /* A spender of the leaf kickoff's output that is not the leaf transaction: no budget (fail closed). */
    d2_member(own, 1, 1);
    confirm_prefix(L);
    {
        gz_outpoint_t o;
        input_op(&PLAN, L, &o);
        chain_force(&o);
        memcpy(HOLD, T[NT - 1].txid, 32);
        HOLD_ON = 1;
    }
    while (TIP < END + 3) block();
    CHECK(NBUMP == 0 && count_log("payout_conflict_kept") == 1);
    HOLD_ON = 0;
    /* Locked: the anchor-only package at E (it replaces an unbumped leaf transaction). */
    d2_member(own, 0, 1);
    confirm_prefix(L);
    CHECK(chain_try(PLAN.step[L].tx, PLAN.step[L].len, 1, &fee, &vs) == 1);
    memcpy(HOLD, PLAN.node[L].txid, 32);
    HOLD_ON = 1;
    while (TIP < END) block();
    {
        int i = first_bcast(J1H.p[j].txid);
        uint8_t child[32];
        w_child_txid((size_t)j, child);
        CHECK(i >= 0 && BC_TIP[i] == END && first_bcast(child) == i + 1 && NBUMP == 0);
    }
    HOLD_ON = 0;
    /* Locked and pinned as in (ii), past GZ_XE_CLIMB (fix round 2, mutant b0-1-locked-no-package):
     * the anchor-only package only, refused; no child is ever asked of a port it does not have;
     * nothing of the member's is spent and the host's package stays. */
    d2_member(own, 0, 1);
    RBF_ON = 1;
    PIN_FEE = 9500;
    PIN_VS = 1000;
    WALLET_RATE = 10000;
    confirm_prefix(L);
    CHECK(chain_try(PLAN.step[L].tx, PLAN.step[L].len, 1, &fee, &vs) == 1);
    memcpy(HOLD, PLAN.node[L].txid, 32);
    HOLD_ON = 1;
    while (TIP < END + 3) block();
    i = first_bcast(J1H.p[j].txid);
    CHECK(i >= 0 && BC_TIP[i] == END && NBUMP == 0);
    CHECK(tx_find(J1H.p[j].txid) < 0 && tx_find(PLAN.node[L].txid) >= 0);
    HOLD_ON = 0;
    RBF_ON = 0;
    PIN_FEE = 0;
}

/* Each rule switched off: no payouts held, no start and nothing sent; the
 * refusals of set_payouts; and the record's load checks. */
static void test_w1_rules(void)
{
    int refused = -1;
    d2_member(1, 1, 0);
    while (TIP < END + 3) block();
    CHECK(rec_at(GZ_XE_REC_STARTED, 0) < 0 && NBC == 0 && NPKG == 0);       /* no payouts: no start */
    /* set_payouts: twice, another factory, another member's, a host plan */
    d2_member(1, 1, 1);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_payouts(&X, &J1H, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_PAYOUTS && L.count == 0);
    d2_member(1, 1, 0);
    memcpy(J1H.scope, OTHER_SCOPE, 32);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_payouts(&X, &J1H, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_SCOPE && L.count == 0);
    memcpy(J1H.scope, SCOPE, 32);
    CHECK(j1_make(2) == GZ_XE_HELD_OK);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_payouts(&X, &J1H, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_PAYOUTS && L.count == 0);
    CHECK(!X.have_held);
    while (TIP < END + 1) block();
    CHECK(rec_at(GZ_XE_REC_STARTED, 0) < 0 && NBC == 0);
    /* the load: the record twice, another member's under the plan, after the start; a payout step
     * out of range, of another txid, or of the other kind */
    {
        size_t n;
        static uint8_t other[1u << 18];
        size_t no;
        lrec_t r[4];
        int kp, ks;
        CHECK(j1_make(2) == GZ_XE_HELD_OK);
        no = gz_xe_held_encode(&J1H, other, sizeof other);
        d2_member(1, 1, 1);
        while (TIP < END) block();
        kp = rec_at(GZ_XE_REC_PLAN, 0);
        CHECK(kp >= 0 && rec_at(GZ_XE_REC_PAYOUTS_HELD, 0) >= 0 && rec_at(GZ_XE_REC_STARTED, 0) >= 0);
        if (kp < 0) return;
        r[0] = jrec((size_t)kp);
        r[1] = jrec((size_t)rec_at(GZ_XE_REC_PAYOUTS_HELD, 0));
        r[2] = jrec((size_t)rec_at(GZ_XE_REC_STARTED, 0));
        CHECK(load_recs(r, 3) == GZ_OK && X.have_held && X.started);
        r[2] = r[1];
        CHECK(load_recs(r, 3) == GZ_ERR_CORRUPT);                            /* twice */
        r[1].data = other; r[1].len = no;
        CHECK(load_recs(r, 2) == GZ_ERR_CORRUPT);                            /* member 2's under member 1's plan */
        r[0] = r[1]; r[1] = jrec((size_t)kp);
        CHECK(load_recs(r, 2) == GZ_ERR_CORRUPT);                            /* the same, plan second */
        r[0] = jrec((size_t)kp);
        r[1] = jrec((size_t)rec_at(GZ_XE_REC_STARTED, 0));
        r[2] = jrec((size_t)rec_at(GZ_XE_REC_PAYOUTS_HELD, 0));
        CHECK(load_recs(r, 3) == GZ_ERR_CORRUPT);                            /* after the start */
        ks = -1;
        for (size_t k = 0; k < NJ && ks < 0; k++) {
            gz_bytes_t s = { JPOOL + J[k].off, J[k].len }, v;
            if (J[k].type == GZ_XE_REC_STEP && gz_rec_find(s, 10, &v) == 1 && v.data[0] == GZ_XE_KIND_DISTRIBUTION) ks = (int)k;
        }
        CHECK(ks >= 0);
        if (ks < 0) return;
        r[0] = jrec((size_t)kp);
        r[1] = jrec((size_t)rec_at(GZ_XE_REC_PAYOUTS_HELD, 0));
        r[2] = jrec((size_t)rec_at(GZ_XE_REC_STARTED, 0));
        r[3] = jrec((size_t)ks);
        CHECK(load_recs(r, 4) == GZ_OK && gz_xe_payout_state(&X, 0) == GZ_XE_ST_SENT);
        {
            static uint8_t bad[512];
            gz_bytes_t s = { JPOOL + J[ks].off, J[ks].len }, v;
            n = J[ks].len;
            CHECK(n <= sizeof bad);
            r[3].data = bad;
            memcpy(bad, s.data, n);
            CHECK(gz_rec_find(s, 2, &v) == 1);
            bad[(size_t)(v.data - s.data) + 1] = (uint8_t)J1H.n;             /* out of range */
            CHECK(load_recs(r, 4) == GZ_ERR_CORRUPT);
            bad[(size_t)(v.data - s.data) + 1] = 1;                          /* a payout's index, the distribution's kind */
            CHECK(load_recs(r, 4) == GZ_ERR_CORRUPT);
            memcpy(bad, s.data, n);
            CHECK(gz_rec_find(s, 4, &v) == 1);
            bad[(size_t)(v.data - s.data)] ^= 1;                             /* another txid */
            CHECK(load_recs(r, 4) == GZ_ERR_CORRUPT);
            memcpy(bad, s.data, n);
            CHECK(load_recs(r, 3) == GZ_OK);                                 /* control */
            r[1] = r[3];                                                     /* no payouts held */
            CHECK(load_recs(r, 3) == GZ_ERR_CORRUPT);
        }
    }
    {   /* a host plan holds none */
        gz_action_list_reset(&L);
        planned_host(4, NULL);
        build_d2(4);
        CHECK(j1_make(1) == GZ_XE_HELD_OK);
        gz_action_list_reset(&L);
        CHECK(gz_xe_set_payouts(&X, &J1H, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_PAYOUTS && L.count == 0);
    }
}

/* A crash after the payout was sent: the start sends it again first, and the exit ends as before. */
static void test_w1_restart(void)
{
    gz_action_kind_t first[2];
    uint8_t how = 0;
    size_t paid[1] = { 0 };
    d2_member(3, 1, 1);
    while (TIP < END) block();
    CHECK(gz_xe_payout_state(&X, 0) == GZ_XE_ST_SENT);
    DROP_BCAST = 1;                                                          /* it never reached the network */
    restart(first);
    CHECK(first[0] == GZ_ACTION_BROADCAST_PACKAGE && memcmp(FIRST_TXID, J1H.p[0].txid, 32) == 0);
    CHECK(X.have_held && X.started && gz_xe_payout_state(&X, 0) == GZ_XE_ST_SENT);
    run_until_end(400);
    CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION && ended_outputs(paid, 1, GZ_XE_END_DISTRIBUTION, NULL));
    CHECK(journal_pay(0, GZ_XE_ST_SENT, NULL) == 1 && journal_pay(0, GZ_XE_ST_BURIED, NULL) == 1);
}

/* The first bid and each later one (W2): from the competitor's fee plus the incremental
 * relay fee on the package, a quarter more a tip, never above the gain. */
static uint64_t w_first_bid(size_t j, uint64_t in_amount, uint64_t cfee, uint64_t gain)
{
    uint64_t pfee, pv, need, bid;
    w_fee(J1H.p[j].tx, J1H.p[j].len, in_amount, &pfee, &pv);
    need = cfee + ((pv + GZ_XE_CHILD_VSIZE) * GZ_XE_INCR_RELAY + 999u) / 1000u;
    bid = need > pfee ? need - pfee : 1u;
    return bid > gain ? gain : bid;
}

/* A quarter more, and at least the incremental relay fee on the child's 111 vB (revkpa L2). */
static uint64_t w_next_bid(uint64_t prev, uint64_t gain)
{
    uint64_t up = prev + (prev / 4u > 111u ? prev / 4u : 111u);
    return up > gain ? gain : up;
}

/* RD2-6's engine half: the host's commitment of the channel output in a mempool only:
 * the channel payout and a child on the member's own output, its fee climbing to the
 * gain (the payout less what the host's commitment pays the member) and no further. */
static void test_w2_channel(void)
{
    uint32_t own = 1;
    uint16_t L;
    int jc, js;
    uint64_t pfee, pv, first, gain, owed;
    gz_outpoint_t chan;
    uint8_t how = 0, forced[32];
    size_t paid[1];
    d2_member(own, 1, 1);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    confirm_prefix((size_t)L + 1u);                                          /* the leaf transaction on chain */
    jc = w_pay(GZ_PAYOUT_CHANNEL, 0);
    js = w_pay(GZ_PAYOUT_SPARE, 0);
    CHECK(jc >= 0 && js >= 0);
    if (jc < 0 || js < 0) return;
    memcpy(chan.txid, PLAN.node[L].txid, 32);
    chan.vout = 0;
    chain_force(&chan);                                                      /* the host's commitment */
    memcpy(forced, T[NT - 1].txid, 32);
    memcpy(HOLD, forced, 32);
    HOLD_ON = 1;                                                             /* in a mempool only */
    w_fee(J1H.p[jc].tx, J1H.p[jc].len, PLAN.node[L].chan_amount, &pfee, &pv);
    first = w_first_bid((size_t)jc, PLAN.node[L].chan_amount, 0, UINT64_MAX);
    CHECK(first >= 1 && first * 4u < J1H.p[jc].own_amount);
    owed = J1H.p[jc].own_amount - (first * 5u) / 2u;                         /* the gain: 2.5 first bids */
    gain = J1H.p[jc].own_amount - owed;
    gz_xe_set_owed(&X, owed);
    while (TIP < END) block();
    CHECK(NBUMP == 1 && BUMPS[0].tip == END && memcmp(BUMPS[0].txid, J1H.p[jc].txid, 32) == 0);
    CHECK(BUMPS[0].vout == J1H.p[jc].own_index && BUMPS[0].amount == J1H.p[jc].own_amount && BUMPS[0].fee == first);
    CHECK(first_bcast(J1H.p[jc].txid) >= 0 && first_bcast(BUMPS[0].child_txid) == first_bcast(J1H.p[jc].txid) + 1);
    CHECK(journal_pay((size_t)jc, GZ_XE_ST_SENT, NULL) == 1);
    for (int t = 0; t < 8; t++) block();
    CHECK(NBUMP == 9);
    for (size_t k = 1; k < NBUMP; k++) {
        CHECK(BUMPS[k].tip == END + k && memcmp(BUMPS[k].txid, J1H.p[jc].txid, 32) == 0);
        CHECK(BUMPS[k].fee == w_next_bid(BUMPS[k - 1].fee, gain) && BUMPS[k].fee <= gain);
    }
    CHECK(BUMPS[NBUMP - 1].fee == gain && gain < J1H.p[jc].own_amount - 330u);   /* capped at the gain */
    for (size_t k = 0; k < NBUMP; k++) CHECK(memcmp(BUMPS[k].txid, J1H.p[js].txid, 32) != 0);   /* never the spare */
    CHECK(first_bcast(J1H.p[js].txid) >= 0);                                 /* the spare paid alongside */
    /* the commitment confirms: the channel output went to the host; the spare received */
    HOLD_ON = 0;
    run_until_end(400);
    CHECK(ended(&how) && how == GZ_XE_END_MIXED);
    paid[0] = (size_t)js;
    CHECK(ended_outputs(paid, 1, GZ_XE_END_PAID_AT_END_DATE, NULL));
    CHECK(tx_find(J1H.p[jc].txid) < 0 || T[tx_find(J1H.p[jc].txid)].height == 0);
    /* the gain 0 (the commitment pays the member as much): nothing sent, said once */
    d2_member(own, 1, 1);
    confirm_prefix((size_t)L + 1u);
    chain_force(&chan);
    memcpy(HOLD, T[NT - 1].txid, 32);
    HOLD_ON = 1;
    gz_xe_set_owed(&X, J1H.p[jc].own_amount);
    while (TIP < END + 4) block();
    CHECK(NBUMP == 0 && first_bcast(J1H.p[jc].txid) < 0 && count_log("payout_conflict_kept") == 1);
    CHECK(first_bcast(J1H.p[js].txid) >= 0);
    HOLD_ON = 0;
}

/* qr193 M1: what the host's commitment pays the member unknown (gz_xe_set_owed never
 * called, or not again after a start: memory only): no budget, nothing sent on the
 * channel conflict, said once; the spare still paid. */
static void test_w2_owed_unknown(void)
{
    uint16_t L;
    int jc, js;
    gz_outpoint_t chan;
    gz_action_kind_t first[2];
    for (int restarted = 0; restarted < 2; restarted++) {
        d2_member(1, 1, 1);
        L = (uint16_t)(PLAN.n_nodes - 1u);
        confirm_prefix((size_t)L + 1u);
        jc = w_pay(GZ_PAYOUT_CHANNEL, 0);
        js = w_pay(GZ_PAYOUT_SPARE, 0);
        CHECK(jc >= 0 && js >= 0);
        if (jc < 0 || js < 0) return;
        memcpy(chan.txid, PLAN.node[L].txid, 32);
        chan.vout = 0;
        chain_force(&chan);
        memcpy(HOLD, T[NT - 1].txid, 32);
        HOLD_ON = 1;
        if (restarted) {
            gz_xe_port_t port = { fake_sweep, port_rate, NULL, fake_bump, fake_child_verify, NULL, NULL };
            gz_xe_set_owed(&X, 0);                       /* known before the crash ... */
            restart(first);                              /* ... not after it */
            X.port = port;
        }
        while (TIP < END + 4) block();
        CHECK(NBUMP == 0 && first_bcast(J1H.p[jc].txid) < 0 && count_log("payout_conflict_kept") == 1);
        CHECK(journal_pay((size_t)jc, GZ_XE_ST_SENT, NULL) == 0 && first_bcast(J1H.p[js].txid) >= 0);
        /* told now: the bids start */
        gz_xe_set_owed(&X, 0);
        block();
        CHECK(NBUMP == 1 && first_bcast(J1H.p[jc].txid) >= 0);
        HOLD_ON = 0;
    }
}

/* The distribution against the root kickoff in a mempool: the gain is the distribution
 * less what the member gets below the root kickoff (the next payout down). Once the
 * kickoff is gone, the distribution goes through. */
static void test_w2_distribution_at(uint32_t rate)
{
    uint32_t own = 1;
    uint64_t fee, vs, cfee, cv, gain, below, mine;
    uint16_t L;
    uint8_t how = 0;
    size_t paid[1] = { 0 };
    int jb;
    D2_RATE = rate;
    d2_member(own, 1, 1);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    while (TIP < END - 2) block();
    CHECK(chain_try(PLAN.step[0].tx, PLAN.step[0].len, 1, &fee, &vs) == 1);
    memcpy(HOLD, PLAN.node[0].txid, 32);
    HOLD_ON = 1;
    w_fee(PLAN.step[0].tx, PLAN.step[0].len, PLAN.node[0].in_amount, &cfee, &cv);
    if (L > 1) { jb = w_pay(GZ_PAYOUT_TREE, 1); CHECK(jb > 0); below = jb > 0 ? J1H.p[jb].own_amount : 0; }
    else below = J1H.p[w_pay(GZ_PAYOUT_CHANNEL, 0)].own_amount + J1H.p[w_pay(GZ_PAYOUT_SPARE, 0)].own_amount;
    mine = J1H.p[0].own_amount;
    gain = mine > below ? mine - below : 0;
    while (TIP < END + 2) block();
    if (gain == 0) {
        CHECK(NBUMP == 0 && count_log("payout_conflict_kept") == 1);
    } else {
        CHECK(NBUMP == 3 && BUMPS[0].tip == END && BUMPS[0].fee == w_first_bid(0, FUND_AMT, cfee, gain));
        CHECK(BUMPS[1].fee == w_next_bid(BUMPS[0].fee, gain) && BUMPS[2].fee == w_next_bid(BUMPS[1].fee, gain));
        for (size_t k = 0; k < NBUMP; k++) CHECK(BUMPS[k].fee <= gain && memcmp(BUMPS[k].txid, J1H.p[0].txid, 32) == 0);
    }
    if (rate) CHECK(gain > 0 && BUMPS[0].fee < gain);   /* the first bid below the gain: the competitor's fee counts */
    printf("w2 distribution: mine %llu below %llu gain %llu competitor fee %llu\n", (unsigned long long)mine,
           (unsigned long long)below, (unsigned long long)gain, (unsigned long long)cfee);
    /* the kickoff dropped from the mempool: the distribution is received */
    HOLD_ON = 0;
    chain_vanish(PLAN.node[0].txid);
    run_until_end(400);
    CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION && ended_outputs(paid, 1, GZ_XE_END_DISTRIBUTION, NULL));
    CHECK(tx_find(PLAN.node[0].txid) < 0);
    D2_RATE = 0;
}

/* At the T1 terms' 0.1 sat/vB the gain (one tree transaction's fee) caps the first bid;
 * at 50 sat/vB the first bid is the competitor's fee plus the relay increment, below it. */
static void test_w2_distribution(void)
{
    test_w2_distribution_at(0);
    D2_RATE = 50000;
    test_w2_distribution_at(50000);
}

/* The spare is never bumped: a host spend of it in a mempool waits; once buried, it
 * ends the spare's part, and the channel payout is what was received. */
static void test_w2_spare(void)
{
    uint16_t L;
    int jc, js;
    gz_outpoint_t sp;
    uint8_t how = 0;
    size_t paid[1];
    d2_member(0, 1, 1);
    L = (uint16_t)(PLAN.n_nodes - 1u);
    confirm_prefix((size_t)L + 1u);
    jc = w_pay(GZ_PAYOUT_CHANNEL, 0);
    js = w_pay(GZ_PAYOUT_SPARE, 0);
    CHECK(jc >= 0 && js >= 0);
    if (jc < 0 || js < 0) return;
    memcpy(sp.txid, PLAN.node[L].txid, 32);
    sp.vout = 1;
    chain_force(&sp);
    memcpy(HOLD, T[NT - 1].txid, 32);
    HOLD_ON = 1;
    while (TIP < END + 3) block();
    CHECK(NBUMP == 0 && first_bcast(J1H.p[js].txid) < 0 && first_bcast(J1H.p[jc].txid) >= 0);
    CHECK(!ended(NULL));                                                     /* waits for the host's spend */
    HOLD_ON = 0;
    run_until_end(400);
    paid[0] = (size_t)jc;
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE && ended_outputs(paid, 1, GZ_XE_END_PAID_AT_END_DATE, NULL));
}

/* The port's child is checked: failed, another output spent, or a sat short:
 * nothing sent, counted; and with no bump port, nothing sent, said once. */
static void test_w2_port(void)
{
    for (int mode = 0; mode <= 4; mode++) {
        uint16_t L;
        int jc;
        gz_outpoint_t chan;
        d2_member(1, mode != 4, 1);
        L = (uint16_t)(PLAN.n_nodes - 1u);
        confirm_prefix((size_t)L + 1u);
        jc = w_pay(GZ_PAYOUT_CHANNEL, 0);
        CHECK(jc >= 0);
        if (jc < 0) return;
        memcpy(chan.txid, PLAN.node[L].txid, 32);
        chan.vout = 0;
        chain_force(&chan);
        memcpy(HOLD, T[NT - 1].txid, 32);
        HOLD_ON = 1;
        BUMP_MODE = mode == 4 ? 0 : mode;
        gz_xe_set_owed(&X, 0);
        while (TIP < END + 2) block();
        if (mode == 0) {
            CHECK(NBUMP == 3 && first_bcast(J1H.p[jc].txid) >= 0 && X.port_refused == 0);
        } else if (mode < 4) {
            CHECK(NBUMP == 3 && first_bcast(J1H.p[jc].txid) < 0 && X.port_refused == 3);
            CHECK(journal_pay((size_t)jc, GZ_XE_ST_SENT, NULL) == 0);
        } else {
            CHECK(NBUMP == 0 && first_bcast(J1H.p[jc].txid) < 0 && count_log("payout_conflict_kept") == 1);
        }
        HOLD_ON = 0;
    }
}

/* ==== rev2nd193 scratch tests (review only) ==== */
/* F-A: an unknown spender of the funding output (a co-signed close) in a mempool at E:
 * the competitor's payment to the member is unknown, so the budget must be 0 (fail
 * closed, as qr193 M1 for the channel). */
static void rv_unknown_competitor(void)
{
    uint64_t maxfee = 0;
    d2_member(1, 1, 1);
    while (TIP < END - 2) block();
    chain_force(&FUND);
    memcpy(HOLD, T[NT - 1].txid, 32);
    HOLD_ON = 1;
    while (TIP < END + 40) block();
    for (size_t k = 0; k < NBUMP; k++) if (BUMPS[k].fee > maxfee) maxfee = BUMPS[k].fee;
    printf("rv F-A: distribution own %llu, bids %zu, highest bid %llu\n", (unsigned long long)J1H.p[0].own_amount,
           (size_t)NBUMP, (unsigned long long)maxfee);
    CHECK(NBUMP == 0);                                   /* expected: nothing bid against an unknown competitor */
    HOLD_ON = 0;
}

static gz_status_t rv_reload(void)
{
    gz_xe_port_t port = { fake_sweep, port_rate, NULL, NULL, NULL, NULL, NULL };
    CHECK(gz_xe_init(&X, SCOPE, &port) == GZ_OK);
    for (size_t i = 0; i < NJ; i++) {
        gz_record_t r;
        gz_status_t st;
        r.type = J[i].type;
        r.bytes.data = JPOOL + J[i].off;
        r.bytes.len = J[i].len;
        if ((st = gz_xe_load(&X, &r, J[i].batch)) != GZ_OK) return st;
    }
    return GZ_OK;
}

/* F-B: payouts held after a leave-alone started: accepted at run time, refused at load. */
static void rv_held_after_start(void)
{
    int refused = -1;
    gz_status_t st;
    d2_member(1, 1, 0);
    begin(GZ_XE_WHY_USER);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_payouts(&X, &J1H, &L, &refused) == GZ_OK);
    printf("rv F-B: set_payouts after start: refused %d\n", refused);
    if (refused == 0) { submit(); deliver_results(); settle(); }
    st = rv_reload();
    printf("rv F-B: reload status %d\n", (int)st);
    CHECK(refused != 0 || st == GZ_OK);                  /* run time and load must agree */
}

/* F-C: a plan saved again after the payouts are held, not the held set's path. */
static void rv_plan_after_held(void)
{
    int refused = -1;
    gz_status_t st;
    gz_xe_plan_t p2;
    gz_xe_tree_in_t in;
    d2_member(1, 1, 1);
    in = tin(); in.d2 = 1; in.has_channel = 1; in.balance_sat = 100000;
    CHECK(gz_xe_plan_member(&in, 2, MEM[2], &p2) == GZ_XE_PLAN_OK);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_plan(&X, &p2, &L, &refused) == GZ_OK);
    printf("rv F-C: set_plan of another path after held: refused %d\n", refused);
    if (refused == 0) { submit(); deliver_results(); settle(); }
    st = rv_reload();
    printf("rv F-C: reload status %d\n", (int)st);
    CHECK(refused != 0 || st == GZ_OK);
}

/* F-D: host-gone D2-5 (path down to the leaf kickoff on chain), the member leaves alone
 * long before E: DESIGN-2-BUILD 4.1 W1 / mutant 22 (rev158a L-1): the leaf transaction no
 * earlier than E - S_spare + B. */
static void rv_leaf_early(void)
{
    uint16_t Lf;
    int i;
    uint32_t limit;
    d2_member(2, 1, 1);
    Lf = (uint16_t)(PLAN.n_nodes - 1u);
    confirm_prefix(Lf);
    begin(GZ_XE_WHY_USER);
    limit = END - PLAN.node[Lf].spare_csv + PLAN.c.B;
    while (TIP < limit) block();
    i = first_bcast(PLAN.node[Lf].txid);
    printf("rv F-D: spare_csv %u B %u limit %u; leaf first sent at %d (TIP0 %u)\n", PLAN.node[Lf].spare_csv, PLAN.c.B,
           limit, i >= 0 ? (int)BC_TIP[i] : -1, (unsigned)TIP0);
    CHECK(i < 0 || BC_TIP[i] >= limit);
}

/* F-E: the member's own distribution, confirmed, is journaled as spend_seen S8 (unexplained). */
static void rv_own_payout_s8(void)
{
    uint8_t how = 0;
    size_t n8 = 0;
    d2_member(1, 1, 1);
    while (TIP < END) block();
    run_until_end(400);
    CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION);
    for (size_t k = 0; k < NJ; k++) {
        gz_bytes_t s = { JPOOL + J[k].off, J[k].len }, v;
        if (J[k].type != GZ_XE_REC_SEEN) continue;
        if (gz_rec_find(s, 4, &v) == 1 && v.len == 32 && memcmp(v.data, J1H.p[0].txid, 32) == 0
            && gz_rec_find(s, 6, &v) == 1 && v.len == 1 && v.data[0] == GZ_XE_S8) n8++;
    }
    printf("rv F-E: own distribution journaled S8 %zu times\n", n8);
    CHECK(n8 == 0);
}

/* ==== rev2nd193 fix round: the outcomes behind the reviewer's tests ==== */
/* M2: a refused plan or payouts leave the engine as it was; the held path's own plan is
 * still accepted after the payouts are held. */
static void fx_refusals_keep_state(void)
{
    int refused = -1;
    gz_xe_plan_t p2;
    gz_xe_tree_in_t in;
    uint8_t member0;
    d2_member(1, 1, 1);
    in = tin(); in.d2 = 1; in.has_channel = 1; in.balance_sat = 100000;
    CHECK(gz_xe_plan_member(&in, 2, MEM[2], &p2) == GZ_XE_PLAN_OK);
    member0 = (uint8_t)X.plan.member;
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_plan(&X, &p2, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_PAYOUTS);
    CHECK(L.count == 0 && X.plan.member == member0 && memcmp(X.plan.node[X.plan.n_nodes - 1].txid,
                                                         PLAN.node[PLAN.n_nodes - 1].txid, 32) == 0);
    gz_action_list_reset(&L);
    CHECK(gz_xe_begin(&X, &p2, GZ_XE_WHY_USER, 0, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_PAYOUTS);
    CHECK(L.count == 0 && !X.started && X.plan.member == member0);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_plan(&X, &PLAN, &L, &refused) == GZ_OK && refused == 0 && L.count == 1);   /* its own path: kept */
    submit(); deliver_results(); settle();
    CHECK(rv_reload() == GZ_OK && X.have_held && X.plan.member == member0);

    d2_member(1, 1, 0);
    begin(GZ_XE_WHY_USER);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_payouts(&X, &J1H, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_STARTED);
    CHECK(L.count == 0 && !X.have_held);
    CHECK(rv_reload() == GZ_OK && !X.have_held && X.started);
}

/* M3, exactly: the leaf transaction is first sent at E - S_spare + B, not a block
 * before; noted once; then at E both leaf payouts pay the member, the spare included. */
static void fx_leaf_wait_exact(void)
{
    uint16_t Lf;
    uint32_t limit;
    uint8_t how = 0;
    int i, jc, js;
    d2_member(2, 1, 1);
    Lf = (uint16_t)(PLAN.n_nodes - 1u);
    confirm_prefix(Lf);
    begin(GZ_XE_WHY_USER);
    limit = END - PLAN.node[Lf].spare_csv + PLAN.c.B;
    CHECK(TIP + 10u < limit);
    while (TIP < limit - 1u) block();
    CHECK(first_bcast(PLAN.node[Lf].txid) < 0 && has_log("exit_leaf_wait_spare"));
    block();
    i = first_bcast(PLAN.node[Lf].txid);
    CHECK(i >= 0 && BC_TIP[i] == limit);
    while (TIP < END) block();
    run_until_end(400);
    CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE);
    jc = w_pay(GZ_PAYOUT_CHANNEL, 0);
    js = w_pay(GZ_PAYOUT_SPARE, 0);
    CHECK(jc >= 0 && js >= 0);
    if (jc >= 0 && js >= 0) {
        int a = tx_find(J1H.p[jc].txid), b = tx_find(J1H.p[js].txid);
        CHECK(a >= 0 && T[a].height > END && T[a].outv[J1H.p[jc].own_index] == J1H.p[jc].own_amount);
        CHECK(b >= 0 && T[b].height > END && T[b].outv[J1H.p[js].own_index] == J1H.p[js].own_amount);
        for (uint32_t q = 0; q < J1PS.n; q++)                        /* the spare's own entry, to the sat */
            if (J1PS.p[q].kind == GZ_PAYOUT_SPARE && memcmp(J1PS.p[q].spent_txid, PLAN.node[Lf].txid, 32) == 0)
                CHECK(J1H.p[js].own_amount == gz_payout_amount(&J1PS, &J1PS.p[q], 2) && J1H.p[js].own_amount > 0);
    }
}

/* L1: the member's own distribution is journaled S1, once. */
static void fx_own_payout_s1(void)
{
    size_t n1 = 0;
    d2_member(1, 1, 1);
    while (TIP < END) block();
    run_until_end(400);
    for (size_t k = 0; k < NJ; k++) {
        gz_bytes_t s = { JPOOL + J[k].off, J[k].len }, v;
        if (J[k].type != GZ_XE_REC_SEEN) continue;
        if (gz_rec_find(s, 4, &v) == 1 && v.len == 32 && memcmp(v.data, J1H.p[0].txid, 32) == 0
            && gz_rec_find(s, 6, &v) == 1 && v.len == 1 && v.data[0] == GZ_XE_S1) n1++;
    }
    CHECK(n1 == 1);
}

/* ---- W3: the locked watcher runs W1 from the bundle (DESIGN-2-BUILD 4.1) ----
 * The unlocked node holds member `own`'s plan and payouts in its journal and
 * writes them to the bundle. Then the wallet locks: the journal, the engine's
 * memory and every key are out of reach. The watcher loads the bundle's entry
 * into a fresh engine whose port signs nothing, and runs RD2-1's engine half:
 * nothing before E, the distribution at E with its anchor-only child, buried;
 * the member's output holds exactly its payout amount. */
static uint8_t W3E[1u << 18], W3C[1u << 19], W3H[1u << 18], W3POOL[1u << 20], W3R[1u << 18];

/* 1 when `needle` (32 bytes) appears anywhere in buf. */
static int has_bytes(const uint8_t *buf, size_t len, const uint8_t needle[32])
{
    for (size_t k = 0; k + 32 <= len; k++)
        if (memcmp(buf + k, needle, 32) == 0) return 1;
    return 0;
}
static jrec_t W3J[64];
static size_t W3NJ, W3USED;
static size_t W3EL, W3CL;

/* The unlocked node's side: the bundle's contents from the journal's records. */
static void w3_bundle(uint32_t own)
{
    int kp, kh;
    gz_bytes_t pr, hr, e;
    d2_member(own, 1, 1);
    kp = rec_at(GZ_XE_REC_PLAN, 0);
    kh = rec_at(GZ_XE_REC_PAYOUTS_HELD, 0);
    CHECK(kp >= 0 && kh >= 0);
    if (kp < 0 || kh < 0) return;
    pr.data = JPOOL + J[kp].off; pr.len = J[kp].len;
    hr.data = JPOOL + J[kh].off; hr.len = J[kh].len;
    CHECK(gz_xb_entry(SCOPE, pr, hr, W3E, sizeof W3E, &W3EL) == GZ_XB_OK);
    e.data = W3E; e.len = W3EL;
    CHECK(gz_xb_contents(&e, 1, W3C, sizeof W3C, &W3CL) == GZ_XB_OK);
    /* storage-encryption.md 8.7.2: never a lobby id (rev207b M-2): the journal's records hold the scope, the
     * bundle's contents nowhere; its local number is the funding outpoint's */
    {
        uint8_t local[32];
        CHECK(has_bytes(pr.data, pr.len, SCOPE) && has_bytes(hr.data, hr.len, SCOPE));
        CHECK(!has_bytes(W3C, W3CL, SCOPE));
        CHECK(gz_xb_local_id(pr, local) && has_bytes(W3C, W3CL, local) && memcmp(local, SCOPE, 32) != 0);
        {
            gz_bytes_t f;
            CHECK(gz_rec_find(pr, 4, &f) == 1 && f.len == 36 && memcmp(local + 4, f.data + 4, 28) == 0);
            for (size_t k = 0; k < 4 && f.len == 36; k++) CHECK(local[k] == (uint8_t)(f.data[k] ^ f.data[32 + k]));
        }
    }
    /* the journal as the unlocked node left it */
    CHECK(NJ <= 64 && JUSED <= sizeof W3POOL);
    W3NJ = NJ; W3USED = JUSED;
    memcpy(W3J, J, NJ * sizeof J[0]);
    memcpy(W3POOL, JPOOL, JUSED);
}

/* The lock: nothing of the node's is left; the watcher's engine from the bundle alone. */
static gz_xb_err_t w3_lock(void)
{
    static const gz_xe_port_t locked = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };   /* signs nothing */
    gz_bytes_t c = { W3C, W3CL }, e;
    gz_xb_err_t r;
    int more = 1;
    NJ = 0; JUSED = 0; NW = 0; NPEND = 0; NBC = 0; NPKG = 0; NPLAIN = 0; NBUMP = 0; NLOG = 0;
    memset(&X, 0xa5, sizeof X);
    CHECK(gz_xb_contents_get(c, 0, &e) == 1 && e.len == W3EL);
    CHECK(gz_xb_contents_get(c, 1, &e) == 0);
    CHECK(gz_xb_contents_get(c, 0, &e) == 1);
    r = gz_xb_load(&X, &locked, e);
    if (r != GZ_XB_OK) return r;
    CHECK(gz_runner_init(&RUN, RSLOTS, sizeof RSLOTS / sizeof RSLOTS[0], RBYTES, sizeof RBYTES, ++INC, exec, NULL) == GZ_OK);
    gz_action_list_reset(&L);
    CHECK(gz_xe_resume(&X, &L, &more) == GZ_OK && more == 0);
    submit();
    deliver_results();
    tip_events();
    return GZ_XB_OK;
}

static void test_w3_locked(void)
{
    for (uint32_t own = 0; own < 4; own++) {
        uint8_t how = 0, child[32];
        uint32_t why = 0, tip = 0;
        int i;
        w3_bundle(own);
        CHECK(w3_lock() == GZ_XB_OK);
        CHECK(X.have_plan && !X.plan.host && X.plan.member == own);
        CHECK(memcmp(X.scope, SCOPE, 32) != 0);                              /* the watcher never learns the lobby id */
        while (TIP < END - 1) block();
        CHECK(NBC == 0 && NPKG == 0 && rec_at(GZ_XE_REC_STARTED, 0) < 0);   /* nothing before E */
        block();                                                             /* E */
#if GZ_XB_RULE_OFF == 1   /* GZ_XB_RULE_PAYOUTS */
        (void)child; (void)why; (void)tip; (void)i;
        for (unsigned k = 0; k < 3u * PLAN.c.B; k++) block();
        /* the loss: locked past E + 3B, nothing sent, the member holds nothing */
        CHECK(!X.have_held && NBC == 0 && NPKG == 0 && tx_find(J1H.p[0].txid) < 0);
        CHECK(!ended(&how));
        if (own == 0) printf("rule 1 off: locked past E + %u, the distribution never sent; member %u holds 0 of %llu\n",
                             3u * PLAN.c.B, own, (unsigned long long)J1H.p[0].own_amount);
#else
        CHECK(started_why(&why, &tip) && why == GZ_XE_WHY_PAYOUT && tip == END);
        i = first_bcast(J1H.p[0].txid);
        w_child_txid(0, child);
        CHECK(i >= 0 && BC_TIP[i] == END && first_bcast(child) == i + 1);   /* with its anchor-only child */
        CHECK(first_bcast(PLAN.node[0].txid) < 0);                          /* never the root kickoff */
        run_until_end(400);
        CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION);
        i = tx_find(J1H.p[0].txid);
        CHECK(i >= 0 && T[i].height == END + 1);
        if (i >= 0) CHECK(T[i].outv[J1H.p[0].own_index] == J1H.p[0].own_amount);
        CHECK(J1H.p[0].own_amount == gz_payout_amount(&J1PS, &J1PS.p[0], own) && J1H.p[0].own_amount > 0);
        CHECK(tx_find(PLAN.node[0].txid) < 0 && NBUMP == 0);                /* no tree, no key used */
        for (size_t j = 1; j < J1H.n; j++) CHECK(first_bcast(J1H.p[j].txid) < 0);
        if (own == 0) printf("W3: locked, member %u paid %llu by the distribution at E from the bundle alone\n", own,
                             (unsigned long long)J1H.p[0].own_amount);

        /* The unlock: the node's own engine, from its journal (which never
         * saw the watcher's steps), takes its decisions from the chain. */
        {
            gz_action_kind_t first[2];
            size_t nbc = NBC;
            uint8_t how2 = 0;
            NJ = W3NJ; JUSED = W3USED;
            memcpy(J, W3J, W3NJ * sizeof J[0]);
            memcpy(JPOOL, W3POOL, W3USED);
            restart(first);
            for (unsigned k = 0; k < 2u * PLAN.c.B; k++) block();
            CHECK(ended(&how2) && how2 == GZ_XE_END_DISTRIBUTION);
            for (size_t k = nbc; k < NBC; k++) {                            /* nothing new, nothing else */
                CHECK(memcmp(BC[k], J1H.p[0].txid, 32) == 0 || memcmp(BC[k], child, 32) == 0);
            }
            i = tx_find(J1H.p[0].txid);
            CHECK(i >= 0 && T[i].height == END + 1);                        /* the same payout, once */
            CHECK(NBUMP == 0);
        }
#endif
    }
}

/* The bundle's refusals: nothing but a member's design-2 entry loads. */
/* B10, the deadline list (storage-encryption.md 8.7.2; local-api.md 4.10
 * IL-8; B0-13): written beside the factory entries, read back exactly, and
 * the design-2 unlock_by is its earliest deadline; the entries still load;
 * a list that is not well formed is refused, never read in part; heights
 * and local numbers only (no amount or hash fits in an entry). */
/* B10's next list (local-api.md 4.10 IL-8; revlbb M2, revlba L-3): an
 * engine that reports nothing never empties it, a batch with no payment
 * record removes nothing, an entry is removed only in the batch whose own
 * record shows its end, and entries are added or brought up to date at once.
 * Asserted byte for byte. */
/* An entry compared field by field: the struct's padding after kind is never set (a compound literal leaves it
 * unspecified) and is never stored (an entry is written as its 17 bytes), so memcmp of whole entries would read
 * uninitialised bytes. */
static int dl_eq(const gz_xb_deadline_t *x, const gz_xb_deadline_t *y, size_t n)
{
    for (size_t k = 0; k < n; k++)
        if (x[k].kind != y[k].kind || x[k].a != y[k].a || x[k].b != y[k].b || x[k].h != y[k].h ||
            x[k].deadline != y[k].deadline)
            return 0;
    return 1;
}

static void test_b10_merge(void)
{
    gz_xb_deadline_t old[2], cur[2], snap[2], out[GZ_XB_MAX_DEADLINES];
    size_t n;
    old[0] = (gz_xb_deadline_t){ GZ_XB_DL_PAYMENT, 51, 2, 900144, 900104 };
    old[1] = (gz_xb_deadline_t){ GZ_XB_DL_PAYMENT, 7, 0, 900090, 900050 };
    /* a held engine (nothing reported, no record): kept byte for byte */
    n = gz_xb_dl_merge(old, 2, NULL, 0, NULL, 0, 0, out, GZ_XB_MAX_DEADLINES);
    CHECK(n == 2 && dl_eq(out, old, 2));
    /* the engine's memory is past an end, but this batch has no payment record: kept */
    cur[0] = old[0];
    n = gz_xb_dl_merge(old, 2, cur, 1, NULL, 0, 0, out, GZ_XB_MAX_DEADLINES);
    CHECK(n == 2 && dl_eq(out, old, 2));
    /* a batch before the end: its record still names payment 7, kept */
    snap[0] = old[0];
    snap[1] = old[1];
    n = gz_xb_dl_merge(old, 2, cur, 1, snap, 2, 1, out, GZ_XB_MAX_DEADLINES);
    CHECK(n == 2 && dl_eq(out, old, 2));
    /* the batch that records the end: removed, the other kept as it was */
    n = gz_xb_dl_merge(old, 2, cur, 1, snap, 1, 1, out, GZ_XB_MAX_DEADLINES);
    CHECK(n == 1 && dl_eq(&out[0], &old[0], 1));
    /* a record naming nothing, while the engine still reports payment 51: kept */
    n = gz_xb_dl_merge(old, 2, cur, 1, NULL, 0, 1, out, GZ_XB_MAX_DEADLINES);
    CHECK(n == 1 && out[0].a == 51 && out[0].deadline == 900104);
    /* added at once, before any record (the release's batch) */
    cur[1] = (gz_xb_deadline_t){ GZ_XB_DL_PAYMENT, 9, 1, 900200, 900160 };
    n = gz_xb_dl_merge(old, 2, cur, 2, NULL, 0, 0, out, GZ_XB_MAX_DEADLINES);
    CHECK(n == 3 && dl_eq(out, old, 2) && dl_eq(&out[2], &cur[1], 1));
    /* brought up to date: the same entry (kind, a, b) with a new h and deadline */
    cur[0] = (gz_xb_deadline_t){ GZ_XB_DL_PAYMENT, 51, 2, 900150, 900110 };
    n = gz_xb_dl_merge(old, 2, cur, 1, NULL, 0, 0, out, GZ_XB_MAX_DEADLINES);
    CHECK(n == 2 && out[0].h == 900150 && out[0].deadline == 900110 && dl_eq(&out[1], &old[1], 1));
    /* the same payment number on another channel is another entry */
    cur[0] = (gz_xb_deadline_t){ GZ_XB_DL_PAYMENT, 51, 3, 900144, 900104 };
    n = gz_xb_dl_merge(old, 2, cur, 1, NULL, 0, 0, out, GZ_XB_MAX_DEADLINES);
    CHECK(n == 3);
    /* the room: never past cap */
    n = gz_xb_dl_merge(old, 2, cur, 1, NULL, 0, 0, out, 1);
    CHECK(n == 1 && dl_eq(&out[0], &old[0], 1));
}

static void test_w3_deadlines(void)
{
    static uint8_t out[1u << 19];
    gz_bytes_t c, e;
    gz_xb_deadline_t dl[3], got[GZ_XB_MAX_DEADLINES], many[GZ_XB_MAX_DEADLINES + 1];
    size_t n = 0, len = 0, at;
    static const uint8_t FMT[1] = { GZ_XB_FORMAT };
    static const gz_xe_port_t locked = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };
    w3_bundle(1);
    memset(dl, 0, sizeof dl);
    dl[0] = (gz_xb_deadline_t){ GZ_XB_DL_PAYMENT, 51, 2, 900144, 900104 };
    dl[1] = (gz_xb_deadline_t){ GZ_XB_DL_PAYMENT, 7, 0, 900090, 900050 };
    dl[2] = (gz_xb_deadline_t){ GZ_XB_DL_EXIT_STEP, 3, 4, 0, 900400 };
    e.data = W3E; e.len = W3EL;
    CHECK(gz_xb_contents_dl(&e, 1, dl, 3, out, sizeof out, &len) == GZ_XB_OK);
    c.data = out; c.len = len;
    CHECK(len == W3CL + 2 + 3 * GZ_XB_DL_LEN);                     /* type 6, length 51, three entries */
    CHECK(gz_xb_deadlines_get(c, got, GZ_XB_MAX_DEADLINES, &n) == 1 && n == 3);
    CHECK(n == 3 && got[0].kind == GZ_XB_DL_PAYMENT && got[0].a == 51 && got[0].b == 2 && got[0].h == 900144 &&
          got[0].deadline == 900104 && got[1].a == 7 && got[1].deadline == 900050 &&
          got[2].kind == GZ_XB_DL_EXIT_STEP && got[2].b == 4 && got[2].deadline == 900400);
    CHECK(gz_xb_unlock_by(got, n) == 900050);                       /* the earliest, not the first */
    CHECK(gz_xb_unlock_by(got, 0) == 0);
    /* the factory entry beside it still reads and loads */
    CHECK(gz_xb_contents_get(c, 0, &e) == 1 && e.len == W3EL && gz_xb_contents_get(c, 1, &e) == 0);
    CHECK(gz_xb_contents_get(c, 0, &e) == 1 && gz_xb_load(&X, &locked, e) == GZ_XB_OK);
    /* none: absent, and read as none */
    c.data = W3C; c.len = W3CL;
    CHECK(gz_xb_deadlines_get(c, got, GZ_XB_MAX_DEADLINES, &n) == 1 && n == 0);
    /* refused on write: an unknown kind, a deadline 0, too many */
    dl[1].kind = 3;
    CHECK(gz_xb_contents_dl(&e, 1, dl, 3, out, sizeof out, &len) == GZ_XB_ARGUMENT);
    dl[1].kind = GZ_XB_DL_PAYMENT;
    dl[1].deadline = 0;
    CHECK(gz_xb_contents_dl(&e, 1, dl, 3, out, sizeof out, &len) == GZ_XB_ARGUMENT);
    dl[1].deadline = 900050;
    for (size_t i = 0; i <= GZ_XB_MAX_DEADLINES; i++) many[i] = dl[0];
    CHECK(gz_xb_contents_dl(NULL, 0, many, GZ_XB_MAX_DEADLINES + 1, out, sizeof out, &len) == GZ_XB_ARGUMENT);
    CHECK(gz_xb_contents_dl(NULL, 0, many, GZ_XB_MAX_DEADLINES, out, sizeof out, &len) == GZ_XB_OK);
    c.data = out; c.len = len;
    CHECK(gz_xb_deadlines_get(c, got, GZ_XB_MAX_DEADLINES, &n) == 1 && n == GZ_XB_MAX_DEADLINES);
    CHECK(gz_xb_deadlines_get(c, got, GZ_XB_MAX_DEADLINES - 1, &n) == -1 && n == 0);   /* more than the room */
    /* refused on read: a length not a multiple of 17, an unknown kind, a deadline 0 */
    {
        uint8_t v[2 * GZ_XB_DL_LEN];
        memset(v, 0, sizeof v);
        v[0] = GZ_XB_DL_PAYMENT;
        v[13 + 3] = 5;                                              /* deadline 5 */
        at = 0;
        CHECK(gz_rec_put(out, sizeof out, &at, 0, FMT, 1) == GZ_OK);
        CHECK(gz_rec_put(out, sizeof out, &at, 6, v, GZ_XB_DL_LEN - 1) == GZ_OK);
        c.data = out; c.len = at;
        CHECK(gz_xb_deadlines_get(c, got, GZ_XB_MAX_DEADLINES, &n) == -1);
        at = 0;
        v[0] = 9;
        CHECK(gz_rec_put(out, sizeof out, &at, 0, FMT, 1) == GZ_OK);
        CHECK(gz_rec_put(out, sizeof out, &at, 6, v, GZ_XB_DL_LEN) == GZ_OK);
        c.data = out; c.len = at;
        CHECK(gz_xb_deadlines_get(c, got, GZ_XB_MAX_DEADLINES, &n) == -1);
        at = 0;
        v[0] = GZ_XB_DL_PAYMENT;
        v[13 + 3] = 0;
        CHECK(gz_rec_put(out, sizeof out, &at, 0, FMT, 1) == GZ_OK);
        CHECK(gz_rec_put(out, sizeof out, &at, 6, v, GZ_XB_DL_LEN) == GZ_OK);
        c.data = out; c.len = at;
        CHECK(gz_xb_deadlines_get(c, got, GZ_XB_MAX_DEADLINES, &n) == -1);
        at = 0;
        v[13 + 3] = 5;
        CHECK(gz_rec_put(out, sizeof out, &at, 0, FMT, 1) == GZ_OK);
        CHECK(gz_rec_put(out, sizeof out, &at, 6, v, GZ_XB_DL_LEN) == GZ_OK);
        c.data = out; c.len = at;
        CHECK(gz_xb_deadlines_get(c, got, GZ_XB_MAX_DEADLINES, &n) == 1 && n == 1 && got[0].deadline == 5);
        out[2] = 3;                                                 /* another format: nothing read */
        CHECK(gz_xb_deadlines_get(c, got, GZ_XB_MAX_DEADLINES, &n) == -1 && n == 0);
    }
}

static void test_w3_refusals(void)
{
    gz_bytes_t c, e, pr, hr;
    uint8_t bad[1u << 10];
    size_t n, at;
    int kp, kh;
    static const gz_xe_port_t locked = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };
    static const uint8_t FMT[1] = { GZ_XB_FORMAT };   /* the current format: a gap or unknown field alone refuses */
    w3_bundle(1);
    c.data = W3C; c.len = W3CL;
    /* the contents */
    CHECK(W3C[2] == 2);
    W3C[2] ^= 1;                                                        /* format 2 -> 3 */
    CHECK(gz_xb_contents_get(c, 0, &e) == -1);
    W3C[2] = 1;                                                         /* format 1, with the lobby id: refused */
    CHECK(gz_xb_contents_get(c, 0, &e) == -1);
    W3C[2] = 2;
    CHECK(gz_xb_contents_get(c, 0, &e) == 1 && gz_xb_contents_get(c, 1, &e) == 0);
    at = 0;
    CHECK(gz_rec_put(bad, sizeof bad, &at, 0, FMT, 1) == GZ_OK);
    CHECK(gz_rec_put(bad, sizeof bad, &at, 12, (const uint8_t *)"x", 1) == GZ_OK);   /* entry 1 with no entry 0 */
    e.data = bad; e.len = at;
    CHECK(gz_xb_contents_get(e, 0, &pr) == -1);
    at = 0;
    CHECK(gz_rec_put(bad, sizeof bad, &at, 0, FMT, 1) == GZ_OK);
    CHECK(gz_rec_put(bad, sizeof bad, &at, 11, (const uint8_t *)"x", 1) == GZ_OK);   /* an unknown field */
    e.data = bad; e.len = at;
    CHECK(gz_xb_contents_get(e, 0, &pr) == -1);
    CHECK(gz_xb_contents(&e, GZ_XB_MAX_FACTORIES + 1, W3H, sizeof W3H, &n) == GZ_XB_ARGUMENT);

    kp = rec_at(GZ_XE_REC_PLAN, 0);
    kh = rec_at(GZ_XE_REC_PAYOUTS_HELD, 0);
    pr.data = JPOOL + J[kp].off; pr.len = J[kp].len;
    hr.data = JPOOL + J[kh].off; hr.len = J[kh].len;
    /* member 2's payouts with member 1's plan: not this plan's path */
    CHECK(j1_make(2) == GZ_XE_HELD_OK);
    n = gz_xe_held_encode(&J1H, W3H, sizeof W3H);
    CHECK(n > 0);
    e.data = W3H; e.len = n;
    CHECK(gz_xb_entry(SCOPE, pr, e, W3E, sizeof W3E, &n) == GZ_XB_OK);
    e.data = W3E; e.len = n;
    CHECK(gz_xb_load(&X, &locked, e) == GZ_XB_CORRUPT);
    /* the local number: the funding txid, its first four bytes XORed with the vout (big-endian); two outputs
     * of one transaction get two numbers; a record with no funding outpoint has none */
    {
        uint8_t rec[64], l0[32], l1[32], op[36];
        size_t rl = 0;
        for (size_t k = 0; k < 32; k++) op[k] = (uint8_t)(0x10 + k);
        op[32] = 0x01; op[33] = 0x02; op[34] = 0x03; op[35] = 0x04;
        CHECK(gz_rec_put(rec, sizeof rec, &rl, 4, op, 36) == GZ_OK);
        CHECK(gz_xb_local_id((gz_bytes_t){ rec, rl }, l1) == 1);
        CHECK(l1[0] == (0x10 ^ 0x01) && l1[1] == (0x11 ^ 0x02) && l1[2] == (0x12 ^ 0x03) && l1[3] == (0x13 ^ 0x04) &&
              memcmp(l1 + 4, op + 4, 28) == 0);
        rl = 0;
        op[35] = 0x05;
        CHECK(gz_rec_put(rec, sizeof rec, &rl, 4, op, 36) == GZ_OK);
        CHECK(gz_xb_local_id((gz_bytes_t){ rec, rl }, l0) == 1 && memcmp(l0, l1, 32) != 0);
        rl = 0;
        CHECK(gz_rec_put(rec, sizeof rec, &rl, 6, op, 36) == GZ_OK);
        CHECK(gz_xb_local_id((gz_bytes_t){ rec, rl }, l0) == 0);
    }
    /* another factory's scope: its records are not this entry's, the writer refuses them */
    {
        uint8_t other[32];
        memcpy(other, SCOPE, 32);
        other[0] ^= 1;
        CHECK(gz_xb_entry(other, pr, hr, W3E, sizeof W3E, &n) == GZ_XB_CORRUPT);
    }
    /* an entry carrying the lobby id (the records as the journal holds them, format 1's way): refused (M-2) */
    at = 0;
    CHECK(gz_rec_put(W3E, sizeof W3E, &at, 2, pr.data, pr.len) == GZ_OK && gz_rec_put(W3E, sizeof W3E, &at, 4, hr.data, hr.len) == GZ_OK);
    e.data = W3E; e.len = at;
    CHECK(gz_xb_load(&X, &locked, e) == GZ_XB_CORRUPT);
    /* the plan's local number right, the payouts' still the lobby id: no payouts, refused */
    {
        gz_bytes_t sp;
        CHECK(gz_xb_entry(SCOPE, pr, hr, W3R, sizeof W3R, &n) == GZ_XB_OK);
        CHECK(gz_rec_find((gz_bytes_t){ W3R, n }, 2, &sp) == 1);
        at = 0;
        CHECK(gz_rec_put(W3E, sizeof W3E, &at, 2, sp.data, sp.len) == GZ_OK && gz_rec_put(W3E, sizeof W3E, &at, 4, hr.data, hr.len) == GZ_OK);
        e.data = W3E; e.len = at;
        CHECK(gz_xb_load(&X, &locked, e) == GZ_XB_CORRUPT);
    }
    /* a field missing, or one more (format 2's fields, from a good entry) */
    {
        gz_bytes_t sp, sh;
        CHECK(gz_xb_entry(SCOPE, pr, hr, W3R, sizeof W3R, &n) == GZ_XB_OK);
        CHECK(gz_rec_find((gz_bytes_t){ W3R, n }, 2, &sp) == 1 && gz_rec_find((gz_bytes_t){ W3R, n }, 4, &sh) == 1);
        at = 0;
        CHECK(gz_rec_put(W3E, sizeof W3E, &at, 2, sp.data, sp.len) == GZ_OK);
        e.data = W3E; e.len = at;
        CHECK(gz_xb_load(&X, &locked, e) == GZ_XB_CORRUPT);
        CHECK(gz_rec_put(W3E, sizeof W3E, &at, 4, sh.data, sh.len) == GZ_OK);
        e.len = at;
        CHECK(gz_xb_load(&X, &locked, e) == GZ_XB_OK && X.have_held);
        CHECK(gz_rec_put(W3E, sizeof W3E, &at, 6, (const uint8_t *)"x", 1) == GZ_OK);
        e.len = at;
        CHECK(gz_xb_load(&X, &locked, e) == GZ_XB_CORRUPT);
        at = 0;                                                         /* the old scope field: unknown now */
        CHECK(gz_rec_put(W3E, sizeof W3E, &at, 0, SCOPE, 32) == GZ_OK && gz_rec_put(W3E, sizeof W3E, &at, 2, sp.data, sp.len) == GZ_OK &&
              gz_rec_put(W3E, sizeof W3E, &at, 4, sh.data, sh.len) == GZ_OK);
        e.len = at;
        CHECK(gz_xb_load(&X, &locked, e) == GZ_XB_CORRUPT);
    }
    /* a held payout damaged: the engine's own check refuses it */
    CHECK(j1_make(1) == GZ_XE_HELD_OK);
    n = gz_xe_held_encode(&J1H, W3H, sizeof W3H);
    W3H[n - 70] ^= 1;
    e.data = W3H; e.len = n;
    CHECK(gz_xb_entry(SCOPE, pr, e, W3E, sizeof W3E, &n) == GZ_XB_OK);
    e.data = W3E; e.len = n;
    CHECK(gz_xb_load(&X, &locked, e) == GZ_XB_CORRUPT);
    /* the host's plan: nothing a locked member may run */
    memcpy(W3H, hr.data, hr.len);                                       /* the payouts, kept past the host's run */
    hr.data = W3H;
    planned_host(4, NULL);
    kp = rec_at(GZ_XE_REC_PLAN, 0);
    CHECK(kp >= 0);
    pr.data = JPOOL + J[kp].off; pr.len = J[kp].len;
    CHECK(gz_xb_entry(SCOPE, pr, hr, W3E, sizeof W3E, &n) == GZ_XB_OK);
    e.data = W3E; e.len = n;
    CHECK(gz_xb_load(&X, &locked, e) == GZ_XB_NOT_PAYOUT);
    CHECK(gz_xb_load(NULL, &locked, e) == GZ_XB_ARGUMENT);
    printf("W3: the bundle's refusals: format, gap, unknown field, another member's payouts, another scope, "
           "a missing or extra field, a lobby id carried, a damaged payout, a host plan\n");
}


/* ---- B0-10: every automatic spend recorded, under the absolute fee cap (rows 234, 239) ---- */

/* The n-th exit_spend record (0 the first) of `what` (0: any) with txid `txid` (NULL: any), or -1. */
static int xsp_at(uint8_t what, const uint8_t *txid, size_t n)
{
    for (size_t k = 0; k < NJ; k++) {
        gz_bytes_t s = { JPOOL + J[k].off, J[k].len }, v;
        if (J[k].type != GZ_XE_REC_SPEND) continue;
        if (what && (gz_rec_find(s, 2, &v) != 1 || v.len != 1 || v.data[0] != what)) continue;
        if (txid && (gz_rec_find(s, 4, &v) != 1 || v.len != 32 || memcmp(v.data, txid, 32) != 0)) continue;
        if (n-- == 0) return (int)k;
    }
    return -1;
}

static size_t xsp_count(uint8_t what, const uint8_t *txid)
{
    size_t n = 0;
    while (xsp_at(what, txid, n) >= 0) n++;
    return n;
}

static uint64_t xsp_u(int k, uint64_t type)
{
    gz_bytes_t s, v;
    if (k < 0) return UINT64_MAX;
    s.data = JPOOL + J[k].off;
    s.len = J[k].len;
    if (gz_rec_find(s, type, &v) != 1) return UINT64_MAX;
    if (v.len == 1) return v.data[0];
    if (v.len == 4) return gz_get_u32(v.data);
    if (v.len == 8) return gz_get_u64(v.data);
    return UINT64_MAX;
}

/* Record k's 32-byte field `type` into out; 1, or 0. */
static int rec_32(int k, uint64_t type, uint8_t out[32])
{
    gz_bytes_t s, v;
    if (k < 0) return 0;
    s.data = JPOOL + J[k].off;
    s.len = J[k].len;
    if (gz_rec_find(s, type, &v) != 1 || v.len != 32) return 0;
    memcpy(out, v.data, 32);
    return 1;
}

/* exit_spend record k is (what, amount, fee, cap, verdict, at risk). */
static int xsp_is(int k, uint8_t what, uint64_t amount, uint64_t fee, uint64_t cap, uint8_t verdict, uint64_t at_risk)
{
    if (k < 0) return 0;
    return xsp_u(k, 2) == what && xsp_u(k, 6) == amount && xsp_u(k, 8) == fee && xsp_u(k, 10) == cap &&
           xsp_u(k, 12) == verdict && xsp_u(k, 14) == at_risk && xsp_u(k, 16) != UINT64_MAX;
}

/* The value a transaction pays, P2A outputs left out when `skip_anchor`, read here on its own. */
static uint64_t paid_by(const uint8_t *tx, size_t len, int skip_anchor)
{
    static uint8_t bare[1u << 16];
    size_t bl;
    int wit;
    gz_tx_info_t info;
    uint64_t sum = 0;
    CHECK(gz_xe_strip_witness(tx, len, bare, sizeof bare, &bl, &wit) && gz_tx_parse(bare, bl, &info));
    for (size_t o = 0; o < info.n_out; o++) {
        const uint8_t *sc;
        size_t sl;
        uint64_t v = 0;
        CHECK(gz_tx_output(bare, bl, &info, o, &v, &sc, &sl));
        if (skip_anchor && sl == 4 && sc[0] == 0x51 && sc[1] == 0x02 && sc[2] == 0x4e && sc[3] == 0x73) continue;
        sum += v;
    }
    return sum;
}

/* revfca L-3: every transaction the engine broadcast has its exit_spend, save an anchor-only child, which
 * goes with its parent's (a fee bump child has its own). A fee climb that sends a new txid without one
 * fails here. */
static int every_bcast_recorded(void)
{
    for (size_t i = 0; i < NBC; i++) {
        if (xsp_count(0, BC[i]) > 0) continue;
        if (BC_CHILD[i] && i > 0 && xsp_count(0, BC[i - 1]) > 0) continue;
        return 0;
    }
    return 1;
}

/* The member's path: one exit_spend per step, in the batch before its broadcast, its fee the input
 * less what the step pays (the anchor to the miners). With the cap at 1 sat every step still goes:
 * its fee was fixed at signing (FC-0), and the record says it was over the cap, at risk its input. */
static void test_b010_steps(void)
{
    for (int capped = 0; capped < 2; capped++) {
        int m;
        uint8_t how = 0;
        fresh_member(4, 2, &m);
        if (capped) gz_xe_set_fee_cap(&X, 1);
        begin(GZ_XE_WHY_USER);
        run_until_end(4 * (2 + 2) + 10);
        CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE);
        CHECK(X.fee_cap == (capped ? 1u : GZ_FC_DEFAULT_SAT));
        CHECK(xsp_count(GZ_XE_SPEND_STEP, NULL) == PLAN.n_steps);
        for (size_t i = 0; i < PLAN.n_steps; i++) {
            const gz_xe_step_t *st = &PLAN.step[i];
            uint64_t in = PLAN.node[st->node].in_amount, out = paid_by(st->tx, st->len, 1), fee = in - out;
            int k = xsp_at(GZ_XE_SPEND_STEP, step_txid(i), 0);
            CHECK(fee > 1 && fee < in);
            CHECK(xsp_count(GZ_XE_SPEND_STEP, step_txid(i)) == 1);          /* once, never at a rebroadcast */
            CHECK(xsp_is(k, GZ_XE_SPEND_STEP, out, fee, capped ? 1u : GZ_FC_DEFAULT_SAT,
                         capped ? GZ_FC_RESCUE : GZ_FC_WITHIN, in));
            CHECK(first_bcast(step_txid(i)) >= 0);                           /* sent either way */
            /* in the very save that marks it sent, which comes before its broadcast */
            CHECK(k >= 1 && J[k - 1].type == GZ_XE_REC_STEP && J[k].batch.sequence == J[k - 1].batch.sequence);
        }
        CHECK(!has_log("exit_spend_asked"));
        CHECK(every_bcast_recorded());
    }
}

/* A host sweep: recorded with its fee (the port's: 500 sat) within the cap; over the cap (499) refused and
 * asked, nothing saved as a sweep or broadcast, the same inputs at the same rate and cap not offered to
 * the port again (revfca L-1), the same sweep asked once, after a restart too (revfcb L-1); the cap
 * raised to the fee itself, the sweep is made and the recovery ends. */
static void test_b010_sweep(void)
{
    uint8_t how = 0, txid[32];
    uint64_t in = 0;
    int k;
    /* within the cap */
    host_plan(4, NULL);
    begin(GZ_XE_WHY_HOST_RECOVER);
    while (TIP < END - 5) block();
    CHECK(NCALL == 1 && journal_count(GZ_XE_REC_SWEEP) == 1);
    for (size_t i = 0; i < CALLS[0].n; i++) in += CALLS[0].in[i].amount;
    k = rec_at(GZ_XE_REC_SWEEP, 0);
    CHECK(k >= 0);
    if (k < 0) return;
    CHECK(rec_32(k, 2, txid));                                        /* the sweep's txid */
    CHECK(xsp_count(GZ_XE_SPEND_SWEEP, NULL) == 1);
    CHECK(xsp_is(xsp_at(GZ_XE_SPEND_SWEEP, txid, 0), GZ_XE_SPEND_SWEEP, in - 500u, 500u, GZ_FC_DEFAULT_SAT,
                 GZ_FC_WITHIN, 0));
    CHECK(first_bcast(txid) >= 0);
    run_until_end(20);
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
    CHECK(xsp_count(GZ_XE_SPEND_SWEEP, NULL) == NCALL);              /* one per sweep made, none twice */
    CHECK(every_bcast_recorded());

    /* over the cap: asked, never sent */
    host_plan(4, NULL);
    begin(GZ_XE_WHY_HOST_RECOVER);
    gz_xe_set_fee_cap(&X, 499);
    SWEEP_SAME_ADDR = 1;
    while (TIP < END - 5) block();
    CHECK(NCALL == 1 && journal_count(GZ_XE_REC_SWEEP) == 0);
    k = xsp_at(GZ_XE_SPEND_SWEEP, NULL, 0);
    CHECK(xsp_is(k, GZ_XE_SPEND_SWEEP, in - 500u, 500u, 499u, GZ_FC_ASK, 0));
    CHECK(rec_32(k, 4, txid));                                        /* its txid */
    CHECK(first_bcast(txid) < 0 && NBC == 2);                        /* the root and its child only */
    CHECK(count_log("exit_spend_asked") == 1);
    block();
    block();
    CHECK(NCALL == 1 && journal_count(GZ_XE_REC_SWEEP) == 0);        /* not built and signed again as it is */
    CHECK(xsp_count(GZ_XE_SPEND_SWEEP, NULL) == 1 && count_log("exit_spend_asked") == 1);   /* asked once */
    CHECK(first_bcast(txid) < 0);
    {
        /* a restart: the port asked again (its memory gone), the refusal read back, so not saved again */
        gz_action_kind_t first[2];
        size_t nlog = count_log("exit_spend_asked");
        RESTART_CAP = 499;
        restart(first);
        RESTART_CAP = 0;
        block();
        CHECK(NCALL == 2 && journal_count(GZ_XE_REC_SWEEP) == 0 && first_bcast(txid) < 0);
        CHECK(xsp_count(GZ_XE_SPEND_SWEEP, NULL) == 1 && count_log("exit_spend_asked") == nlog);
    }
    /* the cap at the fee itself: within it (FC-1's edge), the same sweep made and sent */
    gz_xe_set_fee_cap(&X, 500);
    block();
    CHECK(NCALL == 3);                                                /* a new cap: offered again */
    CHECK(journal_count(GZ_XE_REC_SWEEP) == 1 && first_bcast(txid) >= 0);
    CHECK(xsp_count(GZ_XE_SPEND_SWEEP, txid) == 2);
    CHECK(xsp_is(xsp_at(GZ_XE_SPEND_SWEEP, txid, 1), GZ_XE_SPEND_SWEEP, in - 500u, 500u, 500u, GZ_FC_WITHIN, 0));
    SWEEP_SAME_ADDR = 0;
    run_until_end(20);
    CHECK(ended(&how) && how == GZ_XE_END_HOST_RECOVERED);
    CHECK(every_bcast_recorded());
}

/* A design-2 payout at E (the distribution): recorded with its fee (its input less what it pays, the
 * anchor to the miners) and the member's amount; with the cap at 1 sat still sent, its fee fixed at
 * signing (FC-0), at risk the input it spends (revfcb M-1). */
static void test_b010_payout(void)
{
    for (int capped = 0; capped < 2; capped++) {
        const gz_xe_held_payout_t *h;
        uint64_t in, fee;
        int k;
        d2_member(1, 1, 1);
        if (capped) gz_xe_set_fee_cap(&X, 1);
        h = &J1H.p[0];
        CHECK(h->kind == GZ_PAYOUT_DISTRIBUTION);
        while (TIP < END) block();
        in = FUND_AMT;                                               /* the distribution spends the funding */
        fee = in - paid_by(h->tx, h->len, 1);
        CHECK(fee > 1 && fee < h->own_amount);
        CHECK(first_bcast(h->txid) >= 0);
        CHECK(xsp_count(GZ_XE_SPEND_PAYOUT, NULL) == 1);
        k = xsp_at(GZ_XE_SPEND_PAYOUT, h->txid, 0);
        CHECK(xsp_is(k, GZ_XE_SPEND_PAYOUT, h->own_amount, fee, capped ? 1u : GZ_FC_DEFAULT_SAT,
                     capped ? GZ_FC_RESCUE : GZ_FC_WITHIN, in));
        CHECK(k >= 1 && J[k - 1].type == GZ_XE_REC_STEP && J[k].batch.sequence == J[k - 1].batch.sequence);
        block();
        CHECK(xsp_count(GZ_XE_SPEND_PAYOUT, NULL) == 1);             /* not again at its rebroadcast */
        CHECK(every_bcast_recorded());
    }
}

/* revfcb M-1: a distribution's fee is fixed at signing and shared by every party, so it can exceed one
 * member's own amount. Refusing it saves no fee (anyone who sends it pays the same) and would lose the
 * member's whole amount: over the cap it is sent all the same, judged against the input it spends. At a
 * tree rate high enough that some member's share is below the distribution's fee, with the cap at 1 sat:
 * that member's distribution is broadcast and recorded over_cap_saves_more, at risk the funding amount. */
static void test_b010_payout_shared_fee(void)
{
    const gz_xe_held_payout_t *h;
    uint64_t fee;
    int k;
    D2_KEEP = 1000u;                                                 /* members 1 to 3 keep 1,000 sat of capacity */
    d2_member(1, 0, 1);
    D2_KEEP = 0;
    h = &J1H.p[0];
    CHECK(h->kind == GZ_PAYOUT_DISTRIBUTION);
    fee = FUND_AMT - paid_by(h->tx, h->len, 1);
    CHECK(h->own_amount < fee && fee > 1u);                          /* the shared fee above the member's amount */
    printf("b010 shared fee: own %llu fee %llu funding %llu\n", (unsigned long long)h->own_amount,
           (unsigned long long)fee, (unsigned long long)FUND_AMT);
    gz_xe_set_fee_cap(&X, 1);
    while (TIP < END) block();
    CHECK(first_bcast(h->txid) >= 0);                                /* sent: the member keeps its amount */
    CHECK(!has_log("exit_spend_asked"));
    CHECK(xsp_count(GZ_XE_SPEND_PAYOUT, NULL) == 1);
    k = xsp_at(GZ_XE_SPEND_PAYOUT, h->txid, 0);
    CHECK(xsp_is(k, GZ_XE_SPEND_PAYOUT, h->own_amount, fee, 1u, GZ_FC_RESCUE, FUND_AMT));
    CHECK(k >= 1 && J[k - 1].type == GZ_XE_REC_STEP && J[k].batch.sequence == J[k - 1].batch.sequence);
    CHECK(every_bcast_recorded());
}

/* W2's bids: each child recorded as a fee bump with its package's fee (the payout's fixed fee plus the
 * bid: revfcb L-2), the payout it carries and the gain at risk, beside the payout's own record (its
 * anchor left unspent: no fee). With the cap at the first package's fee, the higher bids still go while
 * below the gain (FC-2); the bid held at the gain itself saves nothing, so it is refused and asked, and
 * that child is never broadcast (FC-3). With the cap at the first bid alone, that bid's package is over
 * it: the payout's own fee counts. */
static void test_b010_bump(void)
{
    for (int capped = 0; capped < 3; capped++) {
        uint16_t L;
        int jc, k;
        uint64_t first, gain, owed, cap, pfee;
        gz_outpoint_t chan;
        d2_member(1, 1, 1);
        L = (uint16_t)(PLAN.n_nodes - 1u);
        confirm_prefix((size_t)L + 1u);
        jc = w_pay(GZ_PAYOUT_CHANNEL, 0);
        CHECK(jc >= 0);
        if (jc < 0) return;
        memcpy(chan.txid, PLAN.node[L].txid, 32);
        chan.vout = 0;
        chain_force(&chan);
        memcpy(HOLD, T[NT - 1].txid, 32);
        HOLD_ON = 1;
        first = w_first_bid((size_t)jc, PLAN.node[L].chan_amount, 0, UINT64_MAX);
        owed = J1H.p[jc].own_amount - (first * 5u) / 2u;
        gain = J1H.p[jc].own_amount - owed;
        gz_xe_set_owed(&X, owed);
        pfee = PLAN.node[L].chan_amount - paid_by(J1H.p[jc].tx, J1H.p[jc].len, 0);   /* the payout's own fee */
        cap = capped == 1 ? pfee + first : capped == 2 ? first : GZ_FC_DEFAULT_SAT;
        CHECK(pfee + gain < GZ_FC_DEFAULT_SAT);
        if (capped) gz_xe_set_fee_cap(&X, cap);
        while (TIP < END) block();
        for (int t = 0; t < 8; t++) block();
        /* fix round 3 (revkp3b M1, L1; D-b012-19): a bid at the gain over the cap is asked once at that cap, and
         * no child is made for it again at the next tips */
        CHECK(capped ? NBUMP >= 2 && NBUMP < 9 && count_log("exit_spend_asked") == 1 : NBUMP == 9);
        /* the payout's own record, once: sent with the first child, its anchor not spent */
        k = xsp_at(GZ_XE_SPEND_PAYOUT, J1H.p[jc].txid, 0);
        CHECK(xsp_count(GZ_XE_SPEND_PAYOUT, J1H.p[jc].txid) == 1);
        CHECK(xsp_is(k, GZ_XE_SPEND_PAYOUT, J1H.p[jc].own_amount, pfee, cap,
                     pfee <= cap ? GZ_FC_WITHIN : GZ_FC_RESCUE, PLAN.node[L].chan_amount));
        for (size_t b = 0; b < NBUMP; b++) {
            uint64_t fee = BUMPS[b].fee;
            uint8_t want = pfee + fee <= cap ? GZ_FC_WITHIN : fee < gain ? GZ_FC_RESCUE : GZ_FC_ASK;
            int kb = xsp_at(GZ_XE_SPEND_BUMP, BUMPS[b].child_txid, 0);
            gz_bytes_t s, v;
            CHECK(xsp_count(GZ_XE_SPEND_BUMP, BUMPS[b].child_txid) == 1);
            CHECK(xsp_is(kb, GZ_XE_SPEND_BUMP, J1H.p[jc].own_amount - fee, pfee + fee, cap, want, gain));
            if (kb >= 0) {
                s.data = JPOOL + J[kb].off;
                s.len = J[kb].len;
                CHECK(gz_rec_find(s, 18, &v) == 1 && v.len == 32 && memcmp(v.data, J1H.p[jc].txid, 32) == 0);
            }
            CHECK((first_bcast(BUMPS[b].child_txid) >= 0) == (want != GZ_FC_ASK));
        }
        CHECK(BUMPS[0].fee == first && BUMPS[NBUMP - 1].fee == gain);
        CHECK(pfee > 0);
        if (capped) {
            CHECK(xsp_u(xsp_at(GZ_XE_SPEND_BUMP, BUMPS[0].child_txid, 0), 12) ==
                  (capped == 1 ? GZ_FC_WITHIN : GZ_FC_RESCUE));   /* the package at the cap, or one over by its fee */
            CHECK(pfee + BUMPS[1].fee > cap && BUMPS[1].fee < gain);                                     /* FC-2 */
            CHECK(first_bcast(BUMPS[1].child_txid) >= 0);
            CHECK(first_bcast(BUMPS[NBUMP - 1].child_txid) < 0 && has_log("exit_spend_asked"));        /* FC-3 */
        } else {
            CHECK(!has_log("exit_spend_asked"));
        }
        CHECK(every_bcast_recorded());
        HOLD_ON = 0;
    }
}

/* ---- B0-14, B0-15: a dated path's push and carried climb (exit.md 5.4) -------------------
 * The member's tree path carries released payments whose date depends on
 * it: every tip a wallet child with a fresh txid at schedule C's bid, within
 * the step's share; at once on a seen eviction, the incremental fee higher,
 * without climbing; the path's L and what it paid derived again after a
 * restart; no child port, or a bad child, means the anchor-only child and
 * the claim unprotected. The model's attack outcomes are test_exit_cycle's;
 * the real chain's are tests/regtest/cycle_regtest.py. */
static uint8_t COIN_TXID[32], COIN0[32];
static uint64_t COIN_V;
static int CHILD_MODE;                        /* 0 good; 1 no coin; 2 wrong lock time; 3 a satoshi short;
                                                 4 a second output (196 vB, past the 153 the fee was sized on) */
static uint32_t EST;                          /* the estimate the port answers, sat/kvB */
static uint32_t EST_BLOCKS;                   /* the horizon the engine last asked it for */
static uint32_t DATED_INCR;                   /* incr_relay dated_set tells; 0: 1,000 sat/kvB */
typedef struct { uint64_t fee, anchor; uint32_t lock, tip; uint8_t parent[32]; } ccall_t;
static ccall_t CC[512];
static size_t NCC;

static void coin_op(uint8_t b[36])
{
    memcpy(b, COIN_TXID, 32);
    memset(b + 32, 0, 4);
}

/* A confirmed wallet coin of v sat, reserved for the path. */
static void add_coin(uint64_t v)
{
    uint8_t label[16] = "wallet coin";
    ctx_t *t = &T[NT++];
    memset(t, 0, sizeof *t);
    tr_sha256(label, sizeof label, t->txid);
    t->n_out = 1;
    t->outv[0] = v;
    t->version = 2;
    t->height = TIP0 - 5;
    t->live = 1;
    memcpy(COIN_TXID, t->txid, 32);
    memcpy(COIN0, t->txid, 32);
    COIN_V = v;
}

/* The coin follows our children: once one's step is confirmed, the child
 * goes in the next block (the pretend chain mines a child a block after its
 * parent), and its change is the coin. */
static void follow_coin(void)
{
    for (;;) {
        uint8_t b[36];
        int s;
        coin_op(b);
        s = spender(b);
        if (s < 0 || (T[s].height == 0 && out_height(T[s].in[0]) <= 0)) return;
        memcpy(COIN_TXID, T[s].txid, 32);
        COIN_V = T[s].outv[0];
    }
}

static int fake_child(void *ctx, const uint8_t scope[32], const uint8_t txid[32], uint32_t vout, uint64_t anchor,
                      uint64_t fee, uint32_t locktime, uint8_t *tx, size_t cap, size_t *tx_len, uint64_t *coin)
{
    size_t at = 0;
    uint64_t back;
    (void)ctx;
    if (memcmp(scope, SCOPE, 32) != 0 || NCC >= 512) return 0;
    CC[NCC].fee = fee;
    CC[NCC].anchor = anchor;
    CC[NCC].lock = locktime;
    CC[NCC].tip = TIP;
    memcpy(CC[NCC].parent, txid, 32);
    NCC++;
    if (CHILD_MODE == 1) return 0;
    follow_coin();
    if (cap < 256 || anchor + COIN_V < fee) return 0;
    back = anchor + COIN_V - fee - (CHILD_MODE == 3 ? 1u : 0u);
    le32(tx + at, 3); at += 4;
    tx[at++] = 0; tx[at++] = 1;
    tx[at++] = 2;
    memcpy(tx + at, txid, 32); at += 32;
    le32(tx + at, vout); at += 4;
    tx[at++] = 0;
    le32(tx + at, 0xfffffffdu); at += 4;
    coin_op(tx + at); at += 36;
    tx[at++] = 0;
    le32(tx + at, 0xfffffffdu); at += 4;
    tx[at++] = CHILD_MODE == 4 ? 2 : 1;
    for (int i = 0; i < 8; i++) tx[at++] = (uint8_t)((back - (CHILD_MODE == 4 ? 330u : 0u)) >> (8 * i));
    tx[at++] = 34; tx[at++] = 0x51; tx[at++] = 0x20;
    memset(tx + at, 0xcd, 32); at += 32;
    if (CHILD_MODE == 4) {
        for (int i = 0; i < 8; i++) tx[at++] = (uint8_t)((uint64_t)330u >> (8 * i));
        tx[at++] = 34; tx[at++] = 0x51; tx[at++] = 0x20;
        memset(tx + at, 0xce, 32); at += 32;
    }
    tx[at++] = 0;                                              /* the anchor: no witness */
    tx[at++] = 1; tx[at++] = 64; memset(tx + at, 0x55, 64); at += 64;
    le32(tx + at, CHILD_MODE == 2 ? locktime + 1 : locktime); at += 4;
    *tx_len = at;
    *coin = COIN_V;
    return 1;
}

static uint32_t fake_est(void *ctx, uint32_t blocks)
{
    (void)ctx;
    EST_BLOCKS = blocks;
    return EST;
}

static void dated_port(void)
{
    X.port.child = fake_child;
    X.port.estimate = fake_est;
}

static void dated_set(uint64_t stake, uint32_t date, uint8_t extra)
{
    gz_xe_dated_t d;
    memset(&d, 0, sizeof d);
    d.stake = stake;
    d.deadline = date;
    d.extra_levels = extra;
    d.incr_relay = DATED_INCR ? DATED_INCR : 1000;
    gz_xe_set_dated(&X, &d);
}

/* Step i's package vsize with a 153-vB child, and its own fee (its anchor not counted). */
static void step_price(size_t i, uint32_t *vs, uint64_t *fp)
{
    uint8_t bare[GZ_XE_MAX_SIGNED];
    size_t bl;
    int wit;
    gz_tx_info_t info;
    uint64_t sum = 0;
    const gz_xe_step_t *s = &PLAN.step[i];
    CHECK(gz_xe_strip_witness(s->tx, s->len, bare, sizeof bare, &bl, &wit) && gz_tx_parse(bare, bl, &info));
    for (size_t o = 0; o < info.n_out; o++) {
        uint64_t v = 0;
        const uint8_t *sc;
        size_t sl;
        CHECK(gz_tx_output(bare, bl, &info, o, &v, &sc, &sl));
        sum += v;
    }
    *vs = (uint32_t)((3 * bl + s->len + 3) / 4) + GZ_XC_CHILD_VSIZE;
    *fp = PLAN.node[s->node].in_amount - sum;
}

/* The bid the schedule gives at L blocks lost, `limit` the step's share less the reserve. */
static uint64_t want_fee(uint32_t L, uint32_t vs, uint64_t fp, uint64_t limit)
{
    uint64_t start = gz_xc_fee_at(110, vs, fp), c = gz_xc_fee_at(L >= 40 ? (uint64_t)1 << 40 : (uint64_t)110 << L, vs, fp);
    uint64_t f = c > start ? c : start;
    if (limit < start) limit = start;
    return f < limit ? f : limit;
}

/* The txid of the last child the engine sent (BC's last package child). */
static int last_child(uint8_t txid[32])
{
    for (size_t i = NBC; i-- > 0;)
        if (BC_CHILD[i]) { memcpy(txid, BC[i], 32); return 1; }
    return 0;
}

static void rescan(void)
{
    for (size_t i = 0; i < NW; i++)
        if (W[i].used && !W[i].fresh) report(&W[i], 0);
    settle();
    deliver_results();
}

/* exit_spend records of what GZ_XE_SPEND_DATED, and the last one's package fee and field 18. */
static size_t dated_spends(uint64_t *fee, uint8_t carries[32])
{
    size_t n = 0;
    for (size_t k = 0; k < NJ; k++) {
        gz_bytes_t s = { JPOOL + J[k].off, J[k].len }, v;
        if (J[k].type != GZ_XE_REC_SPEND || gz_rec_find(s, 2, &v) != 1 || v.data[0] != GZ_XE_SPEND_DATED) continue;
        n++;
        if (fee && gz_rec_find(s, 8, &v) == 1 && v.len == 8) *fee = gz_get_u64(v.data);
        if (carries && gz_rec_find(s, 18, &v) == 1 && v.len == 32) memcpy(carries, v.data, 32);
    }
    return n;
}

/* The climb under attack: the attacker evicts the child before every block
 * and the step is held out of blocks. Each tip: one child, a fresh txid, the
 * fee x2 per block lost until the share; at the share still a fresh txid
 * each tip. A seen eviction pushes at once, the incremental fee higher, L
 * unchanged. Then released: the path confirms within its budget, and the
 * coin pays exactly what the confirmed children paid. */
static void test_dated_climb(void)
{
    int m;
    uint32_t vs, date;
    uint64_t fp, last_fee = 0, pkg = 0;
    uint8_t seen[64][32], carries[32], c[32];
    size_t n_seen = 0;
    const uint64_t S = 100000, limit = 25000 / 4 - 153;   /* T / n less the reserve (153 vB x 1 sat/vB) */
    fresh_member(4, 2, &m);
    CHECK(PLAN.n_steps == 4);
    dated_port();
    EST = 0; CHILD_MODE = 0; NCC = 0;
    add_coin(1000000);
    date = TIP + 34;
    dated_set(S, date, 0);
    CHECK(gz_xe_dated_path(&X) == NULL);
    begin(GZ_XE_WHY_USER);
    step_price(0, &vs, &fp);
    /* the first send: the step with a wallet child at the start (0.11 sat/vB) */
    CHECK(NCC == 1);
    CHECK(CC[0].fee == gz_xc_fee_at(110, vs, fp) && CC[0].lock == TIP && CC[0].anchor == 240);
    CHECK(EST_BLOCKS == date - TIP);                   /* the estimate asked for the blocks left to the date */
    CHECK(memcmp(CC[0].parent, step_txid(0), 32) == 0);
    CHECK(gz_xe_dated_path(&X) != NULL && gz_xe_dated_path(&X)->n == 4 && gz_xe_dated_path(&X)->L == 0);
    CHECK(gz_xe_dated_path(&X)->due_tip == TIP && gz_xe_dated_path(&X)->stake == S);
    CHECK(NPKG == 1 && last_child(c));
    memcpy(seen[n_seen++], c, 32);
    /* recorded before it went: what 6 (GZ_XE_SPEND_DATED), the package's fee, field 18 the step */
    CHECK(dated_spends(&pkg, carries) == 1);
    CHECK(pkg == fp + CC[0].fee && memcmp(carries, step_txid(0), 32) == 0);
    /* attacked: 14 blocks, each child evicted, the step held out */
    memcpy(HOLD, step_txid(0), 32);
    HOLD_ON = 1;
    for (uint32_t k = 1; k <= 14; k++) {
        size_t before = NCC;
        CHECK(last_child(c));
        chain_vanish(c);
        block();
        CHECK(NCC == before + 1);
        CHECK(CC[NCC - 1].fee == want_fee(k, vs, fp, limit));
        CHECK(CC[NCC - 1].lock == TIP);
        CHECK(gz_xe_dated_path(&X)->L == k);
        CHECK(CC[NCC - 1].fee <= 25000 / 4);           /* never past the share */
        CHECK(last_child(c));
        for (size_t j = 0; j < n_seen; j++) CHECK(memcmp(seen[j], c, 32) != 0);   /* a fresh txid every tip */
        if (n_seen < 64) memcpy(seen[n_seen++], c, 32);
        last_fee = CC[NCC - 1].fee;
    }
    CHECK(last_fee == limit);                          /* at the share by now */
    CHECK(dated_spends(NULL, NULL) == 15);
    /* a seen eviction at the same tip: pushed at once, the incremental fee higher
     * (within the share: the reserve), L unchanged; told twice, pushed once */
    {
        gz_outpoint_t a;
        size_t before = NCC;
        uint32_t L = gz_xe_dated_path(&X)->L;
        memcpy(a.txid, step_txid(0), 32);
        a.vout = PLAN.node[PLAN.step[0].node].n_out - 1u;
        chain_force(&a);
        rescan();
        CHECK(NCC == before + 1);
        CHECK(CC[NCC - 1].fee == limit + 153 && CC[NCC - 1].tip == TIP);
        CHECK(gz_xe_dated_path(&X)->L == L);
        rescan();
        CHECK(NCC == before + 1);
        {
            /* the same eviction told again (a view that repeats itself): no second push */
            uint8_t ab[36];
            int sp;
            op36(&a, ab);
            sp = spender(ab);
            CHECK(sp >= 0);
            if (sp >= 0) chain_ev(GZ_CHAIN_OUTPOINT_SPENT, 0, &a, T[sp].txid, 0);
            CHECK(NCC == before + 1);
        }
        /* a second eviction in the same tip: no second push (D-cyc-10: one
         * eviction push a tip, the one increment D-cyc-1 reserves) */
        chain_force(&a);
        rescan();
        CHECK(NCC == before + 1);
        CHECK(gz_xe_dated_path(&X)->L == L);
        chain_vanish(BC[NBC - 1]);                     /* (refused anyway: the forced spend holds the anchor) */
    }
    /* released: the path confirms; the honest bill within the late budget */
    for (size_t k = 0; k < NT; k++)
        if (T[k].live && T[k].height == 0 && T[k].n_in == 1 && T[k].version == 2) evict((int)k);   /* the forced spend goes */
    block();                                           /* a last held block: the next tip's child goes in */
    HOLD_ON = 0;
    for (int b = 0; b < 30 && gz_xe_step_state(&X, 3) < GZ_XE_ST_CONFIRMED; b++) block();
    CHECK(gz_xe_step_state(&X, 0) >= GZ_XE_ST_CONFIRMED && gz_xe_step_state(&X, 3) >= GZ_XE_ST_CONFIRMED);
    CHECK(TIP < date);
    for (int b = 0; b < 4; b++) block();
    {
        /* what the member keeps: its coin, less what the confirmed children
         * paid, plus the anchors they took; the engine's account of the path
         * is the chain's */
        const gz_xc_path_t *p = gz_xe_dated_path(&X);
        uint8_t cur[32], ob[36];
        uint64_t v = 1000000, sum = 0;
        uint32_t k = 0;
        int s;
        memcpy(cur, COIN0, 32);
        for (;;) {
            memcpy(ob, cur, 32);
            memset(ob + 32, 0, 4);
            if ((s = spender(ob)) < 0 || T[s].height == 0) break;
            sum += 240u + v - T[s].outv[0];
            v = T[s].outv[0];
            memcpy(cur, T[s].txid, 32);
            k++;
        }
        CHECK(p != NULL);
        CHECK(k == 4);                                 /* one child per step confirmed */
        CHECK(p && p->paid == sum);
        CHECK(sum <= gz_xc_budget(p, TIP));
        CHECK(sum >= limit);                           /* step 0's child at the share */
        CHECK(v == 1000000 + 240u * k - sum);
    }
}

static void redated(void)
{
    dated_port();
    dated_set(100000, TIP0 + 34, 2);
}

/* A restart: nothing of the path is journaled but its children's exit_spend.
 * L comes back from exit_started's tip, n from the plan and the extra
 * levels, and what the path paid from the children recorded and the
 * anchor's confirmed spender (D-cyclefix-9). */
static void test_dated_restart(void)
{
    int m;
    uint32_t vs;
    uint64_t fp, fee0 = 0;
    uint8_t c[32];
    gz_action_kind_t first[2];
    const uint64_t limit = 25000 / 6 - 153;
    fresh_member(4, 2, &m);
    redated();
    EST = 0; CHILD_MODE = 0; NCC = 0;
    add_coin(500000);
    begin(GZ_XE_WHY_USER);
    CHECK(gz_xe_dated_path(&X)->n == 6);               /* four tree steps, the commitment and the claim */
    step_price(0, &vs, &fp);
    memcpy(HOLD, step_txid(0), 32);
    HOLD_ON = 1;
    for (int k = 1; k <= 3; k++) {
        CHECK(last_child(c));
        chain_vanish(c);
        block();
    }
    CHECK(gz_xe_dated_path(&X)->L == 3 && CC[NCC - 1].fee == want_fee(3, vs, fp, limit));
    {
        uint8_t before[32];
        size_t nb = NBC;
        CHECK(last_child(before));
        RESTART_HOOK = redated;
        restart(first);
        RESTART_HOOK = NULL;
        /* the push at the same tip after the restart: the same fee, never the same bytes */
        CHECK(last_child(c) && NBC > nb && memcmp(c, before, 32) != 0);
        CHECK(count_bcast_after(before, nb) == 0);
        CHECK(CC[NCC - 1].lock == TIP - 1);           /* the same fee at the same tip: a block back */
    }
    CHECK(gz_xe_dated_path(&X) != NULL && gz_xe_dated_path(&X)->L == 3 && gz_xe_dated_path(&X)->n == 6);
    CHECK(gz_xe_dated_path(&X)->due_tip == TIP0);
    CHECK(last_child(c));
    chain_vanish(c);
    block();
    CHECK(gz_xe_dated_path(&X)->L == 4 && CC[NCC - 1].fee == want_fee(4, vs, fp, limit) && CC[NCC - 1].lock == TIP);
    /* step 0 released and confirmed with our child; step 1 attacked; a restart then */
    HOLD_ON = 0;
    for (int b = 0; b < 6 && gz_xe_step_state(&X, 0) < GZ_XE_ST_CONFIRMED; b++) block();
    CHECK(gz_xe_step_state(&X, 0) == GZ_XE_ST_CONFIRMED);
    fee0 = CC[NCC - 1].fee;
    memcpy(HOLD, step_txid(1), 32);
    HOLD_ON = 1;
    if (last_child(c)) chain_vanish(c);                /* step 1's child, evicted once */
    block();
    {
        /* the child that confirmed step 0: the pretend chain's spender of its anchor */
        uint8_t ab[36];
        gz_outpoint_t a;
        int s;
        memcpy(a.txid, step_txid(0), 32);
        a.vout = PLAN.node[PLAN.step[0].node].n_out - 1u;
        op36(&a, ab);
        s = spender(ab);
        CHECK(s >= 0 && T[s].height > 0);
        if (s >= 0) fee0 = 240u + 500000u - T[s].outv[0];
    }
    CHECK(gz_xe_step_state(&X, 0) == GZ_XE_ST_CONFIRMED);   /* not yet buried: its anchor is still watched */
    CHECK(gz_xe_dated_path(&X)->paid == fee0);
    RESTART_HOOK = redated;
    restart(first);
    RESTART_HOOK = NULL;
    CHECK(gz_xe_dated_path(&X) != NULL && gz_xe_dated_path(&X)->paid == fee0);
    CHECK(gz_xe_dated_path(&X)->L >= 4);
    /* the next push uses the rolling share: (T - paid) / k, k = 5 */
    {
        size_t before = NCC;
        uint32_t vs1;
        uint64_t fp1;
        step_price(1, &vs1, &fp1);
        if (last_child(c)) chain_vanish(c);
        block();
        CHECK(NCC == before + 1);
        CHECK(CC[NCC - 1].fee == want_fee(gz_xe_dated_path(&X)->L, vs1, fp1, (25000 - fee0) / 5 - 153));
    }
    /* step 0 buried: its anchor is no longer watched, so after a restart the
     * path counts the most that step's children paid (D-cyc-4), never less
     * than the child that confirmed it */
    CHECK(gz_xe_step_state(&X, 0) == GZ_XE_ST_BURIED);
    {
        uint64_t most = 0;
        for (size_t k = 0; k < NCC; k++)
            if (memcmp(CC[k].parent, step_txid(0), 32) == 0 && CC[k].fee > most) most = CC[k].fee;
        RESTART_HOOK = redated;
        restart(first);
        RESTART_HOOK = NULL;
        CHECK(gz_xe_dated_path(&X) != NULL && gz_xe_dated_path(&X)->paid == most);
        CHECK(most >= fee0 && most > 0);
    }
}

/* Not protected: no child port, no coin, a child the engine refuses, or a
 * first share below the start fee. The anchor-only child goes (fixed bytes),
 * once a tip; the notice once. */
static void test_dated_unprotected(void)
{
    int m;
    uint8_t c[32];
    for (int mode = 0; mode < 5; mode++) {
        unsigned long refused;
        fresh_member(4, 2, &m);
        EST = 0; NCC = 0;
        CHILD_MODE = mode;                              /* 0 here means: no port at all */
        if (mode) dated_port();
        add_coin(500000);
        dated_set(100000, TIP + 34, 0);
        memcpy(HOLD, step_txid(0), 32);                 /* held out of blocks: sent again every tip */
        HOLD_ON = 1;
        refused = (unsigned long)X.port_refused;
        begin(GZ_XE_WHY_USER);
        CHECK(last_child(c) && memcmp(c, PLAN.step[0].child_txid, 32) == 0);
        CHECK(count_log("exit_dated_unprotected") == 1);
        CHECK(dated_spends(NULL, NULL) == 0);
        block();
        block();
        CHECK(count_log("exit_dated_unprotected") == 1);
        CHECK(count_bcast_after(PLAN.step[0].child_txid, 0) >= 2);
        CHECK((unsigned long)X.port_refused == refused + (mode >= 2 ? 3u : 0u));
    }
    /* a first share below the start fee: noted, yet the child goes at its
     * start fee, four start fees inside the late budget (D-cyc-9 as amended) */
    {
        uint32_t vs;
        uint64_t fp;
        fresh_member(4, 2, &m);
        dated_port();
        EST = 6000; CHILD_MODE = 0; NCC = 0;
        add_coin(500000);
        dated_set(10000, TIP + 34, 0);
        begin(GZ_XE_WHY_USER);
        step_price(0, &vs, &fp);
        CHECK(NCC == 1 && CC[0].fee == gz_xc_fee_at(6000, vs, fp));
        CHECK(CC[0].fee > 10000 / 4 / 4 && 4 * CC[0].fee <= 9000);
        CHECK(count_log("exit_dated_unprotected") == 1);
        CHECK(dated_spends(NULL, NULL) == 1);
        /* four start fees past the late budget: no wallet child at all */
        fresh_member(4, 2, &m);
        dated_port();
        EST = 20000; CHILD_MODE = 0; NCC = 0;
        add_coin(500000);
        dated_set(10000, TIP + 34, 0);
        begin(GZ_XE_WHY_USER);
        CHECK(NCC == 0 && count_log("exit_dated_unprotected") == 1 && dated_spends(NULL, NULL) == 0);
        EST = 0;
    }
    /* undated: nothing changes (the anchor-only child, no port call) */
    fresh_member(4, 2, &m);
    dated_port();
    EST = 0; CHILD_MODE = 0; NCC = 0;
    dated_set(0, TIP + 34, 0);
    begin(GZ_XE_WHY_USER);
    CHECK(NCC == 0 && last_child(c) && memcmp(c, PLAN.step[0].child_txid, 32) == 0);
    CHECK(!has_log("exit_dated_unprotected") && gz_xe_dated_path(&X) == NULL);
    /* told late: dated from the next tip on, its L counted from the start */
    dated_set(100000, TIP + 30, 0);
    add_coin(500000);
    memcpy(HOLD, step_txid(0), 32);
    HOLD_ON = 1;
    block();
    CHECK(NCC == 1 && gz_xe_dated_path(&X)->L == 1 && gz_xe_dated_path(&X)->due_tip == TIP - 1);
    /* the date moved: the stake and date follow, L and r0 stay */
    dated_set(200000, TIP + 20, 0);
    CHECK(gz_xe_dated_path(&X)->stake == 200000 && gz_xe_dated_path(&X)->date == TIP + 20 && gz_xe_dated_path(&X)->L == 1);
    CHECK(gz_xe_dated_path(&X)->late_from == TIP + 20 - 3);
    dated_set(0, 0, 0);
    CHECK(gz_xe_dated_path(&X) == NULL);
    HOLD_ON = 0;
}

/* Any transaction of the pretend chain, live or gone. */
static int tx_any(const uint8_t txid[32])
{
    for (size_t i = 0; i < NT; i++)
        if (memcmp(T[i].txid, txid, 32) == 0) return (int)i;
    return -1;
}

/* A mempool transaction `txid` spending `o` (evicting its rival). */
static void chain_put(const uint8_t txid[32], const gz_outpoint_t *o)
{
    uint8_t b[36];
    ctx_t *t;
    int s;
    op36(o, b);
    if ((s = spender(b)) >= 0) evict(s);
    t = &T[NT++];
    memset(t, 0, sizeof *t);
    memcpy(t->txid, txid, 32);
    t->n_in = 1;
    t->seq[0] = 0xffffffffu;
    memcpy(t->in[0], b, 36);
    t->n_out = 1;
    t->version = 3;
    t->live = 1;
}

static void anchor_of(size_t i, gz_outpoint_t *a)
{
    memcpy(a->txid, step_txid(i), 32);
    a->vout = PLAN.node[PLAN.step[i].node].n_out - 1u;
}

/* The share at the limit with the levels after the tree counted (rev260a M2):
 * a path of four tree steps, the commitment and the claim takes (T - paid) / 6
 * per step, never / 4, so the tree steps leave the later levels their budget. */
static void test_dated_k_binds(void)
{
    int m;
    uint32_t vs;
    uint64_t fp;
    uint8_t c[32];
    const uint64_t limit = 25000 / 6 - 153;
    fresh_member(4, 2, &m);
    dated_port();
    EST = 0; CHILD_MODE = 0; NCC = 0;
    add_coin(1000000);
    dated_set(100000, TIP + 34, 2);
    begin(GZ_XE_WHY_USER);
    step_price(0, &vs, &fp);
    CHECK(gz_xe_dated_path(&X) != NULL && gz_xe_dated_path(&X)->n == 6);
    memcpy(HOLD, step_txid(0), 32);
    HOLD_ON = 1;
    for (uint32_t k = 1; k <= 14; k++) {
        CHECK(last_child(c));
        chain_vanish(c);
        block();
        CHECK(CC[NCC - 1].fee == want_fee(k, vs, fp, limit));
    }
    CHECK(CC[NCC - 1].fee == limit);                   /* the share binds at six levels */
    HOLD_ON = 0;
}

/* Nine children, one more than the ring holds (rev260a M1, rev260b M1): the
 * first, out of the ring, comes back and confirms the step; the path counts
 * the most a child that left the ring paid, here the first's own fee, never
 * the dearer ones still in the ring (D-cyc-10). Or the anchor-only child
 * confirms it: nothing, though the ring has wrapped. */
static void ring_run(int anchor_only)
{
    int m, e = -1, s;
    uint8_t first[32], c[32], ab[36];
    uint64_t most = 0;
    gz_outpoint_t a;
    fresh_member(4, 2, &m);
    dated_port();
    EST = 0; CHILD_MODE = 0; NCC = 0;
    add_coin(1000000);
    dated_set(100000, TIP + 34, 0);
    begin(GZ_XE_WHY_USER);
    CHECK(NCC == 1 && last_child(first));
    memcpy(HOLD, step_txid(0), 32);
    HOLD_ON = 1;
    for (int k = 1; k <= 8; k++) {
        CHECK(last_child(c));
        chain_vanish(c);
        block();
    }
    CHECK(NCC == GZ_XE_DATED_RING + 1);
    CHECK(last_child(c));
    chain_vanish(c);
    anchor_of(0, &a);
    if (anchor_only) {
        chain_put(PLAN.step[0].child_txid, &a);
    } else {
        e = tx_any(first);                             /* a node that kept the first child */
        CHECK(e >= 0);
        if (e >= 0) { T[e].live = 1; T[e].height = 0; }
    }
    memcpy(HOLD, step_txid(1), 32);                    /* step 1 held: only step 0's bill counts */
    for (int b = 0; b < 6 && gz_xe_step_state(&X, 0) < GZ_XE_ST_CONFIRMED; b++) block();
    block();
    block();
    op36(&a, ab);
    s = spender(ab);
    CHECK(s >= 0 && T[s].height > 0 && (anchor_only || s == e));
    CHECK(X.dc[0].n_ring == GZ_XE_DATED_RING + 1);     /* one child out of the ring */
    for (size_t k = 0; k < NCC; k++)
        if (memcmp(CC[k].parent, step_txid(0), 32) == 0 && CC[k].fee > most) most = CC[k].fee;
    CHECK(most > CC[0].fee);
    CHECK(gz_xe_dated_path(&X) != NULL && gz_xe_dated_path(&X)->paid == (anchor_only ? 0 : CC[0].fee));
    HOLD_ON = 0;
}

static void test_dated_ring(void)
{
    ring_run(0);
    ring_run(1);
}

/* Spenders of the anchor that are not ours: the step's anchor-only child is
 * no eviction (no push), and a foreign child that confirms the step costs the
 * path nothing (no over-count while the ring holds every child). */
static void test_dated_foreign(void)
{
    int m, s;
    uint8_t c[32], ab[36];
    gz_outpoint_t a;
    size_t before;
    fresh_member(4, 2, &m);
    dated_port();
    EST = 0; CHILD_MODE = 0; NCC = 0;
    add_coin(1000000);
    dated_set(100000, TIP + 34, 0);
    begin(GZ_XE_WHY_USER);
    memcpy(HOLD, step_txid(0), 32);
    HOLD_ON = 1;
    CHECK(last_child(c));
    chain_vanish(c);
    block();
    CHECK(NCC == 2);
    anchor_of(0, &a);
    chain_put(PLAN.step[0].child_txid, &a);            /* the anchor-only child holds the anchor */
    rescan();
    CHECK(NCC == 2);                                   /* not an eviction: no push */
    before = NCC;
    chain_force(&a);                                   /* another party's child */
    rescan();
    CHECK(NCC == before + 1);                          /* an eviction: pushed at once */
    memcpy(HOLD, step_txid(1), 32);
    for (int b = 0; b < 6 && gz_xe_step_state(&X, 0) < GZ_XE_ST_CONFIRMED; b++) block();
    block();
    block();
    op36(&a, ab);
    s = spender(ab);
    CHECK(s >= 0 && T[s].height > 0 && T[s].version == 2);   /* the other party's child confirmed it */
    CHECK(gz_xe_dated_path(&X) != NULL && gz_xe_dated_path(&X)->paid == 0);
    HOLD_ON = 0;
}

/* Past the deadline (D-cyc-8 as amended): bids while tip + k can still meet
 * it, then none: no wallet child, no exit_spend, the anchor-only child every
 * tip, exit_dated_past once and never exit_dated_unprotected. The path told
 * again unchanged each tip notes nothing more (rev260b L1); a new deadline,
 * also out of reach, is noted again. */
static void test_dated_past(void)
{
    int m;
    uint8_t c[32];
    uint32_t date;
    size_t n, spends;
    fresh_member(4, 2, &m);
    dated_port();
    EST = 0; CHILD_MODE = 0; NCC = 0;
    add_coin(1000000);
    date = TIP + 6;                                    /* four levels: the last bid at date - 4 */
    dated_set(100000, date, 0);
    begin(GZ_XE_WHY_USER);
    memcpy(HOLD, step_txid(0), 32);
    HOLD_ON = 1;
    for (int k = 0; k < 2; k++) {
        CHECK(last_child(c));
        chain_vanish(c);
        block();
    }
    CHECK(TIP + 4 == date && NCC == 3);                /* a bid at the last tip the date can be met from */
    CHECK(!has_log("exit_dated_past"));
    n = NCC;
    spends = dated_spends(NULL, NULL);
    CHECK(last_child(c));
    chain_vanish(c);
    block();
    CHECK(NCC == n && count_log("exit_dated_past") == 1);
    CHECK(!has_log("exit_dated_unprotected"));
    for (int k = 0; k < 3; k++) {
        dated_set(100000, date, 0);                    /* told again, unchanged */
        block();
    }
    CHECK(NCC == n);                                   /* no wallet child asked for past the deadline */
    CHECK(dated_spends(NULL, NULL) == spends);
    CHECK(count_log("exit_dated_past") == 1);
    CHECK(!has_log("exit_dated_unprotected"));
    CHECK(last_child(c) && memcmp(c, PLAN.step[0].child_txid, 32) == 0);
    CHECK(count_bcast_after(PLAN.step[0].child_txid, 0) >= 4);
    dated_set(100000, date + 1, 0);                    /* a new deadline, still out of reach */
    block();
    CHECK(count_log("exit_dated_past") == 2 && NCC == n);
    /* rev260c L2: the stake cleared and the same path told again, each tip: not noted again */
    for (int k = 0; k < 4; k++) {
        dated_set(0, 0, 0);
        dated_set(100000, date + 1, 0);
        block();
    }
    CHECK(count_log("exit_dated_past") == 2 && NCC == n);
    HOLD_ON = 0;
}

/* What the chain says the member's coin paid for the path's children. */
static uint64_t confirmed_children(uint32_t *k_out)
{
    uint8_t cur[32], ob[36];
    uint64_t v = 0, sum = 0;
    uint32_t k = 0;
    int s;
    memcpy(cur, COIN0, 32);
    for (size_t t = 0; t < NT; t++)
        if (memcmp(T[t].txid, COIN0, 32) == 0) v = T[t].outv[0];
    for (;;) {
        memcpy(ob, cur, 32);
        memset(ob + 32, 0, 4);
        if ((s = spender(ob)) < 0 || T[s].height == 0) break;
        sum += 240u + v - T[s].outv[0];
        v = T[s].outv[0];
        memcpy(cur, T[s].txid, 32);
        k++;
    }
    *k_out = k;
    return sum;
}

/* The wallet children asked for step s. */
static size_t children_of(size_t s)
{
    size_t c = 0;
    for (size_t k = 0; k < NCC; k++)
        if (memcmp(CC[k].parent, step_txid(s), 32) == 0) c++;
    return c;
}

/* Four steps, a 100,000 stake, the date 34 blocks on, the estimate setting
 * step 0's start fee at `per_step`; step 0 held out of blocks for the first
 * `hold` tips (a market that does not mine its anchor-only child), then run
 * to the end. What the member's coin paid, and *k its children confirmed. */
static uint64_t room_run(uint64_t per_step, int hold, uint32_t *k)
{
    int m;
    uint32_t vs;
    uint64_t fp;
    fresh_member(4, 2, &m);
    dated_port();
    CHILD_MODE = 0; NCC = 0;
    add_coin(10000000);
    step_price(0, &vs, &fp);
    EST = (uint32_t)((per_step + fp) * 1000u / vs);
    dated_set(100000, TIP + 34, 0);
    if (hold) {
        memcpy(HOLD, step_txid(0), 32);
        HOLD_ON = 1;
    }
    begin(GZ_XE_WHY_USER);
    for (int b = 0; b < hold; b++) block();
    HOLD_ON = 0;
    for (int b = 0; b < 60 && gz_xe_step_state(&X, 3) < GZ_XE_ST_CONFIRMED; b++) block();
    for (int b = 0; b < 4; b++) block();
    CHECK(gz_xe_step_state(&X, 3) >= GZ_XE_ST_CONFIRMED);
    EST = 0;
    return confirmed_children(k);
}

/* D-cyc-9 as amended (rev260b H1's and rev260c H1's probes): a step is bid
 * only while the whole remaining path fits, k start fees inside the late
 * budget less paid, the step that completes it inside the stake less paid.
 * The member completes the path for less than the stake or pays nothing,
 * never part of it and then the stake. */
static void test_dated_room(void)
{
    uint32_t k = 0;
    uint64_t sum;
    /* 281 sat/vB (90,000 a step), held as such a market holds an anchor-only
     * child: the path cannot fit, nothing is paid (347,908 at review B's
     * head, 90,000 and the stake at review C's) */
    sum = room_run(90000, 40, &k);
    CHECK(sum == 0 && k == 0 && NCC == 0);
    CHECK(gz_xe_dated_path(&X) != NULL && gz_xe_dated_path(&X)->paid == 0);
    CHECK(count_log("exit_dated_unprotected") == 1 && count_log("exit_dated_past") == 1);
    CHECK(!has_log("exit_spend_asked"));
    /* the same where the anchor-only steps are mined for nothing (the
     * pretend chain, review C's R1): steps 0 to 2 get no wallet child; the
     * last, completing the path, bids inside the stake less paid */
    sum = room_run(90000, 0, &k);
    CHECK(children_of(0) == 0 && children_of(1) == 0 && children_of(2) == 0 && children_of(3) >= 1);
    CHECK(k == 1 && sum == 90000 && sum < 100000);
    CHECK(gz_xe_dated_path(&X)->paid == sum && !has_log("exit_spend_asked"));
    /* 75 sat/vB (24,000 a step; review C's R5): four start fees (96,000)
     * pass the late budget, so step 0 gets none; once it is mined the three
     * left fit: the path completes for less than the stake, never 68,777
     * paid and then the stake lost */
    sum = room_run(24000, 0, &k);
    CHECK(children_of(0) == 0 && k == 3 && sum == 68777 && sum <= 90000);
    CHECK(gz_xe_dated_path(&X)->paid == sum);
    /* held: nothing at all */
    sum = room_run(24000, 40, &k);
    CHECK(sum == 0 && k == 0 && NCC == 0 && count_log("exit_dated_past") == 1);
    /* 69 sat/vB (22,000 a step): the whole path fits; every step paid, the stake saved */
    sum = room_run(22000, 0, &k);
    CHECK(k == 4 && sum == 85046 && sum <= 90000 && children_of(0) >= 1);
    CHECK(gz_xe_dated_path(&X)->paid == sum && !has_log("exit_dated_past"));
}

/* D-cyc-9 as amended: judged afresh at every tip, so a falling estimate bids
 * again. Held at 75 sat/vB (the path does not fit): no wallet child. The
 * estimate falls to 69: the next tip bids step 0 at its start fee, and the
 * path completes inside the late budget. */
static void test_dated_falling(void)
{
    int m;
    uint32_t vs, k = 0;
    uint64_t fp, sum;
    fresh_member(4, 2, &m);
    dated_port();
    CHILD_MODE = 0; NCC = 0;
    add_coin(10000000);
    step_price(0, &vs, &fp);
    EST = (uint32_t)((24000 + fp) * 1000u / vs);
    dated_set(100000, TIP + 34, 0);
    memcpy(HOLD, step_txid(0), 32);
    HOLD_ON = 1;
    begin(GZ_XE_WHY_USER);
    for (int b = 0; b < 3; b++) block();
    CHECK(NCC == 0 && count_log("exit_dated_unprotected") == 1);
    EST = (uint32_t)((22000 + fp) * 1000u / vs);
    block();
    CHECK(NCC == 1 && CC[0].fee == gz_xc_fee_at(EST, vs, fp) && CC[0].tip == TIP);
    HOLD_ON = 0;
    for (int b = 0; b < 60 && gz_xe_step_state(&X, 3) < GZ_XE_ST_CONFIRMED; b++) block();
    for (int b = 0; b < 4; b++) block();
    CHECK(gz_xe_step_state(&X, 3) >= GZ_XE_ST_CONFIRMED);
    /* the pretend chain mines step 0's earlier anchor-only child, so that
     * step costs nothing; every later step bids, inside the late budget */
    sum = confirmed_children(&k);
    CHECK(NCC == 4 && children_of(1) == 1 && children_of(2) == 1 && children_of(3) == 1);
    CHECK(k == 3 && sum == 63046 && sum <= 90000);
    CHECK(gz_xe_dated_path(&X) != NULL && gz_xe_dated_path(&X)->paid == sum);
    EST = 0;
}

/* D-cyc-9 as amended: the step that completes the path may bid up to the
 * stake less paid. At the whole stake with nothing paid before, the cap's
 * judge has no gain to rescue it, so past the cap it asks (review C: the
 * refusal branch reached, here with a 1-sat cap): one exit_spend record and
 * one exit_spend_asked for the step and fee however many tips, the
 * anchor-only child instead, and nothing on the asked ring the sweeps and
 * bumps share, then or after a restart (rev260b L2). */
static void test_dated_asked(void)
{
    int m;
    uint32_t vs;
    uint64_t fp, stake, fee = 0;
    uint8_t c[32];
    gz_action_kind_t first[2];
    fresh_member(4, 2, &m);
    dated_port();
    CHILD_MODE = 0; NCC = 0;
    add_coin(10000000);
    step_price(3, &vs, &fp);
    EST = 75000;
    stake = gz_xc_fee_at(EST, vs, fp);
    gz_xe_set_fee_cap(&X, 1);
    dated_set(stake, TIP + 34, 0);
    memcpy(HOLD, step_txid(3), 32);
    HOLD_ON = 1;
    begin(GZ_XE_WHY_USER);
    for (int b = 0; b < 20 && gz_xe_step_state(&X, 2) < GZ_XE_ST_CONFIRMED; b++) block();
    CHECK(gz_xe_step_state(&X, 2) >= GZ_XE_ST_CONFIRMED);
    for (int b = 0; b < 3; b++) block();
    CHECK(children_of(0) == 0 && children_of(1) == 0 && children_of(2) == 0);
    CHECK(children_of(3) >= 3);                        /* a child every tip, each at the whole stake */
    for (size_t k = 0; k < NCC; k++) CHECK(CC[k].fee == stake);
    CHECK(count_log("exit_spend_asked") == 1);         /* one record per step and fee, not one a tip */
    CHECK(dated_spends(&fee, NULL) == 1 && fee == stake + fp);
    CHECK(last_child(c) && memcmp(c, PLAN.step[3].child_txid, 32) == 0);   /* the anchor-only child instead */
    CHECK(X.n_asked == 0);                             /* off the shared asked ring */
    restart(first);
    CHECK(X.n_asked == 0);                             /* nor put there at load */
    HOLD_ON = 0;
    EST = 0;
}

/* A held market (every step needs its package at the market) of `before`
 * a step until step 0 is mined, then `after` for good; the date tip + 34.
 * What the member's coin paid, *k its children confirmed, *saved 1 if step 3
 * confirmed by the date. */
#define SUNK_RISE1 90777u
#define SUNK_SPIKE1 86971u
static uint64_t sunk_run(uint64_t before, uint64_t after, uint32_t *k, int *saved)
{
    int m;
    uint32_t vs, date, done_at = 0;
    uint64_t fp, sum;
    fresh_member(4, 2, &m);
    dated_port();
    CHILD_MODE = 0; NCC = 0;
    add_coin(10000000);
    step_price(0, &vs, &fp);
    NMKT = 0;
    for (size_t s = 0; s < 4; s++) memcpy(MKT[NMKT++], step_txid(s), 32);
    CHILD_RBF = 1;                       /* a dearer child replaces step 1's first */
    date = TIP + 34;
    EST = (uint32_t)((before + fp) * 1000u / vs);
    MARKET = EST;
    dated_set(100000, date, 0);
    begin(GZ_XE_WHY_USER);
    for (int b = 0; b < 40; b++) {
        uint64_t per = gz_xe_step_state(&X, 0) >= GZ_XE_ST_CONFIRMED ? after : before;
        EST = (uint32_t)((per + fp) * 1000u / vs);
        MARKET = EST;
        block();
        if (!done_at && gz_xe_step_state(&X, 3) >= GZ_XE_ST_CONFIRMED) done_at = TIP;
    }
    *saved = done_at != 0 && done_at <= date;
    sum = confirmed_children(k);
    MARKET = 0; NMKT = 0; EST = 0; CHILD_RBF = 0;
    return sum;
}

/* D-cyc-9 as amended twice (review D of #260, H1): once the path has paid,
 * what it paid is sunk, so the rest may spend up to the stake less paid; a
 * market that rises after step 0 no longer drops a path that still fits.
 * RISE1: 69 sat/vB until step 0 is mined, then 75 (review D lost 122,000:
 * 22,000 and the stake). SPIKE1: 1,000 a step for step 0, then 30,000 a step
 * (review D lost 101,000). Both finish inside the stake and save it: 90,777
 * and 86,971 (step 2 is the smaller). */
static void test_dated_sunk(void)
{
    uint32_t k = 0;
    int saved = 0;
    uint64_t sum;
    sum = sunk_run(22000, 24000, &k, &saved);
    CHECK(saved && k == 4 && sum == SUNK_RISE1 && sum <= 100000);
    CHECK(gz_xe_dated_path(&X) != NULL && gz_xe_dated_path(&X)->paid == sum);
    CHECK(!has_log("exit_dated_past") && !has_log("exit_spend_asked"));
    sum = sunk_run(1000, 30000, &k, &saved);
    CHECK(saved && k == 4 && sum == SUNK_SPIKE1 && sum <= 100000);
    CHECK(gz_xe_dated_path(&X)->paid == sum);
    CHECK(!has_log("exit_dated_past") && !has_log("exit_spend_asked"));
}

/* Review D of #260, L2: every remaining level is priced at the largest
 * remaining step's start fee, not the current step's. The anchor-only steps
 * are mined for nothing; the estimate puts step 3 (167 vB) at 50,000 and the
 * smaller step 2 (124 vB) below 45,000. Steps 0 and 1 cannot fit; at step 2,
 * two levels at step 2's size would fit 90,000 but at step 3's do not, so
 * step 2 gets no wallet child either; step 3 completes the path alone. */
static void test_dated_level(void)
{
    int m;
    uint32_t vs = 0, vs2 = 0, k = 0;
    uint64_t fp = 0, fp2 = 0, sum;
    fresh_member(4, 2, &m);
    dated_port();
    CHILD_MODE = 0; NCC = 0;
    add_coin(10000000);
    step_price(3, &vs, &fp);
    step_price(2, &vs2, &fp2);
    EST = (uint32_t)((50000 + fp) * 1000u / vs);
    CHECK(2 * gz_xc_fee_at(EST, vs2, fp2) <= 90000 && 2 * gz_xc_fee_at(EST, vs, fp) > 90000);
    dated_set(100000, TIP + 34, 0);
    begin(GZ_XE_WHY_USER);
    for (int b = 0; b < 60 && gz_xe_step_state(&X, 3) < GZ_XE_ST_CONFIRMED; b++) block();
    for (int b = 0; b < 4; b++) block();
    CHECK(gz_xe_step_state(&X, 3) >= GZ_XE_ST_CONFIRMED);
    sum = confirmed_children(&k);
    CHECK(children_of(0) == 0 && children_of(1) == 0 && children_of(2) == 0 && children_of(3) >= 1);
    CHECK(k == 1 && sum == gz_xc_fee_at(EST, vs, fp) && sum <= 100000);
    CHECK(gz_xe_dated_path(&X)->paid == sum);
    EST = 0;
}

/* D-cyc-10 (rev260b M1's probe): sixty eviction reports with distinct
 * spenders in one tip push once, the incremental fee (here 0.5 sat/vB: 77
 * sat on 153 vB) higher, L unchanged; the engine's account stays the chain's. */
static void test_dated_flood(void)
{
    int m;
    gz_outpoint_t a;
    size_t n0;
    uint32_t k = 0;
    uint64_t f0, sum;
    fresh_member(4, 2, &m);
    dated_port();
    EST = 0; CHILD_MODE = 0; NCC = 0;
    add_coin(1000000);
    DATED_INCR = 500;
    dated_set(100000, TIP + 34, 0);
    DATED_INCR = 0;
    begin(GZ_XE_WHY_USER);
    n0 = NCC;
    CHECK(n0 == 1);
    f0 = CC[0].fee;
    anchor_of(0, &a);
    for (int j = 0; j < 60; j++) {
        uint8_t fake[32];
        memset(fake, 0xa0, 32);
        fake[0] = (uint8_t)j;
        fake[1] = 0x5a;
        chain_ev(GZ_CHAIN_OUTPOINT_SPENT, 0, &a, fake, 0);
    }
    CHECK(NCC == n0 + 1);
    CHECK(CC[NCC - 1].fee == f0 + 77);
    CHECK(gz_xe_dated_path(&X) != NULL && gz_xe_dated_path(&X)->L == 0);
    rescan();
    for (int b = 0; b < 40 && gz_xe_step_state(&X, 3) < GZ_XE_ST_CONFIRMED; b++) block();
    for (int b = 0; b < 4; b++) block();
    sum = confirmed_children(&k);
    CHECK(k == 4 && gz_xe_dated_path(&X)->paid == sum);
}

/* D-cyc-8 as amended (rev260b M3's probe): held to date - 5 with six levels
 * left, the path can no longer meet its date; released, it bids nothing from
 * the late budget and its steps go with their anchor-only children. */
static void test_dated_infeasible(void)
{
    int m;
    uint8_t c[32];
    uint32_t date, k = 0;
    size_t n0;
    fresh_member(4, 2, &m);
    dated_port();
    EST = 0; CHILD_MODE = 0; NCC = 0;
    add_coin(1000000);
    date = TIP + 34;
    dated_set(100000, date, 2);
    begin(GZ_XE_WHY_USER);
    memcpy(HOLD, step_txid(0), 32);
    HOLD_ON = 1;
    while (TIP < date - 6) {
        CHECK(last_child(c));
        chain_vanish(c);
        block();
    }
    n0 = NCC;
    CHECK(CC[NCC - 1].tip == date - 6);                /* tip + k = date: still a bid */
    CHECK(last_child(c));
    chain_vanish(c);
    block();                                           /* date - 5: tip + k past the date */
    CHECK(NCC == n0 && count_log("exit_dated_past") == 1 && !has_log("exit_dated_unprotected"));
    HOLD_ON = 0;
    while (TIP < date + 3) block();
    CHECK(NCC == n0);
    CHECK(gz_xe_step_state(&X, 3) >= GZ_XE_ST_CONFIRMED);
    CHECK(confirmed_children(&k) == 0 && k == 0);
    CHECK(gz_xe_dated_path(&X) != NULL && gz_xe_dated_path(&X)->paid == 0);
}

/* rev260b L4: a step mined with its anchor unspent costs the path nothing. */
static void test_dated_unspent(void)
{
    int m, s;
    uint8_t c[32], ab[36];
    gz_outpoint_t a;
    fresh_member(4, 2, &m);
    dated_port();
    EST = 0; CHILD_MODE = 0; NCC = 0;
    add_coin(1000000);
    dated_set(100000, TIP + 34, 0);
    begin(GZ_XE_WHY_USER);
    memcpy(HOLD, step_txid(0), 32);
    HOLD_ON = 1;
    CHECK(last_child(c));
    chain_vanish(c);
    block();
    CHECK(last_child(c));
    chain_vanish(c);                                   /* the anchor unspent */
    memcpy(HOLD, step_txid(1), 32);
    block();                                           /* step 0 mined without a child */
    anchor_of(0, &a);
    op36(&a, ab);
    if ((s = spender(ab)) >= 0) {                      /* a child sent at that tip: gone again */
        chain_vanish(T[s].txid);
        rescan();
    }
    block();
    CHECK(gz_xe_step_state(&X, 0) >= GZ_XE_ST_CONFIRMED && spender(ab) < 0);
    CHECK(gz_xe_dated_path(&X) != NULL && gz_xe_dated_path(&X)->paid == 0);
    HOLD_ON = 0;
}

/* A step confirmed at the tip the path became due at is not a level done
 * late: n counts the three left (rev260b's b-due-ge). */
static void test_dated_due_tip(void)
{
    int m;
    uint64_t fee, vs;
    fresh_member(4, 2, &m);
    dated_port();
    EST = 0; CHILD_MODE = 0; NCC = 0;
    add_coin(1000000);
    CHECK(chain_try(PLAN.step[0].tx, PLAN.step[0].len, 1, &fee, &vs) == 1);   /* step 0 sent by another */
    block();                                           /* and confirmed at the tip the path is due at */
    dated_set(100000, TIP + 34, 0);
    memcpy(HOLD, step_txid(1), 32);
    HOLD_ON = 1;
    begin(GZ_XE_WHY_USER);
    block();
    block();
    CHECK(gz_xe_dated_path(&X) != NULL);
    CHECK(gz_xe_dated_path(&X)->due_tip == TIP - 2 && gz_xe_dated_path(&X)->n == 3);
    HOLD_ON = 0;
}

/* The same evicting txid told again (a view that repeats itself, rev260b
 * D-cyc-10's dedupe): twice in a tip, one push; at the next tip, already
 * pushed against, not an eviction again: the climb's own push only. */
static void test_dated_same_evictor(void)
{
    int m;
    gz_outpoint_t a;
    uint8_t ev[32];
    size_t n;
    fresh_member(4, 2, &m);
    dated_port();
    EST = 0; CHILD_MODE = 0; NCC = 0;
    add_coin(1000000);
    dated_set(100000, TIP + 34, 0);
    begin(GZ_XE_WHY_USER);
    memcpy(HOLD, step_txid(0), 32);
    HOLD_ON = 1;
    CHECK(NCC == 1);
    anchor_of(0, &a);
    memset(ev, 0xb7, 32);
    chain_ev(GZ_CHAIN_OUTPOINT_SPENT, 0, &a, ev, 0);
    CHECK(NCC == 2);                                   /* pushed against once */
    chain_ev(GZ_CHAIN_OUTPOINT_SPENT, 0, &a, ev, 0);
    CHECK(NCC == 2);                                   /* the same report again in the tip */
    block();                                           /* the next tip: the climb's push */
    n = NCC;
    chain_ev(GZ_CHAIN_OUTPOINT_SPENT, 0, &a, ev, 0);
    CHECK(NCC == n);                                   /* already pushed against: no eviction push */
    HOLD_ON = 0;
}

int main(void)
{
    gz_action_list_init(&L, LSLOTS, sizeof LSLOTS / sizeof LSLOTS[0], LBYTES, sizeof LBYTES);
#if GZ_XB_RULE_OFF != 0
    /* the rule-off build (test_exit_bundle_off1): W3's case alone, showing the loss */
    test_w3_locked();
    return check_done();
#endif
    test_plans();
    test_member_path(3, 1);
    test_member_path(4, 2);
    test_member_path(16, 3);
    test_skip(4, 2);
    test_skip(16, 3);
    test_skip(3, 1);
    test_restart(4, 2);
    test_restart(16, 3);
    test_host_s1(3);
    test_host_s1(4);
    test_host_s1(16);
    test_host_s4(4, 2, 0);
    test_host_s4(16, 3, 0);
    test_host_s4(3, 1, 0);
    test_host_s4(4, 2, 1);
    test_host_s4(16, 3, 1);
    test_classes();
    test_reorg();
    test_unsynced();
    test_failed();
    test_port();
    test_dead_sweep();
    test_host_chain();
    test_host_restart();
    test_floor();
    test_sweep_evicted();
    test_sweep_reorg();
    test_sweep_reorg_not_back();
    test_old_sweep();
    test_sweep_version(3);
    test_sweep_version(2);
    test_pending_anchor();
    test_late();
    test_child_held_back();
    test_256();
    test_profile();
    test_owed_snapshot();
    test_chan_leaf();
    test_auto_first();
    test_auto_second();
    test_auto_profile();
    test_auto_restart();
    test_auto_unwatched();
    test_funding_elsewhere();
    test_funding_failed();
    test_end_load();
    test_fee_hold();
    test_fee_then_accepted();
    test_fee_classes();
    test_preview_basic();
    test_preview_random(3, 40);
    test_preview_random(4, 40);
    test_preview_random(16, 30);
    test_j1_ended_how();
    test_j1_step_kind();
    test_j1_payouts_held();
    test_j1_bundle();
    test_j1_keep();
    test_w1_distribution();
    test_w1_tree_payout();
    test_w1_leaf();
    test_b01_walk();
    test_b01_spike();
    test_b01_conflict();
    test_b01_floor();
    test_b01_raise();
    test_b01_ask();
    test_b01_other();
    test_b01_held();
    test_b01_restart();
    test_b01_latch();
    test_b01_ratchet();
    test_b01_counted();
    test_b01_backoff();
    test_b01_unsynced();
    test_b01_stale();
    test_b01_load_shape();
    test_b01_askcount();
    test_b01_small();
    test_b01_spare_race();
    test_b01_spare_pin();
    test_b01_spare_cap();
    test_b01_spare_slow();
    test_b01_spare_race_chan();
    test_b01_loadcount();
    test_b01_drop_reset();
    test_w1_rules();
    test_w1_restart();
    test_w2_channel();
    /* B0-10 (rows 234, 239) */
    test_b010_steps();
    test_b010_sweep();
    test_b010_payout();
    test_b010_payout_shared_fee();
    test_b010_bump();
    test_w2_owed_unknown();
    test_w2_distribution();
    /* B0-14, B0-15 (exit.md 5.4): the dated path */
    test_dated_climb();
    test_dated_restart();
    test_dated_unprotected();
    test_dated_k_binds();
    test_dated_ring();
    test_dated_foreign();
    test_dated_past();
    test_dated_room();
    test_dated_falling();
    test_dated_asked();
    test_dated_sunk();
    test_dated_level();
    test_dated_flood();
    test_dated_infeasible();
    test_dated_unspent();
    test_dated_due_tip();
    test_dated_same_evictor();
    test_w2_spare();
    test_w2_port();
    rv_unknown_competitor();
    rv_held_after_start();
    rv_plan_after_held();
    rv_leaf_early();
    rv_own_payout_s8();
    fx_refusals_keep_state();
    fx_leaf_wait_exact();
    fx_own_payout_s1();
    test_w3_locked();
    test_w3_refusals();
    test_w3_deadlines();
    test_b10_merge();
    {
        uint64_t a = one_run(), b = one_run();
        CHECK(a == b);
    }
    test_end_closed();
    test_end_void();
    return check_done();
}

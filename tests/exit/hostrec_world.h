/* The world of the host recovery's tests (test_exit_hostrec.c): T1-4's solo tree and its payouts from the product
 * builder, every commitment either side may publish from the channel library, a pretend chain, a source that reads it
 * (well, late, or lying), and a host whose engine can be cut off after any action and any save.
 *
 * Every transaction that can ever confirm is known before the run (entries). An engine that sends anything else fails
 * the run. The ledger (ledger()) reads only the chain and each output's owner as noted when its entry was made; it
 * never asks the engine.
 *
 * THE KEYS ARE TEST KEYS. A tree signature here is a hash of the bytes and the output it signs, which the verify port
 * checks; the host's commitments carry a dummy (chan_hostpub's own test checks real ones). */
#ifndef HOSTREC_WORLD_H
#define HOSTREC_WORLD_H
#include "../tree/tree_test.h"
#include "gazpacho/channel.h"
#include "gazpacho/exit_hostrec.h"
#include "gazpacho/envelope.h"
#include "gazpacho/tree_import.h"

#define E0 300000u
#ifndef NM                           /* a wider world: both given by the build (node_hostrec_wide) */
#define NM 4u                       /* members */
#define NN 3u                       /* tree transactions: the root, two below it */
#endif
#define NOP (NN + NM)               /* the shared outputs: the one each node spends, then each channel output */
#define NV 3u                       /* histories a channel may have */
#define NK 3u                       /* its commitments, by number */
#define CAP 100253ull               /* T1-4 at 0.1 sat/vB: a channel output */

#define CHECK_EQ(a, b) do { \
        unsigned long long a_ = (unsigned long long)(a), b_ = (unsigned long long)(b); \
        if (a_ != b_) printf("  %s:%d: %s is %llu, not %llu\n", __FILE__, __LINE__, #a, a_, b_); \
        CHECK(a_ == b_); \
    } while (0)

static const uint8_t SCOPE[32] = { 0x48, 0x52, 0x01 };
static gz_tree_t TREE;
static gz_payouts_t PS;
static gz_xf_consts_t KK;
static uint8_t HOSTK[33], MEM[NM][33], SCR[NM][34], SIGS[GZ_TREE_MAX_NODES][64];

/* ---- a small generator, the same on every machine ---- */
static uint64_t RNG;
static uint32_t rnd(uint32_t n)
{
    RNG ^= RNG << 13; RNG ^= RNG >> 7; RNG ^= RNG << 17;
    return (uint32_t)((RNG >> 11) % n);
}
static int pct(uint32_t p) { return rnd(100) < p; }

/* ---- the entries: every transaction that may confirm ---- */
enum { C_TREE, C_HOST, C_MEMBER, C_HTLC, C_ANCHOR };       /* whose an output is */
enum { K_NODE, K_CLOSE, K_PAYOUT, K_HOSTC, K_MEMBC };
typedef struct {
    uint8_t kind, op, m, v, k;                             /* op: the shared output it spends; commitments: member, history, number */
    uint32_t lock;
    uint8_t txid[32];
    uint32_t n_out;
    uint64_t val[16], fee;
    uint8_t cls[16], who[16];
} ent_t;
#define MAXENT (32u * NM)
static ent_t ENT[MAXENT];
static uint32_t NENT;
static gz_ch_commit_t HC[NM][NV][NK];                      /* the host's commitments */
static uint8_t HTX[NM][NV][NK][512];
static size_t HLEN[NM][NV][NK];
static gz_xhr_theirs_t THEIRS[NM][NV][NK];
static const uint64_t BAL[NV][NK] = { { 0, 0, 0 }, { 0, 40000, 15000 }, { 330, 99000, 50000 } };
static const uint64_t PEND[NV][NK] = { { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 20000 } };   /* one payment in flight, the host's offer */
/* The claim delay D of this factory's signed terms (term 44, terms.md 9): not the 144 of a factory saved before the
 * term, so a recovery that waited a constant in its place would show (HOST-RECOVERY.md R5). */
#define TERMS_D 180u
static uint16_t FACTORY_D;                                 /* read from the terms the tree is built from */

static void fake_sig(const uint8_t *bare, size_t len, uint64_t amount, const uint8_t script[34], uint8_t sig[64])
{
    uint8_t b[GZ_TREE_MAX_TX + 42];
    if (len > GZ_TREE_MAX_TX) abort();
    memcpy(b, bare, len);
    memcpy(b + len, script, 34);
    for (int i = 0; i < 8; i++) b[len + 34 + (size_t)i] = (uint8_t)(amount >> (8 * i));
    tr_sha256(b, len + 42, sig);
    memset(sig + 32, 0xaa, 32);
}

static int fake_verify(void *c, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    uint8_t bare[GZ_TREE_MAX_TX], sig[64];
    size_t bl;
    int wit;
    (void)c;
    if (!gz_xe_strip_witness(tx, len, bare, sizeof bare, &bl, &wit) || !wit) return 0;
    fake_sig(bare, bl, amount, script, sig);
    return memcmp(tx + len - 68, sig, 64) == 0;
}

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
    t.tree_design = 2;
    t.claim_delay = TERMS_D;
    if (!gz_claim_delay_ok(&t)) abort();                   /* terms a member would join, sign and open under */
    FACTORY_D = t.claim_delay;
    gz_tree_secp_crypto(test_ctx(), &cr);
    test_pub("host", HOSTK);
    for (uint32_t i = 0; i < NM; i++) {
        snprintf(label, sizeof label, "hostrec member %u factory", i + 1);
        test_pub(label, MEM[i]);
        SCR[i][0] = 0x51; SCR[i][1] = 0x20;
        for (uint32_t k = 0; k < 32; k++) SCR[i][2 + k] = (uint8_t)(i * 13 + k + 3);
    }
    if (gz_tree_params_solo(&t, NM, &prm) != GZ_TREE_P_OK) abort();
    memset(&in, 0, sizeof in);
    in.profile = GZ_TREE_PROFILE_D2;
    in.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    in.spare_rule = GZ_TREE_SPARE_RULE_0;
    in.capacity = prm.capacity;
    in.levels = prm.levels; in.n_levels = prm.n_levels; in.fixed_levels = prm.D; in.n_members = NM;
    in.host_key = HOSTK; in.member_keys = (const uint8_t(*)[33])MEM;
    in.end_height = E0; in.tree_feerate = 100; in.lstock_csv = 144;
    tr_sha256((const uint8_t *)"gazpacho test hostrec funding", 29, in.funding_txid);
    in.funding_amount = prm.funding_amount;
    if (!cr.agg_tweak(cr.ctx, HOSTK, (const uint8_t(*)[33])MEM, NM, NULL, internal, key)) abort();
    in.funding_script[0] = 0x51; in.funding_script[1] = 0x20;
    memcpy(in.funding_script + 2, key, 32);
    if (gz_tree_build(&in, &cr, &TREE) != GZ_TREE_B_OK) abort();
    if (gz_tree_payouts(&TREE, E0, 100, &PS) != GZ_PAYOUT_OK || TREE.n_nodes != NN) { printf("tree of %u transactions, not %u\n", (unsigned)TREE.n_nodes, (unsigned)NN); abort(); }
    for (uint32_t i = 0; i < NN; i++)
        fake_sig(TREE.node[i].tx, TREE.node[i].tx_len, TREE.node[i].spent_amount, TREE.node[i].spent_script, SIGS[i]);
}

static ent_t *new_ent(uint8_t kind, uint32_t op, uint32_t m)
{
    ent_t *e = &ENT[NENT++];
    if (NENT > sizeof ENT / sizeof ENT[0]) abort();
    memset(e, 0, sizeof *e);
    e->kind = kind; e->op = (uint8_t)op; e->m = (uint8_t)m;
    return e;
}
static void ent_out(ent_t *e, uint64_t v, uint8_t cls, uint32_t who)
{
    if (e->n_out == 16) abort();
    e->val[e->n_out] = v; e->cls[e->n_out] = cls; e->who[e->n_out++] = (uint8_t)who;
}

static void chan_state(uint32_t m, uint32_t v, uint32_t k, gz_ch_state_t *st)
{
    char label[64];
    memset(st, 0, sizeof *st);
    memcpy(st->funding_txid, TREE.node[TREE.leaf_state[m]].txid, 32);
    st->funding_vout = TREE.chan_vout[m];
    st->funding_amount = CAP;
    st->payout_reserve = gz_tree_payout_reserve(100);
    st->W = st->W_host = 144;
#define BP(side, field) snprintf(label, sizeof label, "hostrec " #side " %u " #field, m); test_pub(label, st->side.field)
    BP(host, revocation); BP(host, delayed); BP(host, htlc); BP(host, anchor); BP(host, payment);
    BP(member, revocation); BP(member, delayed); BP(member, htlc); BP(member, anchor);
#undef BP
    snprintf(label, sizeof label, "hostrec member %u receive", m); test_pub(label, st->member_K);
    snprintf(label, sizeof label, "hostrec member %u point %u.%u", m, v, k); test_pub(label, st->pcp_member);
    snprintf(label, sizeof label, "hostrec host %u point %u.%u", m, v, k); test_pub(label, st->pcp_host);
    st->member_balance = BAL[v][k];
    if (PEND[v][k]) {
        st->n_htlcs = 1;
        st->htlcs[0].amount = PEND[v][k];
        st->htlcs[0].cltv_expiry = E0 - 500;
        st->htlcs[0].offered_by_host = 1;
        memset(st->htlcs[0].payment_hash, 0x31, 32);
    }
    st->claim_delay = FACTORY_D;                           /* every state holds its factory's D, never 0 */
    st->commit_feerate = 100;
    st->penalty_rate = GZ_CH_PROTECT_RATE;
    st->leaf_form = GZ_CH_LEAF_FORM_SOLO;
}

static void commit_ent(uint8_t kind, uint32_t m, uint32_t v, uint32_t k, const gz_ch_commit_t *c)
{
    ent_t *e = new_ent(kind, NN + m, m);
    int host = kind == K_HOSTC;
    e->v = (uint8_t)v; e->k = (uint8_t)k;
    memcpy(e->txid, c->txid, 32);
    e->fee = c->fee;
    for (uint32_t i = 0; i < c->tx.n_out; i++) {
        int mine = (c->kind[i] == GZ_CH_OUT_TO_LOCAL) == host;             /* the host's main output */
        ent_out(e, c->tx.out[i].value, c->kind[i] == GZ_CH_OUT_ANCHOR ? C_ANCHOR : c->kind[i] == GZ_CH_OUT_HTLC ? C_HTLC :
                mine ? C_HOST : C_MEMBER, m);
        if (!host && c->kind[i] == GZ_CH_OUT_TO_REMOTE) {
            gz_xhr_theirs_t *t = &THEIRS[m][v][k];
            memcpy(t->txid, c->txid, 32);
            t->vout = i; t->value = c->tx.out[i].value; t->n_payments = PEND[v][k] != 0;
        }
    }
}

static void build_entries(void)
{
    static uint8_t buf[GZ_PAYOUT_TX_MAX];
    gz_tx_info_t info;
    ent_t *e;
    for (uint32_t i = 0; i < NN; i++) {
        const gz_tree_node_t *n = &TREE.node[i];
        uint64_t sum = 0;
        e = new_ent(K_NODE, i, 0);
        memcpy(e->txid, n->txid, 32);
        for (uint32_t j = 0; j < n->n_out; j++) {
            ent_out(e, n->out_amount[j], n->out_kind[j] == GZ_OUT_ANCHOR ? C_ANCHOR : C_TREE, 0);
            sum += n->out_amount[j];
        }
        e->fee = n->spent_amount - sum;
    }
    for (uint32_t i = 0; i < PS.n; i++) {
        const gz_payout_t *p = &PS.p[i];
        uint32_t op = p->kind == GZ_PAYOUT_CHANNEL ? NN + p->first : 0;
        size_t len;
        if (p->kind == GZ_PAYOUT_TREE)
            for (uint32_t j = 1; j < NN; j++)
                if (TREE.node[j].parent == p->node && TREE.node[j].parent_vout == p->vout) op = j;
        if (gz_payout_tx(&PS, p, (const uint8_t(*)[34])SCR, buf, sizeof buf, &len, (uint8_t[32]){ 0 }, (uint8_t[32]){ 0 })
            != GZ_PAYOUT_OK || !gz_tx_parse(buf, len, &info)) abort();
        e = new_ent(K_PAYOUT, op, p->first);
        gz_tx_txid(buf, len, e->txid);
        e->lock = info.locktime;
        for (uint32_t j = 0; j < info.n_out; j++) {
            const uint8_t *sc;
            size_t sl;
            uint64_t val;
            uint32_t who = 0;
            if (!gz_tx_output(buf, len, &info, j, &val, &sc, &sl)) abort();
            while (who < NM && (sl != 34 || memcmp(sc, SCR[who], 34) != 0)) who++;
            ent_out(e, val, who < NM ? C_MEMBER : C_ANCHOR, who < NM ? who : 0);
        }
        e->fee = p->fee;
    }
    e = new_ent(K_CLOSE, 0, 0);                            /* the cooperative close: every b to its member (b = 0 here) */
    memset(e->txid, 0xc1, 32);
    ent_out(e, TREE.node[0].spent_amount - 20, C_HOST, 0);
    e->fee = 20;
    for (uint32_t m = 0; m < NM; m++)
        for (uint32_t v = 0; v < NV; v++)
            for (uint32_t k = 0; k < NK; k++) {
                static gz_ch_state_t st;
                static gz_ch_commit_t mc;
                static gz_ch_tx_t tx;
                chan_state(m, v, k, &st);
                if (gz_ch_build_commitment(test_ctx(), &st, GZ_CH_SIDE_HOST, &HC[m][v][k]) != GZ_CH_OK ||
                    gz_ch_build_commitment(test_ctx(), &st, GZ_CH_SIDE_MEMBER, &mc) != GZ_CH_OK) abort();
                tx = HC[m][v][k].tx;
                tx.in[0].n_wit = 1; tx.in[0].wit[0].len = 64;
                memset(tx.in[0].wit[0].b, 0x5a, 64);
                if (gz_ch_tx_serialize(&tx, 1, HTX[m][v][k], sizeof HTX[m][v][k], &HLEN[m][v][k]) != GZ_CH_OK) abort();
                commit_ent(K_HOSTC, m, v, k, &HC[m][v][k]);
                commit_ent(K_MEMBC, m, v, k, &mc);
            }
}

static void world_setup(void)
{
    build_tree();
    build_entries();
    gz_xf_consts_signet(&KK, 0);
}

/* ---- the chain ------------------------------------------------------------ */

static struct {
    uint32_t tip;
    int32_t conf[NOP];                                     /* the entry that spent each shared output, -1 none */
    uint32_t at[NOP];                                      /* and the height */
    uint8_t pool[MAXENT];                                     /* entries in the mempool */
    uint32_t wait[MAXENT];                                    /* blocks since each was first offered */
} CH;

static uint32_t parent_op(uint32_t op) { return op < NN ? (uint32_t)TREE.node[op].parent : TREE.leaf_state[op - NN]; }

static void chain_new(uint32_t tip)
{
    memset(&CH, 0, sizeof CH);
    CH.tip = tip;
    for (uint32_t i = 0; i < NOP; i++) CH.conf[i] = -1;
}

/* Does the output `op` exist in a block at or below `h`? */
static int op_exists(uint32_t op, uint32_t h)
{
    uint32_t p;
    if (op == 0) return 1;
    p = parent_op(op);
    return CH.conf[p] == (int32_t)p && CH.at[p] <= h;      /* entry p is node p */
}

static int offer(uint32_t e)
{
    const ent_t *t = &ENT[e];
    if (!op_exists(t->op, CH.tip) || CH.conf[t->op] >= 0 || t->lock > CH.tip) return 0;
    for (uint32_t i = 0; i < NENT; i++)
        if (i != e && ENT[i].op == t->op && CH.pool[i]) {
            if (pct(50)) return 0;                         /* which of two stays: anyone's guess */
            CH.pool[i] = 0;
        }
    CH.pool[e] = 1;
    return 1;
}

/* One block: each mempool entry in it with chance `p`, and surely once it has waited `most` blocks. */
static void mine(uint32_t p, uint32_t most)
{
    uint32_t h = ++CH.tip, from = rnd(NENT);
    for (uint32_t i = 0; i < NENT; i++) {
        uint32_t e = (from + i) % NENT;
        if (!CH.pool[e]) continue;
        if (!op_exists(ENT[e].op, h - 1u) || CH.conf[ENT[e].op] >= 0 || ENT[e].lock >= h) { CH.pool[e] = 0; continue; }
        if (++CH.wait[e] < most && !pct(p)) continue;
        CH.pool[e] = 0;
        CH.conf[ENT[e].op] = (int32_t)e;
        CH.at[ENT[e].op] = h;
    }
}

/* The last `d` blocks undone; what they held may or may not be offered again. */
static void undo(uint32_t d)
{
    CH.tip -= d;
    for (uint32_t i = 0; i < NOP; i++)
        if (CH.conf[i] >= 0 && CH.at[i] > CH.tip) {
            uint32_t e = (uint32_t)CH.conf[i];
            CH.conf[i] = -1; CH.at[i] = 0; CH.wait[e] = 0;
            if (pct(50) && op_exists(ENT[e].op, CH.tip)) CH.pool[e] = 1;
        }
}

/* Every satoshi of the funding, by owner, read from the chain alone. */
typedef struct { uint64_t host[NM], member[NM], htlc[NM], close, fees, anchors, tree, total; } ledger_t;
static ledger_t ledger(void)
{
    ledger_t l;
    memset(&l, 0, sizeof l);
    if (CH.conf[0] < 0) l.tree = TREE.node[0].spent_amount;
    for (uint32_t op = 0; op < NOP; op++) {
        const ent_t *e;
        if (CH.conf[op] < 0) continue;
        e = &ENT[CH.conf[op]];
        l.fees += e->fee;
        for (uint32_t j = 0; j < e->n_out; j++) {
            if (e->cls[j] == C_TREE) {                     /* still unspent? */
                for (uint32_t q = 1; q < NOP; q++)
                    if (parent_op(q) == op && CH.conf[q] < 0 &&
                        (q < NN ? TREE.node[q].parent_vout : TREE.chan_vout[q - NN]) == j) l.tree += e->val[j];
            } else if (e->cls[j] == C_HOST) { if (e->kind == K_CLOSE) l.close += e->val[j]; else l.host[e->who[j]] += e->val[j]; }
            else if (e->cls[j] == C_MEMBER) l.member[e->who[j]] += e->val[j];
            else if (e->cls[j] == C_HTLC) l.htlc[e->who[j]] += e->val[j];
            else l.anchors += e->val[j];
        }
    }
    l.total = l.close + l.fees + l.anchors + l.tree;
    for (uint32_t m = 0; m < NM; m++) l.total += l.host[m] + l.member[m] + l.htlc[m];
    return l;
}

/* What the host is due on a commitment, by hand (spec/channel.md 4.5): the channel output, less the commitment's fee
 * at 0.1 sat/vB (68 vB, 43 for each output to a key, 13 for the keyless anchor), its anchor, the member's balance, and
 * each payment with its 330. */
static uint64_t due_host(int hosts, uint64_t b, uint64_t pend)
{
    uint64_t outs = 1u + (b != 0) + (pend != 0) + (hosts ? 0u : 1u), vs = 68u + 43u * outs + (hosts ? 13u : 0u);
    return CAP - (vs + 9u) / 10u - (hosts ? 240u : 330u) - b - (pend ? pend + 330u : 0u);
}

/* ---- the host -------------------------------------------------------------- */

static gz_xhr_plan_t PLAN;
static struct {
    gz_xhr_t x;
    uint8_t rec[GZ_XHR_RECORD_MAX];                        /* the disk */
    size_t rec_len;
    uint8_t stopped[NM], lost_mem[NM];                     /* the disk too: the channel's stop; an older journal restored (H22) */
    uint32_t v[NM], k[NM], jk[NM];                         /* the history; the latest commitment; the one the journal shows */
    uint8_t now[NM];
    /* the source's words */
    gz_xhr_spend_t in[NN], out[NM];
    gz_xhr_chan_t ch[NM];
    gz_xhr_view_t view;
    uint64_t estimate;
    /* what came out */
    uint32_t started[NM], notices[NM], losses[NM], alerts[NM], sends, stops;
    gz_xhr_why_t why[NM];
    uint32_t loss_at[NM], voids[NM];
    uint8_t lost[NM];                                      /* what the records say in the end: a loss, not withdrawn */
    uint32_t from[NM];                                     /* the last notice's first forcing height */
    uint32_t told_at[NM];                                  /* the true height of the first notice */
    int far;                                               /* T_dl was wrong in a way that no one can tell from the truth:
                                                            * too high, or low at the notice, or low twice running */
    int low;                                               /* it was low when last read */
} H;

static gz_xhr_err_t make_plan(uint32_t wind_down)
{
    static uint8_t buf[GZ_PAYOUT_TX_MAX];
    return gz_xhr_plan(SCOPE, &TREE, (const uint8_t(*)[64])SIGS, &PS, (const uint8_t(*)[34])SCR, buf, sizeof buf, wind_down,
                       &KK, fake_verify, NULL, &PLAN);
}

static void host_new(uint32_t wind_down)
{
    memset(&H, 0, sizeof H);
    CHECK_EQ(make_plan(wind_down), GZ_XHR_OK);
    CHECK_EQ(gz_xhr_init(&H.x, &PLAN), GZ_XHR_OK);
}

/* The journal of member m's channel, as the engine is given it. */
static void read_chan(uint32_t m)
{
    gz_xhr_chan_t *c = &H.ch[m];
    uint32_t v = H.v[m], k = H.jk[m];
    memset(c, 0, sizeof *c);
    c->present = 1;
    c->stopped = H.stopped[m];
    c->may_publish = !H.lost_mem[m];
    c->now = H.now[m];
    c->own_n = k;
    c->secrets_below = k;
    memcpy(c->own_txid, HC[m][v][k].txid, 32);
    c->tx = HTX[m][v][k]; c->len = HLEN[m][v][k];
    c->local_vout = 0; c->local_delay = 144; c->local_value = HC[m][v][k].host_main;
    c->balance = BAL[v][k];
    c->n_payments = PEND[v][k] != 0;
    c->theirs[c->n_theirs++] = THEIRS[m][v][k];
    if (k) { c->theirs[1] = THEIRS[m][v][k - 1]; c->theirs[1].revoked = 1; c->n_theirs = 2; }
}

/* The view of a source `late` blocks behind, saying it is synced or not. T_dl is the truth: the caller's, not the
 * source's. */
static void read_view(uint32_t late, int synced)
{
    memset(&H.view, 0, sizeof H.view);
    memset(H.in, 0, sizeof H.in);
    memset(H.out, 0, sizeof H.out);
    H.view.synced = (uint8_t)synced;
    H.view.tip = CH.tip - late;
    H.view.t_dl = CH.tip;
    H.view.funding_height = E0 - 5000u;
    H.view.estimate = H.estimate;
    for (uint32_t i = 0; i < NOP; i++) {
        gz_xhr_spend_t *s = i < NN ? &H.in[i] : &H.out[i - NN];
        if (CH.conf[i] < 0 || CH.at[i] > H.view.tip) continue;
        s->height = CH.at[i];
        s->conf = H.view.tip - CH.at[i] + 1u;                  /* the source's count, cut where its watch ends */
        if (s->conf > GZ_XHR_FINAL_DEPTH) s->conf = GZ_XHR_FINAL_DEPTH;
        memcpy(s->txid, ENT[CH.conf[i]].txid, 32);
    }
    for (uint32_t m = 0; m < NM; m++) read_chan(m);
    H.view.in = H.in; H.view.out = H.out; H.view.chan = H.ch;
}

/* A start of the program: the state from the disk alone. */
static void host_restart(void)
{
    memset(&H.x, 0xee, sizeof H.x);
    if (H.rec_len == 0) CHECK_EQ(gz_xhr_init(&H.x, &PLAN), GZ_XHR_OK);
    else CHECK_EQ(gz_xhr_restore(&H.x, &PLAN, H.rec, H.rec_len), GZ_XHR_OK);
}

static uint32_t below(uint32_t m, uint32_t node)          /* is tree transaction `node` on m's path? */
{
    for (int32_t i = TREE.leaf_state[m]; i >= 0; i = TREE.node[i].parent)
        if ((uint32_t)i == node) return 1;
    return 0;
}

/* The rules of every send, checked against the disk and the truth, not the engine. Returns the entry. */
static uint32_t check_send(const gz_xhr_act_t *a)
{
    static gz_xhr_t disk;
    uint8_t bare[4096], id[32];
    uint32_t e = 0, started = 0;
    size_t bl;
    int wit;
    CHECK(gz_xe_strip_witness(a->tx, a->len, bare, sizeof bare, &bl, &wit) && wit);
    gz_tx_txid(bare, bl, id);
    CHECK(memcmp(id, a->txid, 32) == 0);
    while (e < NENT && memcmp(ENT[e].txid, id, 32) != 0) e++;
    CHECK(e < NENT);                                       /* never a transaction nobody signed */
    if (e == NENT) return 0;
    CHECK(ENT[e].kind == K_NODE || ENT[e].kind == K_HOSTC);
    /* saved before sent */
    CHECK_EQ(gz_xhr_restore(&disk, &PLAN, H.rec, H.rec_len), GZ_XHR_OK);
    if (ENT[e].kind == K_NODE) {
        for (uint32_t m = 0; m < NM; m++) started |= below(m, e) && disk.m[m].started_at != 0;
        CHECK(started);                                    /* Kills hr-send-before-save. */
    } else {
        uint32_t m = ENT[e].m;
        CHECK(disk.m[m].chosen && memcmp(disk.m[m].chosen_txid, id, 32) == 0);
        CHECK(ENT[e].v == H.v[m] && ENT[e].k == H.k[m]);   /* never a revoked state: the true latest */
        CHECK(H.stopped[m]);                               /* and nothing newer can be signed */
        CHECK(!H.lost_mem[m]);                             /* H22 */
    }
    CHECK(a->child_len == 0 || a->child_len == GZ_XE_CHILD_LEN);
    if (a->child_len) {
        const uint8_t *op;
        size_t sl;
        uint32_t seq;
        gz_tx_info_t info;
        CHECK(gz_tx_parse(a->child, GZ_XE_CHILD_LEN, &info) && gz_tx_input(a->child, GZ_XE_CHILD_LEN, &info, 0, &op, &sl, &seq));
        CHECK(memcmp(op, id, 32) == 0 && ENT[e].cls[op[32]] == C_ANCHOR);   /* only ever the anchor */
    }
    CHECK_EQ(a->fee, ENT[e].fee + (a->child_len ? 240u : 0u));
    return e;
}

/* The members' payouts, pushed by whoever watches for them: in every block from E that can hold one. */
static void push_payouts(void)
{
    if (CH.tip < E0) return;
    for (uint32_t e = 0; e < NENT; e++)
        if (ENT[e].kind == K_PAYOUT) { CH.wait[e] = 1000; (void)offer(e); }
}

/* Members who act: any transaction of theirs that could confirm, at any time. */
static void members_act(uint32_t chance)
{
    for (uint32_t e = 0; e < NENT; e++) {
        const ent_t *t = &ENT[e];
        if (!pct(chance)) continue;
        if (t->kind == K_NODE) (void)offer(e);
        else if (t->kind == K_MEMBC && t->v == H.v[t->m] && t->k <= H.k[t->m]) (void)offer(e);
    }
}

#endif

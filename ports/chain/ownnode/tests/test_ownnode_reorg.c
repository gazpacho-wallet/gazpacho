/*
 * ctest chain_ownnode_reorg: the own-node backend while the chain changes
 * under one port call.
 *
 * A port call is many requests (a search reads a block per request), and the
 * node's chain may change between any two of them. Here a change, a
 * reorganisation of depth 1, 2 or 6 or a block mined from the mempool, is made
 * to land just before each request of a call in turn (a loop over injection
 * points, as crash injection loops over write points). After each, the call's
 * own answer and every later answer of the same backend must equal a fresh
 * backend's answer on the same chain; a spent coin is never reported unspent
 * and a confirmed transaction never unknown.
 *
 * Then a property run: random transactions, blocks and reorganisations, some
 * landing at a random request inside a random query, each answer held to a
 * fresh backend's.
 *
 * usage: chain_test_ownnode_reorg [SEEDS [STEPS [FIRST_SEED]]]   (default 6 120 1)
 *        chain_test_ownnode_reorg quick   (fewer injection cases: for valgrind)
 */
#define _GNU_SOURCE
#include "fake_node.h"

#include <stdlib.h>
#include <string.h>

static bool quick;

static fn_out out_to(const uint8_t *script, uint64_t v) {
  fn_out o;
  memset(&o, 0, sizeof o);
  memcpy(o.script, script, 22);
  o.script_len = 22;
  o.value = v;
  return o;
}

static int spend(fake_node *f, int from, uint32_t vout, const fn_out *outs, size_t n) {
  uint8_t in[1][32];
  memcpy(in[0], f->tx[from].txid, 32);
  return fn_make_tx(f, (const uint8_t(*)[32])in, &vout, 1, outs, n);
}

static void cfg_default(gz_ownnode_config *c) {
  gz_ownnode_config_default(c);
  c->network = GZ_NET_REGTEST;
  c->rpc_user = "u";
  c->rpc_password = "p";
  c->timeout_ms = 1000;
  c->max_attempts = 2;
  c->backoff_ms = 100;
}

static gz_chain make(fake_node *f, const gz_ownnode_config *c) {
  gz_rpc_transport t = fn_transport(f);
  gz_chain ch;
  if (gz_ownnode_create(c, &t, &ch) != GZ_CHAIN_OK) abort();
  return ch;
}

/* ---- the scenario chain -------------------------------------------------------- */

/*
 * Heights 1..3: coinbases. 4: A (cb1:0 -> S_AA, change). 5: F (cb2:0 -> S_AA,
 * change). 6: W (cb3:0 -> S_BB). 7..14: empty. 15: Z (W:0 -> S_CC). Mempool:
 * D (A:1 -> S_AA, change). Nowhere yet: X (F:1 -> S_BB, change) and Y (X:0 ->
 * S_CC). A reorganisation of depth d replaces blocks 16-d..15: Z leaves the
 * chain and the mempool (so W:0 is unspent again), X lands in the first new
 * block and Y in the last (so X:0 is spent), and the tip is 15 again.
 */
typedef struct sw {
  fake_node *f;
  int A, F, W, Z, X, Y, D;
  uint8_t s_aa[22], s_bb[22], s_cc[22], s1[22];
} sw;

static void sw_build(sw *w) {
  memset(w, 0, sizeof *w);
  w->f = fn_new();
  fake_node *f = w->f;
  fn_script_p2wpkh(0xaa, w->s_aa);
  fn_script_p2wpkh(0xbb, w->s_bb);
  fn_script_p2wpkh(0xcc, w->s_cc);
  fn_script_p2wpkh(0x01, w->s1);
  int cb[4];
  for (int h = 1; h <= 3; h++) {
    fn_mine(f, 0x01, false, NULL, 0);
    cb[h] = f->blk[f->active[h]].txs[0];
  }
  fn_out a[2] = {out_to(w->s_aa, 100000000u), out_to(w->s1, 4899990000u)};
  w->A = spend(f, cb[1], 0, a, 2);
  fn_mine(f, 0x01, false, &w->A, 1);
  fn_out ff[2] = {out_to(w->s_aa, 30000000u), out_to(w->s1, 4969990000u)};
  w->F = spend(f, cb[2], 0, ff, 2);
  fn_mine(f, 0x01, false, &w->F, 1);
  fn_out ww[1] = {out_to(w->s_bb, 4999990000u)};
  w->W = spend(f, cb[3], 0, ww, 1);
  fn_mine(f, 0x01, false, &w->W, 1);
  for (int h = 7; h <= 14; h++) fn_mine(f, 0x01, false, NULL, 0);
  fn_out z[1] = {out_to(w->s_cc, 4999980000u)};
  w->Z = spend(f, w->W, 0, z, 1);
  fn_mine(f, 0x01, false, &w->Z, 1);
  fn_out d[2] = {out_to(w->s_aa, 20000000u), out_to(w->s1, 4879980000u)};
  w->D = spend(f, w->A, 1, d, 2);
  fn_mempool_add(f, w->D);
  fn_out x[2] = {out_to(w->s_bb, 70000000u), out_to(w->s1, 4899980000u)};
  w->X = spend(f, w->F, 1, x, 2);
  fn_out y[1] = {out_to(w->s_cc, 69990000u)};
  w->Y = spend(f, w->X, 0, y, 1);
}

enum { ACT_R1 = 1, ACT_R2 = 2, ACT_R6 = 6, ACT_MINE = 100 };

typedef struct act_ctx {
  sw *w;
  int act;
} act_ctx;

static void sw_reorg(sw *w, uint32_t d) {
  fake_node *f = w->f;
  fn_rewind(f, 15 - d);
  fn_mempool_drop(f, w->Z);
  for (uint32_t i = 0; i < d; i++) {
    int extra[2];
    size_t n = 0;
    if (i == 0) extra[n++] = w->X;
    if (i == d - 1) extra[n++] = w->Y;
    fn_mine(f, 0x02, false, extra, n);
  }
}

static void act_run(fake_node *f, void *arg) {
  (void)f;
  act_ctx *c = arg;
  if (c->act == ACT_MINE)
    fn_mine(c->w->f, 0x03, true, NULL, 0); /* D into block 16 */
  else
    sw_reorg(c->w, (uint32_t)c->act);
}

/* ---- queries and their answers ----------------------------------------------------- */

enum { Q_STATUS = 1, Q_OUTSPEND, Q_RAW, Q_PROOF, Q_OUTPUTS, Q_HISTORY, Q_TIP };

typedef struct query {
  int kind;
  int tx; /* -1: a txid nobody made */
  uint32_t vout;
  const uint8_t *script;
} query;

typedef struct ans {
  gz_chain_result r;
  size_t n;
  uint8_t d[4096];
} ans;

static void put(ans *a, const void *p, size_t n) {
  if (a->n + n > sizeof a->d) abort();
  memcpy(a->d + a->n, p, n);
  a->n += n;
}

static const char *const KIND[] = {"", "tx_status", "outspend", "raw_tx", "merkle_proof",
                                   "script_outputs", "script_history", "tip"};

/* Asks `q` and keeps the answer field by field (no padding compared). */
static void ask(const gz_chain *ch, const fake_node *f, const query *q, ans *a) {
  memset(a, 0, sizeof *a);
  uint8_t txid[32];
  if (q->tx >= 0) memcpy(txid, f->tx[q->tx].txid, 32);
  else memset(txid, 0x5a, 32);
  switch (q->kind) {
    case Q_STATUS: {
      gz_tx_status s;
      a->r = gz_chain_tx_status(ch, txid, &s);
      put(a, &s.state, sizeof s.state);
      put(a, &s.height, sizeof s.height);
      put(a, s.block_hash, 32);
      put(a, &s.claimed_confirmations, sizeof s.claimed_confirmations);
      put(a, &s.tip_height, sizeof s.tip_height);
      break;
    }
    case Q_OUTSPEND: {
      gz_outspend o;
      a->r = gz_chain_outspend(ch, txid, q->vout, &o);
      put(a, &o.spent, 1);
      put(a, o.spender_txid, 32);
      put(a, &o.spender_vin, 4);
      put(a, &o.confirmed, 1);
      put(a, &o.height, 4);
      put(a, o.block_hash, 32);
      break;
    }
    case Q_RAW: {
      uint8_t buf[2048];
      size_t len = 0;
      a->r = gz_chain_raw_tx(ch, txid, buf, sizeof buf, &len);
      if (a->r == GZ_CHAIN_OK) put(a, buf, len);
      break;
    }
    case Q_PROOF: {
      gz_merkle_proof p;
      a->r = gz_chain_merkle_proof(ch, txid, &p);
      if (a->r == GZ_CHAIN_OK) {
        put(a, &p.block_height, 4);
        put(a, &p.pos, 4);
        put(a, &p.depth, 4);
        put(a, p.nodes, (size_t)p.depth * 32);
      }
      break;
    }
    case Q_OUTPUTS: {
      gz_chain_output o[32];
      size_t n = 0;
      a->r = gz_chain_script_outputs(ch, q->script, 22, o, 32, &n, NULL);
      if (a->r == GZ_CHAIN_OK)
        for (size_t i = 0; i < n; i++) {
          put(a, o[i].txid, 32);
          put(a, &o[i].vout, 4);
          put(a, &o[i].value, 8);
          put(a, &o[i].confirmed, 1);
          put(a, &o[i].height, 4);
          put(a, o[i].block_hash, 32);
        }
      break;
    }
    case Q_HISTORY: {
      gz_script_history h;
      a->r = gz_chain_script_history(ch, q->script, 22, &h);
      put(a, &h.confirmed_txs, sizeof h.confirmed_txs);
      put(a, &h.mempool_txs, sizeof h.mempool_txs);
      break;
    }
    case Q_TIP: {
      gz_chain_tip t;
      a->r = gz_chain_tip_get(ch, &t);
      put(a, &t.height, 4);
      put(a, t.hash, 32);
      break;
    }
    default: abort();
  }
}

static bool same(const ans *a, const ans *b) {
  return a->r == b->r && a->n == b->n && memcmp(a->d, b->d, a->n) == 0;
}

/* The answer against the fake node's truth: a spent coin never "not spent", a
 * transaction in a block or the mempool never "unknown". */
static bool truthful(const fake_node *f, const query *q, const ans *a) {
  if (a->r != GZ_CHAIN_OK || q->tx < 0) return true;
  if (q->kind == Q_OUTSPEND) {
    bool spent = a->d[0] != 0;
    if (!spent && fn_spent_anywhere(f, f->tx[q->tx].txid, q->vout)) return false;
  }
  if (q->kind == Q_STATUS) {
    gz_tx_state st;
    memcpy(&st, a->d, sizeof st);
    bool known = fn_confirmed_height(f, q->tx) >= 0 || fn_in_mempool(f, q->tx);
    if (st == GZ_TX_UNKNOWN && known) return false;
  }
  return true;
}

static void say(const char *what, const query *q, const ans *got, const ans *want) {
  fprintf(stderr, "    %s: %s(tx %d, vout %u): got %s, a fresh backend %s%s\n", what, KIND[q->kind], q->tx,
          (unsigned)q->vout, gz_chain_result_name(got->r), gz_chain_result_name(want->r),
          got->r == want->r ? " (the answers differ)" : "");
}

/* ---- the scenario's queries ------------------------------------------------------------- */

#define NQ 40

/* Every query compared after a change; the first `n_under` are also run as
 * the call the change lands in. */
static size_t sw_queries(const sw *w, query *q, size_t *n_under) {
  size_t n = 0;
#define Q(k, t, v, s) q[n++] = (query){(k), (t), (v), (s)}
  /* the calls a change lands in */
  Q(Q_STATUS, w->X, 0, NULL);
  Q(Q_STATUS, w->Y, 0, NULL);
  Q(Q_STATUS, w->Z, 0, NULL);
  Q(Q_STATUS, w->D, 0, NULL);
  Q(Q_STATUS, -1, 0, NULL);
  Q(Q_OUTSPEND, w->X, 0, NULL);
  Q(Q_OUTSPEND, w->W, 0, NULL);
  Q(Q_OUTSPEND, w->F, 1, NULL);
  Q(Q_RAW, w->X, 0, NULL);
  Q(Q_PROOF, w->Y, 0, NULL);
  Q(Q_OUTPUTS, -1, 0, w->s_cc);
  Q(Q_HISTORY, -1, 0, w->s_bb);
  *n_under = quick ? 6 : n;
  /* and the rest of the picture */
  Q(Q_STATUS, w->A, 0, NULL);
  Q(Q_STATUS, w->F, 0, NULL);
  Q(Q_STATUS, w->W, 0, NULL);
  Q(Q_OUTSPEND, w->X, 1, NULL);
  Q(Q_OUTSPEND, w->Y, 0, NULL);
  Q(Q_OUTSPEND, w->Z, 0, NULL);
  Q(Q_OUTSPEND, w->A, 0, NULL);
  Q(Q_OUTSPEND, w->A, 1, NULL);
  Q(Q_RAW, w->Y, 0, NULL);
  Q(Q_RAW, w->Z, 0, NULL);
  Q(Q_RAW, w->D, 0, NULL);
  Q(Q_PROOF, w->X, 0, NULL);
  Q(Q_PROOF, w->Z, 0, NULL);
  Q(Q_OUTPUTS, -1, 0, w->s_aa);
  Q(Q_OUTPUTS, -1, 0, w->s_bb);
  Q(Q_HISTORY, -1, 0, w->s_aa);
  Q(Q_HISTORY, -1, 0, w->s_cc);
  Q(Q_TIP, -1, 0, NULL);
#undef Q
  return n;
}

/* ---- H1 as the review reproduced it -------------------------------------------------------- */

static void h1_action(fake_node *f, void *arg) {
  int *xy = arg;
  fn_rewind(f, 14);
  fn_mine(f, 0x02, false, xy, 2); /* 15' holds X and Y */
  fn_mine(f, 0x02, false, NULL, 0);
}

static void count_getblocks(fake_node *f, void *arg) { *(unsigned *)arg = fn_calls(f, "getblock"); }

/* The tip block replaced right after the search read it, and one more block
 * mined: the polled miss must not be remembered over the block it never
 * read. */
static void test_review_h1(tstate *T) {
  sw w;
  sw_build(&w);
  fake_node *f = w.f;
  fn_mempool_drop(f, w.D);
  gz_ownnode_config c;
  cfg_default(&c);
  gz_chain ch = make(f, &c);
  int xy[2] = {w.X, w.Y};
  /* k: the first request after the search's first getblock (of block 15),
   * found on a scratch copy of the same chain */
  unsigned k = 0;
  for (unsigned i = 1; i < 200 && k == 0; i++) {
    sw w2;
    sw_build(&w2);
    fn_mempool_drop(w2.f, w2.D);
    gz_chain c2 = make(w2.f, &c);
    gz_chain_tip tp;
    gz_chain_tip_get(&c2, &tp);
    unsigned seen = 99;
    fn_hook_in(w2.f, i, count_getblocks, &seen);
    gz_tx_status s;
    gz_chain_tx_status(&c2, w2.f->tx[w2.X].txid, &s);
    if (w2.f->hook_fired && seen == 1) k = i;
    gz_chain_destroy(&c2);
    fn_free(w2.f);
  }
  CHECK(k != 0);
  gz_chain_tip tp;
  CHECK_R(gz_chain_tip_get(&ch, &tp), GZ_CHAIN_OK);
  fn_hook_in(f, k, h1_action, xy);
  gz_tx_status s;
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.X].txid, &s), GZ_CHAIN_OK);
  CHECK(f->hook_fired);
  f->hook = NULL;
  for (int poll = 0; poll < 3; poll++) {
    CHECK_R(gz_chain_tx_status(&ch, f->tx[w.X].txid, &s), GZ_CHAIN_OK);
    CHECK(s.state == GZ_TX_CONFIRMED && s.height == 15 &&
          memcmp(s.block_hash, f->blk[f->active[15]].hash, 32) == 0);
  }
  gz_outspend os;
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.X].txid, 0, &os), GZ_CHAIN_OK);
  CHECK(os.spent && os.confirmed && os.height == 15 && memcmp(os.spender_txid, f->tx[w.Y].txid, 32) == 0);
  gz_chain_destroy(&ch);
  fn_free(f);
}

/* ---- every change at every request ----------------------------------------------------------- */

static void test_injection(tstate *T) {
  static const int acts[] = {ACT_R1, ACT_R2, ACT_R6, ACT_MINE};
  gz_ownnode_config c;
  cfg_default(&c);
  unsigned cases = 0;
  for (size_t ai = 0; ai < sizeof acts / sizeof acts[0]; ai++) {
    for (size_t qi = 0;; qi++) {
      bool more = false;
      for (int warm = 0; warm < 2; warm++) {
        for (unsigned k = 1;; k++) {
          sw w;
          sw_build(&w);
          fake_node *f = w.f;
          query q[NQ];
          size_t n_under, nq = sw_queries(&w, q, &n_under);
          if (qi >= n_under) {
            fn_free(f);
            goto next_act;
          }
          more = true;
          gz_chain ch = make(f, &c);
          ans a, b;
          if (warm)
            for (size_t i = 0; i < nq; i++) ask(&ch, f, &q[i], &a);
          act_ctx ctx = {&w, acts[ai]};
          fn_hook_in(f, k, act_run, &ctx);
          ask(&ch, f, &q[qi], &a);
          bool fired = f->hook_fired;
          f->hook = NULL;
          if (!fired) {
            gz_chain_destroy(&ch);
            fn_free(f);
            break;
          }
          cases++;
          gz_chain fresh = make(f, &c);
          ask(&fresh, f, &q[qi], &b);
          int fails = T->failed;
          CHECK(same(&a, &b));
          CHECK(truthful(f, &q[qi], &a));
          if (!same(&a, &b)) say("the call the change landed in", &q[qi], &a, &b);
          for (size_t i = 0; i < nq; i++) {
            ans x, y;
            ask(&ch, f, &q[i], &x);
            ask(&fresh, f, &q[i], &y);
            CHECK(same(&x, &y));
            CHECK(truthful(f, &q[i], &x));
            if (!same(&x, &y)) say("a later call", &q[i], &x, &y);
          }
          if (T->failed != fails)
            fprintf(stderr, "    (change %d before request %u of %s(tx %d), %s backend)\n", acts[ai], k,
                    KIND[q[qi].kind], q[qi].tx, warm ? "a warm" : "a new");
          gz_chain_destroy(&fresh);
          gz_chain_destroy(&ch);
          fn_free(f);
          if (T->failed > fails + 40) return; /* enough to read */
        }
      }
      if (!more) break;
    }
  next_act:;
  }
  printf("  %u injection cases\n", cases);
  CHECK(cases > 400);
}

/* ---- M1: a coin made before the birthday ------------------------------------------------------- */

static void test_birthday(tstate *T) {
  sw w;
  sw_build(&w);
  fake_node *f = w.f;
  fn_mempool_drop(f, w.D);
  gz_ownnode_config c;
  cfg_default(&c);
  c.history_floor = 7; /* A (4) and its spend D... W (6) and its spend Z (15) */
  gz_chain ch = make(f, &c);
  gz_outspend os;
  /* W:0 made at 6, below the floor, spent by Z at 15: the creator is not
   * searched for below the floor, so "not spent" is not known */
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.W].txid, 0, &os), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(!os.spent);
  gz_ownnode_state st;
  CHECK(gz_ownnode_get_state(&ch, &st) && st.why == GZ_OWNNODE_WHY_NO_INDEX);
  /* an outpoint of a transaction nobody made: not known either, below the floor */
  uint8_t none[32];
  memset(none, 0x5a, 32);
  CHECK_R(gz_chain_outspend(&ch, none, 0, &os), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  /* still answered when the coin is unspent (gettxout shows it) */
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.Z].txid, 0, &os), GZ_CHAIN_OK);
  CHECK(!os.spent);
  gz_chain_destroy(&ch);
  /* from block 0 the search is whole: "no such output" is known */
  c.history_floor = 0;
  ch = make(f, &c);
  CHECK_R(gz_chain_outspend(&ch, none, 0, &os), GZ_CHAIN_OK);
  CHECK(!os.spent);
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.W].txid, 0, &os), GZ_CHAIN_OK);
  CHECK(os.spent && os.confirmed && os.height == 15);
  gz_chain_destroy(&ch);
  /* with -txindex the creator is found at any height, the spend above it */
  f->txindex = true;
  c.history_floor = 7;
  ch = make(f, &c);
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.W].txid, 0, &os), GZ_CHAIN_OK);
  CHECK(os.spent && os.confirmed && os.height == 15 && memcmp(os.spender_txid, f->tx[w.Z].txid, 32) == 0);
  CHECK_R(gz_chain_outspend(&ch, none, 0, &os), GZ_CHAIN_OK); /* the index: no such transaction */
  CHECK(!os.spent);
  gz_chain_destroy(&ch);
  fn_free(f);
}

/* ---- each guard on its own ---------------------------------------------------------------------- */

/* A polled miss reads nothing while the tip is the remembered top, one block
 * per new block, and everything again after a reorganisation below the top. */
static void test_memo_reuse(tstate *T) {
  sw w;
  sw_build(&w);
  fake_node *f = w.f;
  gz_ownnode_config c;
  cfg_default(&c);
  c.block_cache = 1; /* so a re-read shows as requests */
  gz_chain ch = make(f, &c);
  uint8_t none[32];
  memset(none, 0x5a, 32);
  gz_tx_status s;
  CHECK_R(gz_chain_tx_status(&ch, none, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_UNKNOWN);
  unsigned gb = fn_calls(f, "getblock"), gh = fn_calls(f, "getblockheader");
  CHECK_R(gz_chain_tx_status(&ch, none, &s), GZ_CHAIN_OK);
  CHECK(fn_calls(f, "getblock") == gb && fn_calls(f, "getblockheader") == gh);
  fn_mine(f, 0x01, false, NULL, 0); /* 16 */
  CHECK_R(gz_chain_tx_status(&ch, none, &s), GZ_CHAIN_OK);
  CHECK(fn_calls(f, "getblock") == gb + 1);
  /* blocks 14..16 replaced, X in 14' */
  fn_rewind(f, 13);
  fn_mine(f, 0x02, false, &w.X, 1);
  for (int i = 0; i < 3; i++) fn_mine(f, 0x02, false, NULL, 0); /* 15', 16', 17 */
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.X].txid, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_CONFIRMED && s.height == 14);
  gb = fn_calls(f, "getblock");
  CHECK_R(gz_chain_tx_status(&ch, none, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_UNKNOWN && fn_calls(f, "getblock") - gb == 18); /* 0..17 again */
  gz_chain_destroy(&ch);
  fn_free(f);
}

/* A miss remembered from a higher start does not cover a search that must
 * start lower: here the node's prune height went down (it got its blocks
 * back). */
static void test_prune_lowered(tstate *T) {
  sw w;
  sw_build(&w);
  fake_node *f = w.f;
  f->pruned = true;
  f->prune_height = 8;
  gz_ownnode_config c;
  cfg_default(&c);
  gz_chain ch = make(f, &c);
  gz_tx_status s;
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.W].txid, &s), GZ_CHAIN_NEEDS_OTHER_SOURCE); /* W is at 6 */
  f->prune_height = 2;
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.W].txid, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_CONFIRMED && s.height == 6);
  gz_chain_destroy(&ch);
  fn_free(f);
}

/* The node switching to another branch and back between two requests of
 * one call (each switch seen by one request only). */
typedef struct flip {
  sw *w;
  int active[FN_MAX_BLOCKS];
  uint32_t tip;
  int mempool[FN_MAX_TX];
  size_t n_mempool;
} flip;

static void flip_back(fake_node *f, void *arg) {
  flip *x = arg;
  memcpy(f->active, x->active, sizeof f->active);
  f->tip = x->tip;
  memcpy(f->mempool, x->mempool, sizeof f->mempool);
  f->n_mempool = x->n_mempool;
}

static void flip_away(fake_node *f, void *arg) {
  flip *x = arg;
  memcpy(x->active, f->active, sizeof f->active);
  x->tip = f->tip;
  memcpy(x->mempool, f->mempool, sizeof f->mempool);
  x->n_mempool = f->n_mempool;
  sw_reorg(x->w, 1);
  fn_hook_in(f, 1, flip_back, x); /* back before the next request */
}

static void test_flip(tstate *T) {
  sw w;
  sw_build(&w);
  fake_node *f = w.f;
  gz_ownnode_config c;
  cfg_default(&c);
  gz_chain ch = make(f, &c), fresh = make(f, &c);
  query q[3] = {{Q_OUTPUTS, -1, 0, w.s_cc}, {Q_OUTPUTS, -1, 0, w.s_bb}, {Q_HISTORY, -1, 0, w.s_cc}};
  ans want[3];
  for (int i = 0; i < 3; i++) ask(&fresh, f, &q[i], &want[i]);
  gz_chain_tip tp;
  CHECK_R(gz_chain_tip_get(&ch, &tp), GZ_CHAIN_OK);
  /* the UTXO scan made on the other branch: request 3 of the call (after getblockchaininfo and getindexinfo,
   * which every call now starts with) */
  for (int i = 0; i < 2; i++) {
    flip x;
    x.w = &w;
    unsigned sc = fn_calls(f, "scantxoutset");
    fn_hook_in(f, 3, flip_away, &x);
    ans a;
    ask(&ch, f, &q[i], &a);
    CHECK(same(&a, &want[i]));
    CHECK(fn_calls(f, "scantxoutset") == sc + 2); /* asked again */
    f->hook = NULL;
  }
  gz_chain_destroy(&ch);
  gz_chain_destroy(&fresh);
  fn_free(f);
}

/* A stale block named at one height (a node mid-switch): a history must
 * not count it. At the top it is a sibling of the tip; lower it is a
 * sibling of an ancestor. */
static int stale_sibling(sw *w, uint32_t height) {
  fake_node *f = w->f;
  fn_rewind(f, height - 1);
  fn_mempool_drop(f, w->Z);
  /* two transactions paying S_CC, in the stale block only: its count is 2
   * where the active block at that height counts 1 (Z) or 0 */
  fn_out p[1] = {out_to(w->s_cc, 1000u)};
  int P[2];
  P[0] = spend(f, w->X, 1, p, 1);
  P[1] = spend(f, P[0], 0, p, 1);
  fn_mine(f, 0x05, false, P, 2);
  int stale = f->active[height];
  fn_rewind(f, height - 1);
  fn_mempool_drop(f, P[0]);
  fn_mempool_drop(f, P[1]);
  for (uint32_t h = height; h < 15; h++) fn_mine(f, 0x01, false, NULL, 0);
  fn_mine(f, 0x01, false, &w->Z, 1);
  return stale;
}

static void test_history_stale(tstate *T) {
  for (int at = 0; at < 2; at++) {
    sw w;
    sw_build(&w);
    fake_node *f = w.f;
    uint32_t height = at == 0 ? 15 : 10;
    int stale = stale_sibling(&w, height);
    gz_ownnode_config c;
    cfg_default(&c);
    gz_chain ch = make(f, &c), fresh = make(f, &c);
    query q = {Q_HISTORY, -1, 0, w.s_cc};
    ans want, a;
    ask(&fresh, f, &q, &want);
    CHECK(want.r == GZ_CHAIN_OK);
    f->lie_height = height;
    memcpy(f->lie_hash, f->blk[stale].hash, 32);
    f->lie_count = 1;
    ask(&ch, f, &q, &a);
    CHECK(f->lie_count == 0);
    CHECK(same(&a, &want));
    gz_chain_destroy(&ch);
    gz_chain_destroy(&fresh);
    fn_free(f);
  }
}

/* A chain that moves during every try: "cannot know yet", then an answer
 * once it holds still. A block is mined before every getblockchaininfo, so
 * the tip a try starts from is never the one it ends on. */
static void mine_each_look(fake_node *f, const char *method, void *arg) {
  (void)arg;
  if (strcmp(method, "getblockchaininfo") == 0) fn_mine(f, 0x04, false, NULL, 0);
}

static void test_never_settles(tstate *T) {
  sw w;
  sw_build(&w);
  fake_node *f = w.f;
  gz_ownnode_config c;
  cfg_default(&c);
  gz_chain ch = make(f, &c);
  gz_chain_tip tp;
  CHECK_R(gz_chain_tip_get(&ch, &tp), GZ_CHAIN_OK);
  f->on_method = mine_each_look;
  gz_tx_status s;
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.F].txid, &s), GZ_CHAIN_UNREACHABLE);
  gz_ownnode_state st;
  CHECK(gz_ownnode_get_state(&ch, &st) && st.why == GZ_OWNNODE_WHY_MOVING);
  CHECK(s.state == GZ_TX_UNKNOWN && s.height == 0);
  gz_outspend os;
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.W].txid, 0, &os), GZ_CHAIN_UNREACHABLE);
  CHECK(!os.spent && os.height == 0);
  /* nothing half-written by any call */
  uint8_t raw[1024];
  size_t len = 99;
  CHECK_R(gz_chain_raw_tx(&ch, f->tx[w.F].txid, raw, sizeof raw, &len), GZ_CHAIN_UNREACHABLE);
  CHECK(len == 0);
  gz_merkle_proof mp;
  CHECK_R(gz_chain_merkle_proof(&ch, f->tx[w.F].txid, &mp), GZ_CHAIN_UNREACHABLE);
  CHECK(mp.block_height == 0 && mp.depth == 0);
  gz_chain_output outs[8];
  size_t cnt = 99;
  CHECK_R(gz_chain_script_outputs(&ch, w.s_aa, 22, outs, 8, &cnt, NULL), GZ_CHAIN_UNREACHABLE);
  CHECK(cnt == 0);
  gz_script_history hi;
  CHECK_R(gz_chain_script_history(&ch, w.s_aa, 22, &hi), GZ_CHAIN_UNREACHABLE);
  CHECK(hi.confirmed_txs == 0 && hi.mempool_txs == 0);
  f->on_method = NULL;
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.F].txid, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_CONFIRMED && s.height == 5 && s.tip_height == f->tip);
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.W].txid, 0, &os), GZ_CHAIN_OK);
  CHECK(os.spent && os.height == 15);
  gz_chain_destroy(&ch);
  fn_free(f);
}

/* ---- the property run ---------------------------------------------------------------------------- */

typedef struct uni {
  fake_node *f;
  uint64_t rng;
  bool used[FN_MAX_TX][FN_MAX_IO];
  int par[FN_MAX_TX][2];
  int npar[FN_MAX_TX];
  uint8_t scripts[3][22];
} uni;

static uint32_t rnd(uni *u, uint32_t n) {
  u->rng ^= u->rng << 13;
  u->rng ^= u->rng >> 7;
  u->rng ^= u->rng << 17;
  return n == 0 ? 0 : (uint32_t)(u->rng % n);
}

static bool live(const uni *u, int t) { return fn_confirmed_height(u->f, t) >= 0 || fn_in_mempool(u->f, t); }

static size_t n_outs(const fake_node *f, int t) { return f->tx[t].n_out; }

static void u_new_tx(uni *u) {
  fake_node *f = u->f;
  if (f->n_tx + 4 >= FN_MAX_TX) return;
  int cand_t[64];
  uint32_t cand_o[64];
  size_t nc = 0;
  for (size_t t = 1; t < f->n_tx && nc < 64; t++) {
    if (!live(u, (int)t)) continue;
    for (size_t o = 0; o < n_outs(f, (int)t) && nc < 64; o++)
      if (!u->used[t][o]) {
        cand_t[nc] = (int)t;
        cand_o[nc++] = (uint32_t)o;
      }
  }
  if (nc == 0) return;
  size_t nin = 1 + rnd(u, 2);
  if (nin > nc) nin = nc;
  uint8_t in[2][32];
  uint32_t vo[2];
  int pt[2];
  for (size_t i = 0; i < nin; i++) {
    size_t k = rnd(u, (uint32_t)nc);
    pt[i] = cand_t[k];
    vo[i] = cand_o[k];
    memcpy(in[i], f->tx[pt[i]].txid, 32);
    cand_t[k] = cand_t[nc - 1];
    cand_o[k] = cand_o[nc - 1];
    nc--;
  }
  fn_out outs[2];
  size_t nout = 1 + rnd(u, 2);
  for (size_t i = 0; i < nout; i++) outs[i] = out_to(u->scripts[rnd(u, 3)], 1000u + rnd(u, 100000));
  int t = fn_make_tx(f, (const uint8_t(*)[32])in, vo, nin, outs, nout);
  for (size_t i = 0; i < nin; i++) {
    u->used[pt[i]][vo[i]] = true;
    u->par[t][i] = pt[i];
  }
  u->npar[t] = (int)nin;
  fn_mempool_add(f, t);
}

/* A block of mempool transactions whose parents are in the chain or earlier
 * in the block. */
static void u_mine(uni *u) {
  fake_node *f = u->f;
  if (f->n_blk + 2 >= FN_MAX_BLOCKS || f->n_tx + 2 >= FN_MAX_TX) return;
  int pick[40];
  size_t np = 0;
  bool took[FN_MAX_TX];
  memset(took, 0, sizeof took);
  for (int pass = 0; pass < 4; pass++)
    for (size_t i = 0; i < f->n_mempool && np < 40; i++) {
      int t = f->mempool[i];
      if (took[t] || rnd(u, 3) == 0) continue;
      bool ok = true;
      for (int p = 0; p < u->npar[t]; p++)
        ok = ok && (fn_confirmed_height(f, u->par[t][p]) >= 0 || took[u->par[t][p]]);
      if (!ok) continue;
      took[t] = true;
      pick[np++] = t;
    }
  static const uint8_t tags[3] = {0xaa, 0xbb, 0xcc};
  fn_mine(f, tags[rnd(u, 3)], false, pick, np);
}

/* Mempool transactions whose parents are nowhere leave it (as in a node). */
static void u_drop_orphans(uni *u) {
  fake_node *f = u->f;
  for (bool changed = true; changed;) {
    changed = false;
    for (size_t i = 0; i < f->n_mempool; i++) {
      int t = f->mempool[i];
      for (int p = 0; p < u->npar[t]; p++)
        if (!live(u, u->par[t][p])) {
          fn_mempool_drop(f, t);
          changed = true;
          break;
        }
      if (changed) break;
    }
  }
}

static void u_reorg(uni *u, uint32_t d) {
  fake_node *f = u->f;
  if (f->tip <= d + 1 || f->n_blk + d + 3 >= FN_MAX_BLOCKS) return;
  fn_rewind(f, f->tip - d);
  for (size_t i = 0; i < f->n_mempool;)
    if (rnd(u, 3) == 0) fn_mempool_drop(f, f->mempool[i]);
    else i++;
  u_drop_orphans(u);
  uint32_t m = d + rnd(u, 2);
  for (uint32_t i = 0; i < m; i++) u_mine(u);
}

static void u_action(fake_node *f, void *arg) {
  (void)f;
  uni *u = arg;
  switch (rnd(u, 4)) {
    case 0: u_mine(u); break;
    case 1: u_new_tx(u); u_mine(u); break;
    default: u_reorg(u, 1 + rnd(u, 6)); break;
  }
}

static void u_query(uni *u, query *q) {
  const fake_node *f = u->f;
  memset(q, 0, sizeof *q);
  q->kind = 1 + (int)rnd(u, 6);
  q->tx = rnd(u, 12) == 0 ? -1 : (int)(1 + rnd(u, (uint32_t)f->n_tx - 1));
  if (q->tx >= 0) q->vout = rnd(u, (uint32_t)f->tx[q->tx].n_out + 1);
  q->script = u->scripts[rnd(u, 3)];
}

static void u_world(uni *u) {
  if (u->f != NULL) fn_free(u->f);
  memset(u->used, 0, sizeof u->used);
  memset(u->npar, 0, sizeof u->npar);
  u->f = fn_new();
  for (int i = 0; i < 3; i++) fn_script_p2wpkh((uint8_t)(0xaa + 0x11 * i), u->scripts[i]);
  for (int i = 0; i < 6; i++) u_mine(u);
}

static void test_property(tstate *T, unsigned seeds, unsigned steps, unsigned first) {
  unsigned queries = 0, landed = 0;
  for (unsigned seed = first; seed < first + seeds; seed++) {
    uni *u = calloc(1, sizeof *u);
    if (u == NULL) abort();
    u->rng = 0x9e3779b97f4a7c15ull * seed + 1;
    u_world(u);
    gz_ownnode_config c;
    cfg_default(&c);
    c.block_cache = seed % 3 == 0 ? 1 : 32;
    u->f->txindex = seed % 2 == 0;
    gz_chain ch = make(u->f, &c);
    for (unsigned step = 0; step < steps; step++) {
      fake_node *f = u->f;
      if (f->n_blk > FN_MAX_BLOCKS - 30 || f->n_tx > FN_MAX_TX - 60) {
        gz_chain_destroy(&ch);
        bool txi = f->txindex;
        u_world(u);
        u->f->txindex = txi;
        f = u->f;
        ch = make(f, &c);
      }
      uint32_t r = rnd(u, 10);
      if (r < 3) {
        u_new_tx(u);
        continue;
      }
      if (r == 3) {
        u_mine(u);
        continue;
      }
      if (r == 4) {
        u_reorg(u, 1 + rnd(u, 6));
        continue;
      }
      query q;
      u_query(u, &q);
      bool inject = rnd(u, 5) < 3;
      if (inject) fn_hook_in(f, 1 + rnd(u, 40), u_action, u);
      ans a, b, a2;
      ask(&ch, f, &q, &a);
      bool fired = inject && f->hook_fired;
      f->hook = NULL;
      queries++;
      landed += fired;
      gz_chain fresh = make(f, &c);
      ask(&fresh, f, &q, &b);
      ask(&ch, f, &q, &a2);
      gz_chain_destroy(&fresh);
      int fails = T->failed;
      CHECK(same(&a, &b));
      CHECK(same(&a2, &b));
      CHECK(truthful(f, &q, &a));
      if (!same(&a, &b)) say(fired ? "the call a change landed in" : "a call", &q, &a, &b);
      if (!same(&a2, &b)) say("the call asked again", &q, &a2, &b);
      if (T->failed != fails) {
        fprintf(stderr, "    (seed %u, step %u)\n", seed, step);
        gz_chain_destroy(&ch);
        fn_free(u->f);
        free(u);
        return;
      }
    }
    gz_chain_destroy(&ch);
    fn_free(u->f);
    free(u);
  }
  printf("  %u queries, %u with a change landing inside\n", queries, landed);
  CHECK(landed > 0);
}

int main(int argc, char **argv) {
  gz_network_allow_regtest(true);
  unsigned seeds = 6, steps = 120, first = 1;
  if (argc > 1 && strcmp(argv[1], "quick") == 0) {
    quick = true;
    seeds = 2;
    steps = 40;
  } else {
    if (argc > 1) seeds = (unsigned)strtoul(argv[1], NULL, 10);
    if (argc > 2) steps = (unsigned)strtoul(argv[2], NULL, 10);
    if (argc > 3) first = (unsigned)strtoul(argv[3], NULL, 10);
  }
  tstate st = {0, 0, 0};
  tstate *T = &st;
  RUN(test_review_h1);
  RUN(test_birthday);
  RUN(test_memo_reuse);
  RUN(test_prune_lowered);
  RUN(test_flip);
  RUN(test_history_stale);
  RUN(test_never_settles);
  RUN(test_injection);
  {
    int b_ = T->failed;
    T->tests++;
    test_property(T, seeds, steps, first);
    printf("%s test_property (%u seeds x %u steps from seed %u)\n", T->failed == b_ ? "ok  " : "FAIL", seeds,
           steps, first);
  }
  printf("chain_ownnode_reorg: %d tests, %d checks, %d failed\n", st.tests, st.checks, st.failed);
  return st.failed == 0 ? 0 : 1;
}

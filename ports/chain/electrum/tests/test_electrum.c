/*
 * The Electrum-protocol backend against scripted fake servers (no network):
 * honest sync first, then every hostile case: a server that hides a
 * transaction or a coin the other operator shows, a wrong Merkle branch,
 * headers with bad work, oversize and malformed replies, a stall, a lost
 * connection and its resubscription, and a reorganisation. Each case
 * asserts the outcome (the result code and what was or was not written).
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/chain.h"
#include "gazpacho/chain_electrum.h"
#include "gazpacho/chain_multi.h"

#include "../electrum_parse.h"
#include "../../tests/test.h"
#include "fake_electrum.h"

/* ---- the fixture -------------------------------------------------------------- */

typedef struct fixture {
  fw_world w;
  int x1, x2, x3, x4, x5, x6, f1, f2, s, n, p, c, late;
  uint8_t w1[22], w2[22];
  uint8_t sh1[GZ_HASH_LEN], sh2[GZ_HASH_LEN];
  fe_server a, b;
  fe_net net;
  gz_stream stream;
} fixture;

static fixture F;

static void outpoint(uint8_t prev[GZ_HASH_LEN], uint8_t fill) { memset(prev, fill, GZ_HASH_LEN); }

static int tx1(int prev_tx, uint8_t fill, uint32_t vout, const uint8_t *script, size_t script_len,
               uint64_t value) {
  uint8_t prev[1][GZ_HASH_LEN];
  if (prev_tx >= 0) {
    memcpy(prev[0], F.w.tx[prev_tx].id, GZ_HASH_LEN);
  } else {
    outpoint(prev[0], fill);
  }
  fw_out o = {script, script_len, value};
  return fw_tx_new(&F.w, 1, (const uint8_t(*)[GZ_HASH_LEN])prev, &vout, 1, &o);
}

/*
 * Branch A: 1 [] ; 2 [X1 X2] ; 3 [X3 F1 X4] ; 4 [] ; 5 [S X5] ; 6 []
 * Branch B, from 4: 5 [X6] ; 6 [S] ; 7 []
 * F1 pays W1 50000 and W2 7000; S spends F1:0 and pays W2 49000; F2 pays W1
 * 20000 from the mempool. N, P and C are only ever broadcast.
 */
static void setup(void) {
  static const uint8_t filler[4][2] = {{0x01, 0x01}, {0x01, 0x02}, {0x01, 0x03}, {0x01, 0x04}};
  fe_server_free(&F.a);
  fe_server_free(&F.b);
  memset(&F, 0, sizeof F);
  fw_init(&F.w);
  F.w1[0] = 0x00;
  F.w1[1] = 0x14;
  memset(F.w1 + 2, 0xa1, 20);
  F.w2[0] = 0x00;
  F.w2[1] = 0x14;
  memset(F.w2 + 2, 0xb2, 20);
  fe_script_hash(F.w1, sizeof F.w1, F.sh1);
  fe_script_hash(F.w2, sizeof F.w2, F.sh2);

  F.x1 = tx1(-1, 0x11, 1, filler[0], 2, 1000);
  F.x2 = tx1(-1, 0x11, 2, filler[1], 2, 1000);
  F.x3 = tx1(-1, 0x11, 4, filler[2], 2, 1000);
  F.x4 = tx1(-1, 0x11, 5, filler[3], 2, 1000);
  F.x5 = tx1(-1, 0x11, 6, filler[0], 2, 1000);
  F.x6 = tx1(-1, 0x11, 7, filler[1], 2, 1000);
  {
    uint8_t prev[1][GZ_HASH_LEN];
    uint32_t vout = 3;
    outpoint(prev[0], 0x11);
    fw_out o[2] = {{F.w1, sizeof F.w1, 50000}, {F.w2, sizeof F.w2, 7000}};
    F.f1 = fw_tx_new(&F.w, 1, (const uint8_t(*)[GZ_HASH_LEN])prev, &vout, 2, o);
  }
  F.s = tx1(F.f1, 0, 0, F.w2, sizeof F.w2, 49000);
  F.f2 = tx1(-1, 0x11, 8, F.w1, sizeof F.w1, 20000);
  F.n = tx1(-1, 0x11, 9, F.w2, sizeof F.w2, 1000);
  F.p = tx1(-1, 0x11, 10, F.w2, sizeof F.w2, 900);
  F.c = tx1(F.p, 0, 0, F.w2, sizeof F.w2, 800);
  F.late = tx1(-1, 0x11, 11, F.w1, sizeof F.w1, 3000);

  int b2[] = {F.x1, F.x2}, b3[] = {F.x3, F.f1, F.x4}, b5[] = {F.s, F.x5};
  fw_mine(&F.w, 0, NULL, 0);
  fw_mine(&F.w, 0, b2, 2);
  fw_mine(&F.w, 0, b3, 3);
  fw_mine(&F.w, 0, NULL, 0);
  fw_fork(&F.w, 4);
  fw_mine(&F.w, 0, b5, 2);
  fw_mine(&F.w, 0, NULL, 0);
  int bb5[] = {F.x6}, bb6[] = {F.s};
  fw_mine(&F.w, 1, bb5, 1);
  fw_mine(&F.w, 1, bb6, 1);
  fw_mine(&F.w, 1, NULL, 0);

  fe_server_init(&F.a, &F.w, "a.example", 0, 6);
  fe_server_init(&F.b, &F.w, "b.example", 0, 6);
  F.a.mempool[F.f2] = F.b.mempool[F.f2] = true;
  fe_net_init(&F.net);
  fe_net_add(&F.net, &F.a);
  fe_net_add(&F.net, &F.b);
  F.stream = fe_stream(&F.net);
}

static void base_cfg(gz_electrum_config *cfg, const char *host, const char *op) {
  gz_electrum_config_default(cfg);
  cfg->host = host;
  cfg->port = 50002;
  cfg->operator_id = op;
  cfg->network = GZ_NET_REGTEST;
  cfg->timeout_ms = 2000;
  cfg->backoff_ms = 100;
  cfg->min_interval_ms = 0;
}

static gz_chain open_el(const char *host, const char *op) {
  gz_electrum_config cfg;
  gz_chain c;
  base_cfg(&cfg, host, op);
  if (gz_electrum_create(&cfg, &F.stream, &c) != GZ_CHAIN_OK) {
    fprintf(stderr, "cannot create the backend\n");
    exit(2);
  }
  return c;
}

static uint64_t net_clock(void *ctx) { return ((fe_net *)ctx)->now; }

static gz_chain open_multi(gz_chain *a, gz_chain *b) {
  gz_multi_config mc;
  gz_chain servers[2], m;
  *a = open_el("a.example", "op-a");
  *b = open_el("b.example", "op-b");
  servers[0] = *a;
  servers[1] = *b;
  gz_multi_config_default(&mc, GZ_NET_REGTEST);
  mc.now_ms = net_clock;
  mc.clock_ctx = &F.net;
  if (gz_multi_create(&mc, servers, 2, &m) != GZ_CHAIN_OK) {
    fprintf(stderr, "cannot create the comparing backend\n");
    exit(2);
  }
  return m;
}

static const uint8_t *id_of(int tx) { return F.w.tx[tx].id; }
static const fw_block *blk(int branch, uint32_t h) { return fw_block_at(&F.w, branch, h); }

static const gz_chain_output *find_out(const gz_chain_output *o, size_t n, int tx, uint32_t vout) {
  for (size_t i = 0; i < n; i++)
    if (memcmp(o[i].txid, id_of(tx), GZ_HASH_LEN) == 0 && o[i].vout == vout) return &o[i];
  return NULL;
}

static bool all_zero(const void *p, size_t n) {
  const uint8_t *b = p;
  for (size_t i = 0; i < n; i++)
    if (b[i]) return false;
  return true;
}

/* ---- honest sync ---------------------------------------------------------------- */

static void test_normal_sync(test_state *T) {
  setup();
  gz_chain c = open_el("a.example", "op-a");
  gz_chain_tip tip;
  uint8_t hash[GZ_HASH_LEN], header[GZ_HEADER_LEN];
  gz_chain_output outs[8];
  size_t n = 99;
  bool differs = true;

  CHECK_RESULT(gz_chain_check_network(&c, GZ_NET_REGTEST), GZ_CHAIN_OK);
  CHECK_RESULT(gz_chain_check_network(&c, GZ_NET_SIGNET), GZ_CHAIN_WRONG_NETWORK);
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  CHECK(tip.height == 6 && memcmp(tip.hash, blk(0, 6)->id, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_block_header(&c, 3, header), GZ_CHAIN_OK);
  CHECK(memcmp(header, blk(0, 3)->header, GZ_HEADER_LEN) == 0);
  CHECK_RESULT(gz_chain_block_hash(&c, 5, hash), GZ_CHAIN_OK);
  CHECK(memcmp(hash, blk(0, 5)->id, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_block_hash(&c, 7, hash), GZ_CHAIN_NOT_FOUND);

  /* W1: F1:0 is spent by S, so only F2:0 (mempool) is left */
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w1, sizeof F.w1, outs, 8, &n, &differs), GZ_CHAIN_OK);
  CHECK(n == 1 && !differs);
  const gz_chain_output *o = find_out(outs, n, F.f2, 0);
  CHECK(o != NULL && o->value == 20000 && !o->confirmed && o->height == 0);
  /* W2: F1:1 confirmed at 3, S:0 confirmed at 5, each with its checked block */
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_OK);
  CHECK(n == 2);
  o = find_out(outs, n, F.f1, 1);
  CHECK(o != NULL && o->value == 7000 && o->confirmed && o->height == 3 &&
        memcmp(o->block_hash, blk(0, 3)->id, GZ_HASH_LEN) == 0);
  o = find_out(outs, n, F.s, 0);
  CHECK(o != NULL && o->value == 49000 && o->confirmed && o->height == 5 &&
        memcmp(o->block_hash, blk(0, 5)->id, GZ_HASH_LEN) == 0);
  CHECK(n == 2 && memcmp(outs[0].txid, outs[1].txid, GZ_HASH_LEN) < 0); /* sorted */

  gz_script_history hist;
  CHECK_RESULT(gz_chain_script_history(&c, F.w1, sizeof F.w1, &hist), GZ_CHAIN_OK);
  CHECK(hist.confirmed_txs == 2 && hist.mempool_txs == 1);

  gz_tx_status st;
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_CONFIRMED && st.height == 3 && st.tip_height == 6 &&
        st.claimed_confirmations == 4 && memcmp(st.block_hash, blk(0, 3)->id, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f2), &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_MEMPOOL);
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.n), &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_UNKNOWN);

  uint8_t raw[FW_TX_MAX];
  size_t len = 0;
  CHECK_RESULT(gz_chain_raw_tx(&c, id_of(F.f1), raw, sizeof raw, &len), GZ_CHAIN_OK);
  CHECK(len == F.w.tx[F.f1].len && memcmp(raw, F.w.tx[F.f1].raw, len) == 0);
  CHECK_RESULT(gz_chain_raw_tx(&c, id_of(F.n), raw, sizeof raw, &len), GZ_CHAIN_NOT_FOUND);
  CHECK_RESULT(gz_chain_raw_tx(&c, id_of(F.f1), raw, 10, &len), GZ_CHAIN_TOO_LARGE);

  gz_merkle_proof proof;
  CHECK_RESULT(gz_chain_merkle_proof(&c, id_of(F.s), &proof), GZ_CHAIN_OK);
  CHECK(proof.block_height == 5 && proof.pos == 1 && proof.depth == 2);
  CHECK(gz_merkle_verify(id_of(F.s), &proof, blk(0, 5)->header));
  CHECK_RESULT(gz_chain_merkle_proof(&c, id_of(F.f2), &proof), GZ_CHAIN_NOT_FOUND);

  gz_outspend sp;
  CHECK_RESULT(gz_chain_outspend(&c, id_of(F.f1), 0, &sp), GZ_CHAIN_OK);
  CHECK(sp.spent && sp.confirmed && sp.height == 5 && sp.spender_vin == 0 &&
        memcmp(sp.spender_txid, id_of(F.s), GZ_HASH_LEN) == 0 &&
        memcmp(sp.block_hash, blk(0, 5)->id, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_outspend(&c, id_of(F.f1), 1, &sp), GZ_CHAIN_OK);
  CHECK(!sp.spent);
  CHECK_RESULT(gz_chain_outspend(&c, id_of(F.n), 0, &sp), GZ_CHAIN_OK);
  CHECK(!sp.spent);

  gz_block_summary sum;
  CHECK_RESULT(gz_chain_block_summary(&c, 3, &sum), GZ_CHAIN_OK);
  CHECK(sum.tx_count == 4 && memcmp(sum.hash, blk(0, 3)->id, GZ_HASH_LEN) == 0 &&
        memcmp(sum.coinbase_txid, id_of(blk(0, 3)->tx[0]), GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_block_summary(&c, 5, &sum), GZ_CHAIN_OK);
  CHECK(sum.tx_count == 3);
  CHECK_RESULT(gz_chain_block_summary(&c, 2, &sum), GZ_CHAIN_OK);
  CHECK(sum.tx_count == 3);
  CHECK_RESULT(gz_chain_block_summary(&c, 1, &sum), GZ_CHAIN_OK);
  CHECK(sum.tx_count == 1);

  /* the checked confirmation of chain.h, over this backend */
  gz_confirmation conf;
  CHECK_RESULT(gz_chain_confirm_tx(&c, GZ_NET_REGTEST, id_of(F.f1), 3, &conf), GZ_CHAIN_OK);
  CHECK(conf.status.state == GZ_TX_CONFIRMED && conf.checked_confirmations == 3);
  CHECK_RESULT(gz_chain_confirm_tx(&c, GZ_NET_REGTEST, id_of(F.s), 10, &conf), GZ_CHAIN_OK);
  CHECK(conf.checked_confirmations == 2);

  gz_fee_estimates fees;
  CHECK_RESULT(gz_chain_fee_estimates(&c, &fees), GZ_CHAIN_OK);
  CHECK(fees.count == 7 && fees.entries[0].target == 1 && fees.entries[0].sat_per_kvb == 2000 &&
        fees.entries[2].target == 3 && fees.entries[2].sat_per_kvb == 1500 &&
        fees.entries[6].target == 144 && fees.entries[6].sat_per_kvb == 1000);
  uint64_t minfee = 7;
  CHECK_RESULT(gz_chain_mempool_min(&c, &minfee), GZ_CHAIN_UNSUPPORTED);
  CHECK(minfee == 0);

  gz_broadcast_result br;
  CHECK_RESULT(gz_chain_broadcast(&c, F.w.tx[F.n].raw, F.w.tx[F.n].len, &br), GZ_CHAIN_OK);
  CHECK(br.result == GZ_CHAIN_OK && memcmp(br.txid, id_of(F.n), GZ_HASH_LEN) == 0 && !br.already_known);
  CHECK(F.a.mempool[F.n] && F.a.broadcasts == 1);
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.n), &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_MEMPOOL);

  gz_electrum_state es;
  CHECK(gz_electrum_get_state(&c, &es));
  CHECK(es.connected && es.connections == 1 && es.protocol_minor == 4 && !es.package_relay &&
        es.subscriptions == 2 && strcmp(es.server_software, "FakeServer 1.0") == 0);
  gz_chain_info info;
  CHECK(gz_chain_describe(&c, &info));
  CHECK(strcmp(info.endpoint, "ssl://a.example:50002") == 0 && strcmp(info.host, "a.example") == 0 &&
        strcmp(info.operator_id, "op-a") == 0);
  gz_chain_destroy(&c);
}

/* Both sides of the comparing backend may be Electrum servers. */
static void test_multi_agrees(test_state *T) {
  setup();
  gz_chain a, b, m = open_multi(&a, &b);
  gz_chain_output outs[8];
  size_t n = 0;
  bool differs = true;
  gz_tx_status st;
  CHECK_RESULT(gz_chain_script_outputs(&m, F.w2, sizeof F.w2, outs, 8, &n, &differs), GZ_CHAIN_OK);
  CHECK(n == 2 && !differs);
  CHECK_RESULT(gz_chain_tx_status(&m, id_of(F.f1), &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_CONFIRMED && st.height == 3);
  gz_confirmation conf;
  CHECK_RESULT(gz_chain_confirm_tx(&m, GZ_NET_REGTEST, id_of(F.f1), 3, &conf), GZ_CHAIN_OK);
  CHECK(conf.checked_confirmations == 3);
  gz_chain_destroy(&m);
  gz_chain_destroy(&a);
  gz_chain_destroy(&b);
}

/* ---- hostile: hiding ------------------------------------------------------------- */

static void test_hides_spend(test_state *T) {
  /* b hides S, so it still lists F1:0 as an unspent coin of W1; a does not */
  setup();
  F.b.hide[F.s] = true;
  gz_chain a, b, m = open_multi(&a, &b);
  gz_chain_output outs[8];
  size_t n = 77;
  memset(outs, 0x5a, sizeof outs);
  CHECK_RESULT(gz_chain_script_outputs(&m, F.w1, sizeof F.w1, outs, 8, &n, NULL), GZ_CHAIN_DISAGREE);
  CHECK(n == 0); /* the hidden spend's coin is not counted */
  const gz_multi_report *rep = gz_multi_last_report(&m);
  CHECK(rep != NULL && rep->verdict == GZ_CHAIN_DISAGREE);
  CHECK(rep != NULL && rep->answers[0].result == GZ_CHAIN_OK && rep->answers[0].u.outputs.count == 1);
  CHECK(rep != NULL && rep->answers[1].result == GZ_CHAIN_OK && rep->answers[1].u.outputs.count == 2);
  /* ... and the spend itself */
  gz_outspend sp;
  CHECK_RESULT(gz_chain_outspend(&m, id_of(F.f1), 0, &sp), GZ_CHAIN_DISAGREE);
  CHECK(!sp.spent);
  gz_chain_destroy(&m);
  gz_chain_destroy(&a);
  gz_chain_destroy(&b);
}

static void test_hides_coin(test_state *T) {
  /* b hides F1: the confirmed coin F1:1 and F1 itself */
  setup();
  F.b.hide[F.f1] = true;
  gz_chain a, b, m = open_multi(&a, &b);
  gz_chain_output outs[8];
  size_t n = 77;
  gz_tx_status st;
  CHECK_RESULT(gz_chain_script_outputs(&m, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_DISAGREE);
  CHECK(n == 0);
  const gz_multi_report *rep = gz_multi_last_report(&m);
  CHECK(rep != NULL && rep->answers[0].u.outputs.count == 2 && rep->answers[1].u.outputs.count == 1);
  CHECK_RESULT(gz_chain_tx_status(&m, id_of(F.f1), &st), GZ_CHAIN_DISAGREE);
  CHECK(st.state == GZ_TX_UNKNOWN);
  gz_confirmation conf;
  CHECK(gz_chain_confirm_tx(&m, GZ_NET_REGTEST, id_of(F.f1), 1, &conf) != GZ_CHAIN_OK);
  /* a coin hidden in the mempool only: the agreed part stands, flagged */
  setup();
  F.b.hide[F.f2] = true;
  gz_chain_destroy(&m);
  gz_chain_destroy(&a);
  gz_chain_destroy(&b);
  m = open_multi(&a, &b);
  bool differs = false;
  CHECK_RESULT(gz_chain_script_outputs(&m, F.w1, sizeof F.w1, outs, 8, &n, &differs), GZ_CHAIN_OK);
  CHECK(differs && find_out(outs, n, F.f2, 0) == NULL);
  gz_chain_destroy(&m);
  gz_chain_destroy(&a);
  gz_chain_destroy(&b);
}

/* ---- hostile: proofs ------------------------------------------------------------- */

static void test_wrong_merkle(test_state *T) {
  setup();
  F.a.bad_merkle = true;
  gz_chain c = open_el("a.example", "op-a");
  gz_tx_status st;
  gz_chain_output outs[8];
  size_t n = 77;
  gz_merkle_proof proof;
  gz_outspend sp;
  gz_block_summary sum;
  gz_confirmation conf;
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_BAD_PROOF);
  CHECK(st.state == GZ_TX_UNKNOWN && all_zero(st.block_hash, GZ_HASH_LEN));
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_BAD_PROOF);
  CHECK(n == 0);
  CHECK_RESULT(gz_chain_merkle_proof(&c, id_of(F.f1), &proof), GZ_CHAIN_BAD_PROOF);
  CHECK_RESULT(gz_chain_outspend(&c, id_of(F.f1), 0, &sp), GZ_CHAIN_BAD_PROOF);
  CHECK(!sp.spent);
  CHECK_RESULT(gz_chain_block_summary(&c, 3, &sum), GZ_CHAIN_BAD_PROOF);
  CHECK_RESULT(gz_chain_confirm_tx(&c, GZ_NET_REGTEST, id_of(F.f1), 1, &conf), GZ_CHAIN_BAD_PROOF);
  CHECK(conf.checked_confirmations == 0);
  gz_chain_destroy(&c);

  /* in the comparing backend the liar's answer is no answer: no quorum */
  setup();
  F.a.bad_merkle = true;
  gz_chain a, b, m = open_multi(&a, &b);
  CHECK_RESULT(gz_chain_script_outputs(&m, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_NO_QUORUM);
  CHECK(n == 0);
  gz_chain_destroy(&m);
  gz_chain_destroy(&a);
  gz_chain_destroy(&b);

  /* a block count cut short: the last position's branch shows a real neighbour */
  setup();
  F.a.short_count = true;
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_block_summary(&c, 3, &sum), GZ_CHAIN_BAD_PROOF);
  CHECK_RESULT(gz_chain_block_summary(&c, 5, &sum), GZ_CHAIN_BAD_PROOF);
  gz_chain_destroy(&c);
}

static void test_bad_work(test_state *T) {
  gz_chain c;
  uint8_t header[GZ_HEADER_LEN];
  gz_tx_status st;
  gz_chain_tip tip;
  gz_chain_output outs[8];
  size_t n = 77;
  gz_confirmation conf;

  /* a header below its own target */
  setup();
  F.a.weak_height = 3;
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_block_header(&c, 3, header), GZ_CHAIN_BAD_PROOF);
  CHECK(all_zero(header, sizeof header));
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_BAD_PROOF);
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_BAD_PROOF);
  CHECK(n == 0);
  /* piece 2: nothing above it links to the held chain either (piece 1
   * believed block 4 here, checking it alone) */
  CHECK_RESULT(gz_chain_block_header(&c, 4, header), GZ_CHAIN_BAD_PROOF);
  gz_chain_destroy(&c);

  /* a tip below its own target */
  setup();
  F.a.weak_tip = true;
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
  CHECK(tip.height == 0);
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_BAD_PROOF);
  gz_chain_destroy(&c);

  /* a header with good work from another chain: it does not link, so the
   * held chain refuses it (piece 2; piece 1 returned it and left the walk
   * along the headers to the checked confirmation, which refuses it too) */
  setup();
  F.a.graft_height = 4;
  memcpy(F.a.graft, blk(1, 5)->header, GZ_HEADER_LEN);
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_block_header(&c, 4, header), GZ_CHAIN_BAD_PROOF);
  CHECK(all_zero(header, sizeof header));
  CHECK_RESULT(gz_chain_confirm_tx(&c, GZ_NET_REGTEST, id_of(F.f1), 3, &conf), GZ_CHAIN_BAD_PROOF);
  gz_chain_destroy(&c);

  /* work too easy for the network: regtest headers told as signet. Piece 2
   * finds it at block 0, which must be signet's genesis block, before
   * anything else is asked */
  setup();
  gz_electrum_config cfg;
  base_cfg(&cfg, "a.example", "op-a");
  cfg.network = GZ_NET_SIGNET;
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_OK);
  CHECK_RESULT(gz_chain_block_header(&c, 3, header), GZ_CHAIN_WRONG_NETWORK);
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_WRONG_NETWORK);
  CHECK(fe_count(&F.a, "blockchain.headers.subscribe") == 0);
  gz_chain_destroy(&c);
}

/* ---- hostile: oversize and malformed --------------------------------------------- */

static void test_oversize(test_state *T) {
  setup();
  gz_chain c = open_el("a.example", "op-a");
  uint8_t header[GZ_HEADER_LEN];
  gz_chain_output outs[8];
  size_t n = 77;
  gz_electrum_state es;
  F.a.fault = FE_HUGE;
  F.a.huge = 600000; /* past the 512 KiB reply cap */
  F.a.fault_method = "blockchain.block.header";
  F.a.fault_times = 1;
  CHECK_RESULT(gz_chain_block_header(&c, 3, header), GZ_CHAIN_TOO_LARGE);
  CHECK(all_zero(header, sizeof header));
  CHECK(gz_electrum_get_state(&c, &es) && !es.connected); /* the connection is not used again */
  CHECK_RESULT(gz_chain_block_header(&c, 3, header), GZ_CHAIN_OK);
  CHECK(gz_electrum_get_state(&c, &es) && es.connections == 2);
  /* a list longer than the caller's room */
  F.a.fault = FE_NONE;
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 1, &n, NULL), GZ_CHAIN_TOO_LARGE);
  CHECK(n == 0);
  /* a header reply far longer than a header, though under the cap */
  F.a.fault = FE_HUGE;
  F.a.huge = 5000;
  F.a.fault_times = 0;
  F.a.fault_seen = 0;
  CHECK_RESULT(gz_chain_block_header(&c, 3, header), GZ_CHAIN_TOO_LARGE);
  gz_chain_destroy(&c);
}

typedef struct bad_reply {
  const char *method; /* the request the reply answers */
  const char *line;
  gz_chain_result want;
} bad_reply;

static char hdr3_hex[161], hdr3_upper[161];

static gz_chain_result call_for(gz_chain *c, const char *method) {
  uint8_t header[GZ_HEADER_LEN];
  gz_chain_output outs[8];
  size_t n = 0;
  gz_script_history h;
  gz_chain_tip tip;
  gz_fee_estimates fees;
  gz_chain_result r;
  if (strcmp(method, "blockchain.block.header") == 0) {
    r = gz_chain_block_header(c, 3, header);
    return r == GZ_CHAIN_OK || all_zero(header, sizeof header) ? r : GZ_CHAIN_NO_MEMORY;
  }
  if (strcmp(method, "blockchain.scripthash.listunspent") == 0) {
    r = gz_chain_script_outputs(c, F.w2, sizeof F.w2, outs, 8, &n, NULL);
    return r == GZ_CHAIN_OK || n == 0 ? r : GZ_CHAIN_NO_MEMORY;
  }
  if (strcmp(method, "blockchain.scripthash.get_history") == 0) {
    r = gz_chain_script_history(c, F.w1, sizeof F.w1, &h);
    return r == GZ_CHAIN_OK || (h.confirmed_txs == 0 && h.mempool_txs == 0) ? r : GZ_CHAIN_NO_MEMORY;
  }
  if (strcmp(method, "blockchain.estimatefee") == 0) {
    r = gz_chain_fee_estimates(c, &fees);
    return r == GZ_CHAIN_OK || fees.count == 0 ? r : GZ_CHAIN_NO_MEMORY;
  }
  r = gz_chain_tip_get(c, &tip);
  return r == GZ_CHAIN_OK || tip.height == 0 ? r : GZ_CHAIN_NO_MEMORY;
}

/* A reply line of its own: each call returns a new buffer, so the calls in
 * one initializer may run in any order. */
static const char *line_of(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static const char *line_of(const char *fmt, ...) {
  static char lines[48][1024];
  static size_t used;
  if (used >= sizeof lines / sizeof lines[0]) {
    fprintf(stderr, "too many reply lines\n");
    exit(2);
  }
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(lines[used], sizeof lines[used], fmt, ap);
  va_end(ap);
  return lines[used++];
}

static void test_malformed(test_state *T) {
  setup();
  const fw_block *b3 = blk(0, 3);
  for (size_t i = 0; i < GZ_HEADER_LEN; i++) {
    snprintf(hdr3_hex + 2 * i, 3, "%02x", b3->header[i]);
    snprintf(hdr3_upper + 2 * i, 3, "%02X", b3->header[i]);
  }
  char tx[65];
  gz_hash_to_hex(F.w.tx[F.f1].id, tx);
  const bad_reply cases[] = {
      {"blockchain.block.header", "not json at all", GZ_CHAIN_MALFORMED},
      {"blockchain.block.header", "{}", GZ_CHAIN_MALFORMED},
      {"blockchain.block.header", "{\"jsonrpc\":\"2.0\",\"id\":", GZ_CHAIN_MALFORMED},
      {"blockchain.block.header", "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"result\":\"zz\"}", GZ_CHAIN_MALFORMED},
      {"blockchain.block.header", line_of("{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":\"%s\"}", hdr3_upper),
       GZ_CHAIN_MALFORMED},
      {"blockchain.block.header", line_of("{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":\"%.158s\"}", hdr3_hex),
       GZ_CHAIN_MALFORMED},
      {"blockchain.block.header", line_of("{\"jsonrpc\":\"1.0\",\"id\":%%ID%%,\"result\":\"%s\"}", hdr3_hex),
       GZ_CHAIN_MALFORMED},
      {"blockchain.block.header", line_of("{\"id\":%%ID%%,\"result\":\"%s\"}", hdr3_hex), GZ_CHAIN_MALFORMED},
      {"blockchain.block.header",
       line_of("{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":\"%s\",\"extra\":1}", hdr3_hex), GZ_CHAIN_MALFORMED},
      {"blockchain.block.header",
       line_of("{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"id\":%%ID%%,\"result\":\"%s\"}", hdr3_hex), GZ_CHAIN_MALFORMED},
      {"blockchain.block.header",
       line_of("{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":\"%s\",\"error\":{\"code\":1,\"message\":\"x\"}}",
            hdr3_hex),
       GZ_CHAIN_MALFORMED},
      {"blockchain.block.header", "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"error\":{\"code\":1}}", GZ_CHAIN_MALFORMED},
      {"blockchain.block.header", line_of("{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":\"%s\"} x", hdr3_hex),
       GZ_CHAIN_MALFORMED},
      {"blockchain.block.header", line_of("{\"jsonrpc\":\"2.0\",\"id\":1%%ID%%,\"result\":\"%s\"}", hdr3_hex),
       GZ_CHAIN_MALFORMED}, /* another request's id */
      {"blockchain.block.header", "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"result\":\"\xc3\xa9\"}", GZ_CHAIN_MALFORMED},
      {"blockchain.block.header",
       "{\"jsonrpc\":\"2.0\",\"method\":\"blockchain.relayfee\",\"params\":[]}", GZ_CHAIN_MALFORMED},
      {"blockchain.block.header",
       "{\"jsonrpc\":\"2.0\",\"method\":\"blockchain.scripthash.subscribe\",\"params\":[\""
       "1111111111111111111111111111111111111111111111111111111111111111\",null]}",
       GZ_CHAIN_MALFORMED}, /* a script never subscribed */
      {"blockchain.block.header", "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"result\":160}", GZ_CHAIN_MALFORMED},
      {"blockchain.scripthash.listunspent",
       line_of("{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":[{\"tx_hash\":\"%s\",\"tx_pos\":1,\"height\":3,"
            "\"value\":2100000000000001}]}",
            tx),
       GZ_CHAIN_MALFORMED},
      {"blockchain.scripthash.listunspent",
       line_of("{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":[{\"tx_hash\":\"%s\",\"tx_pos\":1,\"height\":3,"
            "\"value\":7000},{\"tx_hash\":\"%s\",\"tx_pos\":1,\"height\":3,\"value\":7000}]}",
            tx, tx),
       GZ_CHAIN_MALFORMED},
      {"blockchain.scripthash.listunspent",
       line_of("{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":[{\"tx_hash\":\"%s\",\"tx_pos\":1,\"height\":-1,"
            "\"value\":7000}]}",
            tx),
       GZ_CHAIN_MALFORMED},
      {"blockchain.scripthash.listunspent",
       line_of("{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":[{\"tx_hash\":\"%s\",\"tx_pos\":1,\"height\":3,"
            "\"value\":7000,\"x\":0}]}",
            tx),
       GZ_CHAIN_MALFORMED},
      /* an unspent output in no transaction of the script's history */
      {"blockchain.scripthash.listunspent",
       "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"result\":[{\"tx_hash\":"
       "\"2222222222222222222222222222222222222222222222222222222222222222\",\"tx_pos\":0,\"height\":3,"
       "\"value\":7000}]}",
       GZ_CHAIN_MALFORMED},
      {"blockchain.scripthash.get_history",
       line_of("{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":[{\"tx_hash\":\"%s\",\"height\":0},"
            "{\"tx_hash\":\"%s\",\"height\":3}]}",
            tx, tx),
       GZ_CHAIN_MALFORMED},
      {"blockchain.scripthash.get_history",
       line_of("{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":[{\"tx_hash\":\"%s\",\"height\":3,\"fee\":1}]}", tx),
       GZ_CHAIN_MALFORMED},
      {"blockchain.scripthash.get_history",
       line_of("{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":[{\"tx_hash\":\"%s\",\"height\":-2}]}", tx),
       GZ_CHAIN_MALFORMED},
      /* well formed, but not the history the server's own status hashes */
      {"blockchain.scripthash.get_history",
       line_of("{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":[{\"tx_hash\":\"%s\",\"height\":3}]}", tx),
       GZ_CHAIN_MALFORMED},
      {"blockchain.estimatefee", "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"result\":\"0.0001\"}", GZ_CHAIN_MALFORMED},
      {"blockchain.estimatefee", "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"result\":0.06}", GZ_CHAIN_MALFORMED},
      {"blockchain.estimatefee", "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"result\":1e400}", GZ_CHAIN_MALFORMED},
      {"server.version", "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"result\":[\"X\",\"1.3\"]}", GZ_CHAIN_MALFORMED},
      {"server.version", "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"result\":[\"X\",\"2.0\"]}", GZ_CHAIN_MALFORMED},
      {"server.version", "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"result\":[\"X\",\"1.4\",\"x\"]}", GZ_CHAIN_MALFORMED},
      {"blockchain.headers.subscribe", "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"result\":{\"height\":6}}",
       GZ_CHAIN_MALFORMED},
      /* Kills pa-header-note-keys: a third key beside height and hex */
      {"blockchain.headers.subscribe",
       line_of("{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":{\"height\":3,\"hex\":\"%s\",\"x\":1}}", hdr3_hex),
       GZ_CHAIN_MALFORMED},
      /* Kills pa-error-extra: an error object with more than code and message */
      {"blockchain.block.header",
       "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"error\":{\"code\":1,\"message\":\"x\",\"data\":1}}",
       GZ_CHAIN_MALFORMED},
      /* Kills pa-version-max: a version above the range offered */
      {"server.version", "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"result\":[\"X\",\"1.7\"]}", GZ_CHAIN_MALFORMED},
  };
  for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
    gz_chain c = open_el("a.example", "op-a");
    F.a.fault = FE_GARBAGE;
    F.a.garbage = cases[i].line;
    F.a.fault_method = cases[i].method;
    F.a.fault_times = 0;
    F.a.fault_seen = 0;
    F.a.fault_skip = 0;
    gz_chain_result got = call_for(&c, cases[i].method);
    T->checks++;
    if (got != cases[i].want) {
      T->failed++;
      fprintf(stderr, "  malformed case %zu (%s): got %s, wanted %s\n", i, cases[i].method,
              gz_chain_result_name(got), gz_chain_result_name(cases[i].want));
    }
    F.a.fault = FE_NONE;
    gz_chain_destroy(&c);
  }
  /* the server's own status contradicted: refused */
  setup();
  F.a.status_lie = true;
  gz_chain c = open_el("a.example", "op-a");
  gz_script_history h;
  CHECK_RESULT(gz_chain_script_history(&c, F.w1, sizeof F.w1, &h), GZ_CHAIN_MALFORMED);
  CHECK(h.confirmed_txs == 0 && h.mempool_txs == 0);
  gz_chain_destroy(&c);
  /* a flood of notifications instead of a reply */
  setup();
  F.a.fault = FE_FLOOD;
  F.a.fault_method = "blockchain.block.header";
  c = open_el("a.example", "op-a");
  uint8_t header[GZ_HEADER_LEN];
  CHECK_RESULT(gz_chain_block_header(&c, 3, header), GZ_CHAIN_MALFORMED);
  gz_chain_destroy(&c);
  /* a reply under the next id */
  setup();
  F.a.fault = FE_WRONG_ID;
  F.a.fault_method = "blockchain.block.header";
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_block_header(&c, 3, header), GZ_CHAIN_MALFORMED);
  gz_chain_destroy(&c);
}

/* ---- hostile: stalls ------------------------------------------------------------- */

static void test_stall(test_state *T) {
  setup();
  gz_chain c = open_el("a.example", "op-a");
  uint8_t header[GZ_HEADER_LEN];
  gz_electrum_state es;
  F.a.fault = FE_STALL;
  F.a.fault_method = "blockchain.block.header";
  uint64_t t0 = F.net.now;
  CHECK_RESULT(gz_chain_block_header(&c, 3, header), GZ_CHAIN_UNREACHABLE);
  uint64_t took = F.net.now - t0;
  /* three tries, each cut at the 2 s limit, with 100 + 200 ms between */
  CHECK(took >= 3 * 2000 && took <= 3 * 2000 + 300 + 50);
  CHECK(gz_electrum_get_state(&c, &es) && es.connections == 3 && !es.connected);
  CHECK(fe_count(&F.a, "blockchain.block.header") == 3);

  /* a reply that drips in a byte at a time never completes in time; Kills el-deadline */
  F.a.fault = FE_DRIP;
  F.a.fault_seen = 0;
  t0 = F.net.now;
  CHECK_RESULT(gz_chain_block_header(&c, 3, header), GZ_CHAIN_UNREACHABLE);
  CHECK(F.net.now - t0 <= 3 * (2000 + 700) + 300); /* each try ends at its limit, a byte's overrun at most */
  gz_chain_destroy(&c);

  /* a broadcast that stalls is never sent again */
  setup();
  c = open_el("a.example", "op-a");
  F.a.fault = FE_STALL;
  F.a.fault_method = "blockchain.transaction.broadcast";
  gz_broadcast_result br;
  CHECK_RESULT(gz_chain_broadcast(&c, F.w.tx[F.n].raw, F.w.tx[F.n].len, &br), GZ_CHAIN_UNREACHABLE);
  CHECK(br.result == GZ_CHAIN_UNREACHABLE && F.a.broadcasts == 1);
  gz_chain_destroy(&c);

  /* a server that is down */
  setup();
  F.a.down = true;
  c = open_el("a.example", "op-a");
  gz_chain_tip tip;
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_UNREACHABLE);
  gz_chain_destroy(&c);

  /* one server stalled, one honest: nothing compared, nothing counted */
  setup();
  F.a.fault = FE_STALL;
  gz_chain a, b, m = open_multi(&a, &b);
  gz_chain_output outs[8];
  size_t n = 77;
  CHECK_RESULT(gz_chain_script_outputs(&m, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_NO_QUORUM);
  CHECK(n == 0);
  gz_chain_destroy(&m);
  gz_chain_destroy(&a);
  gz_chain_destroy(&b);
}

/* ---- reconnection and resubscription --------------------------------------------- */

static void test_reconnect(test_state *T) {
  setup();
  gz_chain c = open_el("a.example", "op-a");
  gz_chain_output outs[8];
  size_t n = 0;
  gz_electrum_state es;
  gz_chain_tip tip;
  uint8_t changed[4][GZ_HASH_LEN];
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w1, sizeof F.w1, outs, 8, &n, NULL), GZ_CHAIN_OK);
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_OK);
  CHECK(gz_electrum_get_state(&c, &es) && es.subscriptions == 2 && es.changed == 0);

  /* the server closes the connection: the next call connects again and
   * renews both subscriptions before asking */
  F.a.fault = FE_CLOSE;
  F.a.fault_method = "blockchain.headers.subscribe";
  F.a.fault_times = 1;
  fe_log_clear(&F.a);
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  CHECK(tip.height == 6);
  CHECK(gz_electrum_get_state(&c, &es) && es.connections == 2 && es.connected);
  /* piece 2: block 0 is held to the network's genesis before the tip */
  CHECK(strcmp(F.a.log,
               "blockchain.headers.subscribe\nserver.version\nblockchain.block.header\nblockchain.headers.subscribe\n"
               "blockchain.scripthash.subscribe\nblockchain.scripthash.subscribe\n"
               "blockchain.headers.subscribe\n") == 0);
  CHECK(F.a.nsubs == 2); /* the server holds both again */
  CHECK(es.changed == 0);

  /* something changes while the connection is down: the renewal shows it */
  F.a.fault = FE_NONE;
  F.a.close_now = true;
  F.a.mempool[F.n] = true; /* N pays W2 */
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  CHECK(gz_electrum_get_state(&c, &es) && es.connections == 3 && es.changed == 1);
  CHECK(gz_electrum_take_changes(&c, changed, 4) == 1 && memcmp(changed[0], F.sh2, GZ_HASH_LEN) == 0);
  CHECK(gz_electrum_take_changes(&c, changed, 4) == 0);

  /* ... and while it is up, by notification */
  F.a.mempool[F.late] = true; /* pays W1 */
  fe_notify_scripts(&F.a);
  fw_mine(&F.w, 0, NULL, 0);
  F.a.tip = 7;
  fe_notify_tip(&F.a);
  CHECK_RESULT(gz_chain_block_hash(&c, 1, changed[3]), GZ_CHAIN_OK);
  CHECK(gz_electrum_get_state(&c, &es) && es.changed == 1 && es.notified_height == 7 && es.connections == 3);
  CHECK(gz_electrum_take_changes(&c, changed, 4) == 1 && memcmp(changed[0], F.sh1, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w1, sizeof F.w1, outs, 8, &n, NULL), GZ_CHAIN_OK);
  CHECK(n == 2 && find_out(outs, n, F.late, 0) != NULL);
  gz_chain_destroy(&c);
}

/* ---- reorganisation --------------------------------------------------------------- */

static void test_reorg(test_state *T) {
  setup();
  gz_chain c = open_el("a.example", "op-a");
  gz_tx_status st;
  gz_chain_tip tip;
  gz_chain_output outs[8];
  size_t n = 0;
  gz_outspend sp;
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.s), &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_CONFIRMED && st.height == 5 && memcmp(st.block_hash, blk(0, 5)->id, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_OK);

  /* the server moves to branch B: S is now in B's block 6 */
  F.a.branch = 1;
  F.a.tip = 7;
  fe_notify_tip(&F.a);
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  CHECK(tip.height == 7 && memcmp(tip.hash, blk(1, 7)->id, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.s), &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_CONFIRMED && st.height == 6 && memcmp(st.block_hash, blk(1, 6)->id, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_OK);
  const gz_chain_output *o = find_out(outs, n, F.s, 0);
  CHECK(o != NULL && o->height == 6 && memcmp(o->block_hash, blk(1, 6)->id, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_outspend(&c, id_of(F.f1), 0, &sp), GZ_CHAIN_OK);
  CHECK(sp.spent && sp.confirmed && sp.height == 6 && memcmp(sp.block_hash, blk(1, 6)->id, GZ_HASH_LEN) == 0);

  /* back to before S confirmed on B: it is in the mempool again */
  F.a.tip = 5;
  F.a.mempool[F.s] = true;
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.s), &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_MEMPOOL && st.height == 0);
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_OK);
  o = find_out(outs, n, F.s, 0);
  CHECK(o != NULL && !o->confirmed);
  gz_chain_destroy(&c);

  /* two operators on the two branches at one height: not lag, disagreement */
  setup();
  F.b.branch = 1;
  gz_chain a, b, m = open_multi(&a, &b);
  CHECK_RESULT(gz_chain_tx_status(&m, id_of(F.s), &st), GZ_CHAIN_DISAGREE);
  CHECK(st.state == GZ_TX_UNKNOWN);
  gz_chain_destroy(&m);
  gz_chain_destroy(&a);
  gz_chain_destroy(&b);
}

/* ---- broadcasts and packages ------------------------------------------------------ */

static void test_packages(test_state *T) {
  const fw_tx *p, *ch;
  gz_package_result pr;
  setup();
  p = &F.w.tx[F.p];
  ch = &F.w.tx[F.c];
  gz_chain c = open_el("a.example", "op-a");
  /* protocol 1.4: no package call, said as such, nothing sent */
  CHECK_RESULT(gz_chain_broadcast_package(&c, p->raw, p->len, ch->raw, ch->len, &pr), GZ_CHAIN_UNSUPPORTED);
  CHECK(pr.result == GZ_CHAIN_UNSUPPORTED && pr.parent.result == GZ_CHAIN_UNSUPPORTED &&
        pr.child.result == GZ_CHAIN_UNSUPPORTED);
  CHECK(strstr(pr.reason, "package relay unavailable") != NULL);
  CHECK(F.a.packages == 0 && F.a.broadcasts == 0 && !F.a.mempool[F.p] && !F.a.mempool[F.c]);
  gz_chain_destroy(&c);

  /* protocol 1.6: sent as one package */
  setup();
  p = &F.w.tx[F.p];
  ch = &F.w.tx[F.c];
  F.a.minor = 6;
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_broadcast_package(&c, p->raw, p->len, ch->raw, ch->len, &pr), GZ_CHAIN_OK);
  CHECK(memcmp(pr.parent.txid, p->id, GZ_HASH_LEN) == 0 && memcmp(pr.child.txid, ch->id, GZ_HASH_LEN) == 0);
  CHECK(F.a.packages == 1 && F.a.mempool[F.p] && F.a.mempool[F.c]);
  gz_electrum_state es;
  CHECK(gz_electrum_get_state(&c, &es) && es.package_relay && es.protocol_minor == 6);
  /* refused, with the server's words for the parent */
  F.a.reject = "min relay fee not met";
  CHECK_RESULT(gz_chain_broadcast_package(&c, p->raw, p->len, ch->raw, ch->len, &pr), GZ_CHAIN_REJECTED);
  CHECK(pr.parent.result == GZ_CHAIN_REJECTED && strcmp(pr.parent.reason, "min relay fee not met") == 0);
  /* a single broadcast refused, with the words */
  gz_broadcast_result br;
  CHECK_RESULT(gz_chain_broadcast(&c, F.w.tx[F.n].raw, F.w.tx[F.n].len, &br), GZ_CHAIN_REJECTED);
  CHECK(strcmp(br.reason, "min relay fee not met") == 0);
  /* "already known", believed because the server shows it */
  F.a.reject = "txn-already-known";
  F.a.mempool[F.n] = true;
  CHECK_RESULT(gz_chain_broadcast(&c, F.w.tx[F.n].raw, F.w.tx[F.n].len, &br), GZ_CHAIN_OK);
  CHECK(br.already_known && memcmp(br.txid, id_of(F.n), GZ_HASH_LEN) == 0);
  /* "already known" for one it does not show: still a refusal */
  F.a.mempool[F.n] = false;
  CHECK_RESULT(gz_chain_broadcast(&c, F.w.tx[F.n].raw, F.w.tx[F.n].len, &br), GZ_CHAIN_REJECTED);
  CHECK(!br.already_known);
  /* it named 1.6 but has no such method */
  F.a.reject = NULL;
  F.a.fault = FE_GARBAGE;
  F.a.fault_method = "blockchain.transaction.broadcast_package";
  F.a.garbage = "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"error\":{\"code\":-32601,\"message\":\"unknown method\"}}";
  CHECK_RESULT(gz_chain_broadcast_package(&c, p->raw, p->len, ch->raw, ch->len, &pr), GZ_CHAIN_UNSUPPORTED);
  CHECK(strstr(pr.reason, "package relay unavailable") != NULL);
  /* "success" with an error listed contradicts itself */
  char bad[512], pid[65];
  gz_hash_to_hex(p->id, pid);
  snprintf(bad, sizeof bad,
           "{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":{\"success\":true,\"errors\":[{\"txid\":\"%s\","
           "\"error\":\"x\"}]}}",
           pid);
  F.a.garbage = bad;
  CHECK_RESULT(gz_chain_broadcast_package(&c, p->raw, p->len, ch->raw, ch->len, &pr), GZ_CHAIN_MALFORMED);
  gz_chain_destroy(&c);

  /* the comparing backend over two 1.4 servers: unsupported, nothing sent */
  setup();
  p = &F.w.tx[F.p];
  ch = &F.w.tx[F.c];
  gz_chain a, b, m = open_multi(&a, &b);
  CHECK_RESULT(gz_chain_broadcast_package(&m, p->raw, p->len, ch->raw, ch->len, &pr), GZ_CHAIN_UNSUPPORTED);
  CHECK(F.a.packages == 0 && F.b.packages == 0);
  gz_chain_destroy(&m);
  gz_chain_destroy(&a);
  gz_chain_destroy(&b);
}

/* ---- configuration and mainnet ---------------------------------------------------- */

static void test_config(test_state *T) {
  setup();
  gz_electrum_config cfg;
  gz_chain c;
  base_cfg(&cfg, "a.example", "op-a");
  cfg.tls = false; /* plain TCP to another machine */
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_INVALID_ARG);
  CHECK(c.ctx == NULL);
  cfg.host = "127.0.0.1";
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_OK);
  gz_chain_info info;
  CHECK(gz_chain_describe(&c, &info) && strcmp(info.endpoint, "tcp://127.0.0.1:50002") == 0);
  gz_chain_destroy(&c);
  base_cfg(&cfg, "A.Example.", NULL);
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_OK);
  CHECK(gz_chain_describe(&c, &info) && strcmp(info.host, "a.example") == 0 &&
        strcmp(info.operator_id, "a.example") == 0);
  gz_chain_destroy(&c);
  base_cfg(&cfg, "a.example:50002", "op-a");
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_INVALID_ARG);
  base_cfg(&cfg, "a.example", "Op_A");
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_INVALID_ARG);
  base_cfg(&cfg, "a.example", "op-a");
  cfg.port = 0;
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_INVALID_ARG);
  base_cfg(&cfg, "a.example", "op-a");
  cfg.network = GZ_NET_INVALID;
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_INVALID_ARG);
  base_cfg(&cfg, "a.example", "op-a");
  cfg.timeout_ms = 0;
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_INVALID_ARG);
  base_cfg(&cfg, "a.example", "op-a");
  cfg.max_response_bytes = GZ_ELECTRUM_MAX_REPLY_BYTES + 1;
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_INVALID_ARG);
  /* a stream without a clock */
  gz_stream broken = F.stream;
  broken.now_ms = NULL;
  base_cfg(&cfg, "a.example", "op-a");
  CHECK_RESULT(gz_electrum_create(&cfg, &broken, &c), GZ_CHAIN_INVALID_ARG);
  CHECK(!gz_electrum_get_state(&c, &(gz_electrum_state){0}));

  /* mainnet: reads are possible, broadcasts are refused before anything is sent */
  base_cfg(&cfg, "a.example", "op-a");
  cfg.network = GZ_NET_MAINNET;
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_OK);
  gz_broadcast_result br;
  gz_package_result pr;
  const fw_tx *p = &F.w.tx[F.p], *ch = &F.w.tx[F.c];
  CHECK_RESULT(gz_chain_broadcast(&c, F.w.tx[F.n].raw, F.w.tx[F.n].len, &br), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_broadcast_package(&c, p->raw, p->len, ch->raw, ch->len, &pr), GZ_CHAIN_INVALID_ARG);
  CHECK(F.a.requests == 0 && F.a.connections == 0);
  gz_chain_destroy(&c);
}

/* ---- the parsers directly ---------------------------------------------------------- */

static bool fee_of(const char *num, bool *has, uint64_t *rate) {
  char line[128];
  gz_json_tok toks[8];
  size_t n;
  snprintf(line, sizeof line, "%s", num);
  if (!gz_chain_json_parse(line, strlen(line), toks, 8, &n)) return false;
  return gz_el_parse_fee(line, &toks[0], has, rate);
}

static void test_parse_fee(test_state *T) {
  bool has = true;
  uint64_t r = 9;
  CHECK(fee_of("-1", &has, &r) && !has && r == 0);
  CHECK(fee_of("0", &has, &r) && !has);
  CHECK(fee_of("0.00001", &has, &r) && has && r == 1000);
  CHECK(fee_of("1e-05", &has, &r) && has && r == 1000);
  CHECK(fee_of("1E-5", &has, &r) && has && r == 1000);
  CHECK(fee_of("0.000012345", &has, &r) && has && r == 1235); /* rounded up */
  CHECK(fee_of("1.5e-5", &has, &r) && has && r == 1500);
  CHECK(fee_of("1e-12", &has, &r) && has && r == 1);         /* above zero: never rounded to nothing */
  CHECK(fee_of("1e-30", &has, &r) && has && r == 1);         /* Kills pa-fee-tiny */
  CHECK(fee_of("0.05", &has, &r) && has && r == 5000000);    /* the largest allowed */
  CHECK(!fee_of("0.050000001", &has, &r));                    /* above it */
  CHECK(!fee_of("12345678901234567890123", &has, &r));
  CHECK(!fee_of("\"0.0001\"", &has, &r));
  CHECK(!fee_of("null", &has, &r));
}

static void test_parse_status(test_state *T) {
  /* the status of a history, as the protocol defines it, against a value
   * worked out by hand: sha256("<txid>:3:") */
  gz_el_hist h[2];
  uint8_t got[GZ_HASH_LEN], want[GZ_HASH_LEN];
  memset(h, 0, sizeof h);
  memset(h[0].txid, 0xab, GZ_HASH_LEN);
  h[0].height = 3;
  memset(h[1].txid, 0x01, GZ_HASH_LEN);
  h[1].height = -1;
  const char *text =
      "abababababababababababababababababababababababababababababababab:3:"
      "0101010101010101010101010101010101010101010101010101010101010101:-1:";
  gz_script_hash((const uint8_t *)text, strlen(text), want);
  gz_el_history_status(h, 2, got);
  CHECK(memcmp(got, want, GZ_HASH_LEN) == 0);
  gz_el_history_status(h, 1, got);
  CHECK(memcmp(got, want, GZ_HASH_LEN) != 0);
}


/* ---- each check caught alone ---------------------------------------------------- */

/* A reply for one request only, wrong in one way. */
static void one_bad(fe_server *s, const char *method, const char *line) {
  s->fault = FE_GARBAGE;
  s->fault_method = method;
  s->garbage = line;
  s->fault_times = 1;
  s->fault_seen = 0;
  s->fault_skip = 0;
}

static void branch_json(int branch, uint32_t height, int pos, bool flip, char *out, size_t cap) {
  const fw_block *b = blk(branch, height);
  uint8_t ids[FW_BLOCK_TXS][GZ_HASH_LEN], br[FW_BLOCK_TXS][GZ_HASH_LEN];
  int depth;
  for (int k = 0; k < b->ntx; k++) memcpy(ids[k], id_of(b->tx[k]), GZ_HASH_LEN);
  fw_merkle((const uint8_t(*)[GZ_HASH_LEN])ids, b->ntx, pos, br, &depth, NULL);
  if (flip) br[0][7] ^= 1;
  size_t at = (size_t)snprintf(out, cap, "[");
  for (int k = 0; k < depth; k++) {
    char h[65];
    gz_hash_to_hex(br[k], h);
    at += (size_t)snprintf(out + at, cap - at, "%s\"%s\"", k ? "," : "", h);
  }
  snprintf(out + at, cap - at, "]");
}

static void lie_coin(fe_server *s, const uint8_t *script, size_t script_len, const uint8_t txid[GZ_HASH_LEN],
                     uint32_t vout, uint64_t value, int32_t height);
static void serve_raw(fe_server *s, int tx);

static void test_each_check(test_state *T) {
  char line[4096], br[2048], t1[65], t2[65];
  gz_chain_output outs[8];
  size_t n = 77;
  gz_tx_status st;
  gz_chain c;

  /* Kills el-utxo-in-history: X1:0 is confirmed with a good branch, but it
   * is in no transaction of W2's history */
  setup();
  c = open_el("a.example", "op-a");
  gz_hash_to_hex(id_of(F.x1), t1);
  snprintf(line, sizeof line,
           "{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":[{\"tx_hash\":\"%s\",\"tx_pos\":0,\"height\":2,\"value\":1000}]}", t1);
  one_bad(&F.a, "blockchain.scripthash.listunspent", line);
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_MALFORMED);
  CHECK(n == 0);
  /* Kills el-utxo-height-match: F1:1 listed as unconfirmed, its history says 3 */
  gz_hash_to_hex(id_of(F.f1), t1);
  snprintf(line, sizeof line,
           "{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":[{\"tx_hash\":\"%s\",\"tx_pos\":1,\"height\":0,\"value\":7000}]}", t1);
  one_bad(&F.a, "blockchain.scripthash.listunspent", line);
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_MALFORMED);
  /* Kills el-merkle-height: F1's good branch, labelled with another height */
  branch_json(0, 3, 2, false, br, sizeof br);
  snprintf(line, sizeof line, "{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":{\"block_height\":4,\"merkle\":%s,\"pos\":2}}", br);
  one_bad(&F.a, "blockchain.transaction.get_merkle", line);
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_MALFORMED);
  CHECK(st.state == GZ_TX_UNKNOWN);
  /* Kills el-broadcast-txid: "accepted" under another txid */
  gz_hash_to_hex(id_of(F.f2), t2);
  snprintf(line, sizeof line, "{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":\"%s\"}", t2);
  one_bad(&F.a, "blockchain.transaction.broadcast", line);
  gz_broadcast_result bres;
  CHECK_RESULT(gz_chain_broadcast(&c, F.w.tx[F.n].raw, F.w.tx[F.n].len, &bres), GZ_CHAIN_MALFORMED);
  CHECK(all_zero(bres.txid, GZ_HASH_LEN));
  /* Kills el-coinbase-branch: a bad branch for the coinbase alone */
  {
    char cb[65];
    gz_hash_to_hex(id_of(blk(0, 3)->tx[0]), cb);
    branch_json(0, 3, 0, true, br, sizeof br);
    snprintf(line, sizeof line, "{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":{\"tx_hash\":\"%s\",\"merkle\":%s}}", cb, br);
    one_bad(&F.a, "blockchain.transaction.id_from_pos", line);
    gz_block_summary sum;
    CHECK_RESULT(gz_chain_block_summary(&c, 3, &sum), GZ_CHAIN_BAD_PROOF);
    CHECK(sum.tx_count == 0);
  }
  /* Kills el-fetch-txid, el-fetch-clear: another transaction's bytes */
  {
    char hex[2 * FW_TX_MAX + 1];
    uint8_t raw[FW_TX_MAX];
    size_t len = 99;
    for (size_t i = 0; i < F.w.tx[F.f2].len; i++) snprintf(hex + 2 * i, 3, "%02x", F.w.tx[F.f2].raw[i]);
    snprintf(line, sizeof line, "{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":\"%s\"}", hex);
    one_bad(&F.a, "blockchain.transaction.get", line);
    memset(raw, 0x5a, sizeof raw);
    CHECK_RESULT(gz_chain_raw_tx(&c, id_of(F.f1), raw, sizeof raw, &len), GZ_CHAIN_MALFORMED);
    CHECK(len == 0 && all_zero(raw, F.w.tx[F.f2].len));
  }
  /* Kills el-outspend-vout, el-outspend-contradiction: F1:1 not listed as
   * unspent, and nothing in W2's history spends it (S spends F1:0) */
  one_bad(&F.a, "blockchain.scripthash.listunspent", "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"result\":[]}");
  gz_outspend sp;
  CHECK_RESULT(gz_chain_outspend(&c, id_of(F.f1), 1, &sp), GZ_CHAIN_MALFORMED);
  CHECK(!sp.spent);
  /* Kills el-outspend-unspent-listed: another output of F1 listed unspent */
  snprintf(line, sizeof line,
           "{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":[{\"tx_hash\":\"%s\",\"tx_pos\":5,\"height\":3,\"value\":1}]}", t1);
  one_bad(&F.a, "blockchain.scripthash.listunspent", line);
  CHECK_RESULT(gz_chain_outspend(&c, id_of(F.f1), 0, &sp), GZ_CHAIN_OK);
  CHECK(sp.spent && memcmp(sp.spender_txid, id_of(F.s), GZ_HASH_LEN) == 0);
  F.a.fault = FE_NONE;
  /* Kills el-vcache-block: F1 checked at 3, then the header at 3 replaced:
   * the cached check names the old block and is not reused */
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_OK);
  F.a.graft_height = 3;
  memcpy(F.a.graft, blk(1, 5)->header, GZ_HEADER_LEN);
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_BAD_PROOF);
  gz_chain_destroy(&c);

  /* Kills el-merkle-verify: the transaction's own branch is wrong, the
   * coinbase's (which pins the depth) is good */
  setup();
  F.a.bad_tx_merkle = true;
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_BAD_PROOF);
  CHECK(st.state == GZ_TX_UNKNOWN);
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_BAD_PROOF);
  CHECK(n == 0);
  gz_chain_destroy(&c);

  /* Kills el-vcache-block: X5 checked in A's block 5, then a reorganisation
   * to B (more work), and the server still places X5 at height 5, where B's
   * block does not hold it: the cached check names A's block and is not
   * reused, and the server has no branch for it there */
  setup();
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.x5), &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_CONFIRMED && st.height == 5 && memcmp(st.block_hash, blk(0, 5)->id, GZ_HASH_LEN) == 0);
  F.a.branch = 1;
  F.a.tip = 7;
  gz_chain_tip tip;
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  {
    static const uint8_t filler0[2] = {0x01, 0x01}; /* X5's output script */
    lie_coin(&F.a, filler0, sizeof filler0, id_of(F.x5), 0, 1000, 5);
    serve_raw(&F.a, F.x5);
  }
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.x5), &st), GZ_CHAIN_MALFORMED);
  CHECK(st.state == GZ_TX_UNKNOWN);
  gz_chain_destroy(&c);

  /* Kills el-drop-after-error: a reply under another id ends the connection */
  setup();
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  F.a.fault = FE_WRONG_ID;
  F.a.fault_method = "blockchain.transaction.get";
  F.a.fault_times = 1;
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_MALFORMED);
  {
    gz_electrum_state es;
    CHECK(gz_electrum_get_state(&c, &es) && !es.connected && es.connections == 1);
  }
  F.a.fault = FE_NONE;
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_OK);
  gz_chain_destroy(&c);

  /* Kills el-above-tip: a confirmation above the tip the server announces */
  setup();
  F.a.claim_tip = 4;
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.s), &st), GZ_CHAIN_MALFORMED);
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_MALFORMED);
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_OK); /* at 3, below it: fine */
  gz_chain_destroy(&c);

  /* Kills el-status-null: "no history" with a history listed */
  setup();
  F.a.status_null = true;
  c = open_el("a.example", "op-a");
  gz_script_history h;
  CHECK_RESULT(gz_chain_script_history(&c, F.w1, sizeof F.w1, &h), GZ_CHAIN_MALFORMED);
  gz_chain_destroy(&c);

  /* Kills el-locate-unlisted: the transaction is served but listed under
   * none of its scripts */
  setup();
  F.a.hide[F.f1] = true;
  F.a.hide_from_history = true;
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_MALFORMED);
  gz_chain_destroy(&c);

  /* Kills el-utxo-height-match: the unspent list and the history name two
   * heights for one transaction (the branch at the list's height is good) */
  setup();
  F.a.hist_shift = true;
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_MALFORMED);
  CHECK(n == 0);
  gz_chain_destroy(&c);

  /* Kills el-sort: sorted whichever order the server lists in */
  for (int rev = 0; rev < 2; rev++) {
    setup();
    F.a.utxo_reverse = rev != 0;
    c = open_el("a.example", "op-a");
    CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_OK);
    CHECK(n == 2 && memcmp(outs[0].txid, outs[1].txid, GZ_HASH_LEN) < 0);
    gz_chain_destroy(&c);
  }
}

static gz_el_list_result hist_of(const char *text, size_t *count) {
  static gz_json_tok toks[256];
  gz_el_hist h[8];
  size_t n;
  if (!gz_chain_json_parse(text, strlen(text), toks, 256, &n)) return GZ_EL_LIST_MALFORMED;
  return gz_el_parse_history(text, toks, 0, h, 8, count);
}

static void test_parse_history(test_state *T) {
  size_t n = 0;
#define A "\"aa00000000000000000000000000000000000000000000000000000000000000\""
#define B "\"bb00000000000000000000000000000000000000000000000000000000000000\""
  CHECK(hist_of("[{\"tx_hash\":" A ",\"height\":3},{\"tx_hash\":" B ",\"height\":0,\"fee\":5}]", &n) == GZ_EL_LIST_OK && n == 2);
  CHECK(hist_of("[{\"tx_hash\":" A ",\"height\":-1}]", &n) == GZ_EL_LIST_OK);
  /* Kills pa-hist-order: a confirmed entry after a mempool one */
  CHECK(hist_of("[{\"tx_hash\":" A ",\"height\":0},{\"tx_hash\":" B ",\"height\":3}]", &n) == GZ_EL_LIST_MALFORMED);
  CHECK(hist_of("[{\"tx_hash\":" A ",\"height\":4},{\"tx_hash\":" B ",\"height\":3}]", &n) == GZ_EL_LIST_MALFORMED);
  /* Kills pa-hist-fee: a fee on a confirmed entry */
  CHECK(hist_of("[{\"tx_hash\":" A ",\"height\":3,\"fee\":5}]", &n) == GZ_EL_LIST_MALFORMED);
  /* Kills pa-hist-neg: no height below -1 */
  CHECK(hist_of("[{\"tx_hash\":" A ",\"height\":-2}]", &n) == GZ_EL_LIST_MALFORMED);
  CHECK(hist_of("[{\"tx_hash\":" A ",\"height\":3},{\"tx_hash\":" A ",\"height\":4}]", &n) == GZ_EL_LIST_MALFORMED);
  CHECK(hist_of("[{\"tx_hash\":" A ",\"height\":3}]", &n) == GZ_EL_LIST_OK && n == 1);
  size_t many = 0;
  CHECK(hist_of("[{\"tx_hash\":" A ",\"height\":1},{\"tx_hash\":" B ",\"height\":1}]", &many) == GZ_EL_LIST_OK && many == 2);
#undef A
#undef B
}

/* ---- piece 2: every coin held to its transaction (M1) ------------------------------ */

static void lie_coin(fe_server *s, const uint8_t *script, size_t script_len, const uint8_t txid[GZ_HASH_LEN],
                     uint32_t vout, uint64_t value, int32_t height) {
  memset(&s->lie, 0, sizeof s->lie);
  s->lie.on = true;
  fe_script_hash(script, script_len, s->lie.sh);
  memcpy(s->lie.txid, txid, GZ_HASH_LEN);
  s->lie.vout = vout;
  s->lie.value = value;
  s->lie.height = height;
  s->lie.cut_from = -1;
}

static void serve_raw(fe_server *s, int tx) {
  memcpy(s->lie.raw, F.w.tx[tx].raw, F.w.tx[tx].len);
  s->lie.raw_len = F.w.tx[tx].len;
}

static void test_coin_lies(test_state *T) {
  gz_chain_output outs[8];
  size_t n = 77;
  gz_chain c;
  memset(outs, 0, sizeof outs);

  /* a coin's value is not its output's: F1:1 and S:0 each listed 1 sat
   * higher; Kills el2-coin-check */
  setup();
  F.a.utxo_value_delta = 1;
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_BAD_PROOF);
  CHECK(n == 0 && all_zero(outs, sizeof outs));
  /* ... and lower: Kills el2-coin-value */
  F.a.utxo_value_delta = -1;
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_BAD_PROOF);
  F.a.utxo_value_delta = 0;
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_OK);
  CHECK(n == 2);
  gz_chain_destroy(&c);

  /* a vout the transaction does not have: F2:1 (F2 has one output); Kills el2-coin-vout */
  setup();
  F.a.utxo_vout_delta = 1;
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w1, sizeof F.w1, outs, 8, &n, NULL), GZ_CHAIN_BAD_PROOF);
  CHECK(n == 0);
  gz_chain_destroy(&c);

  /* an output that pays another script: F2:0 pays W1, listed under W2 (the
   * mempool), history and status covering it; Kills el2-coin-script */
  setup();
  lie_coin(&F.a, F.w2, sizeof F.w2, id_of(F.f2), 0, 20000, 0);
  serve_raw(&F.a, F.f2);
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_BAD_PROOF);
  CHECK(n == 0);
  gz_chain_destroy(&c);
  /* ... confirmed: X1:0 (block 2, a good branch) listed under W2 */
  setup();
  lie_coin(&F.a, F.w2, sizeof F.w2, id_of(F.x1), 0, 1000, 2);
  serve_raw(&F.a, F.x1);
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_BAD_PROOF);
  CHECK(n == 0);
  gz_chain_destroy(&c);

  /* an inner node of block 3's tree as a txid: H(F1 || X4), at height 3,
   * with F1's branch less its first node (a correct branch from that node),
   * and the 64 bytes F1 || X4 as its "transaction" */
  setup();
  {
    uint8_t pair[2 * GZ_HASH_LEN], inner[GZ_HASH_LEN];
    memcpy(pair, id_of(F.f1), GZ_HASH_LEN);
    memcpy(pair + GZ_HASH_LEN, id_of(F.x4), GZ_HASH_LEN);
    gz_sha256d(pair, sizeof pair, inner);
    gz_merkle_proof check;
    memset(&check, 0, sizeof check);
    lie_coin(&F.a, F.w2, sizeof F.w2, inner, 0, 7000, 3);
    memcpy(F.a.lie.raw, pair, sizeof pair);
    F.a.lie.raw_len = sizeof pair;
    F.a.lie.cut_from = F.f1;
    F.a.lie.cut = 1;
    c = open_el("a.example", "op-a");
    CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_MALFORMED);
    CHECK(n == 0 && all_zero(outs, sizeof outs));
    /* the same with the "transaction" withheld: no answer either */
    F.a.lie.raw_len = 0;
    CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_MALFORMED);
    /* the lie's branch does reach the root: only the leaf rule refuses it */
    gz_tx_status st;
    CHECK_RESULT(gz_chain_tx_status(&c, inner, &st), GZ_CHAIN_OK);
    CHECK(st.state == GZ_TX_UNKNOWN);
    gz_chain_destroy(&c);
  }

  /* a coinbase branch that does not reach the root (the coin's own branch
   * is good): the depth it would pin is no answer; Kills el2-depth-root */
  setup();
  {
    char line[2048], br[1024], cb[65];
    branch_json(0, 3, 0, true, br, sizeof br);
    gz_hash_to_hex(id_of(blk(0, 3)->tx[0]), cb);
    snprintf(line, sizeof line, "{\"jsonrpc\":\"2.0\",\"id\":%%ID%%,\"result\":{\"tx_hash\":\"%s\",\"merkle\":%s}}", cb, br);
    c = open_el("a.example", "op-a");
    one_bad(&F.a, "blockchain.transaction.id_from_pos", line);
    CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_BAD_PROOF);
    CHECK(n == 0);
    gz_chain_destroy(&c);
  }

  /* a real coin whose transaction is withheld: cannot know, never a coin
   * without its transaction; Kills el2-coin-withheld */
  setup();
  F.a.withhold[F.f1] = true;
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_MALFORMED);
  CHECK(n == 0);
  gz_chain_destroy(&c);
  /* compared with an honest operator: no quorum, nothing counted */
  setup();
  F.a.utxo_value_delta = 1;
  gz_chain a, b, m = open_multi(&a, &b);
  CHECK_RESULT(gz_chain_script_outputs(&m, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_NO_QUORUM);
  CHECK(n == 0);
  gz_chain_destroy(&m);
  gz_chain_destroy(&a);
  gz_chain_destroy(&b);
}

/* ---- piece 2: more scripts than the subscription table (M2) ------------------------- */

static void script_n(uint8_t out[22], uint32_t i) {
  out[0] = 0x00;
  out[1] = 0x14;
  memset(out + 2, 0xc3, 20);
  for (int k = 0; k < 4; k++) out[2 + k] = (uint8_t)(i >> (8 * k));
}

static void test_many_scripts(test_state *T) {
  enum { MANY = 5000 };
  static uint8_t scripts[MANY][22];
  gz_chain_output outs[8];
  size_t n = 77;
  gz_electrum_state es;
  gz_chain_tip tip;
  uint8_t changed[8][GZ_HASH_LEN];
  setup();
  for (uint32_t i = 0; i < MANY; i++) script_n(scripts[i], i);
  gz_chain c = open_el("a.example", "op-a"); /* the default table: 1024 */
  for (uint32_t i = 0; i < 1025; i++) {
    gz_chain_result r = gz_chain_script_outputs(&c, scripts[i], 22, outs, 8, &n, NULL);
    if (r != GZ_CHAIN_OK || n != 0) {
      CHECK_RESULT(r, GZ_CHAIN_OK);
      break;
    }
  }
  CHECK(gz_electrum_get_state(&c, &es) && es.subscriptions == 1024 && es.polled == 1 && es.connections == 1);
  CHECK(F.a.nsubs == 1024); /* the 1,025th was never subscribed */

  /* Kills el2-table-full (above) and el2-polled-count.
   * the 1,025th script and a kept one both get a coin: the server tells of
   * the kept one only; the connection stays, and polling finds the other */
  int t1025 = tx1(-1, 0x22, 1, scripts[1024], 22, 4100);
  int t5 = tx1(-1, 0x22, 2, scripts[5], 22, 4200);
  F.a.mempool[t1025] = F.a.mempool[t5] = true;
  uint8_t sh[GZ_HASH_LEN];
  fe_script_hash(scripts[1024], 22, sh);
  fe_notify_script(&F.a, sh); /* not subscribed: nothing sent */
  fe_script_hash(scripts[5], 22, sh);
  fe_notify_script(&F.a, sh);
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  CHECK(gz_electrum_get_state(&c, &es) && es.connections == 1 && es.connected && es.changed == 1);
  CHECK(gz_electrum_take_changes(&c, changed, 8) == 1 && memcmp(changed[0], sh, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_script_outputs(&c, scripts[1024], 22, outs, 8, &n, NULL), GZ_CHAIN_OK);
  CHECK(n == 1 && find_out(outs, n, t1025, 0) != NULL && outs[0].value == 4100 && !outs[0].confirmed);
  CHECK(gz_electrum_get_state(&c, &es) && es.polled == 2);
  /* a polled coin is checked like any other: a listed value that is not its output's */
  F.a.utxo_value_delta = 5;
  CHECK_RESULT(gz_chain_script_outputs(&c, scripts[1024], 22, outs, 8, &n, NULL), GZ_CHAIN_BAD_PROOF);
  F.a.utxo_value_delta = 0;

  /* 5,000 scripts: still 1,024 subscriptions, the rest polled */
  for (uint32_t i = 1025; i < MANY; i++) {
    gz_chain_result r = gz_chain_script_outputs(&c, scripts[i], 22, outs, 8, &n, NULL);
    if (r != GZ_CHAIN_OK) {
      CHECK_RESULT(r, GZ_CHAIN_OK);
      break;
    }
  }
  CHECK(gz_electrum_get_state(&c, &es) && es.subscriptions == 1024 && es.polled == 3 + (MANY - 1025) &&
        es.connections == 1);
  CHECK(F.a.nsubs == 1024);
  /* the last one confirms in a new block: found by polling */
  int t4999 = tx1(-1, 0x22, 3, scripts[MANY - 1], 22, 4300);
  int mined[] = {t4999};
  fw_mine(&F.w, 0, mined, 1);
  F.a.tip = 7;
  fe_notify_tip(&F.a);
  CHECK_RESULT(gz_chain_script_outputs(&c, scripts[MANY - 1], 22, outs, 8, &n, NULL), GZ_CHAIN_OK);
  CHECK(n == 1 && outs[0].confirmed && outs[0].height == 7 && memcmp(outs[0].block_hash, blk(0, 7)->id, GZ_HASH_LEN) == 0);
  /* a reconnection renews the 1,024 kept, never the 3,976 others */
  F.a.close_now = true;
  fe_log_clear(&F.a);
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  CHECK(fe_count(&F.a, "blockchain.scripthash.subscribe") == 1024 && F.a.nsubs == 1024);
  gz_chain_destroy(&c);
}

/* ---- piece 2: the held header chain ------------------------------------------------- */

static bool asked_scripts(const fe_server *s) { return strstr(s->log, "blockchain.scripthash.") != NULL; }

static void test_chain_lies(test_state *T) {
  gz_chain c;
  gz_chain_tip tip;
  gz_tx_status st;
  gz_chain_output outs[8];
  size_t n = 77;
  gz_electrum_state es;
  uint8_t hash[GZ_HASH_LEN];

  /* another network's block 0: nothing else asked, no script sent; Kills
   * el2-genesis and el2-genesis-asked */
  setup();
  F.a.genesis_lie = true;
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_WRONG_NETWORK);
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_WRONG_NETWORK);
  CHECK(n == 0 && !asked_scripts(&F.a) && fe_count(&F.a, "blockchain.headers.subscribe") == 0);
  gz_chain_destroy(&c);

  /* a tip that does not link to the chain below it (another branch's block
   * 6 announced on branch A): no answer, and no script sent */
  setup();
  F.a.graft_height = 6;
  memcpy(F.a.graft, blk(1, 6)->header, GZ_HEADER_LEN);
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_BAD_PROOF);
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_BAD_PROOF);
  CHECK(n == 0 && !asked_scripts(&F.a) && st.state == GZ_TX_UNKNOWN);
  gz_chain_destroy(&c);

  /* the scripts are not renewed on a connection whose chain fails: a tip
   * below its target, then one with good work that does not link; Kills
   * el2-sync-before-scripts */
  setup();
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_OK);
  F.a.close_now = true;
  F.a.weak_tip = true;
  fe_log_clear(&F.a);
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
  CHECK(!asked_scripts(&F.a));
  F.a.weak_tip = false;
  F.a.graft_height = 6;
  memcpy(F.a.graft, blk(1, 6)->header, GZ_HEADER_LEN);
  fe_log_clear(&F.a);
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
  CHECK(!asked_scripts(&F.a) && fe_count(&F.a, "blockchain.headers.subscribe") >= 1);
  gz_chain_destroy(&c);

  /* a tip whose header is not the one the chain below it ends in (the
   * headers are honest, the announced tip is B's block 6); Kills el2-sync-tip-hash */
  setup();
  F.a.tip_lie = true;
  memcpy(F.a.graft, blk(1, 6)->header, GZ_HEADER_LEN);
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
  CHECK(tip.height == 0);
  gz_chain_destroy(&c);
  /* ... and a script asked first: the connection itself fails, nothing sent */
  setup();
  F.a.tip_lie = true;
  memcpy(F.a.graft, blk(1, 6)->header, GZ_HEADER_LEN);
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_BAD_PROOF);
  CHECK(n == 0 && !asked_scripts(&F.a));
  gz_chain_destroy(&c);

  /* a header in the middle of the chain below its own target, every header
   * after it relinked and meeting its own: Kills el2-headers-pow */
  setup();
  {
    fw_block *b3 = &F.w.blk[F.w.chain[0][3]];
    fw_weaken(b3->header);
    gz_header_hash(b3->header, b3->id);
    for (uint32_t h = 4; h <= F.w.top[0]; h++) {
      fw_block *b = &F.w.blk[F.w.chain[0][h]];
      memcpy(b->header + 4, F.w.blk[F.w.chain[0][h - 1]].id, GZ_HASH_LEN);
      for (uint32_t nonce = 0; gz_header_check_pow(b->header, GZ_NET_REGTEST) != GZ_POW_OK; nonce++)
        for (int k = 0; k < 4; k++) b->header[76 + k] = (uint8_t)(nonce >> (8 * k));
      gz_header_hash(b->header, b->id);
    }
  }
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_BAD_PROOF);
  CHECK(n == 0 && !asked_scripts(&F.a));
  gz_chain_destroy(&c);

  /* a fork with less work, then with as much, then with more */
  setup();
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  CHECK(tip.height == 6 && gz_electrum_get_state(&c, &es) && es.held_base == 0 && es.held_top == 6);
  F.a.branch = 1;
  F.a.tip = 5; /* B's 5: one block against A's 5 and 6; Kills el2-fork-work */
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_BAD_PROOF); /* block 3, on both */
  CHECK(st.state == GZ_TX_UNKNOWN);
  F.a.tip = 6; /* as much work: the first seen is kept; Kills el2-fork-equal */
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
  CHECK(gz_electrum_get_state(&c, &es) && es.held_top == 6);
  CHECK_RESULT(gz_chain_block_hash(&c, 5, hash), GZ_CHAIN_BAD_PROOF);
  F.a.tip = 7; /* more: B replaces A above 4 (Kills el2-tip-sync with the refusals above) */
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  CHECK(tip.height == 7 && memcmp(tip.hash, blk(1, 7)->id, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_block_hash(&c, 5, hash), GZ_CHAIN_OK);
  CHECK(memcmp(hash, blk(1, 5)->id, GZ_HASH_LEN) == 0);
  F.a.branch = 0;
  F.a.tip = 6; /* back to A: less work than the B now held */
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
  CHECK_RESULT(gz_chain_script_outputs(&c, F.w2, sizeof F.w2, outs, 8, &n, NULL), GZ_CHAIN_BAD_PROOF);
  CHECK(n == 0);
  gz_chain_destroy(&c);

  /* a block on the chain's own heights that is not the held one: Kills el2-header-held */
  setup();
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  F.a.graft_height = 2;
  memcpy(F.a.graft, blk(1, 5)->header, GZ_HEADER_LEN);
  uint8_t header[GZ_HEADER_LEN];
  CHECK_RESULT(gz_chain_block_header(&c, 2, header), GZ_CHAIN_BAD_PROOF);
  CHECK(all_zero(header, sizeof header));
  gz_chain_destroy(&c);

  /* a checkpoint: held from block 3, and down from it when asked */
  setup();
  gz_electrum_config cfg;
  base_cfg(&cfg, "a.example", "op-a");
  cfg.has_checkpoint = true;
  cfg.checkpoint_height = 3;
  memcpy(cfg.checkpoint_hash, blk(0, 3)->id, GZ_HASH_LEN);
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_OK);
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.s), &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_CONFIRMED && st.height == 5);
  CHECK(gz_electrum_get_state(&c, &es) && es.held_base == 3 && es.held_top == 6);
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.x1), &st), GZ_CHAIN_OK); /* block 2, below it */
  CHECK(st.state == GZ_TX_CONFIRMED && st.height == 2 && memcmp(st.block_hash, blk(0, 2)->id, GZ_HASH_LEN) == 0);
  CHECK(gz_electrum_get_state(&c, &es) && es.held_base == 2);
  /* ... a tip announced at the checkpoint's height that is another block,
   * with the chain held above it; Kills el2-checkpoint-block */
  F.a.tip_lie = true;
  F.a.claim_tip = 3;
  memcpy(F.a.graft, blk(1, 5)->header, GZ_HEADER_LEN);
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
  CHECK(gz_electrum_get_state(&c, &es) && es.held_base == 2 && es.held_top == 6);
  F.a.tip_lie = false;
  F.a.claim_tip = 0;
  /* ... a header below it that is not the one the checkpoint names; Kills el2-down-link */
  F.a.graft_height = 1;
  memcpy(F.a.graft, blk(1, 5)->header, GZ_HEADER_LEN);
  CHECK_RESULT(gz_chain_block_hash(&c, 1, hash), GZ_CHAIN_BAD_PROOF);
  gz_chain_destroy(&c);
  /* ... and a server whose chain does not hold the checkpoint */
  setup();
  cfg.checkpoint_height = 5;
  memcpy(cfg.checkpoint_hash, blk(1, 5)->id, GZ_HASH_LEN); /* B's block 5; the server is on A */
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_OK);
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
  CHECK(!asked_scripts(&F.a));
  F.a.tip = 5; /* another block at the checkpoint's height; Kills el2-checkpoint-block */
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
  F.a.tip = 4; /* below the checkpoint; Kills el2-below-checkpoint */
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
  gz_chain_destroy(&c);

  /* a checkpoint whose own height the server answers with another block
   * that names the right parent: refused when the chain is extended down
   * from it; Kills el2-down-base */
  setup();
  cfg.checkpoint_height = 3;
  memcpy(cfg.checkpoint_hash, blk(0, 3)->id, GZ_HASH_LEN);
  F.a.graft_height = 3;
  memcpy(F.a.graft, blk(0, 3)->header, GZ_HEADER_LEN);
  F.a.graft[68] ^= 1;
  for (uint32_t nonce = 0; gz_header_check_pow(F.a.graft, GZ_NET_REGTEST) != GZ_POW_OK; nonce++)
    for (int k = 0; k < 4; k++) F.a.graft[76 + k] = (uint8_t)(nonce >> (8 * k));
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_OK);
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK); /* 4 names the checkpoint: fine */
  CHECK_RESULT(gz_chain_block_hash(&c, 2, hash), GZ_CHAIN_BAD_PROOF);
  CHECK(gz_electrum_get_state(&c, &es) && es.held_base == 3);
  /* block 0 below the held chain is held to the genesis block; Kills el2-below-genesis */
  F.a.graft_height = 0;
  uint8_t genesis[GZ_HASH_LEN];
  CHECK(gz_network_genesis(GZ_NET_REGTEST, genesis));
  CHECK_RESULT(gz_chain_block_hash(&c, 0, hash), GZ_CHAIN_OK);
  CHECK(memcmp(hash, genesis, GZ_HASH_LEN) == 0);
  F.a.genesis_lie = true; /* on the open connection */
  CHECK_RESULT(gz_chain_block_hash(&c, 0, hash), GZ_CHAIN_WRONG_NETWORK);
  gz_chain_destroy(&c);

  /* fewer headers than the server's chain has: no answer; Kills el2-headers-count */
  setup();
  F.a.headers_short = true;
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_MALFORMED);
  gz_chain_destroy(&c);

  /* protocol 1.6's list of headers reads the same */
  setup();
  F.a.headers_list = true;
  F.a.minor = 6;
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.s), &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_CONFIRMED && st.height == 5 && st.tip_height == 6);
  gz_chain_destroy(&c);
}

/* ---- piece 2: certificates ---------------------------------------------------------- */

static void test_certs(test_state *T) {
  gz_chain c;
  gz_chain_tip tip;
  gz_electrum_state es;
  gz_electrum_config cfg;

  /* not valid under the CA store, not pinned: refused before anything is
   * sent, once (no retry), the key shown; Kills el2-cert-refused and el2-cert-seen */
  setup();
  F.a.ca_invalid = true;
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
  CHECK(F.a.requests == 0 && F.a.connections == 0 && F.a.cert_refusals == 1);
  CHECK(gz_electrum_get_state(&c, &es) && es.cert_refused && es.cert_seen_known &&
        memcmp(es.cert_seen, F.a.key, GZ_HASH_LEN) == 0);
  gz_chain_destroy(&c);

  /* the person confirms that key: pinned, it is accepted */
  base_cfg(&cfg, "a.example", "op-a");
  cfg.cert_pinned = true;
  memcpy(cfg.cert_pin, es.cert_seen, GZ_HASH_LEN);
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_OK);
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  CHECK(gz_electrum_get_state(&c, &es) && !es.cert_refused);
  /* an accepted server's key is reported too, to pin on first use; Kills el2-cert-seen-ok */
  CHECK(es.cert_seen_known && memcmp(es.cert_seen, F.a.key, GZ_HASH_LEN) == 0);
  /* the server's key changes (the certificate now valid under the CA
   * store): refused until the person confirms the new one */
  F.a.key[5] ^= 1;
  F.a.ca_invalid = false;
  F.a.close_now = true;
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
  CHECK(gz_electrum_get_state(&c, &es) && es.cert_refused && memcmp(es.cert_seen, F.a.key, GZ_HASH_LEN) == 0);
  gz_chain_destroy(&c);

  /* plain TCP to this machine: no key to report */
  setup();
  base_cfg(&cfg, "localhost", "op-l");
  cfg.tls = false;
  fe_server_free(&F.a);
  fe_server_init(&F.a, &F.w, "localhost", 0, 6);
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_OK);
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  CHECK(gz_electrum_get_state(&c, &es) && !es.cert_refused && !es.cert_seen_known);
  gz_chain_destroy(&c);
  base_cfg(&cfg, "a.example", "op-a");
  cfg.cert_pinned = true;

  /* a pin without TLS is a configuration error */
  cfg.tls = false;
  cfg.host = "localhost";
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_INVALID_ARG);
}

/* ---- piece 2: real servers' error objects ------------------------------------------- */

static void test_error_forms(test_state *T) {
  char line[512], t1[65];
  gz_tx_status st;
  gz_broadcast_result br;
  setup();
  gz_chain c = open_el("a.example", "op-a");
  gz_hash_to_hex(id_of(F.f1), t1);
  /* ElectrumX's "not found", spaced as Python writes JSON */
  one_bad(&F.a, "blockchain.transaction.get",
          "{\"jsonrpc\": \"2.0\", \"error\": {\"code\": 2, \"message\": \"daemon error: DaemonError({'code': -5, "
          "'message': 'No such mempool or blockchain transaction. Use gettransaction for wallet transactions.'})\"}, "
          "\"id\": %ID%}");
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_UNKNOWN);
  /* Fulcrum's broadcast refusal: the reason on several lines */
  one_bad(&F.a, "blockchain.transaction.broadcast",
          "{\"error\":{\"code\":1,\"message\":\"the transaction was rejected by network rules.\\n\\nbad-txns-inputs-missingorspent\\n\"},"
          "\"id\":%ID%,\"jsonrpc\":\"2.0\"}");
  CHECK_RESULT(gz_chain_broadcast(&c, F.w.tx[F.n].raw, F.w.tx[F.n].len, &br), GZ_CHAIN_REJECTED);
  CHECK(strstr(br.reason, "rejected by network rules") != NULL);
  /* an error object without a message is no error object; Kills pa-error-message */
  one_bad(&F.a, "blockchain.transaction.get", "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"error\":{\"code\":2}}");
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_MALFORMED);
  /* an error object with more than code and message stays refused
   * (D-electrum1-12; no server known sends more) */
  snprintf(line, sizeof line, "%s",
           "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"error\":{\"code\":2,\"message\":\"x\",\"data\":1}}");
  one_bad(&F.a, "blockchain.transaction.get", line);
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_MALFORMED);
  gz_chain_destroy(&c);
}

/* ---- piece 2: the blockchain.block.headers parser ------------------------------------ */

static gz_el_list_result headers_of(const char *text, size_t cap, size_t *count, uint8_t (*out)[GZ_HEADER_LEN]) {
  static gz_json_tok toks[256];
  size_t n;
  if (!gz_chain_json_parse(text, strlen(text), toks, 256, &n)) return GZ_EL_LIST_MALFORMED;
  return gz_el_parse_headers(text, toks, 0, out, cap, count);
}

static void test_parse_headers(test_state *T) {
  static char text[4096];
  char h1[161], h2[161];
  uint8_t out[4][GZ_HEADER_LEN];
  size_t n = 0;
  setup();
  for (size_t i = 0; i < GZ_HEADER_LEN; i++) {
    snprintf(h1 + 2 * i, 3, "%02x", blk(0, 1)->header[i]);
    snprintf(h2 + 2 * i, 3, "%02x", blk(0, 2)->header[i]);
  }
  /* protocol 1.4's form and 1.6's form give the same headers */
  snprintf(text, sizeof text, "{\"count\":2,\"hex\":\"%s%s\",\"max\":2016}", h1, h2);
  CHECK(headers_of(text, 4, &n, out) == GZ_EL_LIST_OK && n == 2 && memcmp(out[1], blk(0, 2)->header, GZ_HEADER_LEN) == 0);
  snprintf(text, sizeof text, "{\"max\":2016,\"count\":2,\"headers\":[\"%s\",\"%s\"]}", h1, h2);
  CHECK(headers_of(text, 4, &n, out) == GZ_EL_LIST_OK && n == 2 && memcmp(out[0], blk(0, 1)->header, GZ_HEADER_LEN) == 0);
  CHECK(headers_of("{\"count\":0,\"hex\":\"\",\"max\":2016}", 4, &n, out) == GZ_EL_LIST_OK && n == 0);
  /* Kills pa2-headers-len: a count the hex does not have */
  snprintf(text, sizeof text, "{\"count\":2,\"hex\":\"%s\",\"max\":2016}", h1);
  CHECK(headers_of(text, 4, &n, out) == GZ_EL_LIST_MALFORMED);
  snprintf(text, sizeof text, "{\"count\":1,\"hex\":\"%s%s\",\"max\":2016}", h1, h2);
  CHECK(headers_of(text, 4, &n, out) == GZ_EL_LIST_MALFORMED);
  /* Kills pa2-headers-list-count: a count the list does not have */
  snprintf(text, sizeof text, "{\"count\":1,\"headers\":[\"%s\",\"%s\"],\"max\":2016}", h1, h2);
  CHECK(headers_of(text, 4, &n, out) == GZ_EL_LIST_MALFORMED);
  /* Kills pa2-headers-cap: more than asked */
  snprintf(text, sizeof text, "{\"count\":2,\"hex\":\"%s%s\",\"max\":2016}", h1, h2);
  CHECK(headers_of(text, 1, &n, out) == GZ_EL_LIST_TOO_MANY);
  /* Kills pa2-headers-keys: count or max missing */
  snprintf(text, sizeof text, "{\"hex\":\"%s\",\"max\":2016}", h1);
  CHECK(headers_of(text, 4, &n, out) == GZ_EL_LIST_MALFORMED);
  snprintf(text, sizeof text, "{\"count\":1,\"hex\":\"%s\"}", h1);
  CHECK(headers_of(text, 4, &n, out) == GZ_EL_LIST_MALFORMED);
  /* both forms at once, another key, upper case, a short entry */
  snprintf(text, sizeof text, "{\"count\":1,\"hex\":\"%s\",\"headers\":[\"%s\"],\"max\":2016}", h1, h1);
  CHECK(headers_of(text, 4, &n, out) == GZ_EL_LIST_MALFORMED);
  snprintf(text, sizeof text, "{\"count\":1,\"hex\":\"%s\",\"max\":2016,\"root\":\"00\"}", h1);
  CHECK(headers_of(text, 4, &n, out) == GZ_EL_LIST_MALFORMED);
  CHECK(headers_of("{\"count\":1,\"hex\":\"ZZ\",\"max\":2016}", 4, &n, out) == GZ_EL_LIST_MALFORMED);
  snprintf(text, sizeof text, "{\"count\":1,\"headers\":[\"%.158s\"],\"max\":2016}", h1);
  CHECK(headers_of(text, 4, &n, out) == GZ_EL_LIST_MALFORMED);
  CHECK(headers_of("{\"count\":2017,\"hex\":\"\",\"max\":2016}", 4, &n, out) == GZ_EL_LIST_MALFORMED);
  CHECK(headers_of("[]", 4, &n, out) == GZ_EL_LIST_MALFORMED);
}

/* The wait for the pace is counted (gz_chain_ops.paced_ms), as long as it really was. */
static void test_pace_counted(test_state *T) {
  gz_electrum_config cfg;
  gz_chain c;
  gz_chain_tip tip;
  setup();
  base_cfg(&cfg, "a.example", "op-a");
  cfg.min_interval_ms = 700;
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_OK);
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  uint64_t paced = c.ops->paced_ms(c.ctx), t = F.net.now;
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  CHECK(c.ops->paced_ms(c.ctx) - paced >= 600 && c.ops->paced_ms(c.ctx) - paced <= F.net.now - t);
  paced = c.ops->paced_ms(c.ctx);
  F.net.cut = true;
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  F.net.cut = false;
  CHECK(c.ops->paced_ms(c.ctx) == paced);
  gz_chain_destroy(&c);
}

/* ---- asked by turns (gz_chain_ops.by_turns): one question has an end ------------------ */

static bool may_go_on(void *ctx) {
  unsigned *left = ctx;
  if (*left == 0) return false;
  --*left;
  return true;
}

/* A history of many transactions, none of which spends the output until the last: a question that ends early goes on
 * where it was, and with the time up nothing is sent. */
static void test_spend_scan_kept(test_state *T) {
  gz_chain c;
  gz_outspend sp;
  unsigned left = 100;
  gz_chain_turns turns = {may_go_on, &left, 0};
  setup();
  int many[12], last;
  for (int i = 0; i < 12; i++) many[i] = tx1(-1, 0x22, (uint32_t)i, F.w1, sizeof F.w1, 100u + (uint32_t)i);
  last = F.s;
  for (int i = 0; i < 12; i++) F.a.mempool[many[i]] = true;
  (void)last;
  c = open_el("a.example", "op-a");
  c.ops->by_turns(c.ctx, &turns);
  /* F.f1's second output pays w2, and nothing spends it; hide it from the list of unspent ones */
  CHECK_RESULT(gz_chain_outspend(&c, id_of(F.f1), 0, &sp), GZ_CHAIN_OK);
  CHECK(sp.spent && memcmp(sp.spender_txid, id_of(F.s), GZ_HASH_LEN) == 0);
  /* now it says the output is spent and hides the spender: all of the history is read, a part at a time */
  F.a.hide_from_history = true;
  F.a.hide[F.s] = true;
  F.a.lie.on = false;
  gz_chain_destroy(&c);
  c = open_el("a.example", "op-a");
  c.ops->by_turns(c.ctx, &turns);
  left = 100;
  gz_chain_tip tip;
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  F.a.utxo_vout_delta = 7; /* the output is not listed as unspent */
  unsigned rounds = 0;
  fe_log_clear(&F.a);
  gz_chain_result r = GZ_CHAIN_UNREACHABLE;
  while (r == GZ_CHAIN_UNREACHABLE && rounds < 50) {
    left = 5; /* the transaction, the list, the history, and two more */
    rounds++;
    r = gz_chain_outspend(&c, id_of(F.f1), 0, &sp);
  }
  CHECK_RESULT(r, GZ_CHAIN_MALFORMED); /* neither unspent nor spent by anything it lists */
  CHECK(rounds >= 6 && rounds <= 8);
  CHECK(fe_count(&F.a, "blockchain.transaction.get") <= rounds + 13);
  left = 0;
  unsigned requests = F.a.requests, connections = F.a.connections;
  CHECK_RESULT(gz_chain_outspend(&c, id_of(F.f1), 0, &sp), GZ_CHAIN_UNREACHABLE);
  CHECK(F.a.requests == requests);
  left = 100;
  CHECK_RESULT(gz_chain_outspend(&c, id_of(F.f1), 0, &sp), GZ_CHAIN_MALFORMED);
  CHECK(F.a.connections == connections); /* the connection stayed good */
  gz_chain_destroy(&c);
}

/* By turns each request is made once, and given no longer than it may take: what is written, and a reply that drips. */
static void test_turns_limit(test_state *T) {
  gz_chain c;
  gz_chain_tip tip;
  unsigned left = 100;
  gz_chain_turns turns = {may_go_on, &left, 500};
  setup();
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  c.ops->by_turns(c.ctx, &turns);
  F.a.fault = FE_STALL;
  uint64_t from = F.net.now;
  unsigned requests = F.a.requests;
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_UNREACHABLE);
  CHECK(F.net.now - from == 500 && F.a.requests == requests + 1);
  c.ops->by_turns(c.ctx, NULL);
  from = F.net.now;
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_UNREACHABLE);
  CHECK(F.net.now - from >= 2000);
  gz_chain_destroy(&c);
}

/* With the argument "hostile": only the lying, stalling and refused-server
 * cases (ctest hostile_electrum_servers); with none: every test. */
int main(int argc, char **argv) {
  test_state st = {0, 0, 0}, *T = &st;
  bool all = argc < 2;
  if (!all && (argc != 2 || strcmp(argv[1], "hostile") != 0)) {
    fprintf(stderr, "usage: chain_test_electrum [hostile]\n");
    return 2;
  }
  gz_network_allow_regtest(true);
  if (all) RUN(test_normal_sync);
  if (all) RUN(test_multi_agrees);
  RUN(test_hides_spend);
  RUN(test_hides_coin);
  RUN(test_wrong_merkle);
  RUN(test_bad_work);
  RUN(test_oversize);
  RUN(test_malformed);
  RUN(test_stall);
  if (all) RUN(test_reconnect);
  RUN(test_reorg);
  if (all) RUN(test_packages);
  if (all) RUN(test_config);
  if (all) RUN(test_parse_fee);
  if (all) RUN(test_parse_status);
  RUN(test_each_check);
  if (all) RUN(test_parse_history);
  RUN(test_coin_lies);
  RUN(test_many_scripts);
  RUN(test_chain_lies);
  RUN(test_certs);
  RUN(test_pace_counted);
  RUN(test_spend_scan_kept);
  RUN(test_turns_limit);
  if (all) RUN(test_error_forms);
  if (all) RUN(test_parse_headers);
  fe_server_free(&F.a);
  fe_server_free(&F.b);
  TEST_MAIN_END(all ? "chain_electrum" : "hostile_electrum_servers");
}

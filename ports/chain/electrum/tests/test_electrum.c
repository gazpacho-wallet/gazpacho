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
  CHECK_RESULT(gz_chain_block_header(&c, 4, header), GZ_CHAIN_OK); /* the rest is fine */
  gz_chain_destroy(&c);

  /* a tip below its own target */
  setup();
  F.a.weak_tip = true;
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
  CHECK(tip.height == 0);
  CHECK_RESULT(gz_chain_tx_status(&c, id_of(F.f1), &st), GZ_CHAIN_BAD_PROOF);
  gz_chain_destroy(&c);

  /* a header with good work from another chain: it does not link, and the
   * checked confirmation's walk along the headers refuses it */
  setup();
  F.a.graft_height = 4;
  memcpy(F.a.graft, blk(1, 5)->header, GZ_HEADER_LEN);
  c = open_el("a.example", "op-a");
  CHECK_RESULT(gz_chain_block_header(&c, 4, header), GZ_CHAIN_OK);
  CHECK_RESULT(gz_chain_confirm_tx(&c, GZ_NET_REGTEST, id_of(F.f1), 3, &conf), GZ_CHAIN_BAD_PROOF);
  gz_chain_destroy(&c);

  /* work too easy for the network: regtest headers told as signet */
  setup();
  gz_electrum_config cfg;
  base_cfg(&cfg, "a.example", "op-a");
  cfg.network = GZ_NET_SIGNET;
  CHECK_RESULT(gz_electrum_create(&cfg, &F.stream, &c), GZ_CHAIN_OK);
  CHECK_RESULT(gz_chain_block_header(&c, 3, header), GZ_CHAIN_BAD_PROOF);
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_BAD_PROOF);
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
  CHECK(strcmp(F.a.log,
               "blockchain.headers.subscribe\nserver.version\nblockchain.headers.subscribe\n"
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

int main(void) {
  test_state st = {0, 0, 0}, *T = &st;
  gz_network_allow_regtest(true);
  RUN(test_normal_sync);
  RUN(test_multi_agrees);
  RUN(test_hides_spend);
  RUN(test_hides_coin);
  RUN(test_wrong_merkle);
  RUN(test_bad_work);
  RUN(test_oversize);
  RUN(test_malformed);
  RUN(test_stall);
  RUN(test_reconnect);
  RUN(test_reorg);
  RUN(test_packages);
  RUN(test_config);
  RUN(test_parse_fee);
  RUN(test_parse_status);
  RUN(test_each_check);
  RUN(test_parse_history);
  fe_server_free(&F.a);
  fe_server_free(&F.b);
  TEST_MAIN_END("chain_electrum");
}

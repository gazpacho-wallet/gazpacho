/*
 * ctest chain_ownnode: the own-node backend against the scripted fake node
 * (fake_node.c). Every check asserts an outcome: the answer, field by field,
 * or the exact refusal, and that nothing was written or sent when it must
 * not be.
 */
#define _GNU_SOURCE
#include "fake_node.h"

#include "../ownnode_parse.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

#include <openssl/evp.h>

#include "gazpacho/chain_source.h"

/* ---- the standard chain ------------------------------------------------------- */

typedef struct world {
  fake_node *f;
  int cb[4]; /* coinbases of heights 1..3 */
  int A, B, C, D, E, F;
  uint8_t s_aa[22], s_bb[22], s_cc[22];
} world;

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

/*
 * Heights 1..3: coinbases. 4: A (coinbase 1 -> 1 BTC to S_AA, change). 5: B
 * (A:1 -> 0.5 BTC to S_AA, change). 6: C (A:0 -> S_BB). 7: F (coinbase 2 ->
 * 0.3 BTC to S_AA). 8: empty. Mempool: D (B:1 -> 0.2 BTC to S_AA), E (B:0 ->
 * S_CC). So S_AA has F:0 confirmed and D:0 unconfirmed unspent; A:0 is spent
 * in block 6 and B:0 in the mempool.
 */
static void build(world *w) {
  memset(w, 0, sizeof *w);
  w->f = fn_new();
  fake_node *f = w->f;
  fn_script_p2wpkh(0xaa, w->s_aa);
  fn_script_p2wpkh(0xbb, w->s_bb);
  fn_script_p2wpkh(0xcc, w->s_cc);
  uint8_t s1[22];
  fn_script_p2wpkh(0x01, s1);
  for (int h = 1; h <= 3; h++) {
    fn_mine(f, 0x01, false, NULL, 0);
    w->cb[h] = f->blk[f->active[h]].txs[0];
  }
  fn_out a[2] = {out_to(w->s_aa, 100000000u), out_to(s1, 4899990000u)};
  w->A = spend(f, w->cb[1], 0, a, 2);
  fn_mine(f, 0x01, false, &w->A, 1);
  fn_out b[2] = {out_to(w->s_aa, 50000000u), out_to(s1, 4849980000u)};
  w->B = spend(f, w->A, 1, b, 2);
  fn_mine(f, 0x01, false, &w->B, 1);
  fn_out c[1] = {out_to(w->s_bb, 99990000u)};
  w->C = spend(f, w->A, 0, c, 1);
  fn_mine(f, 0x01, false, &w->C, 1);
  fn_out ff[2] = {out_to(w->s_aa, 30000000u), out_to(s1, 4969990000u)};
  w->F = spend(f, w->cb[2], 0, ff, 2);
  fn_mine(f, 0x01, false, &w->F, 1);
  fn_mine(f, 0x01, false, NULL, 0);
  fn_out d[2] = {out_to(w->s_aa, 20000000u), out_to(s1, 4829970000u)};
  w->D = spend(f, w->B, 1, d, 2);
  fn_mempool_add(f, w->D);
  fn_out e[1] = {out_to(w->s_cc, 49990000u)};
  w->E = spend(f, w->B, 0, e, 1);
  fn_mempool_add(f, w->E);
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

static gz_chain make(fake_node *f, const gz_ownnode_config *c, gz_rpc_transport *t) {
  *t = fn_transport(f);
  gz_chain ch;
  if (gz_ownnode_create(c, t, &ch) != GZ_CHAIN_OK) abort();
  return ch;
}

static bool zero(const void *p, size_t n) {
  const uint8_t *b = p;
  for (size_t i = 0; i < n; i++)
    if (b[i]) return false;
  return true;
}

static gz_ownnode_why why_of(const gz_chain *c) {
  gz_ownnode_state s;
  return gz_ownnode_get_state(c, &s) ? s.why : (gz_ownnode_why)-1;
}

/* ---- configuration ------------------------------------------------------------- */

static void test_config(tstate *T) {
  fake_node *f = fn_new();
  gz_rpc_transport t = fn_transport(f);
  gz_ownnode_config c;
  gz_chain ch;
  cfg_default(&c);
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_OK);
  gz_chain_info info;
  CHECK(gz_chain_describe(&ch, &info));
  CHECK(strcmp(info.endpoint, "http://127.0.0.1:18443/") == 0);
  CHECK(strcmp(info.operator_id, "this-machine") == 0);
  gz_chain_destroy(&ch);

  /* Each refusal on its own; nothing is ever sent. */
  cfg_default(&c); c.network = GZ_NET_MAINNET;
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG);
  cfg_default(&c); c.network = GZ_NET_INVALID;
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG);
  cfg_default(&c); c.host = "node.example.org";
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG); /* remote, not asked for */
  cfg_default(&c); c.host = "node.example.org"; c.allow_remote = true;
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_OK);
  CHECK(gz_chain_describe(&ch, &info) && strcmp(info.operator_id, "example.org") == 0);
  gz_chain_destroy(&ch);
  cfg_default(&c); c.host = "127.1";
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG); /* no canonical form */
  cfg_default(&c); c.cookie_path = "/nonexistent/.cookie";
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG); /* two credentials */
  cfg_default(&c); c.rpc_user = NULL; c.rpc_password = NULL;
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG); /* none */
  cfg_default(&c); c.rpc_user = "a:b";
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG);
  cfg_default(&c); c.rpc_password = NULL;
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG);
  cfg_default(&c); c.unix_path = "/run/node.sock"; c.host = "localhost";
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG);
  cfg_default(&c); c.unix_path = "relative.sock";
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG);
  cfg_default(&c); c.unix_path = "/run/node.sock"; c.tls = true;
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG);
  cfg_default(&c); c.unix_path = "/run/node.sock";
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_OK);
  CHECK(gz_chain_describe(&ch, &info) && strcmp(info.operator_id, "this-machine") == 0 &&
        strcmp(info.endpoint, "unix:/run/node.sock") == 0);
  gz_chain_destroy(&ch);
  cfg_default(&c); c.max_scan_blocks = 0;
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG);
  cfg_default(&c); c.block_cache = 0;
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG);
  cfg_default(&c); c.max_fee_rate_sat_per_kvb = GZ_FEE_MAX_SAT_PER_KVB + 1;
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG);
  cfg_default(&c); c.max_mempool_txs = GZ_OWNNODE_MAX_ITEMS + 1;
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG);
  cfg_default(&c); c.max_attempts = 0;
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG);
  cfg_default(&c); c.operator_id = "Bad Name";
  CHECK_R(gz_ownnode_create(&c, &t, &ch), GZ_CHAIN_INVALID_ARG);
  CHECK(f->requests == 0);
  /* A chain that is not one */
  gz_ownnode_state st;
  gz_chain none = {0};
  CHECK(!gz_ownnode_get_state(&none, &st));
  fn_free(f);
}

/* ---- normal sync ------------------------------------------------------------------ */

static void test_normal_sync(tstate *T) {
  world w;
  build(&w);
  fake_node *f = w.f;
  f->fee_text[0] = '\0';
  snprintf(f->fee_text, sizeof f->fee_text, "0.00002000");
  f->fee_blocks = 144;
  gz_ownnode_config c;
  cfg_default(&c);
  gz_rpc_transport t;
  gz_chain ch = make(f, &c, &t);

  gz_chain_tip tip;
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  CHECK(tip.height == 8 && memcmp(tip.hash, f->blk[f->active[8]].hash, 32) == 0);
  CHECK(strcmp(f->last_auth, "Basic dTpw") == 0);
  gz_ownnode_state st;
  CHECK(gz_ownnode_get_state(&ch, &st) && st.connected && st.node_version == 290200 && !st.pruned &&
        !st.txindex && st.tip_height == 8);

  uint8_t h[32], hdr[80];
  CHECK_R(gz_chain_block_hash(&ch, 5, h), GZ_CHAIN_OK);
  CHECK(memcmp(h, f->blk[f->active[5]].hash, 32) == 0);
  CHECK_R(gz_chain_block_hash(&ch, 9, h), GZ_CHAIN_NOT_FOUND);
  CHECK_R(gz_chain_block_header(&ch, 5, hdr), GZ_CHAIN_OK);
  CHECK(memcmp(hdr, f->blk[f->active[5]].header, 80) == 0);
  CHECK_R(gz_chain_block_header(&ch, 9, hdr), GZ_CHAIN_NOT_FOUND);

  gz_block_summary bs;
  CHECK_R(gz_chain_block_summary(&ch, 4, &bs), GZ_CHAIN_OK);
  CHECK(bs.tx_count == 2 && memcmp(bs.coinbase_txid, f->tx[f->blk[f->active[4]].txs[0]].txid, 32) == 0 &&
        memcmp(bs.hash, f->blk[f->active[4]].hash, 32) == 0);
  CHECK_R(gz_chain_block_summary(&ch, 0, &bs), GZ_CHAIN_OK); /* the real regtest genesis */
  CHECK(bs.tx_count == 1);

  gz_tx_status s;
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.A].txid, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_CONFIRMED && s.height == 4 && s.claimed_confirmations == 5 &&
        s.tip_height == 8 && memcmp(s.block_hash, f->blk[f->active[4]].hash, 32) == 0);
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.D].txid, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_MEMPOOL && s.height == 0);
  uint8_t nothing[32];
  memset(nothing, 0x5a, 32);
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_UNKNOWN);

  uint8_t raw[1024];
  size_t rl;
  CHECK_R(gz_chain_raw_tx(&ch, f->tx[w.B].txid, raw, sizeof raw, &rl), GZ_CHAIN_OK); /* from its block */
  CHECK(rl == f->tx[w.B].len && memcmp(raw, f->tx[w.B].raw, rl) == 0);
  CHECK_R(gz_chain_raw_tx(&ch, f->tx[w.D].txid, raw, sizeof raw, &rl), GZ_CHAIN_OK); /* mempool */
  CHECK(rl == f->tx[w.D].len);
  CHECK_R(gz_chain_raw_tx(&ch, f->tx[w.B].txid, raw, 10, &rl), GZ_CHAIN_TOO_LARGE);
  CHECK_R(gz_chain_raw_tx(&ch, nothing, raw, sizeof raw, &rl), GZ_CHAIN_NOT_FOUND);

  gz_merkle_proof mp;
  CHECK_R(gz_chain_merkle_proof(&ch, f->tx[w.B].txid, &mp), GZ_CHAIN_OK);
  CHECK(mp.block_height == 5 && mp.pos == 1 && mp.depth == 1);
  CHECK(gz_merkle_verify(f->tx[w.B].txid, &mp, f->blk[f->active[5]].header));
  CHECK_R(gz_chain_merkle_proof(&ch, f->tx[w.D].txid, &mp), GZ_CHAIN_NOT_FOUND);

  gz_confirmation conf;
  CHECK_R(gz_chain_confirm_tx(&ch, GZ_NET_REGTEST, f->tx[w.A].txid, 3, &conf), GZ_CHAIN_OK);
  CHECK(conf.status.state == GZ_TX_CONFIRMED && conf.checked_confirmations == 3);

  gz_chain_output outs[8];
  size_t n;
  bool differs = true;
  CHECK_R(gz_chain_script_outputs(&ch, w.s_aa, 22, outs, 8, &n, &differs), GZ_CHAIN_OK);
  CHECK(!differs && n == 2);
  int fi = memcmp(outs[0].txid, f->tx[w.F].txid, 32) == 0 ? 0 : 1;
  CHECK(memcmp(outs[fi].txid, f->tx[w.F].txid, 32) == 0 && outs[fi].vout == 0 &&
        outs[fi].value == 30000000u && outs[fi].confirmed && outs[fi].height == 7 &&
        memcmp(outs[fi].block_hash, f->blk[f->active[7]].hash, 32) == 0);
  CHECK(memcmp(outs[1 - fi].txid, f->tx[w.D].txid, 32) == 0 && outs[1 - fi].value == 20000000u &&
        !outs[1 - fi].confirmed && outs[1 - fi].height == 0);
  CHECK(memcmp(outs[0].txid, outs[1].txid, 32) < 0); /* sorted */
  CHECK_R(gz_chain_script_outputs(&ch, w.s_aa, 22, outs, 1, &n, NULL), GZ_CHAIN_TOO_LARGE);

  gz_script_history hi;
  CHECK_R(gz_chain_script_history(&ch, w.s_aa, 22, &hi), GZ_CHAIN_OK);
  CHECK(hi.confirmed_txs == 4 && hi.mempool_txs == 2); /* A, B, C, F; D, E */
  uint8_t unused[22];
  fn_script_p2wpkh(0x77, unused);
  CHECK_R(gz_chain_script_history(&ch, unused, 22, &hi), GZ_CHAIN_OK);
  CHECK(hi.confirmed_txs == 0 && hi.mempool_txs == 0);

  gz_outspend os;
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.A].txid, 0, &os), GZ_CHAIN_OK);
  CHECK(os.spent && os.confirmed && os.height == 6 && os.spender_vin == 0 &&
        memcmp(os.spender_txid, f->tx[w.C].txid, 32) == 0 &&
        memcmp(os.block_hash, f->blk[f->active[6]].hash, 32) == 0);
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.B].txid, 0, &os), GZ_CHAIN_OK);
  CHECK(os.spent && !os.confirmed && memcmp(os.spender_txid, f->tx[w.E].txid, 32) == 0 && os.height == 0);
  /* A:1 is spent at 5 by B; block 6, read first, spends A:0 (kills on-spend-vout) */
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.A].txid, 1, &os), GZ_CHAIN_OK);
  CHECK(os.spent && os.confirmed && os.height == 5 && memcmp(os.spender_txid, f->tx[w.B].txid, 32) == 0);
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.F].txid, 0, &os), GZ_CHAIN_OK);
  CHECK(!os.spent && zero(os.spender_txid, 32));
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.A].txid, 5, &os), GZ_CHAIN_OK); /* no such output */
  CHECK(!os.spent);

  gz_fee_estimates fe;
  CHECK_R(gz_chain_fee_estimates(&ch, &fe), GZ_CHAIN_OK);
  CHECK(fe.count >= 1 && fe.entries[0].target == 2 && fe.entries[0].sat_per_kvb == 2000);
  for (size_t i = 1; i < fe.count; i++) CHECK(fe.entries[i - 1].target < fe.entries[i].target);
  uint64_t mm;
  CHECK_R(gz_chain_mempool_min(&ch, &mm), GZ_CHAIN_OK);
  CHECK(mm == 1000);
  CHECK_R(gz_chain_check_network(&ch, GZ_NET_REGTEST), GZ_CHAIN_OK);

  /* Broadcast: a new transaction, then the same again (Core answers its txid
   * again for one already in the mempool), then one it has in a block. */
  uint8_t s1[22];
  fn_script_p2wpkh(0x02, s1);
  fn_out g[1] = {out_to(s1, 2999990000u)};
  int G = spend(f, w.cb[3], 0, g, 1);
  gz_broadcast_result br;
  CHECK_R(gz_chain_broadcast(&ch, f->tx[G].raw, f->tx[G].len, &br), GZ_CHAIN_OK);
  CHECK(br.result == GZ_CHAIN_OK && memcmp(br.txid, f->tx[G].txid, 32) == 0 && !br.already_known);
  CHECK(strcmp(f->last_maxfeerate, "0.01000000") == 0); /* the configured ceiling, 1000 sat/vB */
  CHECK_R(gz_chain_broadcast(&ch, f->tx[G].raw, f->tx[G].len, &br), GZ_CHAIN_OK);
  CHECK_R(gz_chain_broadcast(&ch, f->tx[w.A].raw, f->tx[w.A].len, &br), GZ_CHAIN_OK);
  CHECK(br.already_known && memcmp(br.txid, f->tx[w.A].txid, 32) == 0);
  /* a double spend of A:0 */
  fn_out dbl[1] = {out_to(s1, 99000000u)};
  int X = spend(f, w.A, 0, dbl, 1);
  CHECK_R(gz_chain_broadcast(&ch, f->tx[X].raw, f->tx[X].len, &br), GZ_CHAIN_REJECTED);
  CHECK(br.result == GZ_CHAIN_REJECTED && strstr(br.reason, "missingorspent") != NULL &&
        zero(br.txid, 32) && !br.already_known);

  /* A package */
  fn_out p1[1] = {out_to(s1, 4999990000u)};
  int fresh_cb = f->blk[f->active[8]].txs[0];
  int P = spend(f, fresh_cb, 0, p1, 1);
  fn_out c1[1] = {out_to(s1, 4999980000u)};
  int K = spend(f, P, 0, c1, 1);
  gz_package_result pr;
  CHECK_R(gz_chain_broadcast_package(&ch, f->tx[P].raw, f->tx[P].len, f->tx[K].raw, f->tx[K].len, &pr),
          GZ_CHAIN_OK);
  CHECK(pr.parent.result == GZ_CHAIN_OK && pr.child.result == GZ_CHAIN_OK &&
        memcmp(pr.parent.txid, f->tx[P].txid, 32) == 0 && memcmp(pr.child.txid, f->tx[K].txid, 32) == 0);
  f->package = false;
  CHECK_R(gz_chain_broadcast_package(&ch, f->tx[P].raw, f->tx[P].len, f->tx[K].raw, f->tx[K].len, &pr),
          GZ_CHAIN_UNSUPPORTED);
  CHECK(strcmp(pr.reason, GZ_OWNNODE_NO_PACKAGE) == 0 && strncmp(pr.reason, "package relay unavailable", 25) == 0 &&
        pr.parent.result == GZ_CHAIN_UNSUPPORTED && pr.child.result == GZ_CHAIN_UNSUPPORTED);
  /* and through a whitelist that refuses the method */
  f->package = true;
  fn_on(f, "submitpackage", FN_STATUS, "", 403, 1);
  CHECK_R(gz_chain_broadcast_package(&ch, f->tx[P].raw, f->tx[P].len, f->tx[K].raw, f->tx[K].len, &pr),
          GZ_CHAIN_UNSUPPORTED);
  CHECK(strcmp(pr.reason, GZ_OWNNODE_NO_PACKAGE) == 0);
  fn_clear_scripts(f);

  gz_chain_destroy(&ch);
  fn_free(f);
}

/* ---- a pruned node ----------------------------------------------------------------- */

static void test_pruned(tstate *T) {
  world w;
  build(&w);
  fake_node *f = w.f;
  f->pruned = true;
  f->prune_height = 6; /* blocks 0..5 are gone, headers stay */
  gz_ownnode_config c;
  cfg_default(&c);
  gz_rpc_transport t;
  gz_chain ch = make(f, &c, &t);
  gz_chain_tip tip;
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  CHECK(tip.height == 8);
  gz_ownnode_state st;
  CHECK(gz_ownnode_get_state(&ch, &st) && st.pruned && st.prune_height == 6);

  /* What a pruned node still answers */
  uint8_t hdr[80], h[32];
  CHECK_R(gz_chain_block_header(&ch, 2, hdr), GZ_CHAIN_OK);
  CHECK_R(gz_chain_block_hash(&ch, 2, h), GZ_CHAIN_OK);
  gz_block_summary bs;
  CHECK_R(gz_chain_block_summary(&ch, 7, &bs), GZ_CHAIN_OK);
  CHECK(bs.tx_count == 2);
  gz_tx_status s;
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.F].txid, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_CONFIRMED && s.height == 7);
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.D].txid, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_MEMPOOL);
  gz_chain_output outs[8];
  size_t n;
  CHECK_R(gz_chain_script_outputs(&ch, w.s_aa, 22, outs, 8, &n, NULL), GZ_CHAIN_OK);
  CHECK(n == 2); /* current coins come from the UTXO set, which a pruned node keeps */
  /* a coin made below the prune height and still unspent: listed too */
  uint8_t s1[22];
  fn_script_p2wpkh(0x01, s1);
  CHECK_R(gz_chain_script_outputs(&ch, s1, 22, outs, 8, &n, NULL), GZ_CHAIN_OK);
  bool has_cb3 = false;
  for (size_t i = 0; i < n; i++)
    if (memcmp(outs[i].txid, f->tx[w.cb[3]].txid, 32) == 0) has_cb3 = outs[i].height == 3 && outs[i].confirmed;
  CHECK(has_cb3);
  gz_outspend os;
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.F].txid, 0, &os), GZ_CHAIN_OK);
  CHECK(!os.spent);
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.B].txid, 0, &os), GZ_CHAIN_OK); /* spent in the mempool */
  CHECK(os.spent && !os.confirmed);

  /* History below the prune height: "needs another source", never "not found" */
  unsigned gbk = fn_calls(f, "getblock");
  CHECK_R(gz_chain_block_summary(&ch, 3, &bs), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_PRUNED && zero(&bs, sizeof bs));
  /* the last pruned height and the first kept one; nothing asked for a block
   * the prune height already says is gone (kills on-pruned-early, -below) */
  CHECK_R(gz_chain_block_summary(&ch, 5, &bs), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(fn_calls(f, "getblock") == gbk);
  CHECK_R(gz_chain_block_summary(&ch, 6, &bs), GZ_CHAIN_OK);
  CHECK(fn_calls(f, "getblock") == gbk + 1 && bs.tx_count == 2);
  memset(&s, 0x11, sizeof s);
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.A].txid, &s), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_PRUNED && zero(&s, sizeof s));
  uint8_t nothing[32];
  memset(nothing, 0x5a, 32);
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_NEEDS_OTHER_SOURCE); /* could be below */
  uint8_t raw[1024];
  size_t rl;
  CHECK_R(gz_chain_raw_tx(&ch, f->tx[w.A].txid, raw, sizeof raw, &rl), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  gz_merkle_proof mp;
  CHECK_R(gz_chain_merkle_proof(&ch, f->tx[w.B].txid, &mp), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.A].txid, 0, &os), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(!os.spent);
  gz_script_history hi;
  CHECK_R(gz_chain_script_history(&ch, w.s_aa, 22, &hi), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(hi.confirmed_txs == 0);
  gz_confirmation conf;
  CHECK_R(gz_chain_confirm_tx(&ch, GZ_NET_REGTEST, f->tx[w.A].txid, 1, &conf), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(conf.status.state == GZ_TX_UNKNOWN && conf.checked_confirmations == 0);
  /* the comparing backend's verdicts: no reply */
  CHECK(strcmp(gz_chain_result_name(GZ_CHAIN_NEEDS_OTHER_SOURCE), "needs-other-source") == 0);
  gz_chain_destroy(&ch);

  /* A wallet born at or above the prune height needs nothing older: the
   * same questions are answered in full. */
  c.history_floor = 6;
  ch = make(f, &c, &t);
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_UNKNOWN);
  CHECK_R(gz_chain_script_history(&ch, w.s_aa, 22, &hi), GZ_CHAIN_OK);
  CHECK(hi.confirmed_txs == 1 && hi.mempool_txs == 1); /* F; D (E spends B:0, made below the floor) */
  CHECK_R(gz_chain_raw_tx(&ch, nothing, raw, sizeof raw, &rl), GZ_CHAIN_NOT_FOUND);
  gz_chain_destroy(&ch);

  /* The node prunes a block between two looks (it says so in its error). */
  c.history_floor = 0;
  f->prune_height = 0;
  f->pruned = false;
  ch = make(f, &c, &t);
  fn_on(f, "getblock", FN_ERROR, "Block not available (pruned data)", -1, 1);
  CHECK_R(gz_chain_block_summary(&ch, 7, &bs), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_PRUNED);
  CHECK(gz_ownnode_get_state(&ch, &st) && strstr(st.reason, "pruned") != NULL);
  gz_chain_destroy(&ch);
  fn_free(f);
}

/* ---- a node on the wrong network --------------------------------------------------------- */

static void test_wrong_network(tstate *T) {
  world w;
  build(&w);
  fake_node *f = w.f;
  gz_ownnode_config c;
  cfg_default(&c);
  gz_rpc_transport t;
  /* the main network */
  snprintf(f->chain, sizeof f->chain, "main");
  gz_chain ch = make(f, &c, &t);
  gz_chain_tip tip;
  memset(&tip, 0x22, sizeof tip);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_WRONG_NETWORK);
  CHECK(zero(&tip, sizeof tip) && why_of(&ch) == GZ_OWNNODE_WHY_MAINNET);
  unsigned before = f->requests;
  gz_broadcast_result br;
  CHECK_R(gz_chain_broadcast(&ch, f->tx[w.A].raw, f->tx[w.A].len, &br), GZ_CHAIN_WRONG_NETWORK);
  gz_package_result pr;
  CHECK_R(gz_chain_broadcast_package(&ch, f->tx[w.A].raw, f->tx[w.A].len, f->tx[w.B].raw, f->tx[w.B].len, &pr),
          GZ_CHAIN_WRONG_NETWORK);
  gz_tx_status s;
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.A].txid, &s), GZ_CHAIN_WRONG_NETWORK);
  CHECK(f->requests == before && fn_calls(f, "sendrawtransaction") == 0 &&
        fn_calls(f, "submitpackage") == 0); /* sticky: nothing more is asked */
  /* even if it later says regtest */
  snprintf(f->chain, sizeof f->chain, "regtest");
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_WRONG_NETWORK);
  gz_chain_destroy(&ch);

  /* another test network */
  snprintf(f->chain, sizeof f->chain, "signet");
  ch = make(f, &c, &t);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_WRONG_NETWORK);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_CHAIN);
  gz_chain_destroy(&ch);

  /* the right name, another block 0 */
  snprintf(f->chain, sizeof f->chain, "regtest");
  ch = make(f, &c, &t);
  fn_on(f, "getblockhash", FN_RESULT, "\"0000000000000000000000000000000000000000000000000000000000000001\"", 0, 1);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_WRONG_NETWORK);
  fn_clear_scripts(f);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_WRONG_NETWORK);
  gz_chain_destroy(&ch);

  /* switched to the main network after a good connection */
  ch = make(f, &c, &t);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  snprintf(f->chain, sizeof f->chain, "main");
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_WRONG_NETWORK);
  before = fn_calls(f, "sendrawtransaction");
  CHECK_R(gz_chain_broadcast(&ch, f->tx[w.A].raw, f->tx[w.A].len, &br), GZ_CHAIN_WRONG_NETWORK);
  CHECK(fn_calls(f, "sendrawtransaction") == before);
  gz_chain_destroy(&ch);

  /* an old node, then a syncing one */
  snprintf(f->chain, sizeof f->chain, "regtest");
  f->version = 270100;
  ch = make(f, &c, &t);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_UNSUPPORTED);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_OLD_NODE);
  f->version = 290200;
  f->ibd = true;
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_UNREACHABLE);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_SYNCING && zero(&tip, sizeof tip));
  f->ibd = false;
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  /* warming up */
  gz_chain_destroy(&ch);
  ch = make(f, &c, &t);
  fn_on(f, "getnetworkinfo", FN_ERROR, "Loading block index...", -28, 1);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_UNREACHABLE);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_SYNCING);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  gz_chain_destroy(&ch);
  fn_free(f);
}

/* ---- credentials -------------------------------------------------------------------------- */

static bool contains(const void *hay, size_t n, const char *needle) {
  return memmem(hay, n, needle, strlen(needle)) != NULL;
}

static void test_credentials(tstate *T) {
  world w;
  build(&w);
  fake_node *f = w.f;
  gz_ownnode_config c;
  cfg_default(&c);
  c.rpc_password = "wrong-secret-xyz";
  gz_rpc_transport t;
  gz_chain ch = make(f, &c, &t);
  gz_chain_tip tip;
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_REJECTED);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_AUTH && f->requests == 1); /* not retried */
  gz_ownnode_state st;
  CHECK(gz_ownnode_get_state(&ch, &st) && !contains(&st, sizeof st, "wrong-secret-xyz"));
  gz_chain_info info;
  CHECK(gz_chain_describe(&ch, &info) && !contains(&info, sizeof info, "wrong-secret-xyz") &&
        !contains(&info, sizeof info, "u:"));
  gz_chain_destroy(&ch);

  /* a cookie file, rewritten when the node restarts (closed to others, as Bitcoin Core writes it) */
  mode_t old_mask = umask(077);
  char dir[] = "/tmp/gz-ownnode-XXXXXX";
  CHECK(mkdtemp(dir) != NULL);
  char path[256];
  snprintf(path, sizeof path, "%s/.cookie", dir);
  FILE *fp = fopen(path, "w");
  fputs("__cookie__:aaaa\n", fp);
  fclose(fp);
  snprintf(f->auth, sizeof f->auth, "Basic X19jb29raWVfXzphYWFh"); /* __cookie__:aaaa */
  cfg_default(&c);
  c.rpc_user = c.rpc_password = NULL;
  c.cookie_path = path;
  ch = make(f, &c, &t);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  /* restart: new cookie */
  fp = fopen(path, "w");
  fputs("__cookie__:bbbb", fp);
  fclose(fp);
  snprintf(f->auth, sizeof f->auth, "Basic X19jb29raWVfXzpiYmJi"); /* __cookie__:bbbb */
  unsigned ni = fn_calls(f, "getnetworkinfo");
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  CHECK(strcmp(f->last_auth, f->auth) == 0);
  /* a new cookie is a node that started again: the next call checks it from the start (version, chain, block 0)
   * (kills on-401-reconnect) */
  CHECK(fn_calls(f, "getnetworkinfo") == ni);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  CHECK(fn_calls(f, "getnetworkinfo") == ni + 1);
  /* a cookie the node does not take, even after reading it again */
  snprintf(f->auth, sizeof f->auth, "Basic other");
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_REJECTED);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_AUTH);
  /* the file gone (the node stopped) */
  unlink(path);
  gz_chain_destroy(&ch);
  ch = make(f, &c, &t);
  unsigned before = f->requests;
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_UNREACHABLE);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_CREDENTIAL && f->requests == before);
  /* a cookie file that is no cookie */
  fp = fopen(path, "w");
  fputs("nocolonhere", fp); /* printable, but no user:password (kills on-cookie-colon) */
  fclose(fp);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_UNREACHABLE);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_CREDENTIAL && f->requests == before);
  /* fix round 2 (review c M2): the backend's own read checks the descriptor: a cookie others may read is
   * refused, and so is a link in its place. Kills on-cookie-mode, on-cookie-nofollow. */
  unlink(path);
  fp = fopen(path, "w");
  fputs("__cookie__:aaaa\n", fp);
  fclose(fp);
  snprintf(f->auth, sizeof f->auth, "Basic X19jb29raWVfXzphYWFh");
  CHECK(chmod(path, 0644) == 0);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_UNREACHABLE);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_CREDENTIAL && f->requests == before);
  CHECK(chmod(path, 0600) == 0);
  char other[300];
  snprintf(other, sizeof other, "%s/other", dir);
  CHECK(rename(path, other) == 0);
  CHECK(symlink(other, path) == 0);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_UNREACHABLE);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_CREDENTIAL && f->requests == before);
  unlink(path);
  unlink(other);
  gz_chain_destroy(&ch);
  rmdir(dir);
  umask(old_mask);
  fn_free(f);
}

/* Fix round 2 (review c M2): the program's checked read (gz_source_read_credential) is the backend's read_cookie,
 * so the file is checked at the first use AND at the read after a 401. The cookie is swapped for a link between
 * the first use and the node's restart: the read again refuses it, and its content is never sent. */
typedef struct {
  char path[300];
  const char *roots[1];
  unsigned reads;
} cookie_rules;
static bool checked_cookie(void *ctx, char *out, size_t cap, size_t *len) {
  cookie_rules *k = ctx;
  k->reads++;
  return gz_source_read_credential(k->path, true, k->roots, 1, out, cap, len, NULL, 0) == GZ_CHAIN_OK;
}

#define COOKIE_A "__cookie__:" "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define COOKIE_B "__cookie__:" "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"

static void auth_of(char out[200], const char *line) {
  unsigned char enc[200];
  int n = EVP_EncodeBlock(enc, (const unsigned char *)line, (int)strlen(line));
  snprintf(out, 200, "Basic %.*s", n, (const char *)enc);
}

static void test_cookie_checked_reread(tstate *T) {
  world w;
  build(&w);
  fake_node *f = w.f;
  gz_ownnode_config c;
  gz_chain ch;
  gz_chain_tip tip;
  gz_rpc_transport t;
  cookie_rules k;
  char dir[] = "/tmp/gz-ownnode-XXXXXX", other[300];
  mode_t old_mask = umask(077);
  memset(&k, 0, sizeof k);
  CHECK(mkdtemp(dir) != NULL);
  k.roots[0] = dir;
  snprintf(k.path, sizeof k.path, "%s/.cookie", dir);
  snprintf(other, sizeof other, "%s/elsewhere", dir);
  FILE *fp = fopen(k.path, "w");
  fputs(COOKIE_A "\n", fp);
  fclose(fp);
  auth_of(f->auth, COOKIE_A);
  cfg_default(&c);
  c.rpc_user = c.rpc_password = NULL;
  c.cookie_path = k.path;
  c.read_cookie = checked_cookie;
  c.read_cookie_ctx = &k;
  ch = make(f, &c, &t);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  CHECK(k.reads == 1);
  /* the node restarts with cookie B, and the cookie path is now a link to a file holding B: the 401's read again
   * goes through the checks and refuses the link; B is never sent */
  fp = fopen(other, "w");
  fputs(COOKIE_B "\n", fp);
  fclose(fp);
  CHECK(unlink(k.path) == 0 && symlink(other, k.path) == 0);
  auth_of(f->auth, COOKIE_B);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_UNREACHABLE);
  CHECK(k.reads == 2 && why_of(&ch) == GZ_OWNNODE_WHY_CREDENTIAL);
  CHECK(strcmp(f->last_auth, f->auth) != 0);
  /* the real file back in place: read through the checks, and taken */
  CHECK(unlink(k.path) == 0 && rename(other, k.path) == 0);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  CHECK(k.reads == 3 && strcmp(f->last_auth, f->auth) == 0);
  /* a cookie file others may read: refused at the read again too */
  CHECK(chmod(k.path, 0640) == 0);
  auth_of(f->auth, COOKIE_A);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_UNREACHABLE);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_CREDENTIAL);
  gz_chain_destroy(&ch);
  unlink(k.path);
  rmdir(dir);
  umask(old_mask);
  fn_free(f);
}

/* ---- a stall, a refused connection ----------------------------------------------------------- */

static void test_stall(tstate *T) {
  world w;
  build(&w);
  fake_node *f = w.f;
  gz_ownnode_config c;
  cfg_default(&c);
  c.max_attempts = 3;
  gz_rpc_transport t;
  gz_chain ch = make(f, &c, &t);
  gz_chain_tip tip;
  fn_on(f, "", FN_STALL, NULL, 0, -1);
  uint64_t t0 = f->now_ms;
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_UNREACHABLE);
  CHECK(f->requests == 3 && f->now_ms - t0 == 3 * 1000 + 100 + 200); /* three limits, two waits */
  fn_clear_scripts(f);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  /* a broadcast that stalls is never sent again */
  uint8_t s1[22];
  fn_script_p2wpkh(0x02, s1);
  fn_out g[1] = {out_to(s1, 2999990000u)};
  int G = spend(f, w.cb[3], 0, g, 1);
  fn_on(f, "sendrawtransaction", FN_STALL, NULL, 0, -1);
  gz_broadcast_result br;
  CHECK_R(gz_chain_broadcast(&ch, f->tx[G].raw, f->tx[G].len, &br), GZ_CHAIN_UNREACHABLE);
  CHECK(fn_calls(f, "sendrawtransaction") == 1 && br.result == GZ_CHAIN_UNREACHABLE && zero(br.txid, 32));
  gz_package_result pr;
  fn_on(f, "submitpackage", FN_STALL, NULL, 0, -1);
  CHECK_R(gz_chain_broadcast_package(&ch, f->tx[G].raw, f->tx[G].len, f->tx[w.D].raw, f->tx[w.D].len, &pr),
          GZ_CHAIN_UNREACHABLE);
  CHECK(fn_calls(f, "submitpackage") == 1);
  fn_clear_scripts(f);
  /* a refused connection: nothing was sent, so even a broadcast is tried again */
  fn_on(f, "sendrawtransaction", FN_REFUSE, NULL, 0, 1);
  CHECK_R(gz_chain_broadcast(&ch, f->tx[G].raw, f->tx[G].len, &br), GZ_CHAIN_OK);
  CHECK(fn_calls(f, "sendrawtransaction") == 3);
  /* a node that is down */
  fn_on(f, "", FN_REFUSE, NULL, 0, -1);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_UNREACHABLE);
  fn_clear_scripts(f);
  /* a stalled UTXO scan gets its own, longer limit and is not repeated */
  fn_on(f, "scantxoutset", FN_STALL, NULL, 0, -1);
  gz_chain_output outs[4];
  size_t n;
  unsigned sc = fn_calls(f, "scantxoutset");
  CHECK_R(gz_chain_script_outputs(&ch, w.s_aa, 22, outs, 4, &n, NULL), GZ_CHAIN_UNREACHABLE);
  CHECK(f->last_timeout_ms == c.scan_timeout_ms && fn_calls(f, "scantxoutset") - sc == 3);
  fn_clear_scripts(f);
  /* another scan already running on the node */
  fn_on(f, "scantxoutset", FN_ERROR, "Scan already in progress, use action \\\"abort\\\" or \\\"status\\\"", -8, 1);
  CHECK_R(gz_chain_script_outputs(&ch, w.s_aa, 22, outs, 4, &n, NULL), GZ_CHAIN_UNREACHABLE);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_BUSY);
  /* a node that does not allow scantxoutset */
  fn_on(f, "scantxoutset", FN_STATUS, "", 403, 1);
  CHECK_R(gz_chain_script_outputs(&ch, w.s_aa, 22, outs, 4, &n, NULL), GZ_CHAIN_UNSUPPORTED);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_NOT_ALLOWED);
  gz_chain_destroy(&ch);
  fn_free(f);
}

/* ---- oversize replies --------------------------------------------------------------------------- */

static void test_oversize(tstate *T) {
  world w;
  build(&w);
  fake_node *f = w.f;
  gz_ownnode_config c;
  cfg_default(&c);
  gz_rpc_transport t;
  gz_chain ch = make(f, &c, &t);
  gz_chain_tip tip;
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  fn_on(f, "getblockchaininfo", FN_OVERSIZE, NULL, 0, 1);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_TOO_LARGE);
  CHECK(zero(&tip, sizeof tip));
  /* a hash reply longer than its cap */
  char big[600];
  memset(big, 'a', sizeof big);
  big[0] = '"';
  big[sizeof big - 2] = '"';
  big[sizeof big - 1] = '\0';
  fn_on(f, "getblockhash", FN_RESULT, big, 0, 1);
  uint8_t h[32];
  CHECK_R(gz_chain_block_hash(&ch, 3, h), GZ_CHAIN_TOO_LARGE);
  CHECK(zero(h, 32));
  /* a mempool larger than allowed */
  gz_chain_destroy(&ch);
  c.max_mempool_txs = 1;
  ch = make(f, &c, &t);
  gz_chain_output outs[4];
  size_t n;
  CHECK_R(gz_chain_script_outputs(&ch, w.s_aa, 22, outs, 4, &n, NULL), GZ_CHAIN_TOO_LARGE);
  /* more coins than the caller has room for */
  c.max_mempool_txs = 0;
  gz_chain_destroy(&ch);
  ch = make(f, &c, &t);
  uint8_t s1[22];
  fn_script_p2wpkh(0x01, s1);
  CHECK_R(gz_chain_script_outputs(&ch, s1, 22, outs, 2, &n, NULL), GZ_CHAIN_TOO_LARGE);
  /* a raw transaction longer than the room */
  uint8_t raw[16];
  size_t rl;
  CHECK_R(gz_chain_raw_tx(&ch, f->tx[w.D].txid, raw, sizeof raw, &rl), GZ_CHAIN_TOO_LARGE);
  gz_chain_destroy(&ch);
  fn_free(f);
}

/* ---- malformed replies ---------------------------------------------------------------------------- */

typedef struct bad_case {
  const char *method;
  fn_kind kind;
  const char *text;
  long status;
  gz_chain_result want;
} bad_case;

static void test_malformed(tstate *T) {
  world w;
  build(&w);
  fake_node *f = w.f;
  char hdr_bad_hash[200], hdr_bad_pow[200], wrong_txid[100];
  /* a header that is not the block's: block 4's header for block 5's hash */
  snprintf(hdr_bad_hash, sizeof hdr_bad_hash, "\"");
  for (int i = 0; i < 80; i++) snprintf(hdr_bad_hash + 1 + 2 * i, 3, "%02x", f->blk[f->active[4]].header[i]);
  strcat(hdr_bad_hash, "\"");
  /* the tip's header with bits made impossible (too easy for regtest: 0x2100ffff) */
  uint8_t hb[80];
  memcpy(hb, f->blk[f->active[8]].header, 80);
  hb[72] = 0xff; hb[73] = 0xff; hb[74] = 0x00; hb[75] = 0x21;
  snprintf(hdr_bad_pow, sizeof hdr_bad_pow, "\"");
  for (int i = 0; i < 80; i++) snprintf(hdr_bad_pow + 1 + 2 * i, 3, "%02x", hb[i]);
  strcat(hdr_bad_pow, "\"");
  char hx[65];
  gz_hash_to_hex(f->tx[w.B].txid, hx);
  snprintf(wrong_txid, sizeof wrong_txid, "\"%s\"", hx);
  const bad_case cases[] = {
      /* the envelope */
      {"getblockchaininfo", FN_TEXT, "", 0, GZ_CHAIN_MALFORMED},
      {"getblockchaininfo", FN_TEXT, "not json", 0, GZ_CHAIN_MALFORMED},
      {"getblockchaininfo", FN_TEXT, "{\"result\":{},\"error\":null,\"id\":1}", 0, GZ_CHAIN_MALFORMED},
      {"getblockchaininfo", FN_TEXT, "{\"jsonrpc\":\"2.0\",\"result\":{},\"id\":999999}", 0, GZ_CHAIN_MALFORMED},
      {"getblockchaininfo", FN_STATUS, "{}", 500, GZ_CHAIN_MALFORMED},
      {"getblockchaininfo", FN_STATUS, "", 404, GZ_CHAIN_MALFORMED},
      {"getblockchaininfo", FN_STATUS, "", 302, GZ_CHAIN_MALFORMED},
      /* the chain state */
      {"getblockchaininfo", FN_RESULT, "{}", 0, GZ_CHAIN_MALFORMED},
      {"getblockchaininfo", FN_RESULT, "[]", 0, GZ_CHAIN_MALFORMED},
      {"getblockchaininfo", FN_RESULT, "{\"chain\":\"regtest\",\"blocks\":-1,\"headers\":1,\"bestblockhash\":\"00\",\"initialblockdownload\":false,\"pruned\":false}", 0, GZ_CHAIN_MALFORMED},
      {"getblockchaininfo", FN_RESULT, "{\"chain\":\"regtest\",\"chain\":\"regtest\",\"blocks\":1,\"headers\":1,\"bestblockhash\":\"0f9188f13cb7b2c71f2a335e3a4fc328bf5beb436012afca590b1a11466e2206\",\"initialblockdownload\":false,\"pruned\":false}", 0, GZ_CHAIN_MALFORMED},
      {"getblockchaininfo", FN_RESULT, "{\"chain\":\"regtest\",\"blocks\":1,\"headers\":1,\"bestblockhash\":\"0F9188F13CB7B2C71F2A335E3A4FC328BF5BEB436012AFCA590B1A11466E2206\",\"initialblockdownload\":false,\"pruned\":false}", 0, GZ_CHAIN_MALFORMED},
      {"getblockchaininfo", FN_RESULT, "{\"chain\":\"regtest\",\"blocks\":1,\"headers\":1,\"bestblockhash\":\"0f9188f13cb7b2c71f2a335e3a4fc328bf5beb436012afca590b1a11466e2206\",\"initialblockdownload\":\"no\",\"pruned\":false}", 0, GZ_CHAIN_MALFORMED},
      {"getblockchaininfo", FN_RESULT, "{\"chain\":\"regtest\",\"blocks\":1,\"headers\":1,\"bestblockhash\":\"0f9188f13cb7b2c71f2a335e3a4fc328bf5beb436012afca590b1a11466e2206\",\"initialblockdownload\":false,\"pruned\":true}", 0, GZ_CHAIN_MALFORMED},
      {"getblockchaininfo", FN_RESULT, "{\"chain\":\"regtest\",\"blocks\":1,\"headers\":1,\"bestblockhash\":\"0f9188f13cb7b2c71f2a335e3a4fc328bf5beb436012afca590b1a11466e2206\",\"initialblockdownload\":false,\"pruned\":false,\"pruneheight\":3}", 0, GZ_CHAIN_MALFORMED},
      {"getblockchaininfo", FN_RESULT, "{\"chain\":\"regtest\",\"blocks\":1,\"headers\":1,\"bestblockhash\":\"0f9188f13cb7b2c71f2a335e3a4fc328bf5beb436012afca590b1a11466e2206\",\"initialblockdownload\":false,\"pruned\":true,\"pruneheight\":9}", 0, GZ_CHAIN_MALFORMED},
      {"getblockchaininfo", FN_TEXT, "{\"jsonrpc\":\"2.0\",\"result\":{\"chain\":\"r\xc3\xa9gtest\"},\"id\":2}", 0, GZ_CHAIN_MALFORMED},
      /* headers */
      {"getblockheader", FN_RESULT, "\"00\"", 0, GZ_CHAIN_MALFORMED},
      {"getblockheader", FN_RESULT, hdr_bad_hash, 0, GZ_CHAIN_BAD_PROOF},
      {"getblockheader", FN_RESULT, hdr_bad_pow, 0, GZ_CHAIN_BAD_PROOF},
      {"getblockheader", FN_RESULT, "null", 0, GZ_CHAIN_MALFORMED},
      {"getblockheader", FN_ERROR, "Block not found", -5, GZ_CHAIN_MALFORMED},
  };
  gz_ownnode_config c;
  cfg_default(&c);
  gz_rpc_transport t;
  for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
    gz_chain ch = make(f, &c, &t);
    gz_chain_tip tip;
    CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK); /* connected first */
    fn_on(f, cases[i].method, cases[i].kind, cases[i].text, cases[i].status, 1);
    memset(&tip, 0x33, sizeof tip);
    gz_chain_result r = gz_chain_tip_get(&ch, &tip);
    T->checks++;
    if (r != cases[i].want || !zero(&tip, sizeof tip)) {
      T->failed++;
      fprintf(stderr, "  malformed case %zu (%s): %s\n", i, cases[i].method, gz_chain_result_name(r));
    }
    fn_clear_scripts(f);
    gz_chain_destroy(&ch);
  }

  /* per call */
  gz_chain ch = make(f, &c, &t);
  gz_chain_tip tip;
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  uint8_t h[32];
  fn_on(f, "getblockhash", FN_RESULT, "\"zz\"", 0, 1);
  CHECK_R(gz_chain_block_hash(&ch, 1, h), GZ_CHAIN_MALFORMED);
  fn_on(f, "getblockhash", FN_RESULT, "123", 0, 1);
  CHECK_R(gz_chain_block_hash(&ch, 1, h), GZ_CHAIN_MALFORMED);
  fn_on(f, "getblockhash", FN_ERROR, "boom", -1, 1);
  CHECK_R(gz_chain_block_hash(&ch, 1, h), GZ_CHAIN_MALFORMED);
  CHECK(zero(h, 32));
  fn_clear_scripts(f);
  /* a block that is not the header's, one whose Merkle root is wrong, one cut short */
  gz_block_summary bs;
  {
    const fn_block *b5 = &f->blk[f->active[5]], *b6 = &f->blk[f->active[6]];
    char *other = malloc(4096), *rootbad = malloc(4096), *cut = malloc(4096);
    size_t k = 0;
    other[k++] = '"';
    for (int i = 0; i < 80; i++) k += (size_t)sprintf(other + k, "%02x", b6->header[i]);
    k += (size_t)sprintf(other + k, "%02x", (unsigned)b6->n_tx);
    for (size_t j = 0; j < b6->n_tx; j++)
      for (size_t i = 0; i < f->tx[b6->txs[j]].len; i++) k += (size_t)sprintf(other + k, "%02x", f->tx[b6->txs[j]].raw[i]);
    other[k++] = '"';
    other[k] = 0;
    /* block 5's header, block 6's transactions: the root does not match */
    k = 0;
    rootbad[k++] = '"';
    for (int i = 0; i < 80; i++) k += (size_t)sprintf(rootbad + k, "%02x", b5->header[i]);
    k += (size_t)sprintf(rootbad + k, "%02x", (unsigned)b6->n_tx);
    for (size_t j = 0; j < b6->n_tx; j++)
      for (size_t i = 0; i < f->tx[b6->txs[j]].len; i++) k += (size_t)sprintf(rootbad + k, "%02x", f->tx[b6->txs[j]].raw[i]);
    rootbad[k++] = '"';
    rootbad[k] = 0;
    memcpy(cut, rootbad, 200);
    cut[200] = '"';
    cut[201] = 0;
    fn_on(f, "getblock", FN_RESULT, other, 0, 1);
    CHECK_R(gz_chain_block_summary(&ch, 5, &bs), GZ_CHAIN_BAD_PROOF);
    fn_on(f, "getblock", FN_RESULT, rootbad, 0, 1);
    CHECK_R(gz_chain_block_summary(&ch, 5, &bs), GZ_CHAIN_BAD_PROOF);
    fn_on(f, "getblock", FN_RESULT, cut, 0, 1);
    CHECK_R(gz_chain_block_summary(&ch, 5, &bs), GZ_CHAIN_MALFORMED);
    fn_on(f, "getblock", FN_ERROR, "Block not found on disk", -1, 1);
    CHECK_R(gz_chain_block_summary(&ch, 5, &bs), GZ_CHAIN_MALFORMED); /* not pruned: no excuse */
    CHECK(zero(&bs, sizeof bs));
    free(other);
    free(rootbad);
    free(cut);
  }
  fn_clear_scripts(f);
  /* scans */
  gz_chain_output outs[8];
  size_t n;
  char aa[45];
  for (int i = 0; i < 22; i++) sprintf(aa + 2 * i, "%02x", w.s_aa[i]);
  char scan[2048];
  const char *best = "0f9188f13cb7b2c71f2a335e3a4fc328bf5beb436012afca590b1a11466e2206";
  struct {
    const char *entry;
    int height;
    const char *success;
  } sc[] = {
      {"{\"txid\":\"%s\",\"vout\":0,\"scriptPubKey\":\"0014bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\",\"amount\":0.30000000,\"height\":7}", 8, "true"}, /* another script */
      {"{\"txid\":\"%s\",\"vout\":0,\"scriptPubKey\":\"%s\",\"amount\":0.30000000,\"height\":7}", 6, "true"}, /* above the scan */
      {"{\"txid\":\"%s\",\"vout\":0,\"scriptPubKey\":\"%s\",\"amount\":0.300000001,\"height\":7}", 8, "true"}, /* 9 decimals */
      {"{\"txid\":\"%s\",\"vout\":0,\"scriptPubKey\":\"%s\",\"amount\":-0.3,\"height\":7}", 8, "true"},
      {"{\"txid\":\"%s\",\"vout\":0,\"scriptPubKey\":\"%s\",\"amount\":21000000.00000001,\"height\":7}", 8, "true"},
      {"{\"txid\":\"%s\",\"vout\":0,\"scriptPubKey\":\"%s\",\"amount\":3e-1,\"height\":7}", 8, "true"},
      {"{\"txid\":\"%s\",\"vout\":0,\"scriptPubKey\":\"%s\",\"amount\":0.3,\"height\":7}", 8, "false"},
      {"{\"txid\":\"%s\",\"vout\":0,\"scriptPubKey\":\"%s\",\"height\":7}", 8, "true"},
  };
  char fx[65];
  gz_hash_to_hex(f->tx[w.F].txid, fx);
  for (size_t i = 0; i < sizeof sc / sizeof sc[0]; i++) {
    char entry[512];
    snprintf(entry, sizeof entry, sc[i].entry, fx, aa);
    snprintf(scan, sizeof scan, "{\"success\":%s,\"txouts\":1,\"height\":%d,\"bestblock\":\"%s\",\"unspents\":[%s],\"total_amount\":0.3}",
             sc[i].success, sc[i].height, best, entry);
    fn_on(f, "scantxoutset", FN_RESULT, scan, 0, 1);
    memset(outs, 0x44, sizeof outs);
    n = 99;
    gz_chain_result r = gz_chain_script_outputs(&ch, w.s_aa, 22, outs, 8, &n, NULL);
    T->checks++;
    if (r != GZ_CHAIN_MALFORMED || n != 0) {
      T->failed++;
      fprintf(stderr, "  scan case %zu: %s\n", i, gz_chain_result_name(r));
    }
    fn_clear_scripts(f);
  }
  /* the same outpoint twice */
  char e1[512];
  snprintf(e1, sizeof e1, "{\"txid\":\"%s\",\"vout\":0,\"scriptPubKey\":\"%s\",\"amount\":0.30000000,\"height\":7}", fx, aa);
  snprintf(scan, sizeof scan, "{\"success\":true,\"height\":8,\"bestblock\":\"%s\",\"unspents\":[%s,%s]}", best, e1, e1);
  fn_on(f, "scantxoutset", FN_RESULT, scan, 0, 1);
  CHECK_R(gz_chain_script_outputs(&ch, w.s_aa, 22, outs, 8, &n, NULL), GZ_CHAIN_MALFORMED);
  /* a block hash that is not the coin's height's on the chain (a reorganisation mid-scan):
   * asked again; said on every try under one unchanged tip, the node is malformed. The
   * scan names the real tip, so only the coin's block is wrong. */
  char tiphex[65];
  gz_hash_to_hex(f->blk[f->active[f->tip]].hash, tiphex);
  snprintf(e1, sizeof e1, "{\"txid\":\"%s\",\"vout\":0,\"scriptPubKey\":\"%s\",\"amount\":0.30000000,\"height\":7,\"blockhash\":\"%s\"}", fx, aa, best);
  snprintf(scan, sizeof scan, "{\"success\":true,\"height\":%u,\"bestblock\":\"%s\",\"unspents\":[%s]}", (unsigned)f->tip, tiphex, e1);
  fn_on(f, "scantxoutset", FN_RESULT, scan, 0, -1);
  n = 99;
  CHECK_R(gz_chain_script_outputs(&ch, w.s_aa, 22, outs, 8, &n, NULL), GZ_CHAIN_MALFORMED);
  CHECK(n == 0);
  fn_clear_scripts(f);
  /* said once: the next try's scan is believed, the claim never */
  fn_on(f, "scantxoutset", FN_RESULT, scan, 0, 1);
  unsigned scans = fn_calls(f, "scantxoutset");
  CHECK_R(gz_chain_script_outputs(&ch, w.s_aa, 22, outs, 8, &n, NULL), GZ_CHAIN_OK);
  CHECK(fn_calls(f, "scantxoutset") == scans + 2);
  CHECK(n == 2 && outs[0].confirmed != outs[1].confirmed);
  for (size_t i = 0; i < n; i++)
    if (outs[i].confirmed)
      CHECK(memcmp(outs[i].txid, f->tx[w.F].txid, 32) == 0 && outs[i].height == 7 &&
            memcmp(outs[i].block_hash, f->blk[f->active[7]].hash, 32) == 0);
  fn_clear_scripts(f);

  /* transactions: bytes that are another transaction's */
  uint8_t raw[1024];
  size_t rl;
  char other_raw[2100];
  other_raw[0] = '"';
  for (size_t i = 0; i < f->tx[w.E].len; i++) sprintf(other_raw + 1 + 2 * i, "%02x", f->tx[w.E].raw[i]);
  strcat(other_raw, "\"");
  fn_on(f, "getrawtransaction", FN_RESULT, other_raw, 0, 1);
  CHECK_R(gz_chain_raw_tx(&ch, f->tx[w.D].txid, raw, sizeof raw, &rl), GZ_CHAIN_MALFORMED);
  CHECK(zero(raw, 64));
  fn_clear_scripts(f);
  /* a broadcast answered with another txid */
  uint8_t s1[22];
  fn_script_p2wpkh(0x02, s1);
  fn_out g[1] = {out_to(s1, 2999990000u)};
  int G = spend(f, w.cb[3], 0, g, 1);
  fn_on(f, "sendrawtransaction", FN_RESULT, wrong_txid, 0, 1);
  gz_broadcast_result br;
  CHECK_R(gz_chain_broadcast(&ch, f->tx[G].raw, f->tx[G].len, &br), GZ_CHAIN_MALFORMED);
  CHECK(zero(br.txid, 32));
  /* "already known" that the node then does not show */
  fn_on(f, "sendrawtransaction", FN_ERROR, "txn-already-known", -27, 1);
  CHECK_R(gz_chain_broadcast(&ch, f->tx[G].raw, f->tx[G].len, &br), GZ_CHAIN_REJECTED);
  CHECK(!br.already_known && strcmp(br.reason, "txn-already-known") == 0);
  fn_clear_scripts(f);
  /* a package answer about a transaction that was not sent, and with a wrong txid */
  fn_out p1[1] = {out_to(s1, 4999990000u)};
  int P = spend(f, f->blk[f->active[8]].txs[0], 0, p1, 1);
  fn_out c1[1] = {out_to(s1, 4999980000u)};
  int K = spend(f, P, 0, c1, 1);
  gz_package_result pr;
  char pk[1024], ph[65], kh[65];
  gz_hash_to_hex(f->tx[P].txid, ph);
  gz_hash_to_hex(f->tx[K].txid, kh);
  snprintf(pk, sizeof pk, "{\"package_msg\":\"success\",\"tx-results\":{\"%s\":{\"txid\":\"%s\"},\"%s\":{\"txid\":\"%s\"}}}", ph, ph, hx, hx);
  fn_on(f, "submitpackage", FN_RESULT, pk, 0, 1);
  CHECK_R(gz_chain_broadcast_package(&ch, f->tx[P].raw, f->tx[P].len, f->tx[K].raw, f->tx[K].len, &pr), GZ_CHAIN_MALFORMED);
  snprintf(pk, sizeof pk, "{\"package_msg\":\"success\",\"tx-results\":{\"%s\":{\"txid\":\"%s\"}}}", ph, kh);
  fn_on(f, "submitpackage", FN_RESULT, pk, 0, 1);
  CHECK_R(gz_chain_broadcast_package(&ch, f->tx[P].raw, f->tx[P].len, f->tx[K].raw, f->tx[K].len, &pr), GZ_CHAIN_MALFORMED);
  /* a refusal of one side, with the node's words */
  snprintf(pk, sizeof pk, "{\"package_msg\":\"transaction failed\",\"tx-results\":{\"%s\":{\"txid\":\"%s\"},\"%s\":{\"txid\":\"%s\",\"error\":\"min relay fee not met\"}}}", ph, ph, kh, kh);
  fn_on(f, "submitpackage", FN_RESULT, pk, 0, 1);
  CHECK_R(gz_chain_broadcast_package(&ch, f->tx[P].raw, f->tx[P].len, f->tx[K].raw, f->tx[K].len, &pr), GZ_CHAIN_REJECTED);
  CHECK(pr.parent.result == GZ_CHAIN_OK && pr.child.result == GZ_CHAIN_REJECTED &&
        strcmp(pr.child.reason, "min relay fee not met") == 0 && strcmp(pr.reason, "transaction failed") == 0);
  fn_clear_scripts(f);
  /* fee estimates and the mempool minimum out of range */
  gz_fee_estimates fe;
  fn_on(f, "estimatesmartfee", FN_RESULT, "{\"feerate\":0.05000001,\"blocks\":2}", 0, 1);
  CHECK_R(gz_chain_fee_estimates(&ch, &fe), GZ_CHAIN_MALFORMED);
  CHECK(fe.count == 0);
  fn_on(f, "estimatesmartfee", FN_RESULT, "{\"feerate\":0.0001,\"blocks\":1009}", 0, 1);
  CHECK_R(gz_chain_fee_estimates(&ch, &fe), GZ_CHAIN_MALFORMED);
  fn_on(f, "estimatesmartfee", FN_RESULT, "{\"blocks\":2}", 0, 1);
  CHECK_R(gz_chain_fee_estimates(&ch, &fe), GZ_CHAIN_MALFORMED);
  uint64_t mm = 7;
  fn_on(f, "getmempoolinfo", FN_RESULT, "{\"mempoolminfee\":1}", 0, 1);
  CHECK_R(gz_chain_mempool_min(&ch, &mm), GZ_CHAIN_MALFORMED);
  CHECK(mm == 0);
  fn_clear_scripts(f);
  /* a spender in the mempool that does not spend the output */
  char sp[512];
  char ex[65], bx[65];
  gz_hash_to_hex(f->tx[w.E].txid, ex);
  gz_hash_to_hex(f->tx[w.A].txid, bx);
  snprintf(sp, sizeof sp, "[{\"txid\":\"%s\",\"vout\":0,\"spendingtxid\":\"%s\"}]", bx, ex);
  fn_on(f, "gettxout", FN_RESULT, "null", 0, 1);
  fn_on(f, "gettxspendingprevout", FN_RESULT, sp, 0, 1);
  gz_outspend os;
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.A].txid, 0, &os), GZ_CHAIN_MALFORMED);
  CHECK(!os.spent);
  fn_clear_scripts(f);
  /* an output neither unspent nor spent anywhere */
  fn_on(f, "gettxout", FN_RESULT, "null", 0, 1);
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.F].txid, 0, &os), GZ_CHAIN_MALFORMED);
  fn_clear_scripts(f);
  gz_chain_destroy(&ch);
  fn_free(f);
}

/* ---- a reorganisation ------------------------------------------------------------------------- */

static void test_reorg(tstate *T) {
  world w;
  build(&w);
  fake_node *f = w.f;
  gz_ownnode_config c;
  cfg_default(&c);
  gz_rpc_transport t;
  gz_chain ch = make(f, &c, &t);
  /* T confirmed in block 9 */
  uint8_t s1[22];
  fn_script_p2wpkh(0x02, s1);
  fn_out g[1] = {out_to(s1, 2999990000u)};
  int X = spend(f, w.cb[3], 0, g, 1);
  fn_mempool_drop(f, w.D);
  fn_mempool_drop(f, w.E);
  fn_mine(f, 0x01, false, &X, 1);
  gz_chain_tip tip;
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  uint8_t old9[32];
  memcpy(old9, f->blk[f->active[9]].hash, 32);
  gz_tx_status s;
  CHECK_R(gz_chain_tx_status(&ch, f->tx[X].txid, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_CONFIRMED && s.height == 9 && memcmp(s.block_hash, old9, 32) == 0);
  uint8_t nothing[32];
  memset(nothing, 0x5a, 32);
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_OK); /* fills the memo of a miss */
  /* the chain moves to another branch from block 8: X back to the mempool */
  fn_rewind(f, 8);
  fn_mempool_drop(f, X);
  fn_mine(f, 0x03, false, NULL, 0);
  fn_mine(f, 0x03, false, NULL, 0);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  CHECK(tip.height == 10 && memcmp(tip.hash, f->blk[f->active[10]].hash, 32) == 0);
  gz_ownnode_state st;
  CHECK(gz_ownnode_get_state(&ch, &st) && st.reorgs == 1);
  CHECK_R(gz_chain_tx_status(&ch, f->tx[X].txid, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_UNKNOWN); /* the remembered block is gone; not believed */
  uint8_t h9[32];
  CHECK_R(gz_chain_block_hash(&ch, 9, h9), GZ_CHAIN_OK);
  CHECK(memcmp(h9, old9, 32) != 0);
  /* back in the mempool, then mined at 11 on the new branch */
  fn_mempool_add(f, X);
  CHECK_R(gz_chain_tx_status(&ch, f->tx[X].txid, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_MEMPOOL);
  fn_mine(f, 0x03, true, NULL, 0);
  CHECK_R(gz_chain_tx_status(&ch, f->tx[X].txid, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_CONFIRMED && s.height == 11 &&
        memcmp(s.block_hash, f->blk[f->active[11]].hash, 32) == 0);
  /* a spend found in a block, then reorganised away */
  gz_outspend os;
  fn_out g2[1] = {out_to(s1, 2999980000u)};
  int Y = spend(f, X, 0, g2, 1);
  fn_mine(f, 0x03, false, &Y, 1); /* 12 */
  CHECK_R(gz_chain_outspend(&ch, f->tx[X].txid, 0, &os), GZ_CHAIN_OK);
  CHECK(os.spent && os.confirmed && os.height == 12);
  fn_rewind(f, 11);
  fn_mempool_drop(f, Y);
  fn_mine(f, 0x04, false, NULL, 0);
  CHECK_R(gz_chain_outspend(&ch, f->tx[X].txid, 0, &os), GZ_CHAIN_OK);
  CHECK(!os.spent);
  /* the polled miss: after the reorganisation the memo is not used blind */
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_UNKNOWN);
  /* the chain got shorter than the tip seen last */
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  unsigned r0 = (gz_ownnode_get_state(&ch, &st), st.reorgs);
  fn_rewind(f, 10);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  CHECK(tip.height == 10 && gz_ownnode_get_state(&ch, &st) && st.reorgs == r0 + 1);
  gz_chain_destroy(&ch);
  fn_free(f);
}

/* ---- the node comes back without its index (fix round 4 of the wiring, rev415g/h finding 1) ------------------ */

static void lose_index(fake_node *f, const char *method, void *arg) {
  if (strcmp(method, (const char *)arg) == 0) f->txindex = false;
}
static void index_building(fake_node *f, const char *method, void *arg) {
  if (strcmp(method, (const char *)arg) == 0) f->txindex_building = true;
}

/* Bitcoin Core answers getrawtransaction with -5 both for "no such transaction" and for "confirmed, but I have no
 * index" (or "still indexing"). The backend never takes "nowhere" from an index it has not seen answer for THIS
 * call: -txindex is read at every call, and a -5 counts only in the index's own words. */
static void test_index_lost(tstate *T) {
  world w;
  build(&w);
  fake_node *f = w.f;
  gz_ownnode_config c;
  cfg_default(&c);
  gz_rpc_transport t;
  gz_ownnode_state st;
  gz_outspend os;
  gz_tx_status s;
  gz_chain_tip tip;
  uint8_t nothing[32];
  memset(nothing, 0x5a, 32);
  fn_out g[1] = {out_to(w.s_bb, 29990000u)};

  /* THE REVIEWS' CASE. The node has -txindex; F:0 is unspent. */
  f->txindex = true;
  gz_chain ch = make(f, &c, &t);
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.F].txid, 0, &os), GZ_CHAIN_OK);
  CHECK(!os.spent && gz_ownnode_get_state(&ch, &st) && st.txindex);
  /* it is started again WITHOUT the index between two polls (no request failed), and F:0 is then spent in a
   * block the wallet never saw in the mempool: the same backend must say so */
  f->txindex = false;
  int G = spend(f, w.F, 0, g, 1);
  fn_mine(f, 0x01, false, &G, 1);
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.F].txid, 0, &os), GZ_CHAIN_OK);
  CHECK(os.spent && os.confirmed && os.height == 9 && memcmp(os.spender_txid, f->tx[G].txid, 32) == 0);
  CHECK(gz_ownnode_get_state(&ch, &st) && !st.txindex);
  /* a confirmed transaction is not "unknown" either */
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.A].txid, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_CONFIRMED && s.height == 4);
  gz_chain_destroy(&ch);

  /* The flag is read at every call, whatever the call (kills on-index-stale): after a call that looks nothing up */
  f->txindex = true;
  ch = make(f, &c, &t);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  CHECK(gz_ownnode_get_state(&ch, &st) && st.txindex);
  f->txindex = false;
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  CHECK(gz_ownnode_get_state(&ch, &st) && !st.txindex);
  /* ... and back WITH the index: its answers are used again ("unknown" is final without a search) */
  f->txindex = true;
  unsigned gb = fn_calls(f, "getblock");
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_UNKNOWN && fn_calls(f, "getblock") == gb);
  CHECK(gz_ownnode_get_state(&ch, &st) && st.txindex);
  gz_chain_destroy(&ch);

  /* Where the blocks cannot answer in the index's place, the answer is "needs another source" (16), never "not
   * spent" and never "unknown": a search of 2 blocks does not reach the block that made F (7). */
  c.max_scan_blocks = 2;
  f->txindex = true;
  ch = make(f, &c, &t);
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_OK); /* the index: final */
  f->txindex = false;
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.F].txid, 0, &os), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(!os.spent && zero(&os, sizeof os) && why_of(&ch) == GZ_OWNNODE_WHY_SCAN_LIMIT);
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.A].txid, &s), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(s.state == GZ_TX_UNKNOWN);
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  gz_chain_destroy(&ch);

  /* THE INDEX GOES INSIDE ONE CALL: getindexinfo still showed it, the node then answers getrawtransaction in
   * the words of a node without one. Not "nowhere" (kills on-index-words, on-index-words-prefix). */
  f->txindex = true;
  ch = make(f, &c, &t);
  f->on_method = lose_index;
  f->on_method_arg = "getrawtransaction";
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.F].txid, 0, &os), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(!f->txindex && zero(&os, sizeof os));
  f->txindex = true;
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.A].txid, &s), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(!f->txindex && s.state == GZ_TX_UNKNOWN);
  f->on_method = NULL;
  gz_chain_destroy(&ch);
  c.max_scan_blocks = 4320;
  f->txindex = true;
  ch = make(f, &c, &t);
  f->on_method = lose_index;
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.F].txid, 0, &os), GZ_CHAIN_OK); /* the blocks answer in its place */
  CHECK(!f->txindex && os.spent && os.confirmed && os.height == 9);
  CHECK(gz_ownnode_get_state(&ch, &st) && !st.txindex);
  f->on_method = NULL;
  gz_chain_destroy(&ch);

  /* The index being built (Core: "synced" false; -5 "... still in the process of being indexed"): no index for
   * this call, at its start or inside it. */
  f->txindex = true;
  f->txindex_building = true;
  ch = make(f, &c, &t);
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.A].txid, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_CONFIRMED && s.height == 4 && gz_ownnode_get_state(&ch, &st) && !st.txindex);
  f->txindex_building = false;
  f->on_method = index_building;
  f->on_method_arg = "getrawtransaction";
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.B].txid, &s), GZ_CHAIN_OK); /* B: not remembered from the call before */
  CHECK(f->txindex_building && s.state == GZ_TX_CONFIRMED && s.height == 5);
  f->on_method = NULL;
  f->txindex_building = false;
  gz_chain_destroy(&ch);

  /* Words this backend does not know (a later version's) are not the index's "nowhere": the blocks are searched. */
  c.max_scan_blocks = 2;
  ch = make(f, &c, &t);
  snprintf(f->rawtx_words, sizeof f->rawtx_words, "No such transaction");
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  f->rawtx_words[0] = '\0';
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_UNKNOWN);
  gz_chain_destroy(&ch);
  c.max_scan_blocks = 4320;

  /* An output made below history_floor: with the index lost inside the call, "no such output" is not known
   * (kills on-index-fallback-flag: the flag the birthday rule reads is cleared with the index's answer). */
  c.history_floor = 6;
  f->txindex = true;
  ch = make(f, &c, &t);
  uint8_t gone[32];
  memset(gone, 0x6b, 32);
  CHECK_R(gz_chain_outspend(&ch, gone, 0, &os), GZ_CHAIN_OK); /* the index: no such output, final */
  CHECK(!os.spent);
  f->on_method = lose_index;
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.A].txid, 0, &os), GZ_CHAIN_NEEDS_OTHER_SOURCE); /* made at 4, spent at 6 */
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_NO_INDEX && zero(&os, sizeof os));
  f->on_method = NULL;
  gz_chain_destroy(&ch);
  c.history_floor = 0;

  /* A NODE LOADED FROM A UTXO SNAPSHOT (rev415j finding 1). Its index follows the background chain: getindexinfo
   * says "synced" true with best_block_height below the tip, and getrawtransaction answers in the index's own
   * "nowhere" words for a transaction confirmed above that height. The index counts for a call only when it
   * holds every block up to the call's tip: here F (made at 7, spent at 9 by G) is above the index (6). */
  f->txindex = true;
  f->txindex_snapshot = true;
  f->txindex_best = 6;
  ch = make(f, &c, &t);
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.F].txid, 0, &os), GZ_CHAIN_OK); /* the blocks answer, not the index */
  CHECK(os.spent && os.confirmed && os.height == 9 && memcmp(os.spender_txid, f->tx[G].txid, 32) == 0);
  CHECK(gz_ownnode_get_state(&ch, &st) && !st.txindex);
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.F].txid, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_CONFIRMED && s.height == 7); /* a confirmed transaction is not "unknown" */
  gz_chain_destroy(&ch);
  /* where the blocks cannot reach: 16, never "not spent" and never "unknown" */
  c.max_scan_blocks = 2;
  ch = make(f, &c, &t);
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.F].txid, 0, &os), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(zero(&os, sizeof os) && why_of(&ch) == GZ_OWNNODE_WHY_SCAN_LIMIT);
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.F].txid, &s), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(s.state == GZ_TX_UNKNOWN);
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  gz_chain_destroy(&ch);
  c.max_scan_blocks = 4320;
  /* one block below the tip is below the tip (kills on-index-height-edge): G, in the tip block, is found by
   * the search; at the tip the index is used again ("unknown" final, no block read) */
  f->txindex_best = 8;
  ch = make(f, &c, &t);
  CHECK_R(gz_chain_tx_status(&ch, f->tx[G].txid, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_CONFIRMED && s.height == 9 && gz_ownnode_get_state(&ch, &st) && !st.txindex);
  f->txindex_best = 9;
  gb = fn_calls(f, "getblock");
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_UNKNOWN && fn_calls(f, "getblock") == gb && gz_ownnode_get_state(&ch, &st) && st.txindex);
  gz_chain_destroy(&ch);
  f->txindex_snapshot = false;
  /* getindexinfo without the index's height is not an answer */
  ch = make(f, &c, &t);
  fn_on(f, "getindexinfo", FN_RESULT, "{\"txindex\":{\"synced\":true}}", 0, 1);
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_MALFORMED);
  gz_chain_destroy(&ch);

  /* A node seen starting (503, or -28 "warming up") on any request is a new node at the next call: checked from
   * the start again (kills on-503-reconnect, on-warmup-reconnect). */
  f->txindex = false;
  ch = make(f, &c, &t);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  unsigned ni = fn_calls(f, "getnetworkinfo");
  fn_on(f, "getblockheader", FN_STATUS, "", 503, 1);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_UNREACHABLE);
  CHECK(fn_calls(f, "getnetworkinfo") == ni);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  CHECK(fn_calls(f, "getnetworkinfo") == ni + 1);
  fn_on(f, "getblockheader", FN_ERROR, "Loading block index...", -28, 1);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_UNREACHABLE);
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
  CHECK(fn_calls(f, "getnetworkinfo") == ni + 2);
  gz_chain_destroy(&ch);
  fn_free(f);
}

/* ---- the search window, the memo, -txindex ------------------------------------------------------ */

static void test_search(tstate *T) {
  world w;
  build(&w);
  fake_node *f = w.f;
  gz_ownnode_config c;
  cfg_default(&c);
  c.max_scan_blocks = 4;
  gz_rpc_transport t;
  gz_chain ch = make(f, &c, &t);
  uint8_t nothing[32];
  memset(nothing, 0x5a, 32);
  gz_tx_status s;
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(why_of(&ch) == GZ_OWNNODE_WHY_SCAN_LIMIT && s.state == GZ_TX_UNKNOWN);
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.F].txid, &s), GZ_CHAIN_OK); /* 7, inside the window */
  CHECK(s.state == GZ_TX_CONFIRMED && s.height == 7);
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.A].txid, &s), GZ_CHAIN_NEEDS_OTHER_SOURCE); /* 4, outside */
  gz_chain_destroy(&ch);
  /* with -txindex the node finds it without a search, and "unknown" is final */
  f->txindex = true;
  ch = make(f, &c, &t);
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.A].txid, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_CONFIRMED && s.height == 4);
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_OK);
  CHECK(s.state == GZ_TX_UNKNOWN);
  gz_ownnode_state st;
  CHECK(gz_ownnode_get_state(&ch, &st) && st.txindex);
  /* an index naming a block that does not hold the transaction */
  char v[2048], bh[65], ax[65];
  gz_hash_to_hex(f->blk[f->active[5]].hash, bh);
  gz_hash_to_hex(f->tx[w.A].txid, ax);
  size_t k = (size_t)snprintf(v, sizeof v, "{\"txid\":\"%s\",\"hex\":\"", ax);
  for (size_t i = 0; i < f->tx[w.A].len; i++) k += (size_t)sprintf(v + k, "%02x", f->tx[w.A].raw[i]);
  snprintf(v + k, sizeof v - k, "\",\"blockhash\":\"%s\"}", bh);
  fn_on(f, "getrawtransaction", FN_RESULT, v, 0, 1);
  gz_chain_destroy(&ch);
  ch = make(f, &c, &t);
  CHECK_R(gz_chain_tx_status(&ch, f->tx[w.A].txid, &s), GZ_CHAIN_BAD_PROOF);
  fn_clear_scripts(f);
  gz_chain_destroy(&ch);
  f->txindex = false;

  /* the memo: a poll for a missing transaction reads only the new blocks */
  c.max_scan_blocks = 4320;
  ch = make(f, &c, &t);
  unsigned gb0 = fn_calls(f, "getblock");
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_OK);
  unsigned gb = fn_calls(f, "getblock");
  CHECK(gb - gb0 == 9); /* blocks 0..8 once */
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_OK);
  CHECK(fn_calls(f, "getblock") == gb); /* nothing new */
  fn_mine(f, 0x01, false, NULL, 0);
  CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_OK);
  CHECK(fn_calls(f, "getblock") == gb + 1); /* only block 9 */
  gz_chain_destroy(&ch);
  /* a block cache of one still answers right */
  c.block_cache = 1;
  ch = make(f, &c, &t);
  gz_outspend os;
  CHECK_R(gz_chain_outspend(&ch, f->tx[w.A].txid, 0, &os), GZ_CHAIN_OK);
  CHECK(os.spent && os.height == 6 && memcmp(os.spender_txid, f->tx[w.C].txid, 32) == 0);
  gz_merkle_proof mp;
  CHECK_R(gz_chain_merkle_proof(&ch, f->tx[w.C].txid, &mp), GZ_CHAIN_OK);
  CHECK(gz_merkle_verify(f->tx[w.C].txid, &mp, f->blk[f->active[6]].header));
  gz_chain_destroy(&ch);
  fn_free(f);
}

static bool may_go_on(void *ctx) {
  unsigned *left = ctx;
  if (*left == 0) return false;
  --*left;
  return true;
}

/* Asked by turns (gz_chain_ops.by_turns): a search whose time is up is not lost; the next question goes on below the
 * last block read, whatever was mined or undone meanwhile, and what it finds is what a whole search finds. */
static void test_search_by_turns(tstate *T) {
  uint8_t nothing[32];
  memset(nothing, 0x5a, 32);
  for (int change = 0; change < 3; change++) { /* nothing; a new block; two blocks replaced */
    world w;
    build(&w);
    fake_node *f = w.f;
    gz_ownnode_config c;
    cfg_default(&c);
    c.max_scan_blocks = 4320;
    c.block_cache = 1;
    gz_rpc_transport t;
    for (int i = 0; i < 40; i++) fn_mine(f, 0x01, false, NULL, 0);
    gz_chain ch = make(f, &c, &t);
    gz_tx_status s;
    unsigned left = 1000, rounds = 0;
    gz_chain_turns turns = {may_go_on, &left, 0};
    CHECK(ch.ops->by_turns != NULL);
    ch.ops->by_turns(ch.ctx, &turns);
    gz_chain_tip tip;
    CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);
    unsigned gb = fn_calls(f, "getblock");
    gz_chain_result r = GZ_CHAIN_UNREACHABLE;
    while (r == GZ_CHAIN_UNREACHABLE && rounds < 60) {
      left = 20;
      rounds++;
      r = gz_chain_tx_status(&ch, f->tx[w.A].txid, &s); /* in block 4 */
      if (rounds == 2 && change == 1) fn_mine(f, 0x01, false, NULL, 0);
      if (rounds == 2 && change == 2) {
        fn_rewind(f, f->tip - 2);
        for (int i = 0; i < 3; i++) fn_mine(f, 0x02, false, NULL, 0);
      }
    }
    CHECK_R(r, GZ_CHAIN_OK);
    CHECK(s.state == GZ_TX_CONFIRMED && s.height == 4 && rounds > 2);
    /* 45 blocks once each, the new ones, and at most the one it stopped at again; after a reorganisation, anew */
    CHECK(fn_calls(f, "getblock") - gb <= (change == 2 ? 100u : 60u));
    /* a miss: the whole chain was read, a part at a time, and is not read again */
    rounds = 0;
    r = GZ_CHAIN_UNREACHABLE;
    while (r == GZ_CHAIN_UNREACHABLE && rounds < 60) {
      left = 20;
      rounds++;
      r = gz_chain_tx_status(&ch, nothing, &s);
    }
    CHECK_R(r, GZ_CHAIN_OK);
    CHECK(s.state == GZ_TX_UNKNOWN && rounds > 2);
    gb = fn_calls(f, "getblock");
    left = 100;
    CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_OK);
    CHECK(fn_calls(f, "getblock") == gb);
    left = 0;
    unsigned requests = f->requests;
    CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_UNREACHABLE);
    CHECK(f->requests == requests);
    left = 100;
    turns.most_ms = 300;
    ch.ops->by_turns(ch.ctx, &turns);
    CHECK_R(gz_chain_tx_status(&ch, nothing, &s), GZ_CHAIN_OK);
    CHECK(f->last_timeout_ms == 300);
    gz_chain_destroy(&ch);
    fn_free(f);
  }
}

/* ---- the parser's own cases ------------------------------------------------------------------------ */

static void test_parse(tstate *T) {
  gz_on_reply r;
#define ENV(lit, id) gz_on_parse_envelope(lit, strlen(lit), id, &r)
  CHECK_R(ENV("{\"jsonrpc\":\"2.0\",\"result\":null,\"id\":7}\n", 7), GZ_CHAIN_OK);
  CHECK(!r.is_error && gz_on_is_null(r.result, r.result_len));
  CHECK_R(ENV("{\"jsonrpc\":\"2.0\",\"result\":null,\"id\":7}\n\n", 7), GZ_CHAIN_MALFORMED);
  CHECK_R(ENV("{\"jsonrpc\":\"2.0\",\"result\":null,\"id\":7}", 8), GZ_CHAIN_MALFORMED);
  CHECK_R(ENV("{\"jsonrpc\":\"2.0\",\"result\":,\"id\":7}", 7), GZ_CHAIN_MALFORMED);
  const char *e = "{\"jsonrpc\":\"2.0\",\"error\":{\"code\":-5,\"message\":\"No such \\\"tx\\\"\"},\"id\":3}";
  CHECK_R(gz_on_parse_envelope(e, strlen(e), 3, &r), GZ_CHAIN_OK);
  CHECK(r.is_error && r.err_code == -5 && strcmp(r.err_msg, "No such \\\"tx\\\"") == 0);
  e = "{\"jsonrpc\":\"2.0\",\"error\":{\"code\":-5,\"message\":\"x\",\"data\":1},\"id\":3}";
  CHECK_R(gz_on_parse_envelope(e, strlen(e), 3, &r), GZ_CHAIN_MALFORMED);
  e = "{\"jsonrpc\":\"2.0\",\"error\":{\"code\":\"-5\",\"message\":\"x\"},\"id\":3}";
  CHECK_R(gz_on_parse_envelope(e, strlen(e), 3, &r), GZ_CHAIN_MALFORMED);
  e = "{\"jsonrpc\":\"2.0\",\"error\":{\"code\":-5.5,\"message\":\"x\"},\"id\":3}";
  CHECK_R(gz_on_parse_envelope(e, strlen(e), 3, &r), GZ_CHAIN_MALFORMED);
  uint64_t sat;
  CHECK(gz_on_amount("0.00000001", 10, &sat) && sat == 1);
  CHECK(gz_on_amount("21000000", 8, &sat) && sat == GZ_MAX_MONEY);
  CHECK(gz_on_amount("1.5", 3, &sat) && sat == 150000000u);
  CHECK(!gz_on_amount("1.", 2, &sat) && !gz_on_amount(".1", 2, &sat) && !gz_on_amount("01", 2, &sat) &&
        !gz_on_amount("1e8", 3, &sat) && !gz_on_amount("21000001", 8, &sat) && !gz_on_amount("", 0, &sat));
  /* blocks and transactions */
  gz_on_block b;
  uint8_t junk[100] = {0};
  CHECK(gz_on_block_read(junk, sizeof junk, &b) == GZ_ON_READ_MALFORMED);
  CHECK(!gz_on_tx_read(junk, sizeof junk, &b));
  CHECK(b.txids == NULL);
}

/* ---- the checks the first mutation run found untested ------------------------------------------ */

static void hexs(char *out, const uint8_t *p, size_t n) {
  for (size_t i = 0; i < n; i++) sprintf(out + 2 * i, "%02x", p[i]);
}

/* A block of the given transactions under a header holding their Merkle
 * root (no proof of work: the reader does not check it). */
static size_t block_of(const fake_node *f, const int *txs, size_t n, uint8_t *out) {
  uint8_t ids[8][32];
  for (size_t i = 0; i < n; i++) memcpy(ids[i], f->tx[txs[i]].txid, 32);
  size_t m = n;
  while (m > 1) {
    size_t k = 0;
    for (size_t i = 0; i < m; i += 2) {
      uint8_t pair[64];
      memcpy(pair, ids[i], 32);
      memcpy(pair + 32, ids[i + 1 < m ? i + 1 : i], 32);
      gz_sha256d(pair, 64, ids[k++]);
    }
    m = k;
  }
  memset(out, 0, 80);
  out[0] = 1;
  memcpy(out + 36, ids[0], 32);
  size_t len = 80;
  out[len++] = (uint8_t)n;
  for (size_t i = 0; i < n; i++) {
    memcpy(out + len, f->tx[txs[i]].raw, f->tx[txs[i]].len);
    len += f->tx[txs[i]].len;
  }
  return len;
}

static void test_mutant_kills(tstate *T) {
  world w;
  build(&w);
  fake_node *f = w.f;
  gz_ownnode_config c;
  cfg_default(&c);
  gz_rpc_transport t;
  gz_chain ch = make(f, &c, &t);
  gz_chain_tip tip;
  CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_OK);

  /* on-status-200: a well-formed answer under an HTTP status other than 200 */
  char hx[70];
  gz_hash_to_hex(f->blk[f->active[3]].hash, hx + 1);
  hx[0] = '"';
  hx[65] = '"';
  hx[66] = 0;
  uint8_t h[32];
  fn_on(f, "getblockhash", FN_RESULT_HTTP, hx, 500, 1);
  CHECK_R(gz_chain_block_hash(&ch, 3, h), GZ_CHAIN_MALFORMED);
  fn_on(f, "getblockhash", FN_RESULT_HTTP, hx, 201, 1);
  CHECK_R(gz_chain_block_hash(&ch, 3, h), GZ_CHAIN_MALFORMED);
  CHECK(zero(h, 32));
  fn_clear_scripts(f);

  /* on-header-pow: a tip whose header hashes to its hash but whose target is
   * easier than regtest allows */
  {
    uint8_t hb[80], hh[32];
    memcpy(hb, f->blk[f->active[8]].header, 80);
    hb[72] = 0xff; hb[73] = 0xff; hb[74] = 0x00; hb[75] = 0x21;
    gz_header_hash(hb, hh);
    char best[65], info[600], hdr[200];
    gz_hash_to_hex(hh, best);
    snprintf(info, sizeof info, "{\"chain\":\"regtest\",\"blocks\":8,\"headers\":8,\"bestblockhash\":\"%s\",\"initialblockdownload\":false,\"pruned\":false}", best);
    hdr[0] = '"';
    hexs(hdr + 1, hb, 80);
    strcat(hdr, "\"");
    fn_on(f, "getblockchaininfo", FN_RESULT, info, 0, 1);
    fn_on(f, "getblockheader", FN_RESULT, hdr, 0, 1);
    memset(&tip, 0x55, sizeof tip);
    CHECK_R(gz_chain_tip_get(&ch, &tip), GZ_CHAIN_BAD_PROOF);
    CHECK(zero(&tip, sizeof tip));
    fn_clear_scripts(f);
  }

  /* on-mempool-unspent: an unconfirmed coin already spent by another
   * mempool transaction is not listed */
  {
    uint8_t s1[22];
    fn_script_p2wpkh(0x02, s1);
    fn_out o[1] = {out_to(s1, 19990000u)};
    int Z = spend(f, w.D, 0, o, 1);
    fn_mempool_add(f, Z);
    gz_chain_output outs[8];
    size_t n;
    CHECK_R(gz_chain_script_outputs(&ch, w.s_aa, 22, outs, 8, &n, NULL), GZ_CHAIN_OK);
    CHECK(n == 1 && memcmp(outs[0].txid, f->tx[w.F].txid, 32) == 0 && outs[0].confirmed);
    /* more unconfirmed coins than room: refused, not written past the list
     * (on-outputs-cap; the sanitizer build sees the overflow) */
    fn_out o2[3] = {out_to(w.s_aa, 1000u), out_to(w.s_aa, 2000u), out_to(w.s_aa, 3000u)};
    int Q = spend(f, Z, 0, o2, 3);
    fn_mempool_add(f, Q);
    /* a cap of 2 passes the scan (F and B:0, which the mempool spends) and
     * meets the three unconfirmed coins */
    CHECK_R(gz_chain_script_outputs(&ch, w.s_aa, 22, outs, 2, &n, NULL), GZ_CHAIN_TOO_LARGE);
    CHECK_R(gz_chain_script_outputs(&ch, w.s_aa, 22, outs, 1, &n, NULL), GZ_CHAIN_TOO_LARGE);
    CHECK_R(gz_chain_script_outputs(&ch, w.s_aa, 22, outs, 8, &n, NULL), GZ_CHAIN_OK);
    CHECK(n == 4);
    fn_mempool_drop(f, Q);
    fn_mempool_drop(f, Z);
  }

  /* on-package-success: entries without errors but a package refused as a whole */
  {
    uint8_t s1[22];
    fn_script_p2wpkh(0x02, s1);
    fn_out p1[1] = {out_to(s1, 4999990000u)};
    int P = spend(f, f->blk[f->active[8]].txs[0], 0, p1, 1);
    fn_out c1[1] = {out_to(s1, 4999980000u)};
    int K = spend(f, P, 0, c1, 1);
    char pk[1024], ph[65], kh[65];
    gz_hash_to_hex(f->tx[P].txid, ph);
    gz_hash_to_hex(f->tx[K].txid, kh);
    snprintf(pk, sizeof pk, "{\"package_msg\":\"package-not-validated\",\"tx-results\":{\"%s\":{\"txid\":\"%s\"},\"%s\":{\"txid\":\"%s\"}}}", ph, ph, kh, kh);
    fn_on(f, "submitpackage", FN_RESULT, pk, 0, 1);
    gz_package_result pr;
    CHECK_R(gz_chain_broadcast_package(&ch, f->tx[P].raw, f->tx[P].len, f->tx[K].raw, f->tx[K].len, &pr), GZ_CHAIN_REJECTED);
    CHECK(strcmp(pr.reason, "package-not-validated") == 0);
    fn_clear_scripts(f);
  }

  /* pa-spending-txid: an answer about another outpoint, naming a spender
   * that does spend the one asked about */
  {
    char sp[512], ax[65], ex[65];
    gz_hash_to_hex(f->tx[w.A].txid, ax);
    gz_hash_to_hex(f->tx[w.E].txid, ex);
    snprintf(sp, sizeof sp, "[{\"txid\":\"%s\",\"vout\":0,\"spendingtxid\":\"%s\"}]", ax, ex);
    fn_on(f, "gettxspendingprevout", FN_RESULT, sp, 0, 1);
    gz_outspend os;
    CHECK_R(gz_chain_outspend(&ch, f->tx[w.B].txid, 0, &os), GZ_CHAIN_MALFORMED);
    CHECK(!os.spent);
    fn_clear_scripts(f);
  }
  gz_chain_destroy(&ch);

  /* on-txindex-active and pa-rawtx-same: the index's answers held to the chain */
  f->txindex = true;
  ch = make(f, &c, &t);
  {
    char v[2048], bh[65], ax[65];
    gz_hash_to_hex(f->blk[f->active[4]].hash, bh);
    gz_hash_to_hex(f->tx[w.A].txid, ax);
    /* the right txid over another transaction's bytes */
    size_t k = (size_t)snprintf(v, sizeof v, "{\"txid\":\"%s\",\"hex\":\"", ax);
    hexs(v + k, f->tx[w.B].raw, f->tx[w.B].len);
    k += 2 * f->tx[w.B].len;
    snprintf(v + k, sizeof v - k, "\",\"blockhash\":\"%s\"}", bh);
    fn_on(f, "getrawtransaction", FN_RESULT, v, 0, 1);
    gz_tx_status s;
    CHECK_R(gz_chain_tx_status(&ch, f->tx[w.A].txid, &s), GZ_CHAIN_MALFORMED);
    CHECK(s.state == GZ_TX_UNKNOWN);
    fn_clear_scripts(f);
    /* a block the node itself says is off the active chain */
    char hi[300];
    snprintf(hi, sizeof hi, "{\"hash\":\"%s\",\"confirmations\":-1,\"height\":4}", bh);
    fn_on(f, "getblockheader", FN_RESULT, hi, 0, 1);
    CHECK_R(gz_chain_tx_status(&ch, f->tx[w.A].txid, &s), GZ_CHAIN_MALFORMED);
    fn_clear_scripts(f);
    CHECK_R(gz_chain_tx_status(&ch, f->tx[w.A].txid, &s), GZ_CHAIN_OK);
    CHECK(s.state == GZ_TX_CONFIRMED && s.height == 4);
  }
  gz_chain_destroy(&ch);
  f->txindex = false;

  /* on-memo-miss-use and on-memo-miss-top: a polled miss reads only what is
   * new, and starts again when the top it remembers left the chain */
  ch = make(f, &c, &t);
  {
    uint8_t s1[22];
    fn_script_p2wpkh(0x02, s1);
    fn_out o[1] = {out_to(s1, 2999990000u)};
    int X = spend(f, w.cb[3], 0, o, 1);
    gz_tx_status s;
    CHECK_R(gz_chain_tx_status(&ch, f->tx[X].txid, &s), GZ_CHAIN_OK);
    CHECK(s.state == GZ_TX_UNKNOWN);
    unsigned gh = fn_calls(f, "getblockhash");
    CHECK_R(gz_chain_tx_status(&ch, f->tx[X].txid, &s), GZ_CHAIN_OK);
    CHECK(fn_calls(f, "getblockhash") - gh <= 2); /* the remembered top, checked: no search */
    /* the chain from 6 replaced: X confirmed at 7 on the new branch, tip 8 */
    fn_mempool_drop(f, w.D);
    fn_mempool_drop(f, w.E);
    fn_rewind(f, 6);
    fn_mempool_drop(f, w.F);
    fn_mempool_drop(f, w.D);
    fn_mempool_drop(f, w.E);
    fn_mine(f, 0x05, false, &X, 1);
    fn_mine(f, 0x05, false, NULL, 0);
    CHECK_R(gz_chain_tx_status(&ch, f->tx[X].txid, &s), GZ_CHAIN_OK);
    CHECK(s.state == GZ_TX_CONFIRMED && s.height == 7 && memcmp(s.block_hash, f->blk[f->active[7]].hash, 32) == 0);
  }
  gz_chain_destroy(&ch);
  fn_free(f);

  /* the block reader: each rule alone, on blocks whose root is right */
  world w2;
  build(&w2);
  f = w2.f;
  uint8_t raw[4096];
  gz_on_block b;
  int good[3] = {w2.cb[1], w2.A, w2.B};
  size_t len = block_of(f, good, 3, raw);
  CHECK(gz_on_block_read(raw, len, &b) == GZ_ON_READ_OK && b.n_tx == 3);
  /* pa-merkle-odd: the last transaction of an odd row */
  for (uint32_t i = 0; i < 3; i++) {
    gz_merkle_proof p;
    CHECK(gz_on_merkle_branch(&b, i, &p) && gz_merkle_verify(b.txids[i], &p, b.header));
  }
  gz_on_block_free(&b);
  raw[len] = 0x00; /* pa-block-leftover */
  CHECK(gz_on_block_read(raw, len + 1, &b) == GZ_ON_READ_MALFORMED);
  int nocb[2] = {w2.A, w2.B}; /* pa-block-coinbase-first: no coinbase */
  len = block_of(f, nocb, 2, raw);
  CHECK(gz_on_block_read(raw, len, &b) == GZ_ON_READ_MALFORMED);
  int late[2] = {w2.A, w2.cb[1]}; /* a coinbase second */
  len = block_of(f, late, 2, raw);
  CHECK(gz_on_block_read(raw, len, &b) == GZ_ON_READ_MALFORMED);
  /* pa-varint-canonical: the count 2 written in three bytes */
  int two[2] = {w2.cb[1], w2.A};
  len = block_of(f, two, 2, raw);
  CHECK(gz_on_block_read(raw, len, &b) == GZ_ON_READ_OK);
  gz_on_block_free(&b);
  uint8_t wide[4096];
  memcpy(wide, raw, 80);
  wide[80] = 0xfd;
  wide[81] = 0x02;
  wide[82] = 0x00;
  memcpy(wide + 83, raw + 81, len - 81);
  CHECK(gz_on_block_read(wide, len + 2, &b) == GZ_ON_READ_MALFORMED);
  /* pa-witness-flag: a marker followed by a flag other than 1, with a
   * witness section that would otherwise read */
  {
    const fn_tx *a = &f->tx[w2.A];
    uint8_t tx[2048];
    size_t k = 0;
    memcpy(tx, a->raw, 4);
    k = 4;
    tx[k++] = 0x00;
    tx[k++] = 0x02; /* not the segwit flag */
    memcpy(tx + k, a->raw + 4, a->len - 8);
    k += a->len - 8;
    tx[k++] = 0x01; /* one witness item for the one input */
    tx[k++] = 0x01;
    tx[k++] = 0xab;
    memcpy(tx + k, a->raw + a->len - 4, 4);
    k += 4;
    CHECK(!gz_on_tx_read(tx, k, &b));
    tx[5] = 0x01; /* the same with the real flag reads */
    CHECK(gz_on_tx_read(tx, k, &b) && memcmp(b.hash, a->txid, 32) == 0);
    gz_on_block_free(&b);
  }
  fn_free(f);
}

int main(void) {
  gz_network_allow_regtest(true);
  tstate st = {0}, *T = &st;
  RUN(test_config);
  RUN(test_normal_sync);
  RUN(test_pruned);
  RUN(test_wrong_network);
  RUN(test_credentials);
  RUN(test_cookie_checked_reread);
  RUN(test_stall);
  RUN(test_oversize);
  RUN(test_malformed);
  RUN(test_reorg);
  RUN(test_index_lost);
  RUN(test_search);
  RUN(test_search_by_turns);
  RUN(test_parse);
  RUN(test_mutant_kills);
  printf("chain_ownnode: %d tests, %d checks, %d failed\n", T->tests, T->checks, T->failed);
  return T->failed == 0 ? 0 : 1;
}

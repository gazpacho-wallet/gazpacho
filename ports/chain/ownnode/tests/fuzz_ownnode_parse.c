/*
 * Fuzz target for everything in the own-node backend that reads bytes the
 * node chose. The first byte picks what is fed:
 *   0      a whole reply through the envelope parser, then its value through
 *          one of the result parsers (picked by the second byte);
 *   1-13   the rest straight into one result parser;
 *   14     the block reader (with a Merkle branch of every transaction
 *          checked against the header when it reads);
 *   15     the transaction reader;
 *   16     the whole backend: the rest, cut at each 0x00 byte, is the result
 *          of each request in turn, whatever was asked, read by every call.
 * The input is copied into a heap block of exactly its size, so a read one
 * byte too far is seen by AddressSanitizer. Each parser's promises are
 * checked (counts within caps, amounts and rates within range, nothing
 * written unless it answered) and a broken one aborts.
 *
 * Built as the port's other fuzz targets (docs/notes/ci.md): with the plain
 * driver ../../tests/fuzz_main.c as the CTest test chain_fuzz_ownnode, and
 * with libFuzzer when GZ_LIBFUZZER is ON.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/chain.h"
#include "gazpacho/chain_ownnode.h"

#include "../ownnode_parse.h"

static void must(int ok) {
  if (!ok) abort();
}

static bool zero(const void *p, size_t n) {
  const uint8_t *b = p;
  for (size_t i = 0; i < n; i++)
    if (b[i]) return false;
  return true;
}

static const uint8_t SCRIPT[22] = {0x00, 0x14, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa,
                                   0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa};

static void one_result(unsigned which, const char *s, size_t n) {
  uint8_t h[32] = {0}, h2[32] = {0};
  switch (which % 14) {
    case 0: {
      uint8_t buf[100];
      size_t len = 0;
      gz_chain_result r = gz_on_parse_hex(s, n, buf, sizeof buf, &len);
      must(r != GZ_CHAIN_OK || len <= sizeof buf);
      break;
    }
    case 1: gz_on_parse_hash(s, n, h); break;
    case 2: {
      gz_on_chaininfo c;
      memset(&c, 0, sizeof c);
      if (gz_on_parse_chaininfo(s, n, &c) == GZ_CHAIN_OK) {
        must(c.chain[0] != '\0' && c.blocks <= GZ_MAX_HEIGHT);
        must(c.pruned || c.prune_height == 0);
        must(c.prune_height <= c.blocks + 1u);
      } else {
        must(zero(&c, sizeof c));
      }
      break;
    }
    case 3: {
      uint32_t v = 0;
      gz_on_parse_netinfo(s, n, &v);
      bool t = false;
      uint32_t best = 0;
      if (gz_on_parse_indexinfo(s, n, &t, &best) == GZ_CHAIN_OK) must(best <= GZ_MAX_HEIGHT);
      break;
    }
    case 4: {
      uint32_t ht = 0;
      bool active = false;
      if (gz_on_parse_header_info(s, n, h, &ht, &active) == GZ_CHAIN_OK) must(ht <= GZ_MAX_HEIGHT);
      break;
    }
    case 5: {
      gz_on_unspent u[4];
      size_t count = 99;
      uint32_t sh = 0;
      gz_chain_result r = gz_on_parse_scan(s, n, SCRIPT, sizeof SCRIPT, u, 4, &count, &sh, h);
      if (r == GZ_CHAIN_OK) {
        must(count <= 4);
        for (size_t i = 0; i < count; i++) must(u[i].value <= GZ_MAX_MONEY && u[i].height <= sh);
      } else {
        must(count == 99);
      }
      break;
    }
    case 6: {
      bool has = false;
      uint64_t rate = 0;
      uint32_t b = 0;
      if (gz_on_parse_fee(s, n, &has, &rate, &b) == GZ_CHAIN_OK)
        must(!has || (rate > 0 && rate <= GZ_FEE_MAX_SAT_PER_KVB && b >= 1 && b <= 1008));
      break;
    }
    case 7: {
      uint64_t rate = 0;
      if (gz_on_parse_mempoolinfo(s, n, &rate) == GZ_CHAIN_OK) must(rate <= GZ_FEE_MAX_SAT_PER_KVB);
      break;
    }
    case 8: {
      uint8_t ids[3][32];
      size_t count = 99;
      if (gz_on_parse_txids(s, n, ids, 3, &count) == GZ_CHAIN_OK) {
        must(count <= 3);
        for (size_t i = 0; i < count; i++)
          for (size_t k = 0; k < i; k++) must(memcmp(ids[i], ids[k], 32) != 0);
      }
      break;
    }
    case 9: {
      bool spent = false;
      gz_on_parse_spending(s, n, h, 0, &spent, h2);
      break;
    }
    case 10: {
      bool unspent = false;
      uint64_t v = 0;
      if (gz_on_parse_txout(s, n, &unspent, &v) == GZ_CHAIN_OK) must(v <= GZ_MAX_MONEY);
      break;
    }
    case 11: {
      bool conf = false;
      gz_on_parse_rawtx_verbose(s, n, h, &conf, h2);
      break;
    }
    case 12: {
      char msg[GZ_REASON_MAX];
      gz_on_pkg_side p, c;
      if (gz_on_parse_package(s, n, h, h, h2, h2, msg, &p, &c) == GZ_CHAIN_OK) {
        must(strlen(msg) < GZ_REASON_MAX);
        must(!p.ok || p.listed);
      }
      break;
    }
    case 13: {
      uint64_t sat = 0;
      if (gz_on_amount(s, n, &sat)) must(sat <= GZ_MAX_MONEY);
      break;
    }
  }
}

/* ---- a node that answers every request with the next piece of the input -------- */

typedef struct fz {
  const uint8_t *d;
  size_t n, off;
  uint64_t now;
} fz;

static gz_rpc_io_result fz_post(void *ctx, const gz_rpc_target *t, const char *auth, const uint8_t *body,
                                size_t body_len, uint8_t *buf, size_t cap, size_t *got, long *status,
                                uint32_t timeout_ms) {
  fz *f = ctx;
  (void)t;
  (void)auth;
  (void)timeout_ms;
  if (f->off >= f->n) return GZ_RPC_IO_CONNECT;
  const char *idp = strstr((const char *)body, "\"id\":");
  unsigned long long id = idp ? strtoull(idp + 5, NULL, 10) : 0;
  (void)body_len;
  const uint8_t *p = f->d + f->off;
  const uint8_t *e = memchr(p, 0, f->n - f->off);
  size_t k = e ? (size_t)(e - p) : f->n - f->off;
  f->off += k + 1;
  char pre[] = "{\"jsonrpc\":\"2.0\",\"result\":";
  char suf[48];
  int sn = snprintf(suf, sizeof suf, ",\"id\":%llu}", id);
  size_t total = sizeof pre - 1 + k + (size_t)sn;
  if (total > cap) return GZ_RPC_IO_TOO_LARGE;
  memcpy(buf, pre, sizeof pre - 1);
  memcpy(buf + sizeof pre - 1, p, k);
  memcpy(buf + sizeof pre - 1 + k, suf, (size_t)sn);
  *got = total;
  *status = 200;
  return GZ_RPC_IO_OK;
}

static uint64_t fz_now(void *ctx) { return ((fz *)ctx)->now; }
static void fz_sleep(void *ctx, uint32_t ms) { ((fz *)ctx)->now += ms; }

static void whole_backend(const uint8_t *d, size_t n) {
  fz f = {d, n, 0, 0};
  gz_rpc_transport t = {&f, fz_post, fz_now, fz_sleep};
  gz_ownnode_config c;
  gz_ownnode_config_default(&c);
  c.network = GZ_NET_REGTEST;
  c.rpc_user = "u";
  c.rpc_password = "p";
  c.max_attempts = 1;
  c.max_scan_blocks = 8;
  c.max_mempool_txs = 4;
  gz_chain ch;
  must(gz_ownnode_create(&c, &t, &ch) == GZ_CHAIN_OK);
  uint8_t h[32] = {1}, hdr[80], raw[512];
  size_t len;
  gz_chain_tip tip;
  gz_tx_status s;
  gz_block_summary bs;
  gz_chain_output outs[4];
  size_t count;
  gz_outspend os;
  gz_merkle_proof mp;
  gz_script_history hi;
  gz_fee_estimates fe;
  uint64_t mm;
  for (int round = 0; round < 2 && f.off < f.n; round++) {
    if (gz_chain_tip_get(&ch, &tip) != GZ_CHAIN_OK) must(zero(&tip, sizeof tip));
    gz_chain_block_header(&ch, 1, hdr);
    if (gz_chain_block_summary(&ch, 1, &bs) == GZ_CHAIN_OK) must(bs.tx_count >= 1);
    if (gz_chain_tx_status(&ch, h, &s) == GZ_CHAIN_OK && s.state == GZ_TX_CONFIRMED)
      must(s.claimed_confirmations >= 1);
    if (gz_chain_raw_tx(&ch, h, raw, sizeof raw, &len) == GZ_CHAIN_OK) must(len <= sizeof raw);
    if (gz_chain_script_outputs(&ch, SCRIPT, sizeof SCRIPT, outs, 4, &count, NULL) == GZ_CHAIN_OK)
      must(count <= 4);
    gz_chain_outspend(&ch, h, 0, &os);
    if (gz_chain_merkle_proof(&ch, h, &mp) == GZ_CHAIN_OK) must(mp.depth <= GZ_MERKLE_MAX_DEPTH);
    gz_chain_script_history(&ch, SCRIPT, sizeof SCRIPT, &hi);
    if (gz_chain_fee_estimates(&ch, &fe) == GZ_CHAIN_OK) must(fe.count <= GZ_FEE_MAX_TARGETS);
    gz_chain_mempool_min(&ch, &mm);
  }
  gz_chain_destroy(&ch);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  static bool init;
  if (!init) {
    gz_network_allow_regtest(true);
    init = true;
  }
  if (size < 1) return 0;
  uint8_t *d = malloc(size - 1 ? size - 1 : 1);
  if (d == NULL) return 0;
  memcpy(d, data + 1, size - 1);
  size_t n = size - 1;
  const char *s = (const char *)d;
  unsigned which = data[0] % 17;
  if (which == 0) {
    gz_on_reply r;
    if (gz_on_parse_envelope(s, n, 1, &r) == GZ_CHAIN_OK) {
      if (r.is_error) must(strlen(r.err_msg) < GZ_REASON_MAX);
      else {
        must(r.result >= s && r.result + r.result_len <= s + n);
        one_result(n ? d[0] : 0, r.result, r.result_len);
      }
    }
  } else if (which <= 13) {
    one_result(which, s, n);
  } else if (which == 14) {
    gz_on_block b;
    if (gz_on_block_read(d, n, &b) == GZ_ON_READ_OK) {
      must(b.n_tx >= 1);
      for (uint32_t i = 0; i < b.n_tx && i < 64; i++) {
        gz_merkle_proof p;
        must(gz_on_merkle_branch(&b, i, &p));
        must(gz_merkle_verify(b.txids[i], &p, b.header));
      }
      gz_on_block_free(&b);
    }
  } else if (which == 15) {
    gz_on_block b;
    if (gz_on_tx_read(d, n, &b)) {
      must(b.n_tx == 1);
      gz_on_block_free(&b);
    }
  } else {
    whole_backend(d, n);
  }
  free(d);
  return 0;
}

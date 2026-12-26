/*
 * Fuzz target for everything in the Electrum backend that reads bytes a
 * server chose. The first byte picks what is fed:
 *   0-11  one reply line through the envelope parser, then its value through
 *         one of the result parsers;
 *   12    the transaction output reader (bytes the server sent as a tx);
 *   13    the whole backend: after an honest handshake (the version and
 *         signet's block 0, so the calls get past the genesis check), the
 *         rest is what the server sends on the connection, whatever was
 *         asked, read by every call in turn;
 *   14    one reply line through the envelope parser, then its value through
 *         the blockchain.block.headers parser (both forms).
 * The input is copied into a heap block of exactly its size, with no
 * terminating zero, so a read one byte too far is seen by AddressSanitizer.
 *
 * Built as the project's other fuzz targets are (docs/notes/ci.md): with the
 * plain driver ../../tests/fuzz_main.c as the CTest test chain_fuzz_electrum,
 * and with libFuzzer when GZ_LIBFUZZER is ON.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/chain.h"
#include "gazpacho/chain_electrum.h"

#include "../electrum_parse.h"

#define TARGETS 15

static void must(int ok) {
  if (!ok) abort();
}

/* ---- a stream that answers every request with the fuzz bytes --------------- */

typedef struct fz {
  const uint8_t *data;
  size_t len, off;
  uint64_t now;
  int opens;
  const char *prefix; /* the honest handshake, sent first on each connection */
  size_t prefix_len, prefix_off;
} fz;

static gz_stream_result fz_open(void *ctx, const gz_stream_target *to, uint32_t timeout_ms,
                                void **conn, uint8_t seen_key[GZ_HASH_LEN], bool *seen) {
  fz *f = ctx;
  (void)to;
  (void)timeout_ms;
  (void)seen_key;
  *seen = false;
  if (f->opens++ > 6) return GZ_STREAM_E_CONNECT;
  f->off = 0;
  f->prefix_off = 0;
  *conn = f;
  return GZ_STREAM_OK;
}

static gz_stream_result fz_write(void *ctx, void *conn, const uint8_t *d, size_t n, uint32_t t) {
  (void)ctx;
  (void)conn;
  (void)d;
  (void)n;
  (void)t;
  return GZ_STREAM_OK;
}

static gz_stream_result fz_read(void *ctx, void *conn, uint8_t *buf, size_t cap, size_t *got,
                                uint32_t timeout_ms) {
  fz *f = ctx;
  (void)conn;
  *got = 0;
  if (f->prefix_off < f->prefix_len) {
    size_t take = f->prefix_len - f->prefix_off;
    if (take > cap) take = cap;
    memcpy(buf, f->prefix + f->prefix_off, take);
    f->prefix_off += take;
    *got = take;
    return GZ_STREAM_OK;
  }
  if (f->off >= f->len) {
    f->now += timeout_ms;
    return GZ_STREAM_E_TIMEOUT;
  }
  size_t take = f->len - f->off;
  if (take > cap) take = cap;
  if (take > 97) take = 97;
  memcpy(buf, f->data + f->off, take);
  f->off += take;
  *got = take;
  return GZ_STREAM_OK;
}

static void fz_close(void *ctx, void *conn) {
  (void)ctx;
  (void)conn;
}
static uint64_t fz_now(void *ctx) { return ((fz *)ctx)->now; }
static void fz_sleep(void *ctx, uint32_t ms) { ((fz *)ctx)->now += ms; }

static void put32(uint8_t *p, uint32_t v) {
  for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

/* The version reply and signet's block 0, as replies 1 and 2. */
static size_t handshake(char *out, size_t cap) {
  uint8_t g[GZ_HEADER_LEN], hash[GZ_HASH_LEN], want[GZ_HASH_LEN];
  char hex[2 * GZ_HEADER_LEN + 1];
  static const char root[] = "4a5e1e4baab89f3a32518a88c31bc87f618f76673e2cc77ab2127b7afdeda33b";
  memset(g, 0, sizeof g);
  put32(g, 1);
  must(gz_hash_from_hex(root, 64, g + 36));
  put32(g + 68, 1598918400u);
  put32(g + 72, 0x1e0377aeu);
  put32(g + 76, 52613770u);
  gz_header_hash(g, hash);
  must(gz_network_genesis(GZ_NET_SIGNET, want) && memcmp(hash, want, GZ_HASH_LEN) == 0);
  for (size_t i = 0; i < GZ_HEADER_LEN; i++) {
    static const char digits[] = "0123456789abcdef";
    hex[2 * i] = digits[g[i] >> 4];
    hex[2 * i + 1] = digits[g[i] & 15];
  }
  hex[2 * GZ_HEADER_LEN] = '\0';
  int w = snprintf(out, cap,
                   "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":[\"x\",\"1.4\"]}\n"
                   "{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":\"%s\"}\n",
                   hex);
  must(w > 0 && (size_t)w < cap);
  return (size_t)w;
}

static void whole_backend(const uint8_t *d, size_t n) {
  static char prefix[512];
  static size_t prefix_len;
  if (prefix_len == 0) prefix_len = handshake(prefix, sizeof prefix);
  fz f = {d, n, 0, 1000, 0, prefix, prefix_len, 0};
  gz_stream s = {&f, fz_open, fz_write, fz_read, fz_close, fz_now, fz_sleep};
  gz_electrum_config cfg;
  gz_chain c;
  gz_electrum_config_default(&cfg);
  cfg.host = "a.example";
  cfg.port = 50002;
  cfg.network = GZ_NET_SIGNET;
  cfg.timeout_ms = 1000;
  cfg.max_attempts = 1;
  cfg.min_interval_ms = 0;
  cfg.max_response_bytes = 64 * 1024;
  if (gz_electrum_create(&cfg, &s, &c) != GZ_CHAIN_OK) abort();
  uint8_t id[GZ_HASH_LEN], hdr[GZ_HEADER_LEN], raw[512];
  static const uint8_t script[3] = {0x00, 0x01, 0x02};
  memset(id, 0x42, sizeof id);
  gz_chain_tip tip;
  gz_tx_status st;
  gz_chain_output outs[16];
  size_t cnt = 0, len = 0;
  gz_outspend sp;
  gz_block_summary sum;
  gz_merkle_proof pr;
  gz_fee_estimates fees;
  gz_script_history h;
  if (gz_chain_tip_get(&c, &tip) == GZ_CHAIN_OK) must(tip.height <= GZ_MAX_HEIGHT);
  (void)gz_chain_block_header(&c, 7, hdr);
  if (gz_chain_tx_status(&c, id, &st) == GZ_CHAIN_OK && st.state == GZ_TX_CONFIRMED)
    must(st.height >= 1 && st.height <= st.tip_height);
  if (gz_chain_script_outputs(&c, script, sizeof script, outs, 16, &cnt, NULL) == GZ_CHAIN_OK) {
    must(cnt <= 16);
    for (size_t i = 0; i < cnt; i++) must(outs[i].value <= GZ_MAX_MONEY);
  }
  (void)gz_chain_script_history(&c, script, sizeof script, &h);
  if (gz_chain_raw_tx(&c, id, raw, sizeof raw, &len) == GZ_CHAIN_OK) must(len <= sizeof raw);
  (void)gz_chain_outspend(&c, id, 0, &sp);
  if (gz_chain_block_summary(&c, 3, &sum) == GZ_CHAIN_OK) must(sum.tx_count >= 1);
  if (gz_chain_merkle_proof(&c, id, &pr) == GZ_CHAIN_OK) must(pr.depth <= GZ_MERKLE_MAX_DEPTH);
  if (gz_chain_fee_estimates(&c, &fees) == GZ_CHAIN_OK) {
    must(fees.count <= GZ_FEE_MAX_TARGETS);
    for (size_t i = 0; i < fees.count; i++) must(fees.entries[i].sat_per_kvb <= GZ_FEE_MAX_SAT_PER_KVB);
  }
  gz_chain_destroy(&c);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size == 0) return 0;
  unsigned which = data[0] % TARGETS;
  size_t len = size - 1;
  char *s = malloc(len ? len : 1);
  if (s == NULL) return 0;
  if (len) memcpy(s, data + 1, len);

  if (which == 12) {
    uint32_t count = 0;
    if (gz_el_tx_output_count((const uint8_t *)s, len, &count)) {
      for (uint32_t i = 0; i < count && i < 8; i++) {
        const uint8_t *script;
        size_t sl;
        uint64_t v;
        if (gz_el_tx_output((const uint8_t *)s, len, i, &script, &sl, &v))
          must(script >= (const uint8_t *)s && script + sl <= (const uint8_t *)s + len);
      }
    }
  } else if (which == 13) {
    whole_backend((const uint8_t *)s, len);
  } else if (which == 14) {
    static gz_json_tok toks[4096];
    static uint8_t hdrs[64][GZ_HEADER_LEN];
    size_t n = 0, cnt = 0;
    gz_el_msg m;
    if (gz_el_parse_msg(s, len, toks, 4096, &n, &m) &&
        gz_el_parse_headers(s, toks, m.value, hdrs, 64, &cnt) == GZ_EL_LIST_OK)
      must(cnt <= 64);
  } else {
    static gz_json_tok toks[512];
    size_t n = 0;
    gz_el_msg m;
    if (gz_el_parse_msg(s, len, toks, 512, &n, &m)) {
      must(n >= 1 && n <= 512 && m.value < n);
      size_t v = m.value;
      uint8_t hash[GZ_HASH_LEN], hdr[GZ_HEADER_LEN], buf[256];
      char sw[GZ_EL_SOFTWARE_MAX];
      uint32_t u = 0;
      bool has = false;
      uint64_t rate = 0;
      size_t cnt = 0;
      switch (which) {
        case 0:
          if (gz_el_parse_version(s, toks, v, sw, &u))
            must(u >= GZ_EL_PROTO_MIN_MINOR && u <= GZ_EL_PROTO_MAX_MINOR && strlen(sw) < sizeof sw);
          break;
        case 1:
          if (gz_el_parse_header_note(s, toks, v, &u, hdr)) must(u <= GZ_MAX_HEIGHT);
          (void)gz_el_parse_header_params(s, toks, v, &u, hdr);
          break;
        case 2: (void)gz_el_parse_script_params(s, toks, v, hash, &has, hdr); break;
        case 3: (void)gz_el_parse_header_hex(s, &toks[v], hdr); break;
        case 4:
          (void)gz_el_parse_hash(s, &toks[v], hash);
          (void)gz_el_parse_status(s, &toks[v], &has, hash);
          break;
        case 5:
          if (gz_el_parse_tx_hex(s, &toks[v], buf, sizeof buf, &cnt)) must(cnt <= sizeof buf);
          break;
        case 6: {
          gz_el_utxo us[8];
          if (gz_el_parse_utxos(s, toks, v, us, 8, &cnt) == GZ_EL_LIST_OK) {
            must(cnt <= 8);
            for (size_t i = 0; i < cnt; i++) must(us[i].value <= GZ_MAX_MONEY && us[i].height <= GZ_MAX_HEIGHT);
          }
          break;
        }
        case 7: {
          gz_el_hist hs[8];
          if (gz_el_parse_history(s, toks, v, hs, 8, &cnt) == GZ_EL_LIST_OK) {
            must(cnt <= 8);
            bool mem = false;
            for (size_t i = 0; i < cnt; i++) {
              must(hs[i].height >= -1);
              if (hs[i].height <= 0) mem = true;
              else must(!mem);
            }
            gz_el_history_status(hs, cnt, hash);
          }
          break;
        }
        case 8: {
          gz_merkle_proof p;
          if (gz_el_parse_merkle(s, toks, v, &p)) must(p.depth <= GZ_MERKLE_MAX_DEPTH);
          break;
        }
        case 9: {
          gz_merkle_proof p;
          memset(&p, 0, sizeof p);
          if (gz_el_parse_id_from_pos(s, toks, v, hash, &p)) must(p.depth <= GZ_MERKLE_MAX_DEPTH);
          break;
        }
        case 10:
          if (gz_el_parse_fee(s, &toks[v], &has, &rate)) must(rate <= GZ_FEE_MAX_SAT_PER_KVB && (has || rate == 0));
          break;
        case 11: {
          gz_el_package pk;
          uint8_t a[GZ_HASH_LEN], b[GZ_HASH_LEN];
          memset(a, 0x11, sizeof a);
          memset(b, 0x22, sizeof b);
          if (gz_el_parse_package(s, toks, v, a, b, &pk)) must(!(pk.success && (pk.parent_failed || pk.child_failed)));
          break;
        }
        default: break;
      }
    }
  }
  free(s);
  return 0;
}

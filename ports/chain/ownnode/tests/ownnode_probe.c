/*
 * A small probe of the own-node backend over the real libcurl transport,
 * for tests/ownnode_regtest.py: one port call against a node on this
 * machine, its result and answer printed as key=value lines. Regtest only
 * (it allows the local test chain itself); tests only, never installed.
 *
 * usage: ownnode_probe PORT COOKIE_PATH FLOOR CMD [ARGS...]
 *   tip | header H | summary H | status TXID | confirm TXID N | raw TXID |
 *   proof TXID | outputs SCRIPT_HEX | history SCRIPT_HEX | outspend TXID VOUT |
 *   broadcast TX_HEX | package PARENT_HEX CHILD_HEX | fees | minfee | state |
 *   reorgat K DEPTH WARM QUERY ADDR X_HEX Y_HEX
 *
 * reorgat: X and Y (Y spends X:0) are in no block and no mempool. Just before
 * the K-th request of QUERY (status-x, status-y, outspend-x, raw-x, proof-y;
 * after one round of every query first when WARM is 1), the probe itself
 * reorganises the node: the top DEPTH blocks invalidated and DEPTH new ones
 * mined to ADDR, X and Y in the last. Then every query is asked of this
 * backend and of a fresh one: fired=0 when the query made fewer than K
 * requests; verdict=ok when every answer, the interrupted one included, is
 * the fresh backend's, X:0 is never "not spent" and X never "unknown".
 */
#include "gazpacho/chain_ownnode.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void hex(const char *k, const uint8_t h[32]) {
  char t[65];
  gz_hash_to_hex(h, t);
  printf("%s=%s\n", k, t);
}

static uint8_t *unhex(const char *s, size_t *n) {
  size_t l = strlen(s);
  uint8_t *b = malloc(l / 2 + 1);
  if (b == NULL || !gz_hex_decode(s, l, b, l / 2 + 1, n)) {
    fprintf(stderr, "bad hex\n");
    exit(2);
  }
  return b;
}

static void txid_arg(const char *s, uint8_t out[32]) {
  if (!gz_hash_from_hex(s, strlen(s), out)) {
    fprintf(stderr, "bad txid\n");
    exit(2);
  }
}

static void state(const gz_chain *c) {
  gz_ownnode_state st;
  if (!gz_ownnode_get_state(c, &st)) return;
  printf("pruned=%d\nprune_height=%u\nreorgs=%u\nwhy=%d\nversion=%u\ntxindex=%d\n", st.pruned,
         st.prune_height, st.reorgs, (int)st.why, st.node_version, st.txindex);
}

/* ---- reorgat --------------------------------------------------------------------- */

typedef struct inj {
  gz_rpc_transport inner;
  unsigned count, at;
  bool fired, failed;
  int depth;
  const char *addr, *xhex, *yhex;
} inj;

/* One request of the probe's own, around the backend: the result's text. */
static bool own_call(inj *j, const gz_rpc_target *tg, const char *auth, const char *method,
                     const char *params, char *res, size_t cap) {
  size_t blen = strlen(params) + 128;
  char *body = malloc(blen);
  static uint8_t buf[1 << 16];
  if (body == NULL) return false;
  int w = snprintf(body, blen, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"%s\",\"params\":%s}", method, params);
  size_t got = 0;
  long st = 0;
  gz_rpc_io_result io = j->inner.post(j->inner.ctx, tg, auth, (const uint8_t *)body, (size_t)w, buf,
                                      sizeof buf - 1, &got, &st, 60000);
  free(body);
  if (io != GZ_RPC_IO_OK || st != 200) return false;
  buf[got] = 0;
  const char *r = strstr((const char *)buf, "\"result\":");
  if (r == NULL || strncmp(r + 9, "null,\"error\":{", 15) == 0 || strstr((const char *)buf, "\"error\":{") != NULL) {
    fprintf(stderr, "%s: %s\n", method, buf);
    return false;
  }
  r += 9;
  if (*r == '"') r++;
  size_t n = strcspn(r, "\",}");
  if (n >= cap) return false;
  memcpy(res, r, n);
  res[n] = 0;
  return true;
}

static void do_reorg(inj *j, const gz_rpc_target *tg, const char *auth) {
  char res[256], p[1 << 15];
  if (!own_call(j, tg, auth, "getblockcount", "[]", res, sizeof res)) goto bad;
  unsigned long h = strtoul(res, NULL, 10);
  snprintf(p, sizeof p, "[%lu]", h - (unsigned long)j->depth + 1);
  if (!own_call(j, tg, auth, "getblockhash", p, res, sizeof res)) goto bad;
  snprintf(p, sizeof p, "[\"%s\"]", res);
  if (!own_call(j, tg, auth, "invalidateblock", p, res, sizeof res)) goto bad;
  for (int i = 0; i < j->depth; i++) {
    if (i == j->depth - 1)
      snprintf(p, sizeof p, "[\"%s\",[\"%s\",\"%s\"]]", j->addr, j->xhex, j->yhex);
    else
      snprintf(p, sizeof p, "[\"%s\",[]]", j->addr);
    if (!own_call(j, tg, auth, "generateblock", p, res, sizeof res)) goto bad;
  }
  return;
bad:
  j->failed = true;
}

static gz_rpc_io_result inj_post(void *ctx, const gz_rpc_target *target, const char *authorization,
                                 const uint8_t *body, size_t body_len, uint8_t *buf, size_t cap,
                                 size_t *got, long *status, uint32_t timeout_ms) {
  inj *j = ctx;
  if (++j->count == j->at && !j->fired) {
    j->fired = true;
    do_reorg(j, target, authorization);
  }
  return j->inner.post(j->inner.ctx, target, authorization, body, body_len, buf, cap, got, status, timeout_ms);
}
static uint64_t inj_now(void *ctx) { inj *j = ctx; return j->inner.now_ms(j->inner.ctx); }
static void inj_sleep(void *ctx, uint32_t ms) { inj *j = ctx; j->inner.sleep_ms(j->inner.ctx, ms); }

typedef struct pans {
  gz_chain_result r;
  char text[512];
} pans;

static const char *const QUERIES[] = {"status-x", "status-y", "outspend-x", "raw-x", "proof-y", NULL};

static void pask(const gz_chain *ch, int q, const uint8_t x[32], const uint8_t y[32], pans *a) {
  memset(a, 0, sizeof *a);
  char h[65];
  switch (q) {
    case 0:
    case 1: {
      gz_tx_status s;
      a->r = gz_chain_tx_status(ch, q == 0 ? x : y, &s);
      gz_hash_to_hex(s.block_hash, h);
      snprintf(a->text, sizeof a->text, "%d:%u:%s:%u:%u", (int)s.state, s.height, h, s.tip_height, s.claimed_confirmations);
      break;
    }
    case 2: {
      gz_outspend o;
      a->r = gz_chain_outspend(ch, x, 0, &o);
      char sp[65];
      gz_hash_to_hex(o.spender_txid, sp);
      gz_hash_to_hex(o.block_hash, h);
      snprintf(a->text, sizeof a->text, "%d:%s:%u:%d:%u:%s", o.spent, sp, o.spender_vin, o.confirmed, o.height, h);
      break;
    }
    case 3: {
      static uint8_t buf[4096];
      size_t n = 0;
      a->r = gz_chain_raw_tx(ch, x, buf, sizeof buf, &n);
      snprintf(a->text, sizeof a->text, "%zu", a->r == GZ_CHAIN_OK ? n : 0);
      break;
    }
    default: {
      gz_merkle_proof p;
      a->r = gz_chain_merkle_proof(ch, y, &p);
      snprintf(a->text, sizeof a->text, "%u:%u:%u", a->r == GZ_CHAIN_OK ? p.block_height : 0,
               a->r == GZ_CHAIN_OK ? p.pos : 0, a->r == GZ_CHAIN_OK ? p.depth : 0);
      break;
    }
  }
}

static bool pans_same(const pans *a, const pans *b) { return a->r == b->r && strcmp(a->text, b->text) == 0; }

/* X never unknown once it is in a block; X:0 never "not spent" once Y is. */
static bool pans_truthful(int q, const pans *a) {
  if (a->r != GZ_CHAIN_OK) return true;
  if (q == 0 || q == 1) return a->text[0] != '0';
  if (q == 2) return a->text[0] == '1';
  return true;
}

static int reorgat(gz_rpc_transport *t, const gz_ownnode_config *c, int argc, char **argv) {
  if (argc < 12) return 2;
  inj j;
  memset(&j, 0, sizeof j);
  j.inner = *t;
  j.at = (unsigned)strtoul(argv[5], NULL, 10);
  j.depth = atoi(argv[6]);
  int warm = atoi(argv[7]);
  int q = -1;
  for (int i = 0; QUERIES[i] != NULL; i++)
    if (strcmp(QUERIES[i], argv[8]) == 0) q = i;
  j.addr = argv[9];
  j.xhex = argv[10];
  j.yhex = argv[11];
  if (q < 0 || j.depth < 1 || j.at == 0) return 2;
  uint8_t x[32], y[32];
  size_t xn, yn;
  uint8_t *xr = unhex(j.xhex, &xn), *yr = unhex(j.yhex, &yn);
  if (!gz_txid_from_raw(xr, xn, x) || !gz_txid_from_raw(yr, yn, y)) return 2;
  free(xr);
  free(yr);
  gz_rpc_transport wt = {&j, inj_post, inj_now, inj_sleep};
  gz_chain ch, fresh;
  if (gz_ownnode_create(c, &wt, &ch) != GZ_CHAIN_OK) return 2;
  pans a, b;
  if (warm)
    for (int i = 0; QUERIES[i] != NULL; i++) pask(&ch, i, x, y, &a);
  j.at += j.count;
  pans during;
  pask(&ch, q, x, y, &during);
  printf("fired=%d\nduring=%s %s\n", j.fired, gz_chain_result_name(during.r), during.text);
  if (j.failed) {
    printf("result=reorg-failed\n");
    gz_chain_destroy(&ch);
    return 0;
  }
  bool ok = true;
  if (j.fired) {
    if (gz_ownnode_create(c, t, &fresh) != GZ_CHAIN_OK) return 2;
    pask(&fresh, q, x, y, &b);
    if (!pans_same(&during, &b) || !pans_truthful(q, &during)) {
      ok = false;
      printf("mismatch=%s (during): %s %s, fresh %s %s\n", QUERIES[q], gz_chain_result_name(during.r), during.text,
             gz_chain_result_name(b.r), b.text);
    }
    for (int i = 0; QUERIES[i] != NULL; i++) {
      pask(&ch, i, x, y, &a);
      pask(&fresh, i, x, y, &b);
      if (!pans_same(&a, &b) || !pans_truthful(i, &a)) {
        ok = false;
        printf("mismatch=%s: %s %s, fresh %s %s\n", QUERIES[i], gz_chain_result_name(a.r), a.text,
               gz_chain_result_name(b.r), b.text);
      }
    }
    gz_chain_destroy(&fresh);
  }
  printf("verdict=%s\nresult=ok\n", ok ? "ok" : "bad");
  gz_chain_destroy(&ch);
  return 0;
}

int main(int argc, char **argv) {
  if (argc < 5) {
    fprintf(stderr, "usage: ownnode_probe PORT COOKIE_PATH FLOOR CMD [ARGS...]\n");
    return 2;
  }
  gz_network_allow_regtest(true);
  gz_rpc_transport t;
  if (!gz_rpc_curl_create(&t, NULL)) return 2;
  gz_ownnode_config c;
  gz_ownnode_config_default(&c);
  c.network = GZ_NET_REGTEST;
  c.port = (uint16_t)atoi(argv[1]);
  c.cookie_path = argv[2];
  c.history_floor = (uint32_t)strtoul(argv[3], NULL, 10);
  c.timeout_ms = 20000;
  c.max_fee_rate_sat_per_kvb = 100000; /* 100 sat/vB */
  gz_chain ch;
  if (gz_ownnode_create(&c, &t, &ch) != GZ_CHAIN_OK) return 2;
  const char *cmd = argv[4];
  if (strcmp(cmd, "reorgat") == 0) {
    gz_chain_destroy(&ch);
    int rc = reorgat(&t, &c, argc, argv);
    gz_rpc_curl_destroy(&t);
    return rc;
  }
  gz_chain_result r = GZ_CHAIN_INVALID_ARG;
  uint8_t id[32];
  if (strcmp(cmd, "tip") == 0) {
    gz_chain_tip tip;
    r = gz_chain_tip_get(&ch, &tip);
    if (r == GZ_CHAIN_OK) {
      printf("height=%u\n", tip.height);
      hex("hash", tip.hash);
    }
  } else if (strcmp(cmd, "header") == 0 && argc > 5) {
    uint8_t h[80];
    r = gz_chain_block_header(&ch, (uint32_t)atoi(argv[5]), h);
  } else if (strcmp(cmd, "summary") == 0 && argc > 5) {
    gz_block_summary bs;
    r = gz_chain_block_summary(&ch, (uint32_t)atoi(argv[5]), &bs);
    if (r == GZ_CHAIN_OK) {
      printf("tx_count=%u\n", bs.tx_count);
      hex("hash", bs.hash);
    }
  } else if (strcmp(cmd, "status") == 0 && argc > 5) {
    gz_tx_status s;
    txid_arg(argv[5], id);
    r = gz_chain_tx_status(&ch, id, &s);
    if (r == GZ_CHAIN_OK) {
      printf("state=%s\nheight=%u\n", s.state == GZ_TX_CONFIRMED ? "confirmed" : s.state == GZ_TX_MEMPOOL ? "mempool" : "unknown", s.height);
      hex("block", s.block_hash);
    }
  } else if (strcmp(cmd, "confirm") == 0 && argc > 6) {
    gz_confirmation cf;
    txid_arg(argv[5], id);
    r = gz_chain_confirm_tx(&ch, GZ_NET_REGTEST, id, (uint32_t)atoi(argv[6]), &cf);
    if (r == GZ_CHAIN_OK) printf("checked=%u\nheight=%u\n", cf.checked_confirmations, cf.status.height);
  } else if (strcmp(cmd, "raw") == 0 && argc > 5) {
    static uint8_t buf[400000];
    size_t n;
    txid_arg(argv[5], id);
    r = gz_chain_raw_tx(&ch, id, buf, sizeof buf, &n);
    if (r == GZ_CHAIN_OK) printf("len=%zu\n", n);
  } else if (strcmp(cmd, "proof") == 0 && argc > 5) {
    gz_merkle_proof p;
    txid_arg(argv[5], id);
    r = gz_chain_merkle_proof(&ch, id, &p);
    if (r == GZ_CHAIN_OK) printf("height=%u\npos=%u\n", p.block_height, p.pos);
  } else if ((strcmp(cmd, "outputs") == 0 || strcmp(cmd, "history") == 0) && argc > 5) {
    size_t sl;
    uint8_t *sc = unhex(argv[5], &sl);
    if (cmd[0] == 'o') {
      gz_chain_output o[64];
      size_t n;
      r = gz_chain_script_outputs(&ch, sc, sl, o, 64, &n, NULL);
      if (r == GZ_CHAIN_OK) {
        printf("count=%zu\n", n);
        for (size_t i = 0; i < n; i++) {
          char tx[65];
          gz_hash_to_hex(o[i].txid, tx);
          printf("out=%s:%u:%llu:%d:%u\n", tx, o[i].vout, (unsigned long long)o[i].value, o[i].confirmed, o[i].height);
        }
      }
    } else {
      gz_script_history hi;
      r = gz_chain_script_history(&ch, sc, sl, &hi);
      if (r == GZ_CHAIN_OK) printf("confirmed=%llu\nmempool=%llu\n", (unsigned long long)hi.confirmed_txs, (unsigned long long)hi.mempool_txs);
    }
    free(sc);
  } else if (strcmp(cmd, "outspend") == 0 && argc > 6) {
    gz_outspend os;
    txid_arg(argv[5], id);
    r = gz_chain_outspend(&ch, id, (uint32_t)atoi(argv[6]), &os);
    if (r == GZ_CHAIN_OK) {
      printf("spent=%d\nconfirmed=%d\nheight=%u\nvin=%u\n", os.spent, os.confirmed, os.height, os.spender_vin);
      hex("spender", os.spender_txid);
    }
  } else if (strcmp(cmd, "broadcast") == 0 && argc > 5) {
    size_t n;
    uint8_t *tx = unhex(argv[5], &n);
    gz_broadcast_result br;
    r = gz_chain_broadcast(&ch, tx, n, &br);
    if (r == GZ_CHAIN_OK) {
      hex("txid", br.txid);
      printf("already_known=%d\n", br.already_known);
    } else {
      printf("reason=%s\n", br.reason);
    }
    free(tx);
  } else if (strcmp(cmd, "package") == 0 && argc > 6) {
    size_t pn, cn;
    uint8_t *p = unhex(argv[5], &pn), *k = unhex(argv[6], &cn);
    gz_package_result pr;
    r = gz_chain_broadcast_package(&ch, p, pn, k, cn, &pr);
    printf("parent=%s\nchild=%s\nreason=%s\n", gz_chain_result_name(pr.parent.result),
           gz_chain_result_name(pr.child.result), pr.reason);
    free(p);
    free(k);
  } else if (strcmp(cmd, "fees") == 0) {
    gz_fee_estimates fe;
    r = gz_chain_fee_estimates(&ch, &fe);
    if (r == GZ_CHAIN_OK) printf("count=%zu\n", fe.count);
  } else if (strcmp(cmd, "minfee") == 0) {
    uint64_t m;
    r = gz_chain_mempool_min(&ch, &m);
    if (r == GZ_CHAIN_OK) printf("sat_per_kvb=%llu\n", (unsigned long long)m);
  } else if (strcmp(cmd, "state") == 0) {
    gz_chain_tip tip;
    r = gz_chain_tip_get(&ch, &tip);
  }
  printf("result=%s\n", gz_chain_result_name(r));
  state(&ch);
  gz_chain_destroy(&ch);
  gz_rpc_curl_destroy(&t);
  return 0;
}

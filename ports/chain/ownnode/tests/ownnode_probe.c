/*
 * A small probe of the own-node backend over the real libcurl transport,
 * for tests/ownnode_regtest.py: one port call against a node on this
 * machine, its result and answer printed as key=value lines. Regtest only
 * (it allows the local test chain itself); tests only, never installed.
 *
 * usage: ownnode_probe PORT COOKIE_PATH FLOOR CMD [ARGS...]
 *   tip | header H | summary H | status TXID | confirm TXID N | raw TXID |
 *   proof TXID | outputs SCRIPT_HEX | history SCRIPT_HEX | outspend TXID VOUT |
 *   broadcast TX_HEX | package PARENT_HEX CHILD_HEX | fees | minfee | state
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

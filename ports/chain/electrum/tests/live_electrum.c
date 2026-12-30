/*
 * The live test's client (ctest chain_electrum_live, tests/electrum_regtest.py):
 * the real backend over the real libcurl stream, TLS included, against a
 * server on this machine. One call per run; the script compares what it
 * prints with the regtest node.
 *
 *   chain_live_electrum HOST PORT PIN|-|plain CMD [ARG]
 *     PIN: the server key's SHA-256 (hex, as sha256sum prints it), - for
 *          none (the CA store then decides; the script passes a CA file of
 *          its own through GZ_LIVE_CA_FILE), or plain for plain TCP
 *     CMD: tip | outputs SCRIPTHEX | status TXID | broadcast TXHEX |
 *          twice (the tip, a line read from stdin, the tip again)
 *
 * Printed: "result NAME" for the call, then its fields, then
 * "cert refused=0|1 seen=HEX|-".
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/chain.h"
#include "gazpacho/chain_electrum.h"

static void hex_of(const uint8_t *b, size_t n, char *out) {
  for (size_t i = 0; i < n; i++) snprintf(out + 2 * i, 3, "%02x", b[i]);
}

static void print_cert(gz_chain *c) {
  gz_electrum_state es;
  char h[2 * GZ_HASH_LEN + 1] = "-";
  if (!gz_electrum_get_state(c, &es)) return;
  if (es.cert_seen_known) hex_of(es.cert_seen, GZ_HASH_LEN, h);
  printf("cert refused=%d seen=%s\n", es.cert_refused ? 1 : 0, h);
}

static void print_tip(gz_chain *c) {
  gz_chain_tip tip;
  char h[2 * GZ_HASH_LEN + 1];
  memset(&tip, 0, sizeof tip);
  gz_chain_result r = gz_chain_tip_get(c, &tip);
  printf("result %s\n", gz_chain_result_name(r));
  if (r == GZ_CHAIN_OK) {
    gz_hash_to_hex(tip.hash, h);
    printf("tip %u %s\n", (unsigned)tip.height, h);
  }
}

int main(int argc, char **argv) {
  if (argc < 5) {
    fprintf(stderr, "usage: chain_live_electrum HOST PORT PIN|- CMD [ARG]\n");
    return 2;
  }
  gz_network_allow_regtest(true);
  gz_electrum_config cfg;
  gz_electrum_config_default(&cfg);
  cfg.host = argv[1];
  cfg.port = (uint16_t)atoi(argv[2]);
  cfg.network = GZ_NET_REGTEST;
  cfg.operator_id = "live";
  cfg.timeout_ms = 3000;
  cfg.max_attempts = 2; /* the "twice" call finds its connection closed */
  cfg.backoff_ms = 100;
  cfg.min_interval_ms = 0;
  if (strcmp(argv[3], "plain") == 0) {
    cfg.tls = false; /* plain TCP: only to this machine */
  } else if (strcmp(argv[3], "-") != 0) {
    size_t n = 0;
    if (!gz_hex_decode(argv[3], strlen(argv[3]), cfg.cert_pin, GZ_HASH_LEN, &n) || n != GZ_HASH_LEN) {
      fprintf(stderr, "bad pin\n");
      return 2;
    }
    cfg.cert_pinned = true;
  }
  gz_stream_curl_config sc;
  memset(&sc, 0, sizeof sc);
  sc.ca_file = getenv("GZ_LIVE_CA_FILE");
  gz_stream stream;
  if (!gz_stream_curl_create(&stream, &sc)) {
    fprintf(stderr, "no stream\n");
    return 2;
  }
  gz_chain c;
  gz_chain_result r = gz_electrum_create(&cfg, &stream, &c);
  if (r != GZ_CHAIN_OK) {
    printf("result %s\n", gz_chain_result_name(r));
    gz_stream_curl_destroy(&stream);
    return 0;
  }
  const char *cmd = argv[4];
  const char *arg = argc > 5 ? argv[5] : "";
  char h[2 * GZ_HASH_LEN + 1];
  if (strcmp(cmd, "tip") == 0) {
    print_tip(&c);
  } else if (strcmp(cmd, "twice") == 0) {
    print_tip(&c);
    fflush(stdout);
    char line[64];
    if (fgets(line, sizeof line, stdin) == NULL) return 2;
    print_tip(&c);
  } else if (strcmp(cmd, "outputs") == 0) {
    static uint8_t script[10000];
    static gz_chain_output outs[64];
    size_t slen = 0, n = 0;
    if (!gz_hex_decode(arg, strlen(arg), script, sizeof script, &slen)) return 2;
    r = gz_chain_script_outputs(&c, script, slen, outs, 64, &n, NULL);
    printf("result %s\n", gz_chain_result_name(r));
    for (size_t i = 0; r == GZ_CHAIN_OK && i < n; i++) {
      char b[2 * GZ_HASH_LEN + 1] = "-";
      gz_hash_to_hex(outs[i].txid, h);
      if (outs[i].confirmed) gz_hash_to_hex(outs[i].block_hash, b);
      printf("out %s %u %llu %d %u %s\n", h, (unsigned)outs[i].vout, (unsigned long long)outs[i].value,
             outs[i].confirmed ? 1 : 0, (unsigned)outs[i].height, b);
    }
  } else if (strcmp(cmd, "status") == 0) {
    uint8_t txid[GZ_HASH_LEN];
    gz_tx_status st;
    memset(&st, 0, sizeof st);
    if (!gz_hash_from_hex(arg, strlen(arg), txid)) return 2;
    r = gz_chain_tx_status(&c, txid, &st);
    printf("result %s\n", gz_chain_result_name(r));
    if (r == GZ_CHAIN_OK) {
      gz_hash_to_hex(st.block_hash, h);
      printf("status %d %u %s\n", (int)st.state, (unsigned)st.height, h);
    }
  } else if (strcmp(cmd, "broadcast") == 0) {
    static uint8_t raw[GZ_TX_MAX_BYTES];
    size_t len = 0;
    gz_broadcast_result br;
    memset(&br, 0, sizeof br);
    if (!gz_hex_decode(arg, strlen(arg), raw, sizeof raw, &len)) return 2;
    r = gz_chain_broadcast(&c, raw, len, &br);
    printf("result %s\n", gz_chain_result_name(r));
    gz_hash_to_hex(br.txid, h);
    printf("broadcast %s %d %s\n", h, br.already_known ? 1 : 0, br.reason);
  } else {
    fprintf(stderr, "unknown command\n");
    return 2;
  }
  print_cert(&c);
  gz_chain_destroy(&c);
  gz_stream_curl_destroy(&stream);
  return 0;
}

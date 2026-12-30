/* The Esplora backend against a fake transport loaded with recorded signet
 * answers: every call, malformed answers, retries, rate limit, time limits
 * and size caps. */
#define _POSIX_C_SOURCE 200809L
#include "test.h"

#include <pthread.h>
#include <stdatomic.h>
#include <time.h>

#include "../esplora_parse.h"
#include "gazpacho/chain_esplora.h"

#define BASE "https://chain.test/signet/api"

typedef struct fixture {
  fake_http fake;
  gz_chain chain;
} fixture;

static void fx_open(fixture *x) {
  gz_esplora_config cfg;
  gz_http http;
  fake_init(&x->fake);
  fake_load_honest(&x->fake, BASE, false);
  http = fake_transport(&x->fake);
  gz_esplora_config_default(&cfg);
  cfg.base_url = BASE;
  if (gz_esplora_create(&cfg, &http, &x->chain) != GZ_CHAIN_OK) {
    fprintf(stderr, "cannot create backend\n");
    exit(2);
  }
}

/* A backend with a pacer; with `shared`, on that fixture's transport and clock instead of a new one. */
static void fx_open_paced(fixture *x, gz_esplora_pacer *p, fake_http *shared) {
  gz_esplora_config cfg;
  gz_http http;
  if (!shared) {
    fake_init(&x->fake);
    fake_load_honest(&x->fake, BASE, false);
  }
  http = fake_transport(shared ? shared : &x->fake);
  gz_esplora_config_default(&cfg);
  cfg.base_url = BASE;
  cfg.pacer = p;
  if (gz_esplora_create(&cfg, &http, &x->chain) != GZ_CHAIN_OK) {
    fprintf(stderr, "cannot create backend\n");
    exit(2);
  }
}

/* A backend that waits out a 429 up to `waits` times (gz_esplora_config.throttle_waits). */
static void fx_open_throttled(fixture *x, uint32_t waits) {
  gz_esplora_config cfg;
  gz_http http;
  fake_init(&x->fake);
  fake_load_honest(&x->fake, BASE, false);
  http = fake_transport(&x->fake);
  gz_esplora_config_default(&cfg);
  cfg.base_url = BASE;
  cfg.throttle_waits = waits;
  if (gz_esplora_create(&cfg, &http, &x->chain) != GZ_CHAIN_OK) {
    fprintf(stderr, "cannot create backend\n");
    exit(2);
  }
}

static void fx_close(fixture *x) {
  gz_chain_destroy(&x->chain);
  fake_free(&x->fake);
}

/* The body of GET /scripthash/{hash} with these counts, consistent. */
static const char *stats_body(char *buf, size_t cap, const char *hash, unsigned confirmed, unsigned mempool) {
  snprintf(buf, cap,
           "{\"scripthash\":\"%s\",\"chain_stats\":{\"funded_txo_count\":%u,\"funded_txo_sum\":%u,"
           "\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":%u},\"mempool_stats\":{\"funded_txo_count\":%u,"
           "\"funded_txo_sum\":%u,\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":%u}}",
           hash, confirmed, confirmed * 1000u, confirmed, mempool, mempool * 1000u, mempool);
  return buf;
}

/* ---- creation ---- */

static void test_create_validates(test_state *T) {
  fake_http fake;
  gz_esplora_config cfg;
  gz_chain c;
  fake_init(&fake);
  gz_http http = fake_transport(&fake);
  gz_esplora_config_default(&cfg);
  CHECK(cfg.timeout_ms > 0 && cfg.max_attempts >= 1 && cfg.min_interval_ms > 0);
  CHECK_RESULT(gz_esplora_create(&cfg, &http, &c), GZ_CHAIN_INVALID_ARG); /* no address */
  static const char *bad[] = {
      "",
      "mempool.space/signet/api",
      "ftp://mempool.space/api",
      "https://",
      "https://mempool.space/signet/api/",          /* trailing slash */
      "https://mempool.space/api?x=1",              /* query */
      "https://mempool.space/api#frag",
      "https://user@mempool.space/api",             /* credentials */
      "https://mempool.space/a pi",
      "https://mempool.space/api\r\nHost: evil",    /* header injection */
      "https://mempool.space/%2e%2e/api",
  };
  for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
    cfg.base_url = bad[i];
    CHECK_RESULT(gz_esplora_create(&cfg, &http, &c), GZ_CHAIN_INVALID_ARG);
    CHECK(c.ctx == NULL);
  }
  char longurl[400];
  memset(longurl, 'a', sizeof longurl);
  memcpy(longurl, "https://", 8);
  longurl[sizeof longurl - 1] = '\0';
  cfg.base_url = longurl;
  CHECK_RESULT(gz_esplora_create(&cfg, &http, &c), GZ_CHAIN_INVALID_ARG);

  cfg.base_url = BASE;
  cfg.timeout_ms = 0; /* a request without a time limit is refused */
  CHECK_RESULT(gz_esplora_create(&cfg, &http, &c), GZ_CHAIN_INVALID_ARG);
  gz_esplora_config_default(&cfg);
  cfg.base_url = BASE;
  cfg.max_attempts = 0;
  CHECK_RESULT(gz_esplora_create(&cfg, &http, &c), GZ_CHAIN_INVALID_ARG);
  cfg.max_attempts = 100; /* unbounded retries are refused */
  CHECK_RESULT(gz_esplora_create(&cfg, &http, &c), GZ_CHAIN_INVALID_ARG);
  gz_esplora_config_default(&cfg);
  cfg.base_url = BASE;
  cfg.max_response_bytes = (size_t)1 << 30;
  CHECK_RESULT(gz_esplora_create(&cfg, &http, &c), GZ_CHAIN_INVALID_ARG);
  gz_esplora_config_default(&cfg);
  cfg.base_url = BASE;
  gz_http broken = http;
  broken.sleep_ms = NULL;
  CHECK_RESULT(gz_esplora_create(&cfg, &broken, &c), GZ_CHAIN_INVALID_ARG);

  CHECK_RESULT(gz_esplora_create(&cfg, &http, &c), GZ_CHAIN_OK);
  gz_chain_destroy(&c);
  CHECK(c.ctx == NULL && c.ops == NULL);
  gz_chain_destroy(&c); /* twice is harmless */
  gz_chain_destroy(NULL);
  fake_free(&fake);
}

static void test_argument_checks(test_state *T) {
  fixture x;
  gz_chain_tip tip;
  gz_tx_status st;
  gz_chain_output outs[2];
  uint8_t txid[GZ_HASH_LEN] = {0}, buf[8];
  size_t n;
  fx_open(&x);
  gz_chain none = {NULL, NULL};
  CHECK_RESULT(gz_chain_tip_get(NULL, &tip), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_tip_get(&none, &tip), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_tip_get(&x.chain, NULL), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_tx_status(&x.chain, NULL, &st), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_block_hash(&x.chain, GZ_MAX_HEIGHT + 1u, txid), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_script_outputs(&x.chain, buf, 0, outs, 2, &n, NULL), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_script_outputs(&x.chain, buf, GZ_SCRIPT_MAX_LEN + 1, outs, 2, &n, NULL),
               GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_script_outputs(&x.chain, buf, 4, outs, 0, &n, NULL), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_raw_tx(&x.chain, txid, buf, 0, &n), GZ_CHAIN_INVALID_ARG);
  CHECK(x.fake.requests == 0); /* nothing was sent for any of these */
  fx_close(&x);
}

/* ---- tip, block hash, header ---- */

static void test_tip(test_state *T) {
  fixture x;
  gz_chain_tip tip;
  uint8_t want[GZ_HASH_LEN];
  fx_open(&x);
  CHECK_RESULT(gz_chain_tip_get(&x.chain, &tip), GZ_CHAIN_OK);
  test_hash(HASH_329439, want);
  CHECK(tip.height == TIP_HEIGHT);
  CHECK(memcmp(tip.hash, want, GZ_HASH_LEN) == 0);
  CHECK(x.fake.requests == 2 && x.fake.unexpected == 0);
  CHECK(fake_hits(&x.fake, false, BASE "/blocks/tip/height") == 1);
  CHECK(fake_hits(&x.fake, false, BASE "/block-height/329439") == 1);

  static const char *bad_heights[] = {"",       "abc",     "-1",       "329439\n",  " 329439",
                                      "0329439", "3.5",    "1e5",      "4294967296", "2147483648",
                                      "329439x", "0x10",   "+5",       "329 439"};
  for (size_t i = 0; i < sizeof bad_heights / sizeof bad_heights[0]; i++) {
    fake_set(&x.fake, false, BASE "/blocks/tip/height", 200, bad_heights[i]);
    CHECK_RESULT(gz_chain_tip_get(&x.chain, &tip), GZ_CHAIN_MALFORMED);
  }
  /* a server whose own tip has no block */
  fake_set(&x.fake, false, BASE "/blocks/tip/height", 200, "329440");
  CHECK_RESULT(gz_chain_tip_get(&x.chain, &tip), GZ_CHAIN_MALFORMED);
  fx_close(&x);
}

static void test_block_hash(test_state *T) {
  fixture x;
  uint8_t h[GZ_HASH_LEN], want[GZ_HASH_LEN];
  fx_open(&x);
  CHECK_RESULT(gz_chain_block_hash(&x.chain, 329438, h), GZ_CHAIN_OK);
  test_hash(HASH_329438, want);
  CHECK(memcmp(h, want, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_block_hash(&x.chain, 329440, h), GZ_CHAIN_NOT_FOUND);
  fake_set(&x.fake, false, BASE "/block-height/7", 400, "Invalid number");
  CHECK_RESULT(gz_chain_block_hash(&x.chain, 7, h), GZ_CHAIN_REJECTED);
  fake_set(&x.fake, false, BASE "/block-height/7", 301, "moved");
  CHECK_RESULT(gz_chain_block_hash(&x.chain, 7, h), GZ_CHAIN_MALFORMED);
  fake_set(&x.fake, false, BASE "/block-height/7", 204, "");
  CHECK_RESULT(gz_chain_block_hash(&x.chain, 7, h), GZ_CHAIN_MALFORMED);

  static const char *bad[] = {
      "",
      "0000000e272942ba41a93bf06e25f0171c0efc02710e7cd58735243e712a1cf",    /* 63 */
      "0000000E272942BA41A93BF06E25F0171C0EFC02710E7CD58735243E712A1CF4",   /* upper case */
      "0000000e272942ba41a93bf06e25f0171c0efc02710e7cd58735243e712a1cfg",   /* not hex */
      "\"0000e272942ba41a93bf06e25f0171c0efc02710e7cd58735243e712a1cf4\"", /* quoted */
      "0000000e272942ba41a93bf06e25f0171c0efc02710e7cd58735243e712a1c\n",    /* newline */
      "<html>Just a moment...</html>",
  };
  for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
    fake_set(&x.fake, false, BASE "/block-height/7", 200, bad[i]);
    CHECK_RESULT(gz_chain_block_hash(&x.chain, 7, h), GZ_CHAIN_MALFORMED);
  }
  fx_close(&x);
}

static void test_block_header(test_state *T) {
  fixture x;
  uint8_t hdr[GZ_HEADER_LEN], hash[GZ_HASH_LEN], want[GZ_HASH_LEN];
  size_t len;
  fx_open(&x);
  CHECK_RESULT(gz_chain_block_header(&x.chain, 329438, hdr), GZ_CHAIN_OK);
  gz_header_hash(hdr, hash);
  test_hash(HASH_329438, want);
  CHECK(memcmp(hash, want, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_block_header(&x.chain, 329440, hdr), GZ_CHAIN_NOT_FOUND);

  /* a header that is real but is not the block the server named */
  char *other = test_read_data("header_329437.txt", &len);
  fake_set(&x.fake, false, BASE "/block/" HASH_329438 "/header", 200, other);
  CHECK_RESULT(gz_chain_block_header(&x.chain, 329438, hdr), GZ_CHAIN_MALFORMED);
  /* one changed character */
  char *real = test_read_data("header_329438.txt", &len);
  real[100] = real[100] == '0' ? '1' : '0';
  fake_set(&x.fake, false, BASE "/block/" HASH_329438 "/header", 200, real);
  CHECK_RESULT(gz_chain_block_header(&x.chain, 329438, hdr), GZ_CHAIN_MALFORMED);
  real[158] = '\0'; /* too short */
  fake_set(&x.fake, false, BASE "/block/" HASH_329438 "/header", 200, real);
  CHECK_RESULT(gz_chain_block_header(&x.chain, 329438, hdr), GZ_CHAIN_MALFORMED);
  fake_set(&x.fake, false, BASE "/block/" HASH_329438 "/header", 200, "zz");
  CHECK_RESULT(gz_chain_block_header(&x.chain, 329438, hdr), GZ_CHAIN_MALFORMED);
  /* the server named a hash and then denies having it */
  fake_set(&x.fake, false, BASE "/block/" HASH_329438 "/header", 404, "Block not found");
  CHECK_RESULT(gz_chain_block_header(&x.chain, 329438, hdr), GZ_CHAIN_MALFORMED);
  free(other);
  free(real);
  fx_close(&x);
}

/* ---- transaction status ---- */

static void test_tx_status(test_state *T) {
  fixture x;
  gz_tx_status st;
  uint8_t a[GZ_HASH_LEN], none[GZ_HASH_LEN], sp[GZ_HASH_LEN], want[GZ_HASH_LEN];
  fx_open(&x);
  test_hash(TX_A, a);
  test_hash(TX_NONE, none);
  test_hash(TX_SPENDER, sp);

  CHECK_RESULT(gz_chain_tx_status(&x.chain, a, &st), GZ_CHAIN_OK);
  test_hash(HASH_329438, want);
  CHECK(st.state == GZ_TX_CONFIRMED && st.height == 329438);
  CHECK(memcmp(st.block_hash, want, GZ_HASH_LEN) == 0);
  CHECK(st.tip_height == TIP_HEIGHT && st.claimed_confirmations == 2);

  /* never seen: status says unconfirmed and the transaction itself is absent */
  CHECK_RESULT(gz_chain_tx_status(&x.chain, none, &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_UNKNOWN && st.claimed_confirmations == 0);

  /* in the mempool: unconfirmed and the transaction is served */
  fake_set(&x.fake, false, BASE "/tx/" TX_SPENDER "/status", 200, "{\"confirmed\":false}");
  CHECK_RESULT(gz_chain_tx_status(&x.chain, sp, &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_MEMPOOL && st.height == 0 && st.claimed_confirmations == 0);

  /* "in the mempool", but the bytes served are another transaction */
  fake_set_file(&x.fake, BASE "/tx/" TX_SPENDER "/hex", 200, "tx_a_hex.txt");
  CHECK_RESULT(gz_chain_tx_status(&x.chain, sp, &st), GZ_CHAIN_MALFORMED);

  /* confirmed above the server's own tip */
  fake_set(&x.fake, false, BASE "/blocks/tip/height", 200, "329437");
  CHECK_RESULT(gz_chain_tx_status(&x.chain, a, &st), GZ_CHAIN_MALFORMED);
  CHECK(st.state == GZ_TX_UNKNOWN); /* nothing leaked into the output */

  /* status endpoint answering 404 is taken as unknown */
  fake_set(&x.fake, false, BASE "/tx/" TX_A "/status", 404, "Transaction not found");
  CHECK_RESULT(gz_chain_tx_status(&x.chain, a, &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_UNKNOWN);
  fake_set(&x.fake, false, BASE "/tx/" TX_A "/status", 400, "Invalid hex string");
  CHECK_RESULT(gz_chain_tx_status(&x.chain, a, &st), GZ_CHAIN_REJECTED);
  fx_close(&x);
}

#define H38 "\"" HASH_329438 "\""

static void test_status_parser_strict(test_state *T) {
  gz_es_status st;
  const char *good = "{\"confirmed\":true,\"block_height\":329438,\"block_hash\":" H38 ",\"block_time\":1793823982}";
  CHECK(gz_es_parse_status(good, strlen(good), &st) && st.confirmed && st.height == 329438);
  const char *reordered = "{\"block_time\":1,\"block_hash\":" H38 ",\"confirmed\":true,\"block_height\":5}";
  CHECK(gz_es_parse_status(reordered, strlen(reordered), &st) && st.height == 5);
  CHECK(gz_es_parse_status("{\"confirmed\":false}", 19, &st) && !st.confirmed);
  static const char *bad[] = {
      "",
      "{}",
      "[]",
      "null",
      "true",
      "\"confirmed\"",
      "{\"confirmed\":1}",
      "{\"confirmed\":\"true\"}",
      "{\"confirmed\":null}",
      "{\"confirmed\":true}", /* confirmed with no block */
      "{\"confirmed\":true,\"block_height\":329438,\"block_time\":1}",
      "{\"confirmed\":true,\"block_height\":329438,\"block_hash\":" H38 "}",
      "{\"confirmed\":true,\"block_hash\":" H38 ",\"block_time\":1}",
      "{\"confirmed\":false,\"block_height\":329438}", /* unconfirmed with a block */
      "{\"confirmed\":false,\"block_height\":null}",
      "{\"confirmed\":true,\"block_height\":-1,\"block_hash\":" H38 ",\"block_time\":1}",
      "{\"confirmed\":true,\"block_height\":329438.0,\"block_hash\":" H38 ",\"block_time\":1}",
      "{\"confirmed\":true,\"block_height\":\"329438\",\"block_hash\":" H38 ",\"block_time\":1}",
      "{\"confirmed\":true,\"block_height\":99999999999,\"block_hash\":" H38 ",\"block_time\":1}",
      "{\"confirmed\":true,\"block_height\":2147483648,\"block_hash\":" H38 ",\"block_time\":1}",
      "{\"confirmed\":true,\"block_height\":1,\"block_hash\":\"abcd\",\"block_time\":1}",
      "{\"confirmed\":true,\"block_height\":1,\"block_hash\":7,\"block_time\":1}",
      "{\"confirmed\":true,\"block_height\":1,\"block_hash\":" H38 ",\"block_time\":-5}",
      "{\"confirmed\":true,\"block_height\":1,\"block_hash\":" H38 ",\"block_time\":99999999999}",
      "{\"confirmed\":true,\"block_height\":1,\"block_hash\":" H38 ",\"block_time\":1,\"extra\":0}",
      "{\"confirmed\":true,\"block_height\":1,\"block_height\":2,\"block_hash\":" H38 ",\"block_time\":1}",
      "{\"confirmed\":false,\"confirmed\":true,\"block_height\":1,\"block_hash\":" H38 ",\"block_time\":1}",
      "{\"Confirmed\":false}",
      "{\"confirmed\":false} x",
      "{\"confirmed\":false}{\"confirmed\":true}",
      "[{\"confirmed\":false}]",
  };
  for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
    T->checks++;
    if (gz_es_parse_status(bad[i], strlen(bad[i]), &st)) {
      T->failed++;
      fprintf(stderr, "  accepted malformed status #%zu: %s\n", i, bad[i]);
    }
  }
}

/* ---- outputs paying a script ---- */

static void test_script_outputs(test_state *T) {
  fixture x;
  gz_chain_output outs[4];
  uint8_t script[64], a[GZ_HASH_LEN], h38[GZ_HASH_LEN];
  size_t script_len = 0, n = 99;
  fx_open(&x);
  CHECK(gz_hex_decode(SCRIPT_A2, strlen(SCRIPT_A2), script, sizeof script, &script_len));
  test_hash(TX_A, a);
  test_hash(HASH_329438, h38);

  CHECK_RESULT(gz_chain_script_outputs(&x.chain, script, script_len, outs, 4, &n, NULL), GZ_CHAIN_OK);
  CHECK(n == 1);
  CHECK(memcmp(outs[0].txid, a, GZ_HASH_LEN) == 0 && outs[0].vout == 2 && outs[0].value == 43000);
  CHECK(outs[0].confirmed && outs[0].height == 329438);
  CHECK(memcmp(outs[0].block_hash, h38, GZ_HASH_LEN) == 0);
  /* the lookup key is SHA-256(script) in hash order, not reversed: only that
   * address is routed in the fake, as only that one answers on real servers */
  CHECK(strcmp(x.fake.last_url, BASE "/scripthash/" SCRIPT_A2_HASH "/utxo") == 0);
  CHECK(x.fake.unexpected == 0);

  fake_set(&x.fake, false, BASE "/scripthash/" SCRIPT_A2_HASH "/utxo", 200, "[]");
  CHECK_RESULT(gz_chain_script_outputs(&x.chain, script, script_len, outs, 4, &n, NULL), GZ_CHAIN_OK);
  CHECK(n == 0);

  /* two entries, one in the mempool, returned sorted by txid then vout */
  const char *two =
      "[{\"txid\":\"" TX_SPENDER "\",\"vout\":1,\"status\":{\"confirmed\":false},\"value\":5},"
      "{\"txid\":\"" TX_A "\",\"vout\":2,\"status\":{\"confirmed\":true,\"block_height\":329438,"
      "\"block_hash\":" H38 ",\"block_time\":1793823982},\"value\":43000}]";
  fake_set(&x.fake, false, BASE "/scripthash/" SCRIPT_A2_HASH "/utxo", 200, two);
  CHECK_RESULT(gz_chain_script_outputs(&x.chain, script, script_len, outs, 4, &n, NULL), GZ_CHAIN_OK);
  CHECK(n == 2);
  CHECK(memcmp(outs[0].txid, outs[1].txid, GZ_HASH_LEN) < 0);
  int mempool_entries = (!outs[0].confirmed) + (!outs[1].confirmed);
  CHECK(mempool_entries == 1);

  /* more entries than the caller has room for */
  CHECK_RESULT(gz_chain_script_outputs(&x.chain, script, script_len, outs, 1, &n, NULL),
               GZ_CHAIN_TOO_LARGE);
  CHECK(n == 0);
  fx_close(&x);
}

/* Follow-up of review B of PR 93, H-1: whether an address was ever used,
 * spent outputs too, from GET /scripthash/{hash}; strict, and size-capped. */
static void test_script_history(test_state *T) {
  fixture x;
  gz_script_history h;
  uint8_t script[64];
  size_t script_len = 0;
  char body[600];
  static char huge[4000];
  const char *url = BASE "/scripthash/" SCRIPT_A2_HASH;
  fx_open(&x);
  CHECK(gz_hex_decode(SCRIPT_A2, strlen(SCRIPT_A2), script, sizeof script, &script_len));
  /* used: two transactions in blocks (one spent what the other paid), one in the mempool */
  fake_set(&x.fake, false, url, 200,
           "{\"scripthash\":\"" SCRIPT_A2_HASH "\",\"chain_stats\":{\"funded_txo_count\":1,\"funded_txo_sum\":43000,"
           "\"spent_txo_count\":1,\"spent_txo_sum\":43000,\"tx_count\":2},\"mempool_stats\":{\"funded_txo_count\":1,"
           "\"funded_txo_sum\":5,\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":1}}");
  CHECK_RESULT(gz_chain_script_history(&x.chain, script, script_len, &h), GZ_CHAIN_OK);
  CHECK(h.confirmed_txs == 2 && h.mempool_txs == 1);
  CHECK(strcmp(x.fake.last_url, url) == 0);   /* the hash in hash order, as for /utxo */
  CHECK(x.fake.last_cap <= 1024);
  /* never used */
  fake_set(&x.fake, false, url, 200, stats_body(body, sizeof body, SCRIPT_A2_HASH, 0, 0));
  CHECK_RESULT(gz_chain_script_history(&x.chain, script, script_len, &h), GZ_CHAIN_OK);
  CHECK(h.confirmed_txs == 0 && h.mempool_txs == 0);
  /* hostile or broken answers */
  static const char *const bad[] = {
      /* another script's stats */
      "{\"scripthash\":\"" SCRIPT_A2_HASH_OTHER "\",\"chain_stats\":{\"funded_txo_count\":0,\"funded_txo_sum\":0,"
      "\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":0},\"mempool_stats\":{\"funded_txo_count\":0,"
      "\"funded_txo_sum\":0,\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":0}}",
      /* no tx_count */
      "{\"scripthash\":\"" SCRIPT_A2_HASH "\",\"chain_stats\":{\"funded_txo_count\":0,\"funded_txo_sum\":0,"
      "\"spent_txo_count\":0,\"spent_txo_sum\":0},\"mempool_stats\":{\"funded_txo_count\":0,"
      "\"funded_txo_sum\":0,\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":0}}",
      /* no mempool_stats */
      "{\"scripthash\":\"" SCRIPT_A2_HASH "\",\"chain_stats\":{\"funded_txo_count\":0,\"funded_txo_sum\":0,"
      "\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":0}}",
      /* a key nobody sends */
      "{\"scripthash\":\"" SCRIPT_A2_HASH "\",\"extra\":1,\"chain_stats\":{\"funded_txo_count\":0,\"funded_txo_sum\":0,"
      "\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":0},\"mempool_stats\":{\"funded_txo_count\":0,"
      "\"funded_txo_sum\":0,\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":0}}",
      /* a count as a string */
      "{\"scripthash\":\"" SCRIPT_A2_HASH "\",\"chain_stats\":{\"funded_txo_count\":0,\"funded_txo_sum\":0,"
      "\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":\"1\"},\"mempool_stats\":{\"funded_txo_count\":0,"
      "\"funded_txo_sum\":0,\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":0}}",
      /* a negative count */
      "{\"scripthash\":\"" SCRIPT_A2_HASH "\",\"chain_stats\":{\"funded_txo_count\":0,\"funded_txo_sum\":0,"
      "\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":-1},\"mempool_stats\":{\"funded_txo_count\":0,"
      "\"funded_txo_sum\":0,\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":0}}",
      /* transactions with no output funded or spent */
      "{\"scripthash\":\"" SCRIPT_A2_HASH "\",\"chain_stats\":{\"funded_txo_count\":0,\"funded_txo_sum\":0,"
      "\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":3},\"mempool_stats\":{\"funded_txo_count\":0,"
      "\"funded_txo_sum\":0,\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":0}}",
      /* in blocks, more spent than was ever funded */
      "{\"scripthash\":\"" SCRIPT_A2_HASH "\",\"chain_stats\":{\"funded_txo_count\":1,\"funded_txo_sum\":5,"
      "\"spent_txo_count\":2,\"spent_txo_sum\":5,\"tx_count\":2},\"mempool_stats\":{\"funded_txo_count\":0,"
      "\"funded_txo_sum\":0,\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":0}}",
      /* a key twice */
      "{\"scripthash\":\"" SCRIPT_A2_HASH "\",\"chain_stats\":{\"funded_txo_count\":0,\"funded_txo_count\":0,"
      "\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":0},\"mempool_stats\":{\"funded_txo_count\":0,"
      "\"funded_txo_sum\":0,\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":0}}",
      /* the hash in upper case */
      "{\"scripthash\":\"" SCRIPT_A2_HASH_UPPER "\",\"chain_stats\":{\"funded_txo_count\":0,\"funded_txo_sum\":0,"
      "\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":0},\"mempool_stats\":{\"funded_txo_count\":0,"
      "\"funded_txo_sum\":0,\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":0}}",
      "[]",
      "",
  };
  for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
    fake_set(&x.fake, false, url, 200, bad[i]);
    T->checks++;
    if (gz_chain_script_history(&x.chain, script, script_len, &h) != GZ_CHAIN_MALFORMED) {
      T->failed++;
      fprintf(stderr, "  accepted bad stats #%zu: %s\n", i, bad[i]);
    }
    CHECK(h.confirmed_txs == 0 && h.mempool_txs == 0);
  }
  /* refused, unknown path, too large */
  fake_set(&x.fake, false, url, 400, "Invalid scripthash");
  CHECK_RESULT(gz_chain_script_history(&x.chain, script, script_len, &h), GZ_CHAIN_REJECTED);
  fake_set(&x.fake, false, url, 404, "Not found");   /* no such route: no history here (P97-4) */
  CHECK_RESULT(gz_chain_script_history(&x.chain, script, script_len, &h), GZ_CHAIN_UNSUPPORTED);
  memset(huge, ' ', sizeof huge - 1);
  huge[sizeof huge - 1] = '\0';
  fake_set(&x.fake, false, url, 200, huge);
  CHECK_RESULT(gz_chain_script_history(&x.chain, script, script_len, &h), GZ_CHAIN_TOO_LARGE);
  fx_close(&x);
}

#define UTXO_OK_FIELDS "\"txid\":\"" TX_A "\",\"vout\":2,\"status\":{\"confirmed\":false},\"value\":43000"

static void test_utxo_parser_strict(test_state *T) {
  gz_chain_output outs[4];
  size_t n;
  const char *good = "[{" UTXO_OK_FIELDS "}]";
  CHECK(gz_es_parse_utxos(good, strlen(good), outs, 4, &n) == GZ_ES_PARSE_OK && n == 1);
  static const char *bad[] = {
      "",
      "{}",
      "null",
      "[1]",
      "[[]]",
      "[{}]",
      "[{" UTXO_OK_FIELDS "},]",
      "[{" UTXO_OK_FIELDS ",\"extra\":1}]",
      "[{\"txid\":\"" TX_A "\",\"vout\":2,\"status\":{\"confirmed\":false}}]",   /* no value */
      "[{\"txid\":\"" TX_A "\",\"vout\":2,\"value\":43000}]",                     /* no status */
      "[{\"vout\":2,\"status\":{\"confirmed\":false},\"value\":43000}]",          /* no txid */
      "[{\"txid\":\"" TX_A "\",\"status\":{\"confirmed\":false},\"value\":43000}]",
      "[{\"txid\":\"" TX_A "\",\"vout\":-2,\"status\":{\"confirmed\":false},\"value\":43000}]",
      "[{\"txid\":\"" TX_A "\",\"vout\":4294967296,\"status\":{\"confirmed\":false},\"value\":1}]",
      "[{\"txid\":\"" TX_A "\",\"vout\":2,\"status\":{\"confirmed\":false},\"value\":-1}]",
      "[{\"txid\":\"" TX_A "\",\"vout\":2,\"status\":{\"confirmed\":false},\"value\":4.3e4}]",
      "[{\"txid\":\"" TX_A "\",\"vout\":2,\"status\":{\"confirmed\":false},\"value\":43000.5}]",
      "[{\"txid\":\"" TX_A "\",\"vout\":2,\"status\":{\"confirmed\":false},\"value\":\"43000\"}]",
      /* more than 21 million bitcoin */
      "[{\"txid\":\"" TX_A "\",\"vout\":2,\"status\":{\"confirmed\":false},\"value\":2100000000000001}]",
      "[{\"txid\":\"" TX_A "\",\"vout\":2,\"status\":{\"confirmed\":false},\"value\":18446744073709551616}]",
      "[{\"txid\":\"8690\",\"vout\":2,\"status\":{\"confirmed\":false},\"value\":43000}]",
      "[{\"txid\":null,\"vout\":2,\"status\":{\"confirmed\":false},\"value\":43000}]",
      "[{\"txid\":\"" TX_A "\",\"vout\":2,\"status\":true,\"value\":43000}]",
      "[{\"txid\":\"" TX_A "\",\"vout\":2,\"status\":{\"confirmed\":true},\"value\":43000}]",
      /* the same outpoint twice */
      "[{" UTXO_OK_FIELDS "},{" UTXO_OK_FIELDS "}]",
  };
  for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
    T->checks++;
    if (gz_es_parse_utxos(bad[i], strlen(bad[i]), outs, 4, &n) != GZ_ES_PARSE_MALFORMED) {
      T->failed++;
      fprintf(stderr, "  accepted malformed utxo list #%zu: %s\n", i, bad[i]);
    }
  }
  /* exactly the largest amount is allowed */
  const char *max = "[{\"txid\":\"" TX_A "\",\"vout\":0,\"status\":{\"confirmed\":false},\"value\":2100000000000000}]";
  CHECK(gz_es_parse_utxos(max, strlen(max), outs, 4, &n) == GZ_ES_PARSE_OK &&
        outs[0].value == GZ_MAX_MONEY);

  /* a server claiming far more outputs than the caller has room for: the
   * count is taken from what is actually there, never from a number */
  static char many[60000];
  size_t pos = 0;
  many[pos++] = '[';
  for (int i = 0; i < 300; i++) {
    pos += (size_t)snprintf(many + pos, sizeof many - pos,
                            "%s{\"txid\":\"" TX_A "\",\"vout\":%d,\"status\":{\"confirmed\":false},\"value\":1}",
                            i ? "," : "", i);
  }
  many[pos++] = ']';
  gz_chain_output room[8];
  CHECK(gz_es_parse_utxos(many, pos, room, 8, &n) != GZ_ES_PARSE_OK);
  static gz_chain_output big[300];
  CHECK(gz_es_parse_utxos(many, pos, big, 300, &n) == GZ_ES_PARSE_OK && n == 300);
  CHECK(big[0].vout == 0 && big[299].vout == 299);
  CHECK(gz_es_parse_utxos(many, pos, big, 299, &n) == GZ_ES_PARSE_TOO_MANY);
}

/* ---- outspend ---- */

static void test_outspend(test_state *T) {
  fixture x;
  gz_outspend o;
  uint8_t a[GZ_HASH_LEN], sp[GZ_HASH_LEN], h39[GZ_HASH_LEN];
  fx_open(&x);
  test_hash(TX_A, a);
  test_hash(TX_SPENDER, sp);
  test_hash(HASH_329439, h39);

  CHECK_RESULT(gz_chain_outspend(&x.chain, a, 0, &o), GZ_CHAIN_OK);
  CHECK(o.spent && o.spender_vin == 0 && o.confirmed && o.height == 329439);
  CHECK(memcmp(o.spender_txid, sp, GZ_HASH_LEN) == 0);
  CHECK(memcmp(o.block_hash, h39, GZ_HASH_LEN) == 0);

  CHECK_RESULT(gz_chain_outspend(&x.chain, a, 2, &o), GZ_CHAIN_OK);
  CHECK(!o.spent && o.height == 0 && !o.confirmed);

  /* spent by a transaction still in the mempool */
  fake_set(&x.fake, false, BASE "/tx/" TX_A "/outspend/2", 200,
           "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":3,\"status\":{\"confirmed\":false}}");
  CHECK_RESULT(gz_chain_outspend(&x.chain, a, 2, &o), GZ_CHAIN_OK);
  CHECK(o.spent && o.spender_vin == 3 && !o.confirmed && o.height == 0);

  static const char *bad[] = {
      "",
      "{}",
      "[]",
      "{\"spent\":\"false\"}",
      "{\"spent\":0}",
      "{\"spent\":true}", /* spent, by nothing */
      "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":0}",
      "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"status\":{\"confirmed\":false}}",
      "{\"spent\":true,\"vin\":0,\"status\":{\"confirmed\":false}}",
      "{\"spent\":false,\"txid\":\"" TX_SPENDER "\"}", /* unspent, with a spender */
      "{\"spent\":false,\"vin\":0}",
      "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":-1,\"status\":{\"confirmed\":false}}",
      "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":4294967296,\"status\":{\"confirmed\":false}}",
      "{\"spent\":true,\"txid\":\"xyz\",\"vin\":0,\"status\":{\"confirmed\":false}}",
      "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":0,\"status\":{}}",
      "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":0,\"status\":{\"confirmed\":true}}",
      "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":0,\"status\":[]}",
      "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":0,\"status\":{\"confirmed\":false},\"x\":1}",
      "{\"spent\":false,\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":0,\"status\":{\"confirmed\":false}}",
  };
  for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
    fake_set(&x.fake, false, BASE "/tx/" TX_A "/outspend/2", 200, bad[i]);
    T->checks++;
    if (gz_chain_outspend(&x.chain, a, 2, &o) != GZ_CHAIN_MALFORMED) {
      T->failed++;
      fprintf(stderr, "  accepted malformed outspend #%zu: %s\n", i, bad[i]);
    }
    CHECK(!o.spent);
  }
  fx_close(&x);
}

/* ---- raw transaction ---- */

static void test_raw_tx(test_state *T) {
  fixture x;
  uint8_t a[GZ_HASH_LEN], none[GZ_HASH_LEN], buf[1024], check[GZ_HASH_LEN];
  size_t len = 0;
  fx_open(&x);
  test_hash(TX_A, a);
  test_hash(TX_NONE, none);

  CHECK_RESULT(gz_chain_raw_tx(&x.chain, a, buf, sizeof buf, &len), GZ_CHAIN_OK);
  CHECK(len == 244);
  CHECK(gz_txid_from_raw(buf, len, check) && memcmp(check, a, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_raw_tx(&x.chain, a, buf, 244, &len), GZ_CHAIN_OK); /* fits exactly */
  CHECK_RESULT(gz_chain_raw_tx(&x.chain, a, buf, 243, &len), GZ_CHAIN_TOO_LARGE);
  CHECK(len == 0);
  CHECK_RESULT(gz_chain_raw_tx(&x.chain, none, buf, sizeof buf, &len), GZ_CHAIN_NOT_FOUND);

  /* a real transaction, but not the one asked for */
  fake_set_file(&x.fake, BASE "/tx/" TX_A "/hex", 200, "tx_spender_hex.txt");
  CHECK_RESULT(gz_chain_raw_tx(&x.chain, a, buf, sizeof buf, &len), GZ_CHAIN_MALFORMED);
  CHECK(len == 0);

  size_t hex_len;
  char *hex = test_read_data("tx_a_hex.txt", &hex_len);
  hex[120] = hex[120] == '0' ? '1' : '0'; /* one output byte changed */
  fake_set(&x.fake, false, BASE "/tx/" TX_A "/hex", 200, hex);
  CHECK_RESULT(gz_chain_raw_tx(&x.chain, a, buf, sizeof buf, &len), GZ_CHAIN_MALFORMED);
  hex[hex_len - 1] = '\0'; /* odd number of characters */
  fake_set(&x.fake, false, BASE "/tx/" TX_A "/hex", 200, hex);
  CHECK_RESULT(gz_chain_raw_tx(&x.chain, a, buf, sizeof buf, &len), GZ_CHAIN_MALFORMED);
  fake_set(&x.fake, false, BASE "/tx/" TX_A "/hex", 200, "");
  CHECK_RESULT(gz_chain_raw_tx(&x.chain, a, buf, sizeof buf, &len), GZ_CHAIN_MALFORMED);
  fake_set(&x.fake, false, BASE "/tx/" TX_A "/hex", 200, "not hex at all");
  CHECK_RESULT(gz_chain_raw_tx(&x.chain, a, buf, sizeof buf, &len), GZ_CHAIN_MALFORMED);
  free(hex);
  fx_close(&x);
}

/* ---- Merkle proof ---- */

static void test_merkle_proof_call(test_state *T) {
  fixture x;
  gz_merkle_proof p;
  uint8_t a[GZ_HASH_LEN], none[GZ_HASH_LEN], hdr[GZ_HEADER_LEN];
  fx_open(&x);
  test_hash(TX_A, a);
  test_hash(TX_NONE, none);
  CHECK_RESULT(gz_chain_merkle_proof(&x.chain, a, &p), GZ_CHAIN_OK);
  CHECK(p.block_height == 329438 && p.pos == 1 && p.depth == 8);
  CHECK_RESULT(gz_chain_block_header(&x.chain, 329438, hdr), GZ_CHAIN_OK);
  CHECK(gz_merkle_verify(a, &p, hdr));
  CHECK_RESULT(gz_chain_merkle_proof(&x.chain, none, &p), GZ_CHAIN_NOT_FOUND);
  CHECK(p.depth == 0);
  fx_close(&x);
}

static void test_merkle_parser_strict(test_state *T) {
  gz_merkle_proof p;
  char buf[4096];
  const char *one_tx = "{\"block_height\":5,\"merkle\":[],\"pos\":0}";
  CHECK(gz_es_parse_merkle_proof(one_tx, strlen(one_tx), &p) && p.depth == 0);
  static const char *bad[] = {
      "",
      "{}",
      "[]",
      "{\"block_height\":5,\"merkle\":[]}",
      "{\"block_height\":5,\"pos\":0}",
      "{\"merkle\":[],\"pos\":0}",
      "{\"block_height\":5,\"merkle\":[],\"pos\":1}", /* position outside a tree of one */
      "{\"block_height\":5,\"merkle\":[\"" TX_A "\"],\"pos\":2}",
      "{\"block_height\":5,\"merkle\":[\"" TX_A "\"],\"pos\":-1}",
      "{\"block_height\":5,\"merkle\":[\"" TX_A "\"],\"pos\":4294967296}",
      "{\"block_height\":-5,\"merkle\":[\"" TX_A "\"],\"pos\":0}",
      "{\"block_height\":5,\"merkle\":[\"abcd\"],\"pos\":0}",
      "{\"block_height\":5,\"merkle\":[7],\"pos\":0}",
      "{\"block_height\":5,\"merkle\":[[\"" TX_A "\"]],\"pos\":0}",
      "{\"block_height\":5,\"merkle\":[null],\"pos\":0}",
      "{\"block_height\":5,\"merkle\":\"" TX_A "\",\"pos\":0}",
      "{\"block_height\":5,\"merkle\":{},\"pos\":0}",
      "{\"block_height\":5,\"merkle\":[],\"pos\":0,\"extra\":true}",
      "{\"block_height\":5,\"merkle\":[],\"merkle\":[],\"pos\":0}",
  };
  for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
    T->checks++;
    if (gz_es_parse_merkle_proof(bad[i], strlen(bad[i]), &p)) {
      T->failed++;
      fprintf(stderr, "  accepted malformed proof #%zu: %s\n", i, bad[i]);
    }
  }
  /* 32 nodes is the most accepted; 33 is refused */
  for (int count = 32; count <= 33; count++) {
    size_t pos = (size_t)snprintf(buf, sizeof buf, "{\"block_height\":5,\"merkle\":[");
    for (int i = 0; i < count; i++)
      pos += (size_t)snprintf(buf + pos, sizeof buf - pos, "%s\"" TX_A "\"", i ? "," : "");
    pos += (size_t)snprintf(buf + pos, sizeof buf - pos, "],\"pos\":7}");
    CHECK(gz_es_parse_merkle_proof(buf, pos, &p) == (count == 32));
  }
}

/* ---- broadcast ---- */

static size_t load_raw(const char *file, uint8_t *out, size_t cap) {
  size_t len, raw_len = 0;
  char *hex = test_read_data(file, &len);
  if (!gz_hex_decode(hex, len, out, cap, &raw_len)) exit(2);
  free(hex);
  return raw_len;
}

static void test_broadcast(test_state *T) {
  fixture x;
  gz_broadcast_result br;
  uint8_t raw[1024], a[GZ_HASH_LEN];
  size_t hex_len;
  fx_open(&x);
  size_t len = load_raw("tx_a_hex.txt", raw, sizeof raw);
  char *hex = test_read_data("tx_a_hex.txt", &hex_len);
  test_hash(TX_A, a);

  fake_set(&x.fake, true, BASE "/tx", 200, TX_A);
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_OK);
  CHECK(br.result == GZ_CHAIN_OK && br.server_status == 200 && br.reason[0] == '\0');
  CHECK(memcmp(br.txid, a, GZ_HASH_LEN) == 0);
  /* what went over the wire is the lowercase hex of the transaction */
  CHECK(x.fake.last_body_len == hex_len && memcmp(x.fake.last_body, hex, hex_len) == 0);

  /* the txid may come back with a newline or spaces around it */
  fake_set(&x.fake, true, BASE "/tx", 200, TX_A "\n");
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_OK);
  fake_set(&x.fake, true, BASE "/tx", 200, " \t" TX_A "\r\n ");
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_OK);
  CHECK(memcmp(br.txid, a, GZ_HASH_LEN) == 0 && !br.already_known);
  fake_set(&x.fake, true, BASE "/tx", 200, TX_A "\n" TX_A); /* but only one txid */
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_MALFORMED);
  fake_set(&x.fake, true, BASE "/tx", 200, " \n ");
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_MALFORMED);

  /* an ordinary refusal, with the server's words kept */
  const char *low_fee = "sendrawtransaction RPC error -26: min relay fee not met, 110 < 141";
  fake_set(&x.fake, true, BASE "/tx", 400, low_fee);
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_REJECTED);
  CHECK(br.result == GZ_CHAIN_REJECTED && br.server_status == 400 && !br.already_known);
  CHECK(strcmp(br.reason, low_fee) == 0);

  /* "I already have it", in the two operators' own recorded words. The
   * server does have transaction A (confirmed), so this is success. */
  char *m = test_read_data("post_known_mempool.txt", NULL);
  char *b = test_read_data("post_known_blockstream.txt", NULL);
  fake_set(&x.fake, true, BASE "/tx", 400, m);
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_OK);
  CHECK(br.result == GZ_CHAIN_OK && br.already_known && br.server_status == 400);
  CHECK(memcmp(br.txid, a, GZ_HASH_LEN) == 0);
  CHECK(strcmp(br.reason, m) == 0); /* the words are still there to read */
  fake_set(&x.fake, true, BASE "/tx", 400, b);
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_OK);
  CHECK(br.already_known && strcmp(br.reason, b) == 0);
  /* also when the transaction is only in its mempool */
  fake_set(&x.fake, false, BASE "/tx/" TX_A "/status", 200, "{\"confirmed\":false}");
  fake_set(&x.fake, true, BASE "/tx", 400, "sendrawtransaction RPC error -27: Transaction already in block chain");
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_OK);
  CHECK(br.already_known);
  /* A server that says "already known" but cannot show the transaction is
   * not believed: that stays a refusal. */
  fake_set(&x.fake, false, BASE "/tx/" TX_A "/hex", 404, "Transaction not found");
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_REJECTED);
  CHECK(!br.already_known && br.result == GZ_CHAIN_REJECTED);
  CHECK(strstr(br.reason, "already in block chain") != NULL);
  fake_set_file(&x.fake, BASE "/tx/" TX_A "/hex", 200, "tx_a_hex.txt");
  fake_set_file(&x.fake, BASE "/tx/" TX_A "/status", 200, "tx_a_status.json");

  CHECK(gz_es_reason_is_already_known("txn-already-in-mempool"));
  CHECK(gz_es_reason_is_already_known("TXN-ALREADY-KNOWN"));
  CHECK(gz_es_reason_is_already_known("sendrawtransaction RPC error: {\"code\":-27,\"message\":\"Transaction outputs already in utxo set\"}"));
  CHECK(!gz_es_reason_is_already_known("min relay fee not met"));
  CHECK(!gz_es_reason_is_already_known("bad-txns-inputs-missingorspent"));
  CHECK(!gz_es_reason_is_already_known(""));
  CHECK(!gz_es_reason_is_already_known(NULL));

  /* a long reason with control and non-ASCII bytes is cut and cleaned */
  char nasty[600];
  memset(nasty, 'A', sizeof nasty);
  nasty[3] = '\n';
  nasty[4] = (char)0xff;
  nasty[5] = 0x1b;
  nasty[sizeof nasty - 1] = '\0';
  fake_set(&x.fake, true, BASE "/tx", 400, nasty);
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_REJECTED);
  CHECK(strlen(br.reason) == GZ_REASON_MAX - 1);
  CHECK(br.reason[3] == '?' && br.reason[4] == '?' && br.reason[5] == '?' && br.reason[6] == 'A');

  /* "accepted", but the id returned is not the id of what was sent */
  fake_set(&x.fake, true, BASE "/tx", 200, TX_B);
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_MALFORMED);
  fake_set(&x.fake, true, BASE "/tx", 200, "ok");
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_MALFORMED);
  fake_set(&x.fake, true, BASE "/tx", 302, "");
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_MALFORMED);

  /* bytes that are not a transaction are never sent */
  unsigned before = x.fake.requests;
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len - 1, &br), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_broadcast(&x.chain, (const uint8_t *)"zz", 2, &br), GZ_CHAIN_INVALID_ARG);
  CHECK(br.result == GZ_CHAIN_INVALID_ARG);
  CHECK(x.fake.requests == before);
  free(hex);
  free(m);
  free(b);
  fx_close(&x);
}

static void test_broadcast_retry_rules(test_state *T) {
  fixture x;
  gz_broadcast_result br;
  uint8_t raw[1024];
  fx_open(&x);
  size_t len = load_raw("tx_a_hex.txt", raw, sizeof raw);
  fake_set(&x.fake, true, BASE "/tx", 200, TX_A);

  /* a timeout may mean the server acted: not repeated, reported unreachable */
  fake_once(&x.fake, true, BASE "/tx", GZ_HTTP_E_TIMEOUT, 0, "", 1);
  unsigned before = x.fake.requests;
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_UNREACHABLE);
  CHECK(x.fake.requests == before + 1);
  CHECK(br.server_status == 0);
  /* the same for a 5xx answer */
  fake_once(&x.fake, true, BASE "/tx", GZ_HTTP_OK, 502, "bad gateway", 1);
  before = x.fake.requests;
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_UNREACHABLE);
  CHECK(x.fake.requests == before + 1);
  /* never connected: nothing was sent, so it is tried again */
  fake_once(&x.fake, true, BASE "/tx", GZ_HTTP_E_CONNECT, 0, "", 2);
  before = x.fake.requests;
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_OK);
  CHECK(x.fake.requests == before + 3);
  /* 429 is a refusal to look at the request: tried again */
  fake_once(&x.fake, true, BASE "/tx", GZ_HTTP_OK, 429, "slow down", 1);
  before = x.fake.requests;
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_OK);
  CHECK(x.fake.requests == before + 2);
  fx_close(&x);
}

/* ---- packages (POST /txs/package) ---- */

#define PKG_PATH BASE "/txs/package"
#define PKG_PATH_V1 BASE "/v1/txs/package"
#define PROBE_CONTROL BASE GZ_ESPLORA_PROBE_CONTROL_PATH

/* A parent and a child that really spends it: transaction A and its
 * recorded spender. */
typedef struct pkg_pair {
  uint8_t parent[1024], child[1024];
  size_t parent_len, child_len;
  uint8_t p[GZ_HASH_LEN], c[GZ_HASH_LEN];
} pkg_pair;

static void pkg_pair_load(pkg_pair *k) {
  k->parent_len = load_raw("tx_a_hex.txt", k->parent, sizeof k->parent);
  k->child_len = load_raw("tx_spender_hex.txt", k->child, sizeof k->child);
  test_hash(TX_A, k->p);
  test_hash(TX_SPENDER, k->c);
}

/* Bitcoin Core's submitpackage answer, as Esplora passes it on: entries keyed
 * by wtxid (here the txid: these two have no witness), fees as decimals. */
#define PKG_ENTRY_OK(id, extra)                                                                \
  "\"" id "\":{\"txid\":\"" id "\",\"vsize\":61," extra "\"fees\":{\"base\":0.00000240,"       \
  "\"effective-feerate\":0.00001412,\"effective-includes\":[\"" id "\"]}}"
#define PKG_ENTRY_ERR(id, why) "\"" id "\":{\"txid\":\"" id "\",\"error\":\"" why "\"}"
#define PKG_ANSWER(msg, entries) \
  "{\"package_msg\":\"" msg "\",\"tx-results\":{" entries "},\"replaced-transactions\":[]}"
#define PKG_SUCCESS PKG_ANSWER("success", PKG_ENTRY_OK(TX_A, "") "," PKG_ENTRY_OK(TX_SPENDER, ""))
#define PKG_SEND(x, k, pr) \
  gz_chain_broadcast_package(&(x).chain, (k).parent, (k).parent_len, (k).child, (k).child_len, (pr))

static void test_package(test_state *T) {
  fixture x;
  pkg_pair k;
  gz_package_result pr;
  fx_open(&x);
  pkg_pair_load(&k);

  /* accepted: both in, each with its own txid; one request */
  fake_set(&x.fake, true, PKG_PATH, 200, PKG_SUCCESS);
  unsigned before = x.fake.requests;
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_OK);
  CHECK(x.fake.requests == before + 1);
  CHECK(pr.result == GZ_CHAIN_OK && pr.server_status == 200 && pr.reason[0] == '\0');
  CHECK(pr.parent.result == GZ_CHAIN_OK && pr.child.result == GZ_CHAIN_OK);
  CHECK(memcmp(pr.parent.txid, k.p, GZ_HASH_LEN) == 0);
  CHECK(memcmp(pr.child.txid, k.c, GZ_HASH_LEN) == 0);
  CHECK(!pr.parent.already_known && !pr.child.already_known);
  /* the body is a JSON array of the two transactions in hex, parent first */
  {
    size_t ph, chl;
    char *phex = test_read_data("tx_a_hex.txt", &ph);
    char *chex = test_read_data("tx_spender_hex.txt", &chl);
    while (ph > 0 && (phex[ph - 1] == '\n' || phex[ph - 1] == '\r')) ph--;
    while (chl > 0 && (chex[chl - 1] == '\n' || chex[chl - 1] == '\r')) chl--;
    char want[2100];
    int w = snprintf(want, sizeof want, "[\"%.*s\",\"%.*s\"]", (int)ph, phex, (int)chl, chex);
    CHECK(w > 0 && x.fake.last_body_len == (size_t)w);
    CHECK(w > 0 && memcmp(x.fake.last_body, want, (size_t)w) == 0);
    free(phex);
    free(chex);
  }

  /* the parent was already in the server's mempool (other-wtxid) */
  fake_set(&x.fake, true, PKG_PATH, 200,
           PKG_ANSWER("success", PKG_ENTRY_OK(TX_A, "\"other-wtxid\":\"" TX_B "\",") ","
                                     PKG_ENTRY_OK(TX_SPENDER, "")));
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_OK);
  CHECK(pr.parent.already_known && !pr.child.already_known);

  /* rejected, each transaction with the server's own words */
  fake_set(&x.fake, true, PKG_PATH, 200,
           PKG_ANSWER("transaction failed",
                      PKG_ENTRY_ERR(TX_A, "min relay fee not met, 0 < 61") ","
                          PKG_ENTRY_ERR(TX_SPENDER, "unevaluated")));
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_REJECTED);
  CHECK(pr.result == GZ_CHAIN_REJECTED && pr.server_status == 200);
  CHECK(strcmp(pr.reason, "transaction failed") == 0);
  CHECK(pr.parent.result == GZ_CHAIN_REJECTED && pr.child.result == GZ_CHAIN_REJECTED);
  CHECK(strcmp(pr.parent.reason, "min relay fee not met, 0 < 61") == 0);
  CHECK(strcmp(pr.child.reason, "unevaluated") == 0);

  /* the parent went in on its own, the child was refused: the pair is not in */
  fake_set(&x.fake, true, PKG_PATH, 200,
           PKG_ANSWER("transaction failed",
                      PKG_ENTRY_OK(TX_A, "") ","
                          PKG_ENTRY_ERR(TX_SPENDER, "bad-txns-inputs-missingorspent")));
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_REJECTED);
  CHECK(pr.parent.result == GZ_CHAIN_OK && memcmp(pr.parent.txid, k.p, GZ_HASH_LEN) == 0);
  CHECK(pr.child.result == GZ_CHAIN_REJECTED);
  CHECK(strcmp(pr.child.reason, "bad-txns-inputs-missingorspent") == 0);

  /* refused as a whole, in plain text (Esplora's 400 for an RPC error) */
  const char *whole = "submitpackage RPC error: package topology disallowed";
  fake_set(&x.fake, true, PKG_PATH, 400, whole);
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_REJECTED);
  CHECK(pr.server_status == 400 && strcmp(pr.reason, whole) == 0);
  CHECK(pr.parent.result == GZ_CHAIN_REJECTED && pr.child.result == GZ_CHAIN_REJECTED);

  /* no endpoint at the documented path, one at mempool.space's */
  fake_set(&x.fake, true, PKG_PATH, 404, "Not Found");
  fake_set(&x.fake, true, PKG_PATH_V1, 200, PKG_SUCCESS);
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_OK);
  CHECK(fake_hits(&x.fake, true, PKG_PATH_V1) == 1);

  /* no endpoint anywhere: unsupported, a result of its own, not a refusal */
  fake_set(&x.fake, true, PKG_PATH_V1, 404, "Not Found");
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_UNSUPPORTED);
  CHECK(pr.parent.result == GZ_CHAIN_UNSUPPORTED && pr.child.result == GZ_CHAIN_UNSUPPORTED);
  CHECK(pr.server_status == 404);
  fake_set(&x.fake, true, PKG_PATH, 405, "Method Not Allowed");
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_UNSUPPORTED);
  fake_set(&x.fake, true, PKG_PATH_V1, 405, "");
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_UNSUPPORTED);
  fake_set(&x.fake, true, PKG_PATH_V1, 404, "");

  /* oversized answers, as a success and as a refusal */
  static char huge[20000];
  memset(huge, ' ', sizeof huge - 1);
  huge[sizeof huge - 1] = '\0';
  huge[0] = '{';
  fake_set(&x.fake, true, PKG_PATH, 200, huge);
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_TOO_LARGE);
  CHECK(pr.parent.result == GZ_CHAIN_TOO_LARGE && pr.child.result == GZ_CHAIN_TOO_LARGE);
  memset(huge, 'A', sizeof huge - 1);
  fake_set(&x.fake, true, PKG_PATH, 400, huge);
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_TOO_LARGE);

  /* a server that could not be reached */
  x.fake.down = true;
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_UNREACHABLE);
  CHECK(pr.server_status == 0);
  x.fake.down = false;

  /* bytes that are not a transaction, or one transaction twice, are never
   * sent */
  before = x.fake.requests;
  CHECK_RESULT(gz_chain_broadcast_package(&x.chain, k.parent, k.parent_len - 1, k.child,
                                          k.child_len, &pr),
               GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_broadcast_package(&x.chain, k.parent, k.parent_len, k.child, 3, &pr),
               GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_broadcast_package(&x.chain, k.parent, k.parent_len, k.parent,
                                          k.parent_len, &pr),
               GZ_CHAIN_INVALID_ARG);
  CHECK(pr.result == GZ_CHAIN_INVALID_ARG && pr.child.result == GZ_CHAIN_INVALID_ARG);
  CHECK(x.fake.requests == before);
  fx_close(&x);
}

/* Answers that are not exactly a submitpackage result about the two
 * transactions sent are malformed, never "accepted". */
static void test_package_answer_strict(test_state *T) {
  fixture x;
  pkg_pair k;
  gz_package_result pr;
  fx_open(&x);
  pkg_pair_load(&k);
  static const char *const bad[] = {
      "ok",
      "",
      "[]",
      "{}",
      /* no package message */
      "{\"tx-results\":{" PKG_ENTRY_OK(TX_A, "") "," PKG_ENTRY_OK(TX_SPENDER, "") "}}",
      /* the message is not a string */
      "{\"package_msg\":1,\"tx-results\":{}}",
      /* a key twice */
      "{\"package_msg\":\"success\",\"package_msg\":\"success\",\"tx-results\":{" PKG_ENTRY_OK(
          TX_A, "") "," PKG_ENTRY_OK(TX_SPENDER, "") "}}",
      /* "success", but the child is not listed */
      PKG_ANSWER("success", PKG_ENTRY_OK(TX_A, "")),
      /* "success", with no results at all */
      "{\"package_msg\":\"success\"}",
      /* "success", but the child is listed with an error */
      PKG_ANSWER("success", PKG_ENTRY_OK(TX_A, "") "," PKG_ENTRY_ERR(TX_SPENDER, "missing-inputs")),
      /* a transaction that was not sent */
      PKG_ANSWER("success", PKG_ENTRY_OK(TX_A, "") "," PKG_ENTRY_OK(TX_SPENDER, "") "," PKG_ENTRY_OK(
                                TX_B, "")),
      /* an entry with no txid */
      PKG_ANSWER("success", PKG_ENTRY_OK(TX_A, "") "," PKG_ENTRY_OK(TX_SPENDER, "") ",\"" TX_B
                                                                                   "\":{\"vsize\":61}"),
      /* the parent listed twice, under two keys */
      PKG_ANSWER("success", PKG_ENTRY_OK(TX_A, "") "," PKG_ENTRY_OK(TX_SPENDER, "") ",\"" TX_B
                                                                                   "\":{\"txid\":\"" TX_A
                                                                                   "\"}"),
      /* a txid that is not a hash */
      PKG_ANSWER("success", PKG_ENTRY_OK(TX_A, "") ",\"x\":{\"txid\":\"zz\"}"),
      /* an error that is not a string */
      PKG_ANSWER("transaction failed", "\"" TX_A "\":{\"txid\":\"" TX_A "\",\"error\":5}"),
      /* an entry that is not an object */
      PKG_ANSWER("success", "\"" TX_A "\":\"" TX_A "\""),
      /* not "success", yet both transactions in without an error */
      PKG_ANSWER("transaction failed", PKG_ENTRY_OK(TX_A, "") "," PKG_ENTRY_OK(TX_SPENDER, "")),
      /* trailing bytes */
      PKG_SUCCESS "x",
      /* "other-wtxid" that is not a string, or not a hash */
      PKG_ANSWER("success", PKG_ENTRY_OK(TX_A, "\"other-wtxid\":5,") "," PKG_ENTRY_OK(TX_SPENDER, "")),
      PKG_ANSWER("success", PKG_ENTRY_OK(TX_A, "\"other-wtxid\":\"00\",") "," PKG_ENTRY_OK(TX_SPENDER, "")),
      /* "other-wtxid" or "error" of a type that is neither null nor a string
       * (null is Esplora's "absent": test_package_real_answers) */
      PKG_ANSWER("success", PKG_ENTRY_OK(TX_A, "\"other-wtxid\":true,") "," PKG_ENTRY_OK(TX_SPENDER, "")),
      PKG_ANSWER("success", PKG_ENTRY_OK(TX_A, "\"other-wtxid\":\"\",") "," PKG_ENTRY_OK(TX_SPENDER, "")),
      PKG_ANSWER("transaction failed", "\"" TX_A "\":{\"txid\":\"" TX_A "\",\"error\":false}"),
      PKG_ANSWER("transaction failed", "\"" TX_A "\":{\"txid\":\"" TX_A "\",\"error\":{}}"),
      /* a txid that is null: an entry about no transaction */
      PKG_ANSWER("success", PKG_ENTRY_OK(TX_A, "") "," PKG_ENTRY_OK(TX_SPENDER, "") ",\"" TX_B
                                                                                   "\":{\"txid\":null}"),
      /* a null error is no error: "transaction failed" with both in is a
       * contradiction, written as Esplora writes it */
      PKG_ANSWER("transaction failed", PKG_ENTRY_OK(TX_A, "\"error\":null,") "," PKG_ENTRY_OK(
                                           TX_SPENDER, "\"error\":null,")),
      /* "success" with a null error on one side and a real one on the other */
      PKG_ANSWER("success", PKG_ENTRY_OK(TX_A, "\"error\":null,") "," PKG_ENTRY_ERR(TX_SPENDER,
                                                                                  "missing-inputs")),
      /* the package message null */
      "{\"package_msg\":null,\"tx-results\":{" PKG_ENTRY_OK(TX_A, "") "," PKG_ENTRY_OK(TX_SPENDER,
                                                                                         "") "}}",
  };
  for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
    fake_set(&x.fake, true, PKG_PATH, 200, bad[i]);
    gz_chain_result r = PKG_SEND(x, k, &pr);
    CHECK(r == GZ_CHAIN_MALFORMED && pr.result == GZ_CHAIN_MALFORMED &&
          pr.parent.result == GZ_CHAIN_MALFORMED && pr.child.result == GZ_CHAIN_MALFORMED);
    if (r != GZ_CHAIN_MALFORMED) fprintf(stderr, "  answer %zu: %s\n", i, gz_chain_result_name(r));
  }
  /* statuses other than 200 and 4xx are not an answer */
  fake_set(&x.fake, true, PKG_PATH, 201, PKG_SUCCESS);
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_MALFORMED);
  fake_set(&x.fake, true, PKG_PATH, 302, "");
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_MALFORMED);
  /* the words of a refusal are cleaned like any other */
  fake_set(&x.fake, true, PKG_PATH, 400, "bad\x1b[31m package");
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_REJECTED);
  CHECK(strcmp(pr.reason, "bad?[31m package") == 0);
  fx_close(&x);
}

/* The answers of the real servers (D-signetrun-14, D-pkgfix-1).
 * Blockstream's and mempool.space's Esplora (electrs) write Core's
 * submitpackage result through their own record, every absent field as null.
 * On signet run 2 (F3) both servers accepted the root kickoff with its
 * anchor-only child (HTTP 200) and the old parser called the answer
 * malformed, so the package was reported refused. The pair here is F3's own:
 * its parent, a version-3 kickoff with a witness (wtxid differs from txid),
 * and its anchor-only child. package_confirmed_blockstream.json is the body
 * blockstream.info sent back, byte for byte, when the same pair was sent
 * again after it was mined; the others are written as electrs writes them
 * (tests/data/README.md). */
static void test_package_real_answers(test_state *T) {
  fixture x;
  pkg_pair k;
  gz_package_result pr;
  size_t len;
  fx_open(&x);
  k.parent_len = load_raw("package_f3_parent_hex.txt", k.parent, sizeof k.parent);
  k.child_len = load_raw("package_f3_child_hex.txt", k.child, sizeof k.child);
  test_hash("007eb1735bda195614e251db66d7cfc1f9ad8a169f3fdfd1841053de2ff00ab6", k.p);
  test_hash("eaacd193074f7dc9b474dbac131fa0f7111bdcd89bee4c8a0d81f4d0fbe472bb", k.c);

  /* accepted: both in, as sent; no reason; each side's txid is its own */
  char *body = test_read_data("package_accepted_electrs.json", &len);
  /* mempool.space's own backend at /api/v1/txs/package: Core's keys, no
   * nulls, JavaScript's numbers ("base":0) (revpkgb L3) */
  char *v1 = test_read_data("package_accepted_mempool_v1.json", &len);
  for (int path = 0; path < 2; path++) {
    /* electrs at /txs/package (both servers), then, with that path absent,
     * mempool.space's backend at /v1 */
    fake_set(&x.fake, true, PKG_PATH, path == 0 ? 200 : 404, path == 0 ? body : "Not Found");
    fake_set(&x.fake, true, PKG_PATH_V1, 200, v1);
    CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_OK);
    CHECK(pr.server_status == 200 && pr.reason[0] == '\0');
    CHECK(pr.parent.result == GZ_CHAIN_OK && pr.child.result == GZ_CHAIN_OK);
    CHECK(memcmp(pr.parent.txid, k.p, GZ_HASH_LEN) == 0);
    CHECK(memcmp(pr.child.txid, k.c, GZ_HASH_LEN) == 0);
    CHECK(!pr.parent.already_known && !pr.child.already_known);
    CHECK(pr.parent.reason[0] == '\0' && pr.child.reason[0] == '\0');
    CHECK(fake_hits(&x.fake, true, PKG_PATH_V1) == (unsigned)path);
  }
  free(body);
  free(v1);
  fake_set(&x.fake, true, PKG_PATH_V1, 404, "Not Found");

  /* sent again while both are in the server's mempool: accepted (Core
   * answers "success" with no effective fee rate: two more nulls) */
  body = test_read_data("package_in_mempool_electrs.json", &len);
  fake_set(&x.fake, true, PKG_PATH, 200, body);
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_OK);
  CHECK(pr.parent.result == GZ_CHAIN_OK && pr.child.result == GZ_CHAIN_OK);
  CHECK(memcmp(pr.parent.txid, k.p, GZ_HASH_LEN) == 0);
  CHECK(memcmp(pr.child.txid, k.c, GZ_HASH_LEN) == 0);
  free(body);

  /* the parent is there under another witness: accepted, parent known */
  body = test_read_data("package_other_witness_electrs.json", &len);
  fake_set(&x.fake, true, PKG_PATH, 200, body);
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_OK);
  CHECK(pr.parent.result == GZ_CHAIN_OK && pr.parent.already_known);
  CHECK(pr.child.result == GZ_CHAIN_OK && !pr.child.already_known);
  free(body);

  /* refused as Core 28 to 30 write it: the parent with its words, the
   * child, never evaluated, left out of tx-results; not listed is not in */
  body = test_read_data("package_refused_electrs.json", &len);
  fake_set(&x.fake, true, PKG_PATH, 200, body);
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_REJECTED);
  CHECK(strcmp(pr.reason, "transaction failed") == 0);
  CHECK(pr.parent.result == GZ_CHAIN_REJECTED && pr.child.result == GZ_CHAIN_REJECTED);
  CHECK(strcmp(pr.parent.reason, "min relay fee not met, 0 < 167") == 0);
  CHECK(pr.child.reason[0] == '\0');
  CHECK(!pr.parent.already_known && !pr.child.already_known);
  free(body);

  /* refused as Core's master branch writes it: the child listed as
   * "package-not-validated" */
  body = test_read_data("package_not_validated_electrs.json", &len);
  fake_set(&x.fake, true, PKG_PATH, 200, body);
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_REJECTED);
  CHECK(strcmp(pr.reason, "transaction failed") == 0);
  CHECK(pr.parent.result == GZ_CHAIN_REJECTED && pr.child.result == GZ_CHAIN_REJECTED);
  CHECK(strcmp(pr.parent.reason, "min relay fee not met, 0 < 167") == 0);
  CHECK(strcmp(pr.child.reason, "package-not-validated") == 0);
  free(body);

  /* the whole package refused by policy before any transaction was looked
   * at: tx-results is empty, the message is the reason; neither side in */
  body = test_read_data("package_policy_electrs.json", &len);
  fake_set(&x.fake, true, PKG_PATH, 200, body);
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_REJECTED);
  CHECK(pr.server_status == 200 && strcmp(pr.reason, "package-mempool-limits") == 0);
  CHECK(pr.parent.result == GZ_CHAIN_REJECTED && pr.child.result == GZ_CHAIN_REJECTED);
  CHECK(pr.parent.reason[0] == '\0' && pr.child.reason[0] == '\0');
  free(body);

  /* mixed: the parent already in the mempool (fees with nulls, error null),
   * the child refused; the pair is not in, the parent is */
  body = test_read_data("package_mixed_electrs.json", &len);
  fake_set(&x.fake, true, PKG_PATH, 200, body);
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_REJECTED);
  CHECK(strcmp(pr.reason, "transaction failed") == 0);
  CHECK(pr.parent.result == GZ_CHAIN_OK && memcmp(pr.parent.txid, k.p, GZ_HASH_LEN) == 0);
  CHECK(pr.parent.reason[0] == '\0' && !pr.parent.already_known);
  CHECK(pr.child.result == GZ_CHAIN_REJECTED);
  CHECK(strcmp(pr.child.reason, "bad-txns-inputs-missingorspent") == 0);
  free(body);

  /* blockstream.info's real answer for the pair once mined: not taken now.
   * The parent's words say the server already has it; the child's input is
   * spent (by the child itself, in the block). */
  body = test_read_data("package_confirmed_blockstream.json", &len);
  fake_set(&x.fake, true, PKG_PATH, 200, body);
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_REJECTED);
  CHECK(pr.server_status == 200 && strcmp(pr.reason, "transaction failed") == 0);
  CHECK(pr.parent.result == GZ_CHAIN_REJECTED && pr.child.result == GZ_CHAIN_REJECTED);
  CHECK(strcmp(pr.parent.reason, "txn-already-known") == 0);
  CHECK(gz_es_reason_is_already_known(pr.parent.reason));
  CHECK(strcmp(pr.child.reason, "bad-txns-inputs-missingorspent") == 0);
  CHECK(!gz_es_reason_is_already_known(pr.child.reason));
  free(body);

  /* the same real answer about another pair is no answer about this one */
  pkg_pair other;
  pkg_pair_load(&other);
  body = test_read_data("package_accepted_electrs.json", &len);
  fake_set(&x.fake, true, PKG_PATH, 200, body);
  CHECK_RESULT(PKG_SEND(x, other, &pr), GZ_CHAIN_MALFORMED);
  CHECK(pr.parent.result == GZ_CHAIN_MALFORMED && pr.child.result == GZ_CHAIN_MALFORMED);
  free(body);
  fx_close(&x);
}

/* The answer cap is 16384 bytes: an answer of exactly that size is read, one
 * byte more is too large. */
static void test_package_answer_cap(test_state *T) {
  fixture x;
  pkg_pair k;
  gz_package_result pr;
  static char body[16386];
  const char *ok = PKG_SUCCESS;
  size_t ok_len = strlen(ok);
  fx_open(&x);
  pkg_pair_load(&k);
  for (size_t size = 16384; size <= 16385; size++) {
    /* the success answer, padded with spaces after its opening brace */
    body[0] = '{';
    memset(body + 1, ' ', size - ok_len);
    memcpy(body + 1 + (size - ok_len), ok + 1, ok_len - 1);
    body[size] = '\0';
    CHECK(strlen(body) == size);
    fake_set(&x.fake, true, PKG_PATH, 200, body);
    CHECK_RESULT(PKG_SEND(x, k, &pr), size == 16384 ? GZ_CHAIN_OK : GZ_CHAIN_TOO_LARGE);
    CHECK(x.fake.last_cap == 16384);
    /* a refusal of the same sizes */
    memset(body, 'A', size);
    body[size] = '\0';
    fake_set(&x.fake, true, PKG_PATH, 400, body);
    CHECK_RESULT(PKG_SEND(x, k, &pr), size == 16384 ? GZ_CHAIN_REJECTED : GZ_CHAIN_TOO_LARGE);
    if (size == 16384) CHECK(strlen(pr.reason) == GZ_REASON_MAX - 1);
  }
  fx_close(&x);
}

/* A package POST that timed out may have been acted on: it is not sent
 * again, not even to the other path. One that never connected, or drew 429,
 * was not looked at, and the other path is still tried. */
static void test_package_not_reposted(test_state *T) {
  fixture x;
  pkg_pair k;
  gz_package_result pr;
  fx_open(&x);
  pkg_pair_load(&k);
  fake_set(&x.fake, true, PKG_PATH, 200, PKG_SUCCESS);
  fake_set(&x.fake, true, PKG_PATH_V1, 404, "Not Found");

  fake_once(&x.fake, true, PKG_PATH, GZ_HTTP_E_TIMEOUT, 0, "", 1);
  unsigned first = fake_hits(&x.fake, true, PKG_PATH), second = fake_hits(&x.fake, true, PKG_PATH_V1);
  unsigned before = x.fake.requests;
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_UNREACHABLE);
  CHECK(x.fake.requests == before + 1);
  CHECK(fake_hits(&x.fake, true, PKG_PATH_V1) == second); /* the other path was not asked */
  CHECK(fake_hits(&x.fake, true, PKG_PATH) == first + 1);
  CHECK(x.fake.last_timeout_ms == 15000);
  CHECK(pr.server_status == 0 && pr.parent.result == GZ_CHAIN_UNREACHABLE);

  /* the same after a 5xx */
  fake_once(&x.fake, true, PKG_PATH, GZ_HTTP_OK, 502, "bad gateway", 1);
  before = x.fake.requests;
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_UNREACHABLE);
  CHECK(x.fake.requests == before + 1);
  CHECK(fake_hits(&x.fake, true, PKG_PATH_V1) == second);

  /* never connected on any try: nothing was sent, the other path is asked */
  fake_once(&x.fake, true, PKG_PATH, GZ_HTTP_E_CONNECT, 0, "", 3);
  before = x.fake.requests;
  CHECK_RESULT(PKG_SEND(x, k, &pr), GZ_CHAIN_UNREACHABLE);
  CHECK(x.fake.requests == before + 4);
  CHECK(fake_hits(&x.fake, true, PKG_PATH_V1) == second + 1);

  /* and the probe follows the same rule */
  fake_set(&x.fake, true, PROBE_CONTROL, 404, "Not Found");
  fake_once(&x.fake, true, PKG_PATH, GZ_HTTP_E_TIMEOUT, 0, "", 1);
  gz_package_probe pp;
  CHECK_RESULT(gz_esplora_probe_package(&x.chain, &pp), GZ_CHAIN_UNREACHABLE);
  CHECK(fake_hits(&x.fake, true, PKG_PATH_V1) == second + 1);
  fx_close(&x);
}

/* The S12 probe: `[]`, valid JSON but no package (Core takes 2 to 25
 * transactions), so nothing can be broadcast. First to a path that cannot
 * exist, which must answer 404 or 405; then 400 at a package path means the
 * endpoint exists, 404 or 405 at both that it does not. */
static void test_package_probe(test_state *T) {
  fixture x;
  gz_package_probe pp;
  fx_open(&x);
  const char *invalid = "submitpackage RPC error: Array must contain between 2 and 25 transactions.";

  fake_set(&x.fake, true, PROBE_CONTROL, 404, "Not Found");
  fake_set(&x.fake, true, PKG_PATH, 400, invalid);
  unsigned before = x.fake.requests;
  CHECK_RESULT(gz_esplora_probe_package(&x.chain, &pp), GZ_CHAIN_OK);
  CHECK(x.fake.requests == before + 2);
  CHECK(fake_hits(&x.fake, true, PROBE_CONTROL) == 1 && fake_hits(&x.fake, true, PKG_PATH) == 1);
  CHECK(pp.result == GZ_CHAIN_OK && pp.server_status == 400);
  CHECK(strcmp(pp.path, "/txs/package") == 0 && strcmp(pp.reason, invalid) == 0);
  /* what was sent is the fixed probe body: an empty JSON array, which no
   * server can read as transactions */
  CHECK(strcmp(GZ_ESPLORA_PROBE_BODY, "[]") == 0);
  CHECK(x.fake.last_body_len == 2 && memcmp(x.fake.last_body, "[]", 2) == 0);

  /* A server that answers 400 on a path that cannot exist (it reads the
   * body before it routes, or refuses every POST) says nothing about the
   * package endpoint: cannot tell, and the package paths are not asked. */
  fake_set(&x.fake, true, PROBE_CONTROL, 400, "bad request");
  before = fake_hits(&x.fake, true, PKG_PATH);
  CHECK_RESULT(gz_esplora_probe_package(&x.chain, &pp), GZ_CHAIN_REJECTED);
  CHECK(pp.server_status == 400 && strcmp(pp.path, GZ_ESPLORA_PROBE_CONTROL_PATH) == 0);
  CHECK(strcmp(pp.reason, "bad request") == 0);
  CHECK(fake_hits(&x.fake, true, PKG_PATH) == before);
  fake_set(&x.fake, true, PROBE_CONTROL, 200, "");
  CHECK_RESULT(gz_esplora_probe_package(&x.chain, &pp), GZ_CHAIN_REJECTED);
  CHECK(fake_hits(&x.fake, true, PKG_PATH) == before);
  fake_set(&x.fake, true, PROBE_CONTROL, 405, "");
  CHECK_RESULT(gz_esplora_probe_package(&x.chain, &pp), GZ_CHAIN_OK);
  fake_set(&x.fake, true, PROBE_CONTROL, 404, "Not Found");

  /* only at mempool.space's path */
  fake_set(&x.fake, true, PKG_PATH, 404, "Not Found");
  fake_set(&x.fake, true, PKG_PATH_V1, 400, invalid);
  CHECK_RESULT(gz_esplora_probe_package(&x.chain, &pp), GZ_CHAIN_OK);
  CHECK(strcmp(pp.path, "/v1/txs/package") == 0);

  /* absent at both */
  fake_set(&x.fake, true, PKG_PATH_V1, 404, "Not Found");
  CHECK_RESULT(gz_esplora_probe_package(&x.chain, &pp), GZ_CHAIN_UNSUPPORTED);
  CHECK(pp.server_status == 404);
  fake_set(&x.fake, true, PKG_PATH, 405, "");
  CHECK_RESULT(gz_esplora_probe_package(&x.chain, &pp), GZ_CHAIN_UNSUPPORTED);

  /* a server that says it took a body that is not a package is not right */
  fake_set(&x.fake, true, PKG_PATH, 200, "{\"package_msg\":\"success\"}");
  CHECK_RESULT(gz_esplora_probe_package(&x.chain, &pp), GZ_CHAIN_MALFORMED);
  /* another refusal says nothing about the endpoint: kept with its words */
  fake_set(&x.fake, true, PKG_PATH, 403, "forbidden");
  CHECK_RESULT(gz_esplora_probe_package(&x.chain, &pp), GZ_CHAIN_REJECTED);
  CHECK(pp.server_status == 403 && strcmp(pp.reason, "forbidden") == 0);
  /* oversized */
  static char huge[20000];
  memset(huge, 'A', sizeof huge - 1);
  huge[sizeof huge - 1] = '\0';
  fake_set(&x.fake, true, PKG_PATH, 400, huge);
  CHECK_RESULT(gz_esplora_probe_package(&x.chain, &pp), GZ_CHAIN_TOO_LARGE);
  /* down */
  x.fake.down = true;
  CHECK_RESULT(gz_esplora_probe_package(&x.chain, &pp), GZ_CHAIN_UNREACHABLE);
  x.fake.down = false;

  /* only an Esplora backend can be probed */
  gz_chain none;
  memset(&none, 0, sizeof none);
  CHECK_RESULT(gz_esplora_probe_package(&none, &pp), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_esplora_probe_package(NULL, &pp), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_esplora_probe_package(&x.chain, NULL), GZ_CHAIN_INVALID_ARG);
  fx_close(&x);
}

/* ---- fee estimates ---- */

static const gz_fee_estimate *find_fee(const gz_fee_estimates *f, uint16_t target) {
  for (size_t i = 0; i < f->count; i++)
    if (f->entries[i].target == target) return &f->entries[i];
  return NULL;
}

static void test_fee_estimates(test_state *T) {
  fixture x;
  gz_fee_estimates f;
  fx_open(&x);
  /* mempool.space's recorded answer, which arrives with status 203 */
  CHECK_RESULT(gz_chain_fee_estimates(&x.chain, &f), GZ_CHAIN_OK);
  CHECK(f.count == 28);
  CHECK(f.entries[0].target == 1 && f.entries[0].sat_per_kvb == 1000);
  CHECK(find_fee(&f, 3) != NULL && find_fee(&f, 3)->sat_per_kvb == 500);
  CHECK(find_fee(&f, 1008) != NULL && find_fee(&f, 1008)->sat_per_kvb == 100);
  CHECK(f.entries[27].target == 1008);
  for (size_t i = 1; i < f.count; i++) CHECK(f.entries[i - 1].target < f.entries[i].target);

  /* blockstream.info's recorded answer: unordered keys, long fractions */
  fake_set_file(&x.fake, BASE "/fee-estimates", 200, "fee_estimates_blockstream.json");
  CHECK_RESULT(gz_chain_fee_estimates(&x.chain, &f), GZ_CHAIN_OK);
  CHECK(f.count == 28);
  CHECK(find_fee(&f, 1) != NULL && find_fee(&f, 1)->sat_per_kvb == 10000);
  CHECK(find_fee(&f, 8) != NULL && find_fee(&f, 8)->sat_per_kvb == 3398);
  CHECK(find_fee(&f, 144) != NULL && find_fee(&f, 144)->sat_per_kvb == 100); /* 0.0999.. rounded up */

  static const char *bad[] = {
      "",
      "[]",
      "[1,2]",
      "null",
      "{\"1\":-1}",
      "{\"1\":\"1.0\"}",
      "{\"1\":null}",
      "{\"1\":1e3}",
      "{\"1\":{}}",
      "{\"0\":1}",
      "{\"1009\":1}",
      "{\"01\":1}",
      "{\"-1\":1}",
      "{\"1.5\":1}",
      "{\"abc\":1}",
      "{\"\":1}",
      "{\"1\":1,\"1\":2}",
      "{\"1\":99999999999999999999}",
      "{\"1\":3000000000000}", /* above every coin there is, per kvB */
  };
  for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
    fake_set(&x.fake, false, BASE "/fee-estimates", 200, bad[i]);
    T->checks++;
    if (gz_chain_fee_estimates(&x.chain, &f) != GZ_CHAIN_MALFORMED) {
      T->failed++;
      fprintf(stderr, "  accepted malformed fee answer #%zu: %s\n", i, bad[i]);
    }
    CHECK(f.count == 0);
  }
  fake_set(&x.fake, false, BASE "/fee-estimates", 200, "{}");
  CHECK_RESULT(gz_chain_fee_estimates(&x.chain, &f), GZ_CHAIN_OK);
  CHECK(f.count == 0);

  /* more targets than the interface keeps */
  char buf[4096];
  size_t pos = 0;
  buf[pos++] = '{';
  for (int i = 1; i <= GZ_FEE_MAX_TARGETS + 1; i++)
    pos += (size_t)snprintf(buf + pos, sizeof buf - pos, "%s\"%d\":1", i > 1 ? "," : "", i);
  buf[pos++] = '}';
  buf[pos] = '\0';
  fake_set(&x.fake, false, BASE "/fee-estimates", 200, buf);
  CHECK_RESULT(gz_chain_fee_estimates(&x.chain, &f), GZ_CHAIN_MALFORMED);
  fx_close(&x);
}

/* ---- retries, backoff, rate limit, time limit ---- */

static void test_retries_and_backoff(test_state *T) {
  fixture x;
  uint8_t h[GZ_HASH_LEN];
  fx_open(&x);
  const char *url = BASE "/block-height/329438";

  /* two failures, then an answer */
  fake_once(&x.fake, false, url, GZ_HTTP_E_TIMEOUT, 0, "", 1);
  fake_once(&x.fake, false, url, GZ_HTTP_E_CONNECT, 0, "", 1);
  CHECK_RESULT(gz_chain_block_hash(&x.chain, 329438, h), GZ_CHAIN_OK);
  CHECK(x.fake.requests == 3);
  CHECK(x.fake.n_sleeps == 2 && x.fake.sleeps[0] == 500 && x.fake.sleeps[1] == 1000);

  /* 429 and 503 are "try later" */
  fake_once(&x.fake, false, url, GZ_HTTP_OK, 429, "Too Many Requests", 1);
  fake_once(&x.fake, false, url, GZ_HTTP_OK, 503, "Service Unavailable", 1);
  x.fake.requests = 0;
  CHECK_RESULT(gz_chain_block_hash(&x.chain, 329438, h), GZ_CHAIN_OK);
  CHECK(x.fake.requests == 3);

  /* a server that never recovers: exactly max_attempts tries, then give up */
  fake_once(&x.fake, false, url, GZ_HTTP_OK, 500, "oops", 50);
  x.fake.requests = 0;
  CHECK_RESULT(gz_chain_block_hash(&x.chain, 329438, h), GZ_CHAIN_UNREACHABLE);
  CHECK(x.fake.requests == 3);
  x.fake.requests = 0;
  x.fake.down = true;
  CHECK_RESULT(gz_chain_block_hash(&x.chain, 329437, h), GZ_CHAIN_UNREACHABLE);
  CHECK(x.fake.requests == 3);
  x.fake.down = false;

  /* a definite answer is not retried, whatever it is */
  x.fake.requests = 0;
  CHECK_RESULT(gz_chain_block_hash(&x.chain, 329440, h), GZ_CHAIN_NOT_FOUND);
  CHECK(x.fake.requests == 1);
  fx_close(&x);
}

static void test_rate_limit(test_state *T) {
  fixture x;
  uint8_t h[GZ_HASH_LEN];
  fx_open(&x);
  for (int i = 0; i < 5; i++)
    CHECK_RESULT(gz_chain_block_hash(&x.chain, 329438, h), GZ_CHAIN_OK);
  CHECK(x.fake.requests == 5);
  /* no two requests start less than min_interval_ms (250) apart */
  for (unsigned i = 1; i < x.fake.requests; i++)
    CHECK(x.fake.starts[i] - x.fake.starts[i - 1] >= 250);
  /* and it does not wait when enough time has passed anyway */
  size_t sleeps = x.fake.n_sleeps;
  x.fake.now_ms += 10000;
  CHECK_RESULT(gz_chain_block_hash(&x.chain, 329438, h), GZ_CHAIN_OK);
  CHECK(x.fake.n_sleeps == sleeps);
  fx_close(&x);
}

/* A public server's throttle (signet run 2, mempool.space: 429 after about 27 requests at the
 * wallet scan's pace). A 429 is waited out, 2 s first and twice as long each time (to 30 s), up
 * to six times, none of them counted as one of max_attempts; and the client then keeps its
 * requests at least 1 s apart. A server that never stops refusing still ends: unreachable. */
static void test_throttle_waited_out(test_state *T) {
  fixture x;
  uint8_t h[GZ_HASH_LEN];
  fx_open_throttled(&x, 6);
  const char *url = BASE "/block-height/329438";
  fake_once(&x.fake, false, url, GZ_HTTP_OK, 429, "Too Many Requests", 4);
  size_t s0 = x.fake.n_sleeps;
  CHECK_RESULT(gz_chain_block_hash(&x.chain, 329438, h), GZ_CHAIN_OK);
  CHECK(x.fake.requests == 5);
  {
    uint32_t want[4] = {2000, 4000, 8000, 16000};
    size_t k = 0;
    for (size_t i = s0; i < x.fake.n_sleeps && i < FAKE_MAX_SLEEPS; i++)
      if (x.fake.sleeps[i] >= 2000 && k < 4) CHECK(x.fake.sleeps[i] == want[k++]);
    CHECK(k == 4);
  }
  /* after a throttle, no two requests start less than 1 s apart */
  unsigned r0 = x.fake.requests;
  for (int i = 0; i < 3; i++) CHECK_RESULT(gz_chain_block_hash(&x.chain, 329438, h), GZ_CHAIN_OK);
  for (unsigned i = r0; i < x.fake.requests; i++) CHECK(x.fake.starts[i] - x.fake.starts[i - 1] >= 1000);
  /* the default (no throttle_waits): a 429 is one of max_attempts, as before */
  {
    fixture z;
    fx_open(&z);
    fake_once(&z.fake, false, url, GZ_HTTP_OK, 429, "Too Many Requests", 50);
    CHECK_RESULT(gz_chain_block_hash(&z.chain, 329438, h), GZ_CHAIN_UNREACHABLE);
    CHECK(z.fake.requests == 3);
    fx_close(&z);
  }
  /* a server that keeps refusing: six waits, seven requests, then unreachable */
  fake_once(&x.fake, false, url, GZ_HTTP_OK, 429, "Too Many Requests", 50);
  x.fake.requests = 0;
  CHECK_RESULT(gz_chain_block_hash(&x.chain, 329438, h), GZ_CHAIN_UNREACHABLE);
  CHECK(x.fake.requests == 7);
  fx_close(&x);
}

/* Two clients of one server share a pacer (one program's worker and wallet scan): their
 * requests, taken in turns, start at least the pacer's interval apart, though each client's
 * own min_interval_ms (250) would allow four a second. */
static void test_shared_pacer(test_state *T) {
  fixture x, y;
  uint8_t h[GZ_HASH_LEN];
  gz_esplora_pacer p;
  CHECK(gz_esplora_pacer_init(&p, 1000));
  fx_open_paced(&x, &p, NULL);
  fx_open_paced(&y, &p, &x.fake);   /* one transport and one clock for both */
  for (int i = 0; i < 4; i++) {
    CHECK_RESULT(gz_chain_block_hash(&x.chain, 329438, h), GZ_CHAIN_OK);
    CHECK_RESULT(gz_chain_block_hash(&y.chain, 329438, h), GZ_CHAIN_OK);
  }
  CHECK(x.fake.requests == 8);
  for (unsigned i = 1; i < x.fake.requests; i++) CHECK(x.fake.starts[i] - x.fake.starts[i - 1] >= 1000);
  gz_chain_destroy(&y.chain);
  fx_close(&x);
  gz_esplora_pacer_destroy(&p);
}

/* Clients in threads of their own, on the real clock, waiting at one pacer. */
#define PACE_MS 250u
typedef struct line_client {
  gz_chain chain;
  atomic_bool cut; /* interrupted, as gz_http_curl_interrupt does it */
  int who;
  gz_chain_result r;
  uint64_t seen; /* the last time told to this client: its turn's, once it sends */
} line_client;
static pthread_mutex_t line_mu = PTHREAD_MUTEX_INITIALIZER;
static int line_who[16];
static uint64_t line_at[16];
static unsigned line_n;

static uint64_t line_real(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}
/* The clients' clock: it stands still while the line forms, however slow the machine (memcheck), and runs once the
 * test lets it. */
static uint64_t line_start, line_ran_at;
static atomic_bool line_runs;
static uint64_t line_now(void *ctx) {
  uint64_t now = atomic_load(&line_runs) ? line_start + (line_real() - line_ran_at) : line_start;
  if (ctx != NULL) ((line_client *)ctx)->seen = now;
  return now;
}
static void line_tick(long ms) {
  const struct timespec t = {0, ms * 1000000};
  nanosleep(&t, NULL);
}
static void line_sleep(void *ctx, uint32_t ms) {
  line_client *c = ctx;
  uint64_t end = line_now(NULL) + ms;
  while (!atomic_load(&c->cut) && line_now(NULL) < end) line_tick(1);
  line_tick((6 - c->who) * 5L); /* the later it asked, the sooner it is back: only the line keeps the order */
}
static gz_http_result line_request(void *ctx, const gz_http_request *req, uint8_t *buf, size_t cap, gz_http_response *resp) {
  line_client *c = ctx;
  (void)req;
  pthread_mutex_lock(&line_mu);
  if (line_n < 16) {
    line_who[line_n] = c->who;
    line_at[line_n++] = c->seen; /* the time its turn was given at, not when this thread got round to it */
  }
  pthread_mutex_unlock(&line_mu);
  if (cap < 64) return GZ_HTTP_E_TOO_LARGE;
  memset(buf, 'a', 64);
  resp->status = 200;
  resp->len = 64;
  return GZ_HTTP_OK;
}
static void *line_ask(void *arg) {
  line_client *c = arg;
  uint8_t h[GZ_HASH_LEN];
  c->r = gz_chain_block_hash(&c->chain, 329438, h);
  return NULL;
}
static unsigned line_length(gz_esplora_pacer *p) {
  unsigned n = 0;
  pthread_mutex_lock(&p->mu);
  for (const struct gz_esplora_waiter *w = p->first; w != NULL; w = w->next) n++;
  pthread_mutex_unlock(&p->mu);
  return n;
}

/* Kills p-line-race, p-line-interval, p-line-interrupted, p-line-sent-when-cut. The line at a pacer: served in the order of asking, also against a client that asks again at once;
 * never two requests within the interval; an interrupted client leaves, sends nothing and holds up
 * nobody behind it. */
static void test_pacer_line(test_state *T) {
  static line_client c[6];
  static const int order[] = {0, 1, 3, 4, 5};
  pthread_t t[6];
  gz_esplora_pacer p;
  CHECK(gz_esplora_pacer_init(&p, PACE_MS));
  line_n = 0;
  atomic_store(&line_runs, false);
  line_start = line_real();
  for (int i = 0; i < 6; i++) {
    gz_esplora_config cfg;
    gz_http http = {&c[i], line_request, line_now, line_sleep};
    gz_esplora_config_default(&cfg);
    cfg.base_url = BASE;
    cfg.pacer = &p;
    cfg.min_interval_ms = 0;
    c[i].who = i;
    atomic_init(&c[i].cut, false);
    CHECK_RESULT(gz_esplora_create(&cfg, &http, &c[i].chain), GZ_CHAIN_OK);
  }
  line_ask(&c[0]);
  for (int i = 1; i < 6; i++) {
    /* the next asks once the one before stands in line: the clock stands, so nobody is served meanwhile */
    CHECK(pthread_create(&t[i], NULL, line_ask, &c[i]) == 0);
    for (int k = 0; k < 2000 && line_length(&p) < (unsigned)i; k++) line_tick(1);
    CHECK(line_length(&p) == (unsigned)i);
  }
  atomic_store(&c[2].cut, true);
  for (int k = 0; k < 2000 && line_length(&p) != 4; k++) line_tick(1);
  CHECK(line_length(&p) == 4); /* it left before anybody's turn */
  line_ran_at = line_real();
  atomic_store(&line_runs, true);
  CHECK(pthread_join(t[2], NULL) == 0);
  CHECK_RESULT(c[2].r, GZ_CHAIN_UNREACHABLE);
  for (int i = 1; i < 6; i++)
    if (i != 2) CHECK(pthread_join(t[i], NULL) == 0 && c[i].r == GZ_CHAIN_OK);
  CHECK(p.first == NULL && line_n == 5);
  for (unsigned i = 0; i < 5 && i < line_n; i++) CHECK(line_who[i] == order[i]);
  for (unsigned i = 1; i < line_n; i++) CHECK(line_at[i] - line_at[i - 1] >= PACE_MS);
  for (int i = 0; i < 6; i++) gz_chain_destroy(&c[i].chain);
  gz_esplora_pacer_destroy(&p);
}

static void test_time_limit_on_every_request(test_state *T) {
  fixture x;
  gz_chain_tip tip;
  gz_tx_status st;
  gz_fee_estimates f;
  uint8_t a[GZ_HASH_LEN];
  fx_open(&x);
  test_hash(TX_A, a);
  CHECK_RESULT(gz_chain_tip_get(&x.chain, &tip), GZ_CHAIN_OK);
  CHECK(x.fake.last_timeout_ms == 15000);
  CHECK_RESULT(gz_chain_tx_status(&x.chain, a, &st), GZ_CHAIN_OK);
  CHECK(x.fake.last_timeout_ms == 15000);
  CHECK_RESULT(gz_chain_fee_estimates(&x.chain, &f), GZ_CHAIN_OK);
  CHECK(x.fake.last_timeout_ms == 15000);
  /* a server that only ever times out */
  fake_once(&x.fake, false, BASE "/blocks/tip/height", GZ_HTTP_E_TIMEOUT, 0, "", 50);
  CHECK_RESULT(gz_chain_tip_get(&x.chain, &tip), GZ_CHAIN_UNREACHABLE);
  CHECK(tip.height == 0);
  fx_close(&x);
}

/* ---- size caps ---- */

static void test_size_caps(test_state *T) {
  fixture x;
  gz_chain_tip tip;
  gz_tx_status st;
  gz_outspend o;
  gz_merkle_proof p;
  gz_fee_estimates f;
  gz_chain_output outs[2];
  uint8_t a[GZ_HASH_LEN], h[GZ_HASH_LEN], hdr[GZ_HEADER_LEN], script[32];
  size_t n, script_len;
  static char huge[700000];
  fx_open(&x);
  test_hash(TX_A, a);
  CHECK(gz_hex_decode(SCRIPT_A2, strlen(SCRIPT_A2), script, sizeof script, &script_len));
  memset(huge, '1', sizeof huge - 1);
  huge[sizeof huge - 1] = '\0';

  /* each call asks the transport for no more than it can need */
  CHECK_RESULT(gz_chain_block_hash(&x.chain, 329438, h), GZ_CHAIN_OK);
  CHECK(x.fake.last_cap == 64);
  CHECK_RESULT(gz_chain_block_header(&x.chain, 329438, hdr), GZ_CHAIN_OK);
  CHECK(x.fake.last_cap == 160);
  CHECK_RESULT(gz_chain_outspend(&x.chain, a, 0, &o), GZ_CHAIN_OK);
  CHECK(x.fake.last_cap <= 512);
  CHECK_RESULT(gz_chain_merkle_proof(&x.chain, a, &p), GZ_CHAIN_OK);
  CHECK(x.fake.last_cap <= 4096);
  CHECK_RESULT(gz_chain_script_outputs(&x.chain, script, script_len, outs, 2, &n, NULL), GZ_CHAIN_OK);
  CHECK(x.fake.last_cap <= 2 * 320 + 16);

  /* an oversized body on every endpoint is refused, not read */
  fake_set(&x.fake, false, BASE "/blocks/tip/height", 200, "12345678901");
  CHECK_RESULT(gz_chain_tip_get(&x.chain, &tip), GZ_CHAIN_TOO_LARGE);
  fake_set(&x.fake, false, BASE "/blocks/tip/height", 200, "329439");
  fake_set(&x.fake, false, BASE "/block-height/329438", 200, huge);
  CHECK_RESULT(gz_chain_block_hash(&x.chain, 329438, h), GZ_CHAIN_TOO_LARGE);
  CHECK_RESULT(gz_chain_block_header(&x.chain, 329438, hdr), GZ_CHAIN_TOO_LARGE);
  fake_set(&x.fake, false, BASE "/block/" HASH_329439 "/header", 200, huge);
  CHECK_RESULT(gz_chain_block_header(&x.chain, 329439, hdr), GZ_CHAIN_TOO_LARGE);
  fake_set(&x.fake, false, BASE "/tx/" TX_A "/status", 200, huge);
  CHECK_RESULT(gz_chain_tx_status(&x.chain, a, &st), GZ_CHAIN_TOO_LARGE);
  fake_set(&x.fake, false, BASE "/tx/" TX_A "/outspend/0", 200, huge);
  CHECK_RESULT(gz_chain_outspend(&x.chain, a, 0, &o), GZ_CHAIN_TOO_LARGE);
  fake_set(&x.fake, false, BASE "/tx/" TX_A "/merkle-proof", 200, huge);
  CHECK_RESULT(gz_chain_merkle_proof(&x.chain, a, &p), GZ_CHAIN_TOO_LARGE);
  fake_set(&x.fake, false, BASE "/fee-estimates", 200, huge);
  CHECK_RESULT(gz_chain_fee_estimates(&x.chain, &f), GZ_CHAIN_TOO_LARGE);
  fake_set(&x.fake, false, BASE "/scripthash/" SCRIPT_A2_HASH "/utxo", 200, huge);
  CHECK_RESULT(gz_chain_script_outputs(&x.chain, script, script_len, outs, 2, &n, NULL),
               GZ_CHAIN_TOO_LARGE);
  /* a transaction larger than the whole response buffer (512 KiB) */
  static uint8_t txbuf[400000];
  fake_set(&x.fake, false, BASE "/tx/" TX_A "/hex", 200, huge);
  CHECK_RESULT(gz_chain_raw_tx(&x.chain, a, txbuf, sizeof txbuf, &n), GZ_CHAIN_TOO_LARGE);
  /* an oversized refusal text on broadcast */
  uint8_t raw[1024];
  gz_broadcast_result br;
  size_t len = load_raw("tx_a_hex.txt", raw, sizeof raw);
  fake_set(&x.fake, true, BASE "/tx", 400, huge);
  CHECK_RESULT(gz_chain_broadcast(&x.chain, raw, len, &br), GZ_CHAIN_TOO_LARGE);
  /* an oversize answer is not retried */
  x.fake.requests = 0;
  CHECK_RESULT(gz_chain_fee_estimates(&x.chain, &f), GZ_CHAIN_TOO_LARGE);
  CHECK(x.fake.requests == 1);

  /* a transport that breaks its promise and reports more bytes than the cap
   * must not make the backend read past its buffer */
  x.fake.overrun = true;
  CHECK_RESULT(gz_chain_fee_estimates(&x.chain, &f), GZ_CHAIN_TOO_LARGE);
  CHECK_RESULT(gz_chain_block_hash(&x.chain, 329438, h), GZ_CHAIN_TOO_LARGE);
  fx_close(&x);
}

/* ---- a small response buffer still works and still caps ---- */

static void test_small_buffer(test_state *T) {
  fake_http fake;
  gz_esplora_config cfg;
  gz_chain c;
  uint8_t a[GZ_HASH_LEN], buf[1024];
  gz_tx_status st;
  size_t n;
  fake_init(&fake);
  fake_load_honest(&fake, BASE, false);
  gz_http http = fake_transport(&fake);
  gz_esplora_config_default(&cfg);
  cfg.base_url = BASE;
  cfg.max_response_bytes = 4096;
  CHECK_RESULT(gz_esplora_create(&cfg, &http, &c), GZ_CHAIN_OK);
  test_hash(TX_A, a);
  CHECK_RESULT(gz_chain_raw_tx(&c, a, buf, sizeof buf, &n), GZ_CHAIN_OK);
  CHECK(n == 244 && fake.last_cap <= 4096);
  CHECK_RESULT(gz_chain_tx_status(&c, a, &st), GZ_CHAIN_OK);
  static char big[9000];
  memset(big, 'a', sizeof big - 1);
  fake_set(&fake, false, BASE "/tx/" TX_A "/hex", 200, big);
  CHECK_RESULT(gz_chain_raw_tx(&c, a, buf, sizeof buf, &n), GZ_CHAIN_TOO_LARGE);
  gz_chain_destroy(&c);
  fake_free(&fake);
}

/* ---- review of PR 72, P-2: a transaction larger than the response buffer,
 * fetched whole when the caller gives it the room of a proof ---- */

static void test_raw_tx_any_size(test_state *T) {
  fixture x;
  const size_t extra = 1000000;
  const size_t len = 4 + 2 + 1 + 41 + 1 + 8 + 2 + 1 + 5 + extra + 4;
  static const char digits[] = "0123456789abcdef";
  uint8_t *raw = calloc(1, len), *buf = malloc(GZ_TX_CONSENSUS_MAX_BYTES), id[GZ_HASH_LEN];
  char *hex = malloc(2 * len + 1), idhex[2 * GZ_HASH_LEN + 1], path[256];
  size_t p = 0, n = 0;
  if (raw == NULL || buf == NULL || hex == NULL) exit(2);
  raw[p] = 2;
  p += 4;                         /* version */
  raw[p++] = 0;
  raw[p++] = 1;                   /* segwit */
  raw[p++] = 1;                   /* one input */
  memset(raw + p, 0x22, 36);
  p += 36;
  raw[p++] = 0;                   /* no script */
  memset(raw + p, 0xff, 4);
  p += 4;
  raw[p++] = 1;                   /* one output */
  raw[p] = 0x10;
  p += 8;
  raw[p++] = 1;
  raw[p++] = 0x51;
  raw[p++] = 1;                   /* one witness item, a megabyte */
  raw[p++] = 0xfe;
  raw[p++] = (uint8_t)extra;
  raw[p++] = (uint8_t)(extra >> 8);
  raw[p++] = (uint8_t)(extra >> 16);
  raw[p++] = (uint8_t)(extra >> 24);
  memset(raw + p, 0x5a, extra);
  p += extra;
  p += 4;                         /* locktime */
  CHECK(p == len);
  CHECK(gz_txid_from_raw(raw, len, id));
  for (size_t i = 0; i < len; i++) {
    hex[2 * i] = digits[raw[i] >> 4];
    hex[2 * i + 1] = digits[raw[i] & 15];
  }
  hex[2 * len] = '\0';
  gz_hash_to_hex(id, idhex);
  snprintf(path, sizeof path, BASE "/tx/%s/hex", idhex);
  fx_open(&x);
  fake_set(&x.fake, false, path, 200, hex);
  /* the usual room: refused, as ever */
  CHECK_RESULT(gz_chain_raw_tx(&x.chain, id, buf, GZ_TX_MAX_BYTES, &n), GZ_CHAIN_TOO_LARGE);
  /* the room of a proof: fetched whole, past the 512 KiB response buffer */
  CHECK_RESULT(gz_chain_raw_tx(&x.chain, id, buf, GZ_TX_CONSENSUS_MAX_BYTES, &n), GZ_CHAIN_OK);
  CHECK(n == len && memcmp(buf, raw, len) == 0);
  /* a small transaction with the room of a proof: fetched whole, through the
   * ordinary buffer, so no 8 MB answer is asked for (review of PR 72,
   * optional point); the large one above took the large path */
  uint8_t a[GZ_HASH_LEN], small[1024], check[GZ_HASH_LEN];
  size_t n_small = 0;
  test_hash(TX_A, a);
  CHECK_RESULT(gz_chain_raw_tx(&x.chain, a, small, sizeof small, &n_small), GZ_CHAIN_OK);
  CHECK_RESULT(gz_chain_raw_tx(&x.chain, a, buf, GZ_TX_CONSENSUS_MAX_BYTES, &n), GZ_CHAIN_OK);
  CHECK(n == 244 && n == n_small && memcmp(buf, small, n) == 0);
  CHECK(gz_txid_from_raw(buf, n, check) && memcmp(check, a, GZ_HASH_LEN) == 0);
  CHECK(x.fake.last_cap <= 512 * 1024);
  /* and the large one again after it: still the large path, still whole */
  CHECK_RESULT(gz_chain_raw_tx(&x.chain, id, buf, GZ_TX_CONSENSUS_MAX_BYTES, &n), GZ_CHAIN_OK);
  CHECK(n == len && memcmp(buf, raw, len) == 0);
  fx_close(&x);
  free(raw);
  free(buf);
  free(hex);
}

/* ---- block summary ---- */

static void test_block_summary(test_state *T) {
  fixture x;
  gz_block_summary s;
  uint8_t h38[GZ_HASH_LEN], cb[GZ_HASH_LEN];
  size_t len;
  fx_open(&x);
  test_hash(HASH_329438, h38);
  test_hash(TX_COINBASE, cb);
  CHECK_RESULT(gz_chain_block_summary(&x.chain, 329438, &s), GZ_CHAIN_OK);
  CHECK(memcmp(s.hash, h38, GZ_HASH_LEN) == 0 && s.tx_count == 243);
  CHECK(memcmp(s.coinbase_txid, cb, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_block_summary(&x.chain, 329440, &s), GZ_CHAIN_NOT_FOUND);
  CHECK_RESULT(gz_chain_block_summary(&x.chain, GZ_MAX_HEIGHT + 1u, &s), GZ_CHAIN_INVALID_ARG);

  /* a description of some other block */
  fake_set_file(&x.fake, BASE "/block/" HASH_329438, 200, "block_329439.json");
  CHECK_RESULT(gz_chain_block_summary(&x.chain, 329438, &s), GZ_CHAIN_MALFORMED);
  CHECK(s.tx_count == 0);
  /* the right id but another height */
  char *json = test_read_data("block_329438.json", &len);
  char *at = strstr(json, "\"height\":329438");
  CHECK(at != NULL);
  if (at != NULL) memcpy(at, "\"height\":329430", 15);
  fake_set(&x.fake, false, BASE "/block/" HASH_329438, 200, json);
  CHECK_RESULT(gz_chain_block_summary(&x.chain, 329438, &s), GZ_CHAIN_MALFORMED);
  free(json);
  fake_set_file(&x.fake, BASE "/block/" HASH_329438, 200, "block_329438.json");
  fake_set(&x.fake, false, BASE "/block/" HASH_329438 "/txid/0", 200, "nonsense");
  CHECK_RESULT(gz_chain_block_summary(&x.chain, 329438, &s), GZ_CHAIN_MALFORMED);
  fake_set(&x.fake, false, BASE "/block/" HASH_329438 "/txid/0", 404, "tx index out of range");
  CHECK_RESULT(gz_chain_block_summary(&x.chain, 329438, &s), GZ_CHAIN_MALFORMED);
  fx_close(&x);
}

#define BLOCK_FIELDS_BEFORE_COUNT \
  "\"id\":\"" HASH_329438 "\",\"height\":329438,\"version\":536870912,\"timestamp\":1793823982,"
#define BLOCK_FIELDS_AFTER_COUNT                                                              \
  "\"size\":122599,\"weight\":271387,\"merkle_root\":\"" HASH_329437 "\","                    \
  "\"previousblockhash\":\"" HASH_329437 "\",\"mediantime\":1793816297,\"nonce\":162450084," \
  "\"bits\":487902597,\"difficulty\":0.048"

static void test_block_parser_strict(test_state *T) {
  gz_es_block b;
  size_t len;
  char *real = test_read_data("block_329438.json", &len);
  CHECK(gz_es_parse_block(real, len, &b) && b.tx_count == 243 && b.height == 329438);
  free(real);
  const char *good = "{" BLOCK_FIELDS_BEFORE_COUNT "\"tx_count\":1," BLOCK_FIELDS_AFTER_COUNT "}";
  CHECK(gz_es_parse_block(good, strlen(good), &b) && b.tx_count == 1);
  /* block 0 has no predecessor; a negative version is a legal header value */
  const char *genesis =
      "{\"id\":\"" HASH_329438 "\",\"height\":0,\"version\":-1,\"timestamp\":1,\"tx_count\":1,"
      "\"size\":285,\"weight\":1140,\"merkle_root\":\"" HASH_329437 "\",\"previousblockhash\":null,"
      "\"mediantime\":1,\"nonce\":1,\"bits\":1,\"difficulty\":1}";
  CHECK(gz_es_parse_block(genesis, strlen(genesis), &b) && b.height == 0);
  static const char *bad[] = {
      "",
      "{}",
      "[]",
      "{" BLOCK_FIELDS_BEFORE_COUNT BLOCK_FIELDS_AFTER_COUNT "}",                       /* no tx_count */
      "{" BLOCK_FIELDS_BEFORE_COUNT "\"tx_count\":0," BLOCK_FIELDS_AFTER_COUNT "}",     /* an empty block */
      "{" BLOCK_FIELDS_BEFORE_COUNT "\"tx_count\":-3," BLOCK_FIELDS_AFTER_COUNT "}",
      "{" BLOCK_FIELDS_BEFORE_COUNT "\"tx_count\":1000001," BLOCK_FIELDS_AFTER_COUNT "}",
      "{" BLOCK_FIELDS_BEFORE_COUNT "\"tx_count\":4294967297," BLOCK_FIELDS_AFTER_COUNT "}",
      "{" BLOCK_FIELDS_BEFORE_COUNT "\"tx_count\":\"243\"," BLOCK_FIELDS_AFTER_COUNT "}",
      "{" BLOCK_FIELDS_BEFORE_COUNT "\"tx_count\":2.5," BLOCK_FIELDS_AFTER_COUNT "}",
      "{" BLOCK_FIELDS_BEFORE_COUNT "\"tx_count\":1,\"tx_count\":2," BLOCK_FIELDS_AFTER_COUNT "}",
      "{" BLOCK_FIELDS_BEFORE_COUNT "\"tx_count\":1," BLOCK_FIELDS_AFTER_COUNT ",\"extras\":{}}",
      "{" BLOCK_FIELDS_BEFORE_COUNT "\"tx_count\":1}",                                  /* fields missing */
      "{\"id\":\"abcd\",\"height\":1,\"version\":1,\"timestamp\":1,\"tx_count\":1," BLOCK_FIELDS_AFTER_COUNT "}",
      "{\"id\":\"" HASH_329438 "\",\"height\":2147483648,\"version\":1,\"timestamp\":1,\"tx_count\":1,"
      BLOCK_FIELDS_AFTER_COUNT "}",
      "{\"id\":\"" HASH_329438 "\",\"height\":1,\"version\":1.5,\"timestamp\":1,\"tx_count\":1,"
      BLOCK_FIELDS_AFTER_COUNT "}",
      "{\"id\":\"" HASH_329438 "\",\"height\":1,\"version\":1,\"timestamp\":-1,\"tx_count\":1,"
      BLOCK_FIELDS_AFTER_COUNT "}",
  };
  for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
    T->checks++;
    if (gz_es_parse_block(bad[i], strlen(bad[i]), &b)) {
      T->failed++;
      fprintf(stderr, "  accepted malformed block #%zu: %s\n", i, bad[i]);
    }
  }
}

/* ---- which network a server is on ---- */

static void test_network_check(test_state *T) {
  fixture x;
  gz_network found = GZ_NET_MAINNET;
  fx_open(&x);
  CHECK_RESULT(gz_chain_check_network(&x.chain, GZ_NET_SIGNET), GZ_CHAIN_OK);
  CHECK(fake_hits(&x.fake, false, BASE "/block-height/0") == 1);
  CHECK_RESULT(gz_chain_check_network(&x.chain, GZ_NET_MAINNET), GZ_CHAIN_WRONG_NETWORK);
  CHECK_RESULT(gz_chain_check_network(&x.chain, GZ_NET_TESTNET4), GZ_CHAIN_WRONG_NETWORK);
  CHECK_RESULT(gz_chain_check_network(&x.chain, GZ_NET_TESTNET3), GZ_CHAIN_WRONG_NETWORK);
  CHECK_RESULT(gz_chain_check_network(&x.chain, GZ_NET_INVALID), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_check_network(&x.chain, (gz_network)12), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_identify_network(&x.chain, &found), GZ_CHAIN_OK);
  CHECK(found == GZ_NET_SIGNET);

  static const struct {
    const char *genesis;
    gz_network net;
  } nets[] = {{GENESIS_MAINNET, GZ_NET_MAINNET},
              {GENESIS_TESTNET3, GZ_NET_TESTNET3},
              {GENESIS_TESTNET4, GZ_NET_TESTNET4}};
  for (size_t i = 0; i < 3; i++) {
    fake_set(&x.fake, false, BASE "/block-height/0", 200, nets[i].genesis);
    CHECK_RESULT(gz_chain_identify_network(&x.chain, &found), GZ_CHAIN_OK);
    CHECK(found == nets[i].net);
    CHECK_RESULT(gz_chain_check_network(&x.chain, nets[i].net), GZ_CHAIN_OK);
    CHECK_RESULT(gz_chain_check_network(&x.chain, GZ_NET_SIGNET), GZ_CHAIN_WRONG_NETWORK);
  }
  /* some other chain altogether (a private signet, say) */
  fake_set(&x.fake, false, BASE "/block-height/0", 200, HASH_329437);
  CHECK_RESULT(gz_chain_identify_network(&x.chain, &found), GZ_CHAIN_WRONG_NETWORK);
  CHECK(found == GZ_NET_INVALID);
  CHECK_RESULT(gz_chain_check_network(&x.chain, GZ_NET_SIGNET), GZ_CHAIN_WRONG_NETWORK);
  /* a chain with no block 0 */
  fake_set(&x.fake, false, BASE "/block-height/0", 404, "Block not found");
  CHECK_RESULT(gz_chain_check_network(&x.chain, GZ_NET_SIGNET), GZ_CHAIN_WRONG_NETWORK);
  /* could not ask: that is not "wrong network" */
  x.fake.down = true;
  CHECK_RESULT(gz_chain_check_network(&x.chain, GZ_NET_SIGNET), GZ_CHAIN_UNREACHABLE);
  fx_close(&x);
}

/* ---- the fee rate policy ---- */

static void test_choose_fee_rate(test_state *T) {
  fixture x;
  gz_fee_choice c;
  fx_open(&x);
  /* Test networks: 0.1 sat/vB, and the server is not even asked. */
  static const gz_network tests[] = {GZ_NET_SIGNET, GZ_NET_TESTNET3, GZ_NET_TESTNET4};
  for (size_t i = 0; i < 3; i++) {
    CHECK_RESULT(gz_chain_choose_fee_rate(&x.chain, tests[i], 6, 200000, &c), GZ_CHAIN_OK);
    CHECK(c.sat_per_kvb == 100 && c.source == GZ_FEE_FROM_TEST_DEFAULT && !c.capped);
  }
  CHECK(x.fake.requests == 0);
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.chain, GZ_NET_SIGNET, 6, 50, &c), GZ_CHAIN_OK);
  CHECK(c.sat_per_kvb == 50 && c.capped); /* the caller's ceiling still binds */

  /* Mainnet: from the estimates, never above the caller's ceiling. */
  fake_set(&x.fake, false, BASE "/fee-estimates", 200, "{\"1\":80.5,\"6\":20,\"144\":2}");
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.chain, GZ_NET_MAINNET, 6, 200000, &c), GZ_CHAIN_OK);
  CHECK(c.sat_per_kvb == 20000 && c.source == GZ_FEE_FROM_SERVERS && !c.capped);
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.chain, GZ_NET_MAINNET, 100, 200000, &c), GZ_CHAIN_OK);
  CHECK(c.sat_per_kvb == 20000); /* highest listed target not above 100 is 6 */
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.chain, GZ_NET_MAINNET, 1000, 200000, &c), GZ_CHAIN_OK);
  CHECK(c.sat_per_kvb == 2000);
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.chain, GZ_NET_MAINNET, 1, 200000, &c), GZ_CHAIN_OK);
  CHECK(c.sat_per_kvb == 80500);
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.chain, GZ_NET_MAINNET, 1, 30000, &c), GZ_CHAIN_OK);
  CHECK(c.sat_per_kvb == 30000 && c.capped);
  /* every listed target slower than the one asked for: no rate, rather than
   * a slower target's lower one */
  fake_set(&x.fake, false, BASE "/fee-estimates", 200, "{\"6\":20,\"144\":2}");
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.chain, GZ_NET_MAINNET, 2, 200000, &c), GZ_CHAIN_NOT_FOUND);
  CHECK(c.sat_per_kvb == 0 && c.source == GZ_FEE_FROM_NONE);
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.chain, GZ_NET_MAINNET, 6, 200000, &c), GZ_CHAIN_OK);
  CHECK(c.sat_per_kvb == 20000);
  /* entries in any order: still the highest target not above the one asked */
  fake_set(&x.fake, false, BASE "/fee-estimates", 200, "{\"144\":2,\"1\":80,\"6\":20}");
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.chain, GZ_NET_MAINNET, 100, 200000, &c), GZ_CHAIN_OK);
  CHECK(c.sat_per_kvb == 20000);
  /* a server cannot talk the rate down to nothing */
  fake_set(&x.fake, false, BASE "/fee-estimates", 200, "{\"1\":0,\"6\":0.01}");
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.chain, GZ_NET_MAINNET, 6, 200000, &c), GZ_CHAIN_OK);
  CHECK(c.sat_per_kvb == GZ_FEE_MIN_SAT_PER_KVB);
  /* no estimates, or none obtainable: no rate, not a guess */
  fake_set(&x.fake, false, BASE "/fee-estimates", 200, "{}");
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.chain, GZ_NET_MAINNET, 6, 200000, &c), GZ_CHAIN_NOT_FOUND);
  CHECK(c.sat_per_kvb == 0 && c.source == GZ_FEE_FROM_NONE);
  x.fake.down = true;
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.chain, GZ_NET_MAINNET, 6, 200000, &c),
               GZ_CHAIN_UNREACHABLE);
  /* the ceiling is not optional, and neither is the network */
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.chain, GZ_NET_SIGNET, 6, 0, &c), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.chain, GZ_NET_INVALID, 6, 1000, &c), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.chain, GZ_NET_SIGNET, 0, 1000, &c), GZ_CHAIN_INVALID_ARG);
  fx_close(&x);
}

static gz_chain_result writes_then_fails(void *ctx, uint64_t *sat_per_kvb) {
  (void)ctx;
  *sat_per_kvb = 1234;
  return GZ_CHAIN_MALFORMED;
}

/* The current minimum fee (Slice 1.5 plan, P9; owner decision 17c): mempool.space's
 * /v1/fees/recommended, its minimumFee in sat/vB, as sat/kvB rounded up. Blockstream's
 * Esplora has no such route: unsupported, never a guess. */
static void test_mempool_min(test_state *T) {
  fixture x;
  uint64_t m = 7;
  fx_open(&x);
  fake_set(&x.fake, false, BASE "/v1/fees/recommended", 200,
           "{\"fastestFee\":3,\"halfHourFee\":2,\"hourFee\":1,\"economyFee\":1,\"minimumFee\":1}");
  CHECK_RESULT(gz_chain_mempool_min(&x.chain, &m), GZ_CHAIN_OK);
  CHECK(m == 1000);
  CHECK(strcmp(x.fake.last_url, BASE "/v1/fees/recommended") == 0);
  fake_set(&x.fake, false, BASE "/v1/fees/recommended", 200, "{\"minimumFee\":0.1,\"fastestFee\":1.0}");
  CHECK_RESULT(gz_chain_mempool_min(&x.chain, &m), GZ_CHAIN_OK);
  CHECK(m == 100);
  fake_set(&x.fake, false, BASE "/v1/fees/recommended", 200, "{\"minimumFee\":0.0001}");   /* rounded up */
  CHECK_RESULT(gz_chain_mempool_min(&x.chain, &m), GZ_CHAIN_OK);
  CHECK(m == 1);
  fake_set(&x.fake, false, BASE "/v1/fees/recommended", 200, "{\"minimumFee\":5000}");      /* at the limit */
  CHECK_RESULT(gz_chain_mempool_min(&x.chain, &m), GZ_CHAIN_OK);
  CHECK(m == GZ_FEE_MAX_SAT_PER_KVB);
  static const char *bad[] = {
      "", "[]", "null", "{}", "{\"fastestFee\":1}", "{\"minimumFee\":-1}", "{\"minimumFee\":\"1\"}",
      "{\"minimumFee\":null}", "{\"minimumFee\":1e3}", "{\"minimumFee\":{}}", "{\"minimumFee\":5000.001}",
      "{\"minimumFee\":1,\"minimumFee\":2}", "{\"minimumFee\":99999999999999999999}",
      "[\"minimumFee\",1]", /* not an object, though its first two tokens read like a member */
  };
  for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
    fake_set(&x.fake, false, BASE "/v1/fees/recommended", 200, bad[i]);
    m = 7;
    T->checks++;
    if (gz_chain_mempool_min(&x.chain, &m) != GZ_CHAIN_MALFORMED || m != 0) {
      T->failed++;
      fprintf(stderr, "  accepted malformed minimum fee answer #%zu: %s\n", i, bad[i]);
    }
  }
  /* no such route (Blockstream's Esplora): unsupported */
  fake_set(&x.fake, false, BASE "/v1/fees/recommended", 404, "Not found");
  CHECK_RESULT(gz_chain_mempool_min(&x.chain, &m), GZ_CHAIN_UNSUPPORTED);
  CHECK(m == 0);
  CHECK_RESULT(gz_chain_mempool_min(&x.chain, NULL), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_mempool_min(NULL, &m), GZ_CHAIN_INVALID_ARG);
  fx_close(&x);
  {
    uint64_t v = 9;
    const char *ok = "{\"minimumFee\":2.5}";
    CHECK(gz_es_parse_min_fee(ok, strlen(ok), &v) && v == 2500);
    CHECK(!gz_es_parse_min_fee(NULL, 0, &v));
  }
  {
    /* the contract, whatever the backend: 0 unless OK; no call: unsupported */
    gz_chain_ops ops;
    int ctx = 0;
    uint64_t v = 9;
    memset(&ops, 0, sizeof ops);
    ops.tip = NULL;
    gz_chain stub = {&ctx, &ops};
    CHECK_RESULT(gz_chain_mempool_min(&stub, &v), GZ_CHAIN_UNSUPPORTED);
    CHECK(v == 0);
    ops.mempool_min = writes_then_fails;
    v = 9;
    CHECK_RESULT(gz_chain_mempool_min(&stub, &v), GZ_CHAIN_MALFORMED);
    CHECK(v == 0);
  }
}

static void test_fee_parser_upper_bound(test_state *T) {
  gz_fee_estimates f;
  const char *at_limit = "{\"1\":5000}";
  const char *above = "{\"1\":5000.001}";
  const char *far_above = "{\"1\":2100000000000}";
  CHECK(gz_es_parse_fee_estimates(at_limit, strlen(at_limit), &f) &&
        f.entries[0].sat_per_kvb == GZ_FEE_MAX_SAT_PER_KVB);
  CHECK(!gz_es_parse_fee_estimates(above, strlen(above), &f));
  CHECK(!gz_es_parse_fee_estimates(far_above, strlen(far_above), &f));
}

/* ---- gaps found by the reviewer's mutation run ---- */

static gz_chain_result counting_broadcast(void *ctx, const uint8_t *raw, size_t len,
                                          gz_broadcast_result *out) {
  (void)raw;
  (void)len;
  (void)out;
  (*(int *)ctx)++;
  return GZ_CHAIN_OK;
}

static void test_front_checks_before_any_backend(test_state *T) {
  /* The front must refuse bad input itself, not rely on a backend to. */
  fixture x;
  gz_chain_ops ops;
  int calls = 0;
  gz_broadcast_result br;
  uint8_t hdr[GZ_HEADER_LEN], raw[1024];
  gz_tx_status st;
  fx_open(&x);
  memset(&ops, 0, sizeof ops);
  ops.broadcast = counting_broadcast;
  gz_chain stub = {&calls, &ops};
  size_t len = load_raw("tx_a_hex.txt", raw, sizeof raw);
  CHECK_RESULT(gz_chain_broadcast(&stub, raw, len - 1, &br), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_broadcast(&stub, (const uint8_t *)"\x01\x02", 2, &br), GZ_CHAIN_INVALID_ARG);
  CHECK(calls == 0);
  CHECK_RESULT(gz_chain_broadcast(&stub, raw, len, &br), GZ_CHAIN_OK);
  CHECK(calls == 1);

  /* a well-formed transaction that is simply too big is not sent either */
  size_t big_len = 4 + 1 + 41 + 1 + 8 + 5 + (GZ_TX_MAX_BYTES + 100) + 4;
  uint8_t *big = calloc(1, big_len);
  if (big == NULL) exit(2);
  size_t p = 0;
  big[p] = 2; p += 4;
  big[p++] = 1;
  memset(big + p, 0x22, 36); p += 36;
  big[p++] = 0;
  memset(big + p, 0xff, 4); p += 4;
  big[p++] = 1;
  p += 8;
  uint32_t script_len = GZ_TX_MAX_BYTES + 100;
  big[p++] = 0xfe;
  big[p++] = (uint8_t)script_len; big[p++] = (uint8_t)(script_len >> 8);
  big[p++] = (uint8_t)(script_len >> 16); big[p++] = (uint8_t)(script_len >> 24);
  memset(big + p, 0x6a, script_len); p += script_len;
  p += 4;
  CHECK(p == big_len);
  uint8_t id[GZ_HASH_LEN];
  CHECK(gz_txid_from_raw(big, big_len, id)); /* it is a transaction */
  CHECK_RESULT(gz_chain_broadcast(&stub, big, big_len, &br), GZ_CHAIN_INVALID_ARG);
  CHECK(calls == 1);
  unsigned before = x.fake.requests;
  CHECK_RESULT(gz_chain_broadcast(&x.chain, big, big_len, &br), GZ_CHAIN_INVALID_ARG);
  CHECK(x.fake.requests == before);
  free(big);

  /* a height no chain can have */
  CHECK_RESULT(gz_chain_block_header(&x.chain, GZ_MAX_HEIGHT + 1u, hdr), GZ_CHAIN_INVALID_ARG);
  CHECK(x.fake.requests == before);
  /* a backend that lacks a call is refused, not jumped into */
  CHECK_RESULT(gz_chain_tx_status(&stub, raw, &st), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_chain_block_header(&stub, 1, hdr), GZ_CHAIN_INVALID_ARG);
  gz_chain_info info;
  CHECK(!gz_chain_describe(&stub, &info) && info.host[0] == '\0');
  fx_close(&x);
}

static void test_parser_bounds_from_review(test_state *T) {
  uint8_t hdr[GZ_HEADER_LEN];
  gz_merkle_proof p;
  size_t len;
  /* a header must be all 160 characters, not a prefix of them */
  char *hex = test_read_data("header_329438.txt", &len);
  CHECK(gz_es_parse_header(hex, 160, hdr));
  CHECK(!gz_es_parse_header(hex, 158, hdr));
  CHECK(!gz_es_parse_header(hex, 2, hdr));
  CHECK(!gz_es_parse_header(hex, 0, hdr));
  free(hex);
  /* a proof's height has the same bound as every other height */
  const char *ok = "{\"block_height\":2147483647,\"merkle\":[],\"pos\":0}";
  const char *over = "{\"block_height\":2147483648,\"merkle\":[],\"pos\":0}";
  CHECK(gz_es_parse_merkle_proof(ok, strlen(ok), &p));
  CHECK(!gz_es_parse_merkle_proof(over, strlen(over), &p));
}

static void test_fee_status_codes(test_state *T) {
  fixture x;
  gz_fee_estimates f;
  fx_open(&x);
  static const long refused[] = {201, 204, 206, 301, 302, 304};
  for (size_t i = 0; i < sizeof refused / sizeof refused[0]; i++) {
    fake_set(&x.fake, false, BASE "/fee-estimates", refused[i], "{\"1\":1}");
    CHECK_RESULT(gz_chain_fee_estimates(&x.chain, &f), GZ_CHAIN_MALFORMED);
  }
  fake_set(&x.fake, false, BASE "/fee-estimates", 403, "{\"1\":1}");
  CHECK_RESULT(gz_chain_fee_estimates(&x.chain, &f), GZ_CHAIN_REJECTED);
  fake_set(&x.fake, false, BASE "/fee-estimates", 404, "{\"1\":1}");
  CHECK_RESULT(gz_chain_fee_estimates(&x.chain, &f), GZ_CHAIN_MALFORMED);
  fake_set(&x.fake, false, BASE "/fee-estimates", 203, "{\"1\":1}");
  CHECK_RESULT(gz_chain_fee_estimates(&x.chain, &f), GZ_CHAIN_OK);
  fx_close(&x);
}

static void test_backoff_is_capped(test_state *T) {
  fake_http fake;
  gz_esplora_config cfg;
  gz_chain c;
  uint8_t h[GZ_HASH_LEN];
  fake_init(&fake);
  gz_http http = fake_transport(&fake);
  gz_esplora_config_default(&cfg);
  cfg.base_url = BASE;
  cfg.max_attempts = 8;
  cfg.backoff_ms = 8000;
  CHECK_RESULT(gz_esplora_create(&cfg, &http, &c), GZ_CHAIN_OK);
  fake.down = true;
  CHECK_RESULT(gz_chain_block_hash(&c, 5, h), GZ_CHAIN_UNREACHABLE);
  CHECK(fake.requests == 8 && fake.n_sleeps == 7);
  CHECK(fake.sleeps[0] == 8000 && fake.sleeps[1] == 16000);
  for (size_t i = 2; i < 7; i++) CHECK(fake.sleeps[i] == 30000); /* never longer than 30 s */
  gz_chain_destroy(&c);
  fake_free(&fake);
}

static void test_describe_and_addresses(test_state *T) {
  fake_http fake;
  gz_esplora_config cfg;
  gz_chain c;
  gz_chain_info info;
  fake_init(&fake);
  gz_http http = fake_transport(&fake);
  gz_esplora_config_default(&cfg);

  cfg.base_url = "https://Mempool.Space:443/signet/api";
  CHECK_RESULT(gz_esplora_create(&cfg, &http, &c), GZ_CHAIN_OK);
  CHECK(gz_chain_describe(&c, &info));
  CHECK(strcmp(info.host, "mempool.space") == 0);
  CHECK(strcmp(info.operator_id, "mempool.space") == 0);
  CHECK(strcmp(info.endpoint, "https://mempool.space/signet/api") == 0); /* normalised */
  gz_chain_destroy(&c);

  cfg.base_url = "https://esplora.internal.example.org:8443/api";
  cfg.operator_id = "my-own-node";
  CHECK_RESULT(gz_esplora_create(&cfg, &http, &c), GZ_CHAIN_OK);
  CHECK(gz_chain_describe(&c, &info));
  CHECK(strcmp(info.host, "esplora.internal.example.org") == 0);
  CHECK(strcmp(info.operator_id, "my-own-node") == 0);
  CHECK(strcmp(info.endpoint, "https://esplora.internal.example.org:8443/api") == 0);
  gz_chain_destroy(&c);
  /* operator names are accepted only in their one canonical spelling */
  static const char *const bad_names[] = {"Not Allowed!", "", "Acme", "acme.", ".acme", "a..b",
                                          "-acme", "acme-"};
  for (size_t i = 0; i < sizeof bad_names / sizeof bad_names[0]; i++) {
    cfg.operator_id = bad_names[i];
    CHECK_RESULT(gz_esplora_create(&cfg, &http, &c), GZ_CHAIN_INVALID_ARG);
  }
  cfg.operator_id = NULL;

  /* A host is kept in its one canonical form: one trailing dot (the DNS
   * root) removed, lower case. Requests go to the canonical address. */
  cfg.base_url = "https://Chain.TEST.:443/signet/api";
  CHECK_RESULT(gz_esplora_create(&cfg, &http, &c), GZ_CHAIN_OK);
  CHECK(gz_chain_describe(&c, &info));
  CHECK(strcmp(info.host, "chain.test") == 0 && strcmp(info.operator_id, "chain.test") == 0);
  CHECK(strcmp(info.endpoint, BASE) == 0);
  fake_set(&fake, false, BASE "/blocks/tip/height", 200, "329439");
  fake_set(&fake, false, BASE "/block-height/329439", 200, HASH_329439);
  gz_chain_tip tip;
  CHECK_RESULT(gz_chain_tip_get(&c, &tip), GZ_CHAIN_OK);
  CHECK(fake_hits(&fake, false, BASE "/blocks/tip/height") == 1 && fake.unexpected == 0);
  gz_chain_destroy(&c);
  cfg.base_url = "https://mempool.space./signet/api";
  CHECK_RESULT(gz_esplora_create(&cfg, &http, &c), GZ_CHAIN_OK);
  CHECK(gz_chain_describe(&c, &info) && strcmp(info.host, "mempool.space") == 0);
  CHECK(strcmp(info.operator_id, "mempool.space") == 0); /* not "space." */
  gz_chain_destroy(&c);

  /* plain http: this machine only */
  static const char *local[] = {"http://localhost:3002/api", "http://127.0.0.1:3002",
                                "http://[::1]:3002/api", "http://localhost"};
  for (size_t i = 0; i < sizeof local / sizeof local[0]; i++) {
    cfg.base_url = local[i];
    CHECK_RESULT(gz_esplora_create(&cfg, &http, &c), GZ_CHAIN_OK);
    gz_chain_destroy(&c);
  }
  static const char *refused[] = {
      "http://mempool.space/signet/api", /* a public server over plain http */
      "http://198.51.100.10:3002/api",
      "http://localhost.evil.example/api",
      "http://127.0.0.1.evil.example/api",
      "http://127.0.0.2/api", /* address-check: allow (loopback range, not one of the three names) */
      "https://[2001:db8::1]/api", /* only the loopback address may be bracketed */
      "https://mempool.space:0/api",
      "https://mempool.space:65536/api",
      "https://mempool.space:44a/api",
      "https://mempool.space:/api",
      "https://:443/api",
      "https://mem_pool.space/api",
      /* review A and E: spellings that are not one canonical host */
      "https://mempool.space../api",
      "https://.mempool.space/api",
      "https://mem..pool.space/api",
      "https://-mempool.space/api",
      "https://mempool-.space/api",
      "https://user@mempool.space/api",
      "https://localhost:1@mempool.space/api",
      "http://localhost:1@mempool.space/api",
      "https://mempool.space%2e/api",
      "https://m\xc3\xa9mpool.space/api", /* Unicode: only the punycode form is accepted */
      "https://192.0.02.4/api",          /* numeric forms resolvers read as addresses */
      "https://192.0.2/api",
      "https://16909060/api",
      "https://0x7f.0.0.1/api",
      "https://192.0.2.256/api",
      "https://example.123/api",
      "http://127.1/api",
      "http://localhost../api",
      "https://[::1]./api",
  };
  for (size_t i = 0; i < sizeof refused / sizeof refused[0]; i++) {
    cfg.base_url = refused[i];
    T->checks++;
    if (gz_esplora_create(&cfg, &http, &c) != GZ_CHAIN_INVALID_ARG) {
      T->failed++;
      fprintf(stderr, "  accepted address %s\n", refused[i]);
      gz_chain_destroy(&c);
    }
  }
  fake_free(&fake);
}

/* ---- checked confirmation on one server ---- */

static void test_confirm_tx_single_server(test_state *T) {
  fixture x;
  gz_confirmation conf;
  uint8_t a[GZ_HASH_LEN], b[GZ_HASH_LEN], none[GZ_HASH_LEN], cb[GZ_HASH_LEN], sp[GZ_HASH_LEN];
  fx_open(&x);
  test_hash(TX_A, a);
  test_hash(TX_B, b);
  test_hash(TX_NONE, none);
  test_hash(TX_COINBASE, cb);
  test_hash(TX_SPENDER, sp);

  /* Transaction A is in block 329438 and the recorded chain ends at 329439:
   * two confirmations can be checked however many are asked for. */
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 6, &conf), GZ_CHAIN_OK);
  CHECK(conf.status.state == GZ_TX_CONFIRMED && conf.status.claimed_confirmations == 2);
  CHECK(conf.checked_confirmations == 2);
  CHECK(conf.proof.depth == 8 && conf.proof.pos == 1 && conf.block.tx_count == 243);
  CHECK(memcmp(conf.block.coinbase_txid, cb, GZ_HASH_LEN) == 0);
  CHECK(x.fake.unexpected == 0);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 2, &conf), GZ_CHAIN_OK);
  CHECK(conf.checked_confirmations == 2);
  /* asked for one: no later header is fetched */
  unsigned hits = fake_hits(&x.fake, false, BASE "/block/" HASH_329439 "/header");
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 1, &conf), GZ_CHAIN_OK);
  CHECK(conf.checked_confirmations == 1);
  CHECK(fake_hits(&x.fake, false, BASE "/block/" HASH_329439 "/header") == hits);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 0, &conf), GZ_CHAIN_OK);
  CHECK(conf.checked_confirmations == 1); /* zero is read as one */
  /* the coinbase itself, at position 0 */
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, cb, 6, &conf), GZ_CHAIN_OK);
  CHECK(conf.proof.pos == 0 && conf.checked_confirmations == 2);
  /* transaction B, the spender in the next block, and one nobody has */
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, b, 6, &conf), GZ_CHAIN_OK);
  CHECK(conf.proof.pos == 2);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, sp, 6, &conf), GZ_CHAIN_OK);
  CHECK(conf.status.height == 329439 && conf.checked_confirmations == 1 &&
        conf.block.tx_count == 74 && conf.proof.depth == 7);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, none, 6, &conf), GZ_CHAIN_OK);
  CHECK(conf.status.state == GZ_TX_UNKNOWN && conf.checked_confirmations == 0);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_INVALID, a, 6, &conf), GZ_CHAIN_INVALID_ARG);

  /* The same server asked as if it were another network: refused at once. */
  unsigned before = x.fake.requests;
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_MAINNET, a, 6, &conf), GZ_CHAIN_WRONG_NETWORK);
  CHECK(x.fake.requests == before + 1); /* only block 0 was asked for */
  CHECK(conf.status.state == GZ_TX_UNKNOWN);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_TESTNET4, a, 6, &conf), GZ_CHAIN_WRONG_NETWORK);
  /* A server that claims mainnet's block 0 but serves these headers fails
   * mainnet's proof-of-work rule. */
  fake_set(&x.fake, false, BASE "/block-height/0", 200, GENESIS_MAINNET);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_MAINNET, a, 6, &conf), GZ_CHAIN_BAD_PROOF);
  /* ...the block's own header, with no later header asked for */
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_MAINNET, a, 1, &conf), GZ_CHAIN_BAD_PROOF);
  fake_set(&x.fake, false, BASE "/block-height/0", 200, GENESIS_SIGNET);
  fx_close(&x);
}

static void test_confirm_tx_lies_about_inclusion(test_state *T) {
  fixture x;
  gz_confirmation conf;
  uint8_t a[GZ_HASH_LEN], b[GZ_HASH_LEN], none[GZ_HASH_LEN], sp[GZ_HASH_LEN];
  size_t plen;
  fx_open(&x);
  test_hash(TX_A, a);
  test_hash(TX_B, b);
  test_hash(TX_NONE, none);
  test_hash(TX_SPENDER, sp);

  /* A proof whose branch is right but which says it is for another height. */
  char *moved = test_read_data("tx_a_merkle_proof.json", &plen);
  char *digits = strstr(moved, "329438");
  CHECK(digits != NULL);
  if (digits != NULL) memcpy(digits, "329439", 6);
  fake_set(&x.fake, false, BASE "/tx/" TX_A "/merkle-proof", 200, moved);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 6, &conf), GZ_CHAIN_BAD_PROOF);
  CHECK(conf.status.state == GZ_TX_UNKNOWN && conf.checked_confirmations == 0);
  free(moved);
  fake_set_file(&x.fake, BASE "/tx/" TX_A "/merkle-proof", 200, "tx_a_merkle_proof.json");

  /* An invented confirmation for a transaction nobody has: the server cannot
   * produce the transaction itself. */
  fake_set_file(&x.fake, BASE "/tx/" TX_NONE "/status", 200, "tx_a_status.json");
  fake_set_file(&x.fake, BASE "/tx/" TX_NONE "/merkle-proof", 200, "tx_a_merkle_proof.json");
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, none, 6, &conf), GZ_CHAIN_BAD_PROOF);

  /* An invented confirmation for a REAL transaction: the spender exists (it
   * is in block 329439) and is claimed to be in block 329438, backed by the
   * genuine proof of transaction A. Everything is well formed; only the
   * Merkle fold against the header shows it is false. */
  fake_set_file(&x.fake, BASE "/tx/" TX_SPENDER "/status", 200, "tx_a_status.json");
  fake_set_file(&x.fake, BASE "/tx/" TX_SPENDER "/merkle-proof", 200, "tx_a_merkle_proof.json");
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, sp, 6, &conf), GZ_CHAIN_BAD_PROOF);
  /* ...or with no proof offered at all */
  fake_set(&x.fake, false, BASE "/tx/" TX_SPENDER "/merkle-proof", 404,
           "Transaction not found or is unconfirmed");
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, sp, 6, &conf), GZ_CHAIN_BAD_PROOF);

  /* A real transaction claimed to be in a different real block. */
  fake_set_file(&x.fake, BASE "/tx/" TX_A "/status", 200, "tx_spender_status.json"); /* says 329439 */
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 6, &conf), GZ_CHAIN_BAD_PROOF);
  fake_set_file(&x.fake, BASE "/tx/" TX_A "/status", 200, "tx_a_status.json");

  /* The status names a block hash that is not the block at that height. */
  fake_set(&x.fake, false, BASE "/tx/" TX_B "/status", 200,
           "{\"confirmed\":true,\"block_height\":329438,\"block_hash\":\"" HASH_329437
           "\",\"block_time\":1}");
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, b, 6, &conf), GZ_CHAIN_BAD_PROOF);
  fake_set_file(&x.fake, BASE "/tx/" TX_B "/status", 200, "tx_b_status.json");

  /* Confirmed "in" a height the server then has no block for. */
  fake_set(&x.fake, false, BASE "/tx/" TX_B "/status", 200,
           "{\"confirmed\":true,\"block_height\":329440,\"block_hash\":\"" HASH_329438
           "\",\"block_time\":1}");
  fake_set(&x.fake, false, BASE "/blocks/tip/height", 200, "329440");
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, b, 6, &conf), GZ_CHAIN_BAD_PROOF);
  fx_close(&x);
}

static void test_confirm_tx_tree_shape(test_state *T) {
  fixture x;
  gz_confirmation conf;
  uint8_t a[GZ_HASH_LEN], b[GZ_HASH_LEN];
  size_t len;
  fx_open(&x);
  test_hash(TX_A, a);
  test_hash(TX_B, b);

  /* The server understates the number of transactions: the proof is then
   * one step too long for the block it describes. */
  char *json = test_read_data("block_329438.json", &len);
  char *at = strstr(json, "\"tx_count\":243");
  CHECK(at != NULL);
  if (at != NULL) memcpy(at, "\"tx_count\":100", 14);
  fake_set(&x.fake, false, BASE "/block/" HASH_329438, 200, json);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 6, &conf), GZ_CHAIN_BAD_PROOF);
  /* the coinbase itself has no second proof to cross-check with: only the
   * depth rule catches the understated count there */
  uint8_t cbid[GZ_HASH_LEN];
  test_hash(TX_COINBASE, cbid);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, cbid, 6, &conf), GZ_CHAIN_BAD_PROOF);
  /* ...or overstates it */
  if (at != NULL) memcpy(at, "\"tx_count\":999", 14);
  fake_set(&x.fake, false, BASE "/block/" HASH_329438, 200, json);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 6, &conf), GZ_CHAIN_BAD_PROOF);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, cbid, 6, &conf), GZ_CHAIN_BAD_PROOF);
  free(json);
  fake_set_file(&x.fake, BASE "/block/" HASH_329438, 200, "block_329438.json");

  /* The "first transaction" the server names is not a coinbase. */
  fake_set(&x.fake, false, BASE "/block/" HASH_329438 "/txid/0", 200, TX_B);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 6, &conf), GZ_CHAIN_BAD_PROOF);
  /* It names the transaction being proved as the first one. */
  fake_set(&x.fake, false, BASE "/block/" HASH_329438 "/txid/0", 200, TX_A);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 6, &conf), GZ_CHAIN_BAD_PROOF);
  /* It proves the real coinbase at position 0 but names another transaction
   * as the block's first: the server contradicts itself. */
  uint8_t coinbase_id[GZ_HASH_LEN];
  test_hash(TX_COINBASE, coinbase_id);
  fake_set(&x.fake, false, BASE "/block/" HASH_329438 "/txid/0", 200, TX_B);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, coinbase_id, 6, &conf), GZ_CHAIN_BAD_PROOF);
  fake_set_file(&x.fake, BASE "/block/" HASH_329438 "/txid/0", 200, "block_329438_txid_0.txt");

  /* The coinbase is real but the server will not prove it. */
  fake_set(&x.fake, false, BASE "/tx/" TX_COINBASE "/merkle-proof", 404,
           "Transaction not found or is unconfirmed");
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 6, &conf), GZ_CHAIN_BAD_PROOF);
  /* ...or proves it at another position (transaction B's proof, position 2) */
  fake_set_file(&x.fake, BASE "/tx/" TX_COINBASE "/merkle-proof", 200, "tx_b_merkle_proof.json");
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 6, &conf), GZ_CHAIN_BAD_PROOF);
  /* ...or with a proof for the next block's coinbase (other height, depth 7) */
  fake_set_file(&x.fake, BASE "/tx/" TX_COINBASE "/merkle-proof", 200,
                "tx_coinbase_329439_merkle_proof.json");
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 6, &conf), GZ_CHAIN_BAD_PROOF);
  /* ...or will not show the coinbase transaction */
  fake_set_file(&x.fake, BASE "/tx/" TX_COINBASE "/merkle-proof", 200, "tx_coinbase_merkle_proof.json");
  fake_set(&x.fake, false, BASE "/tx/" TX_COINBASE "/hex", 404, "Transaction not found");
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 6, &conf), GZ_CHAIN_BAD_PROOF);
  fake_set_file(&x.fake, BASE "/tx/" TX_COINBASE "/hex", 200, "tx_coinbase_hex.txt");
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 6, &conf), GZ_CHAIN_OK);

  /* A Merkle inner node passed off as a transaction: its "raw transaction"
   * would be the 64 bytes of its two children, which is never accepted. */
  uint8_t pair[64], node[GZ_HASH_LEN], cb[GZ_HASH_LEN];
  char node_hex[65], url[FAKE_URL_MAX], pair_hex[129];
  test_hash(TX_COINBASE, cb);
  memcpy(pair, cb, 32);
  memcpy(pair + 32, a, 32);
  gz_sha256d(pair, 64, node);
  gz_hash_to_hex(node, node_hex);
  for (int i = 0; i < 64; i++) snprintf(pair_hex + 2 * i, 3, "%02x", pair[i]);
  snprintf(url, sizeof url, BASE "/tx/%s/status", node_hex);
  fake_set_file(&x.fake, url, 200, "tx_a_status.json");
  snprintf(url, sizeof url, BASE "/tx/%s/hex", node_hex);
  fake_set(&x.fake, false, url, 200, pair_hex);
  gz_chain_result r = gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, node, 6, &conf);
  CHECK(r != GZ_CHAIN_OK);
  CHECK(conf.status.state == GZ_TX_UNKNOWN && conf.checked_confirmations == 0);
  fx_close(&x);
}

static void test_confirm_tx_header_chain(test_state *T) {
  fixture x;
  gz_confirmation conf;
  uint8_t a[GZ_HASH_LEN];
  fx_open(&x);
  test_hash(TX_A, a);

  /* The reviewer's case: a server claiming a tip a million blocks up. The
   * claim is passed on as a claim; the checked number does not move. */
  fake_set(&x.fake, false, BASE "/blocks/tip/height", 200, "1329439");
  fake_set(&x.fake, false, BASE "/block-height/1329439", 200,
           "1111111111111111111111111111111111111111111111111111111111111111");
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 6, &conf), GZ_CHAIN_OK);
  CHECK(conf.status.claimed_confirmations == 1000002);
  CHECK(conf.checked_confirmations == 2);
  fake_set(&x.fake, false, BASE "/blocks/tip/height", 200, "329439");

  /* The block after ours does not build on ours: here the server offers
   * block 329437's header as the block at height 329439. */
  fake_set(&x.fake, false, BASE "/block-height/329439", 200, HASH_329437);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 6, &conf), GZ_CHAIN_BAD_PROOF);
  CHECK(conf.checked_confirmations == 0);
  /* not asked to look past the block itself: not looked at */
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 1, &conf), GZ_CHAIN_OK);
  CHECK(conf.checked_confirmations == 1);
  fake_set(&x.fake, false, BASE "/block-height/329439", 200, HASH_329439);

  /* a later header that cannot be fetched is a failure, not a shorter count */
  fake_once(&x.fake, false, BASE "/block/" HASH_329439 "/header", GZ_HTTP_E_TIMEOUT, 0, "", 3);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 6, &conf), GZ_CHAIN_UNREACHABLE);
  CHECK(conf.checked_confirmations == 0);
  /* more is asked for than the limit: cut to the limit, still two here */
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 1000000, &conf), GZ_CHAIN_OK);
  CHECK(conf.checked_confirmations == 2);

  /* Review v11: the later header links to ours, hashes to the block hash the
   * server gives for its height, and fails its own proof of work (another
   * nonce). Asked to count it, the check fails. */
  size_t len = 0, raw_len = 0;
  uint8_t hdr[GZ_HEADER_LEN], hh[GZ_HASH_LEN];
  char *hex = test_read_data("header_329439.txt", &len);
  CHECK(gz_hex_decode(hex, 2 * GZ_HEADER_LEN, hdr, sizeof hdr, &raw_len) && raw_len == GZ_HEADER_LEN);
  free(hex);
  CHECK(gz_header_check_pow(hdr, GZ_NET_SIGNET) == GZ_POW_OK);
  do {
    hdr[76]++;
  } while (gz_header_check_pow(hdr, GZ_NET_SIGNET) == GZ_POW_OK);
  char hash_hex[65], hdr_hex[2 * GZ_HEADER_LEN + 1], url[FAKE_URL_MAX];
  gz_header_hash(hdr, hh);
  gz_hash_to_hex(hh, hash_hex);
  for (int i = 0; i < GZ_HEADER_LEN; i++) snprintf(hdr_hex + 2 * i, 3, "%02x", hdr[i]);
  fake_set(&x.fake, false, BASE "/block-height/329439", 200, hash_hex);
  snprintf(url, sizeof url, BASE "/block/%s/header", hash_hex);
  fake_set(&x.fake, false, url, 200, hdr_hex);
  uint8_t h38[GZ_HEADER_LEN];
  CHECK_RESULT(gz_chain_block_header(&x.chain, 329438, h38), GZ_CHAIN_OK);
  CHECK(gz_header_links(h38, hdr)); /* it does link */
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 2, &conf), GZ_CHAIN_BAD_PROOF);
  CHECK(conf.checked_confirmations == 0);
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 1, &conf), GZ_CHAIN_OK);
  fake_set(&x.fake, false, BASE "/block-height/329439", 200, HASH_329439);

  /* Review D, one server: the count stops at the server's own tip, and no
   * header above it is asked for */
  fake_set(&x.fake, false, BASE "/blocks/tip/height", 200, "329438");
  fake_set(&x.fake, false, BASE "/tx/" TX_A "/status", 200,
           "{\"confirmed\":true,\"block_height\":329438,\"block_hash\":\"" HASH_329438
           "\",\"block_time\":1793823982}");
  unsigned before = fake_hits(&x.fake, false, BASE "/block/" HASH_329439 "/header");
  CHECK_RESULT(gz_chain_confirm_tx(&x.chain, GZ_NET_SIGNET, a, 6, &conf), GZ_CHAIN_OK);
  CHECK(conf.checked_confirmations == 1);
  CHECK(fake_hits(&x.fake, false, BASE "/block/" HASH_329439 "/header") == before);
  fx_close(&x);
}

int main(void) {
  test_state state = {0, 0, 0}, *T = &state;
  RUN(test_create_validates);
  RUN(test_argument_checks);
  RUN(test_tip);
  RUN(test_block_hash);
  RUN(test_block_header);
  RUN(test_tx_status);
  RUN(test_status_parser_strict);
  RUN(test_script_outputs);
  RUN(test_utxo_parser_strict);
  RUN(test_script_history);
  RUN(test_outspend);
  RUN(test_raw_tx);
  RUN(test_raw_tx_any_size);
  RUN(test_merkle_proof_call);
  RUN(test_merkle_parser_strict);
  RUN(test_broadcast);
  RUN(test_broadcast_retry_rules);
  RUN(test_package);
  RUN(test_package_answer_strict);
  RUN(test_package_real_answers);
  RUN(test_package_answer_cap);
  RUN(test_package_not_reposted);
  RUN(test_package_probe);
  RUN(test_fee_estimates);
  RUN(test_retries_and_backoff);
  RUN(test_rate_limit);
  RUN(test_throttle_waited_out);
  RUN(test_shared_pacer);
  RUN(test_pacer_line);
  RUN(test_time_limit_on_every_request);
  RUN(test_size_caps);
  RUN(test_small_buffer);
  RUN(test_block_summary);
  RUN(test_block_parser_strict);
  RUN(test_network_check);
  RUN(test_choose_fee_rate);
  RUN(test_fee_parser_upper_bound);
  RUN(test_mempool_min);
  RUN(test_front_checks_before_any_backend);
  RUN(test_parser_bounds_from_review);
  RUN(test_fee_status_codes);
  RUN(test_backoff_is_capped);
  RUN(test_describe_and_addresses);
  RUN(test_confirm_tx_single_server);
  RUN(test_confirm_tx_lies_about_inclusion);
  RUN(test_confirm_tx_tree_shape);
  RUN(test_confirm_tx_header_chain);
  TEST_MAIN_END("test_esplora");
}

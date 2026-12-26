/* The comparing backend over two and three Esplora backends, each on its own
 * fake transport loaded with the recorded signet answers. Lying servers are
 * made by replacing single answers. */
#include "test.h"

#include "gazpacho/chain_esplora.h"
#include "gazpacho/chain_multi.h"

static const char *const BASES[3] = {"https://one.test/api", "https://two.test/api",
                                     "https://three.test/api"};
#define B0 "https://one.test/api"
#define B1 "https://two.test/api"
#define B2 "https://three.test/api"

/* The clock lag is timed by. Tests move it by hand. */
static uint64_t clock_now_ms = 1000000;
static uint64_t test_clock(void *ctx) {
  (void)ctx;
  return clock_now_ms;
}

typedef struct mfx {
  size_t n;
  fake_http fake[3];
  gz_chain server[3];
  gz_chain multi;
} mfx;

static void mfx_open(mfx *x, size_t n) {
  gz_multi_config mc;
  memset(x, 0, sizeof *x);
  x->n = n;
  for (size_t i = 0; i < n; i++) {
    gz_esplora_config cfg;
    fake_init(&x->fake[i]);
    fake_load_honest(&x->fake[i], BASES[i], false);
    gz_http http = fake_transport(&x->fake[i]);
    gz_esplora_config_default(&cfg);
    cfg.base_url = BASES[i];
    if (gz_esplora_create(&cfg, &http, &x->server[i]) != GZ_CHAIN_OK) exit(2);
  }
  gz_multi_config_default(&mc, GZ_NET_SIGNET);
  mc.now_ms = test_clock;
  if (gz_multi_create(&mc, x->server, n, &x->multi) != GZ_CHAIN_OK) exit(2);
}

static void mfx_close(mfx *x) {
  gz_chain_destroy(&x->multi);
  for (size_t i = 0; i < x->n; i++) {
    gz_chain_destroy(&x->server[i]);
    fake_free(&x->fake[i]);
  }
}

static size_t load_raw(const char *file, uint8_t *out, size_t cap) {
  size_t len, raw_len = 0;
  char *hex = test_read_data(file, &len);
  if (!gz_hex_decode(hex, len, out, cap, &raw_len)) exit(2);
  free(hex);
  return raw_len;
}

typedef struct ids {
  uint8_t a[GZ_HASH_LEN], b[GZ_HASH_LEN], spender[GZ_HASH_LEN], none[GZ_HASH_LEN];
  uint8_t h37[GZ_HASH_LEN], h38[GZ_HASH_LEN], h39[GZ_HASH_LEN];
  uint8_t script[32];
  size_t script_len;
} ids;

static void ids_init(ids *k) {
  test_hash(TX_A, k->a);
  test_hash(TX_B, k->b);
  test_hash(TX_SPENDER, k->spender);
  test_hash(TX_NONE, k->none);
  test_hash(HASH_329437, k->h37);
  test_hash(HASH_329438, k->h38);
  test_hash(HASH_329439, k->h39);
  if (!gz_hex_decode(SCRIPT_A2, strlen(SCRIPT_A2), k->script, sizeof k->script, &k->script_len))
    exit(2);
}

#define CONFIRMED_38 \
  "{\"confirmed\":true,\"block_height\":329438,\"block_hash\":\"" HASH_329438 "\",\"block_time\":1793823982}"
#define CONFIRMED_39 \
  "{\"confirmed\":true,\"block_height\":329439,\"block_hash\":\"" HASH_329439 "\",\"block_time\":1793824361}"
#define UTXO_A2_CONFIRMED \
  "{\"txid\":\"" TX_A "\",\"vout\":2,\"status\":" CONFIRMED_38 ",\"value\":43000}"

/* ---- agreement ---- */

static void test_two_servers_agree_on_everything(test_state *T) {
  mfx x;
  ids k;
  gz_chain_tip tip;
  gz_tx_status st;
  gz_outspend o;
  gz_merkle_proof p;
  gz_fee_estimates f;
  gz_block_summary sum;
  gz_chain_output outs[4];
  gz_confirmation conf;
  uint8_t h[GZ_HASH_LEN], hdr[GZ_HEADER_LEN], raw[1024];
  size_t n;
  bool differs = true;
  mfx_open(&x, 2);
  ids_init(&k);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);
  CHECK(rep != NULL && rep->call == GZ_CALL_NONE);
  CHECK(gz_multi_last_report(&x.server[0]) == NULL); /* not a comparing backend */
  CHECK(gz_multi_operator_count(&x.multi) == 2 && gz_multi_operator_count(&x.server[0]) == 0);
  CHECK(x.fake[0].requests == 0 && x.fake[1].requests == 0); /* creating sends nothing */

  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  CHECK(tip.height == TIP_HEIGHT && memcmp(tip.hash, k.h39, GZ_HASH_LEN) == 0);
  CHECK(rep->call == GZ_CALL_TIP && rep->verdict == GZ_CHAIN_OK && rep->server_count == 2);
  CHECK(rep->operator_count == 2 && !rep->unconfirmed_differs);
  CHECK(strcmp(rep->operators[0], "one.test") == 0 && strcmp(rep->operators[1], "two.test") == 0);
  CHECK(rep->answers[0].result == GZ_CHAIN_OK && rep->answers[1].result == GZ_CHAIN_OK);
  CHECK(rep->answers[1].u.tip.height == TIP_HEIGHT);
  /* each server's network was checked once, before its first answer counted */
  CHECK(fake_hits(&x.fake[0], false, B0 "/block-height/0") == 1);
  CHECK(fake_hits(&x.fake[1], false, B1 "/block-height/0") == 1);

  CHECK_RESULT(gz_chain_block_hash(&x.multi, 329438, h), GZ_CHAIN_OK);
  CHECK(memcmp(h, k.h38, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_block_header(&x.multi, 329438, hdr), GZ_CHAIN_OK);
  gz_header_hash(hdr, h);
  CHECK(memcmp(h, k.h38, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_block_summary(&x.multi, 329438, &sum), GZ_CHAIN_OK);
  CHECK(sum.tx_count == 243 && memcmp(sum.hash, k.h38, GZ_HASH_LEN) == 0);

  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_CONFIRMED && st.height == 329438 && st.claimed_confirmations == 2);
  CHECK(!st.unconfirmed_differs);
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.none, &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_UNKNOWN && !st.unconfirmed_differs);

  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, &differs),
               GZ_CHAIN_OK);
  CHECK(n == 1 && outs[0].vout == 2 && outs[0].value == 43000 && !differs);
  CHECK(rep->call == GZ_CALL_SCRIPT_OUTPUTS && rep->answers[1].u.outputs.count == 1);

  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_OK);
  CHECK(o.spent && o.confirmed && memcmp(o.spender_txid, k.spender, GZ_HASH_LEN) == 0);
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 2, &o), GZ_CHAIN_OK);
  CHECK(!o.spent && !o.unconfirmed_differs);

  CHECK_RESULT(gz_chain_raw_tx(&x.multi, k.a, raw, sizeof raw, &n), GZ_CHAIN_OK);
  CHECK(n == 244 && gz_txid_from_raw(raw, n, h) && memcmp(h, k.a, GZ_HASH_LEN) == 0);

  CHECK_RESULT(gz_chain_merkle_proof(&x.multi, k.a, &p), GZ_CHAIN_OK);
  CHECK(gz_merkle_verify(k.a, &p, hdr));

  CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_OK);
  CHECK(f.count == 28 && f.entries[0].target == 1 && f.entries[0].sat_per_kvb == 1000);

  /* the checked confirmation, with every step compared across servers */
  CHECK_RESULT(gz_chain_confirm_tx(&x.multi, GZ_NET_SIGNET, k.a, 6, &conf), GZ_CHAIN_OK);
  CHECK(conf.status.state == GZ_TX_CONFIRMED && conf.checked_confirmations == 2);

  /* both saying "no" is an agreed answer too */
  CHECK_RESULT(gz_chain_block_hash(&x.multi, 329440, h), GZ_CHAIN_NOT_FOUND);
  CHECK_RESULT(gz_chain_merkle_proof(&x.multi, k.none, &p), GZ_CHAIN_NOT_FOUND);
  CHECK_RESULT(gz_chain_raw_tx(&x.multi, k.none, raw, sizeof raw, &n), GZ_CHAIN_NOT_FOUND);
  CHECK(x.fake[0].unexpected == 0 && x.fake[1].unexpected == 0);
  CHECK(fake_hits(&x.fake[0], false, B0 "/block-height/0") <= 2); /* remembered, plus confirm's own check */
  mfx_close(&x);
}

/* ---- one server must never be compared with itself ---- */

static gz_chain make_server(fake_http *fake, const char *url, const char *operator_id) {
  gz_esplora_config cfg;
  gz_chain c;
  gz_http http = fake_transport(fake);
  gz_esplora_config_default(&cfg);
  cfg.base_url = url;
  cfg.operator_id = operator_id;
  if (gz_esplora_create(&cfg, &http, &c) != GZ_CHAIN_OK) exit(2);
  return c;
}

static void test_duplicate_servers_refused(test_state *T) {
  mfx x;
  gz_multi_config mc;
  gz_chain m, pair[2];
  fake_http fake;
  mfx_open(&x, 2);
  fake_init(&fake);
  gz_multi_config_default(&mc, GZ_NET_SIGNET);
  mc.now_ms = test_clock;

  /* the same handle twice */
  pair[0] = x.server[0];
  pair[1] = x.server[0];
  CHECK_RESULT(gz_multi_create(&mc, pair, 2, &m), GZ_CHAIN_INVALID_ARG);
  CHECK(m.ctx == NULL);

  /* two backends, the same address */
  gz_chain same_url = make_server(&fake, B0, NULL);
  pair[1] = same_url;
  CHECK_RESULT(gz_multi_create(&mc, pair, 2, &m), GZ_CHAIN_INVALID_ARG);
  gz_chain_destroy(&same_url);
  /* the same address written differently */
  static const char *variants[] = {"https://ONE.test/api", "https://one.test:443/api",
                                   /* the same host under another path or port */
                                   "https://one.test/signet/api", "https://one.test:8443/api"};
  for (size_t i = 0; i < sizeof variants / sizeof variants[0]; i++) {
    gz_chain v = make_server(&fake, variants[i], NULL);
    pair[1] = v;
    CHECK_RESULT(gz_multi_create(&mc, pair, 2, &m), GZ_CHAIN_INVALID_ARG);
    /* naming a different operator does not make one host two servers */
    gz_chain_destroy(&v);
    v = make_server(&fake, variants[i], "someone-else");
    pair[1] = v;
    CHECK_RESULT(gz_multi_create(&mc, pair, 2, &m), GZ_CHAIN_INVALID_ARG);
    gz_chain_destroy(&v);
  }
  /* a duplicate anywhere in a longer list */
  gz_chain three[3] = {x.server[0], x.server[1], x.server[0]};
  CHECK_RESULT(gz_multi_create(&mc, three, 3, &m), GZ_CHAIN_INVALID_ARG);
  fake_free(&fake);
  mfx_close(&x);
}

static void test_one_operator_is_not_two(test_state *T) {
  /* Two different hosts of one operator, both honest and in full agreement.
   * They are one voice: nothing is confirmed. */
  fake_http fake[3];
  gz_chain s[3], m;
  gz_multi_config mc;
  gz_tx_status st;
  gz_chain_tip tip;
  uint8_t a[GZ_HASH_LEN];
  test_hash(TX_A, a);
  for (int i = 0; i < 3; i++) fake_init(&fake[i]);
  fake_load_honest(&fake[0], "https://a.bigco.test/api", false);
  fake_load_honest(&fake[1], "https://b.bigco.test/api", false);
  fake_load_honest(&fake[2], B2, false);
  s[0] = make_server(&fake[0], "https://a.bigco.test/api", NULL);
  s[1] = make_server(&fake[1], "https://b.bigco.test/api", NULL);
  s[2] = make_server(&fake[2], B2, NULL);
  gz_multi_config_default(&mc, GZ_NET_SIGNET);
  mc.now_ms = test_clock;

  CHECK_RESULT(gz_multi_create(&mc, s, 2, &m), GZ_CHAIN_OK);
  CHECK(gz_multi_operator_count(&m) == 1);
  CHECK_RESULT(gz_chain_tx_status(&m, a, &st), GZ_CHAIN_NO_QUORUM);
  CHECK(st.state == GZ_TX_UNKNOWN);
  const gz_multi_report *rep = gz_multi_last_report(&m);
  CHECK(rep->operator_count == 1 && rep->server_count == 2);
  CHECK(strcmp(rep->operators[0], "bigco.test") == 0 && strcmp(rep->operators[1], "bigco.test") == 0);
  CHECK(rep->answers[0].result == GZ_CHAIN_OK && rep->answers[1].result == GZ_CHAIN_OK);
  CHECK_RESULT(gz_chain_tip_get(&m, &tip), GZ_CHAIN_NO_QUORUM);
  gz_chain_destroy(&m);

  /* with a server of a second operator there are two voices */
  CHECK_RESULT(gz_multi_create(&mc, s, 3, &m), GZ_CHAIN_OK);
  CHECK(gz_multi_operator_count(&m) == 2);
  CHECK_RESULT(gz_chain_tx_status(&m, a, &st), GZ_CHAIN_OK);
  /* ...but if that second operator is down, the first one's two servers are
   * again not enough */
  fake[2].down = true;
  CHECK_RESULT(gz_chain_tx_status(&m, a, &st), GZ_CHAIN_NO_QUORUM);
  gz_chain_destroy(&m);

  /* operators named by the user: the same name on two hosts is one operator */
  gz_chain_destroy(&s[1]);
  gz_chain_destroy(&s[2]);
  fake[2].down = false;
  s[1] = make_server(&fake[1], "https://b.bigco.test/api", "acme");
  s[2] = make_server(&fake[2], B2, "acme");
  gz_chain named[2] = {s[1], s[2]};
  CHECK_RESULT(gz_multi_create(&mc, named, 2, &m), GZ_CHAIN_OK);
  CHECK(gz_multi_operator_count(&m) == 1);
  CHECK_RESULT(gz_chain_tx_status(&m, a, &st), GZ_CHAIN_NO_QUORUM);
  gz_chain_destroy(&m);
  for (int i = 0; i < 3; i++) {
    gz_chain_destroy(&s[i]);
    fake_free(&fake[i]);
  }
}

/* ---- a server on another network ---- */

static void test_wrong_network_server_never_counts(test_state *T) {
  mfx x;
  ids k;
  gz_chain_tip tip;
  gz_tx_status st;
  gz_broadcast_result br;
  uint8_t raw[1024];
  mfx_open(&x, 2);
  ids_init(&k);
  size_t len = load_raw("tx_a_hex.txt", raw, sizeof raw);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);
  /* Server two answers everything exactly like server one, but its block 0
   * is mainnet's. */
  fake_set(&x.fake[1], false, B1 "/block-height/0", 200, GENESIS_MAINNET);
  fake_set(&x.fake[0], true, B0 "/tx", 200, TX_A);
  fake_set(&x.fake[1], true, B1 "/tx", 200, TX_A);

  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_NO_QUORUM);
  CHECK(rep->answers[0].result == GZ_CHAIN_OK);
  CHECK(rep->answers[1].result == GZ_CHAIN_WRONG_NETWORK);
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_NO_QUORUM);
  CHECK(rep->answers[1].result == GZ_CHAIN_WRONG_NETWORK);
  /* it was asked for block 0 once and for nothing else, ever */
  CHECK(x.fake[1].requests == 1);
  /* a broadcast is not sent to it */
  CHECK_RESULT(gz_chain_broadcast(&x.multi, raw, len, &br), GZ_CHAIN_OK);
  CHECK(fake_hits(&x.fake[0], true, B0 "/tx") == 1 && fake_hits(&x.fake[1], true, B1 "/tx") == 0);
  CHECK(rep->answers[1].result == GZ_CHAIN_WRONG_NETWORK);
  CHECK(x.fake[1].requests == 1);
  mfx_close(&x);

  /* both servers on mainnet while signet was asked for: nothing at all */
  mfx_open(&x, 2);
  fake_set(&x.fake[0], false, B0 "/block-height/0", 200, GENESIS_MAINNET);
  fake_set(&x.fake[1], false, B1 "/block-height/0", 200, GENESIS_MAINNET);
  fake_set(&x.fake[0], true, B0 "/tx", 200, TX_A);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_WRONG_NETWORK);
  CHECK(tip.height == 0);
  CHECK_RESULT(gz_chain_broadcast(&x.multi, raw, len, &br), GZ_CHAIN_WRONG_NETWORK);
  CHECK(fake_hits(&x.fake[0], true, B0 "/tx") == 0);
  mfx_close(&x);

  /* a server whose block 0 could not be fetched is asked again next time */
  mfx_open(&x, 2);
  fake_once(&x.fake[1], false, B1 "/block-height/0", GZ_HTTP_E_CONNECT, 0, "", 3);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_NO_QUORUM);
  CHECK(gz_multi_last_report(&x.multi)->answers[1].result == GZ_CHAIN_UNREACHABLE);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  /* a comparing backend cannot be made without saying which network */
  gz_multi_config mc;
  gz_chain m;
  gz_multi_config_default(&mc, GZ_NET_INVALID);
  mc.now_ms = test_clock;
  CHECK_RESULT(gz_multi_create(&mc, x.server, 2, &m), GZ_CHAIN_INVALID_ARG);
  memset(&mc, 0, sizeof mc);
  mc.now_ms = test_clock;
  mc.quorum = 2;
  mc.max_outputs = 16;
  mc.fee_ceiling_sat_per_kvb = 1000;
  mc.fee_disagree_factor = 3;
  CHECK_RESULT(gz_multi_create(&mc, x.server, 2, &m), GZ_CHAIN_INVALID_ARG); /* zeroed network */
  mfx_close(&x);
}

/* ---- the tip rule ---- */

static void test_tip_rule(test_state *T) {
  mfx x;
  ids k;
  gz_chain_tip tip;
  mfx_open(&x, 2);
  ids_init(&k);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);

  /* one block apart on the same chain: the lower tip is the answer */
  fake_set(&x.fake[0], false, B0 "/blocks/tip/height", 200, "329438");
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  CHECK(tip.height == 329438 && memcmp(tip.hash, k.h38, GZ_HASH_LEN) == 0);
  CHECK(rep->answers[0].u.tip.height == 329438 && rep->answers[1].u.tip.height == 329439);
  /* the same, the other way round */
  fake_set(&x.fake[0], false, B0 "/blocks/tip/height", 200, "329439");
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329438");
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  CHECK(tip.height == 329438);
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329439");

  /* two blocks apart, on one chain: within GZ_MULTI_LAG_MAX_BLOCKS */
  fake_set(&x.fake[0], false, B0 "/blocks/tip/height", 200, "329437");
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  CHECK(tip.height == 329437 && memcmp(tip.hash, k.h37, GZ_HASH_LEN) == 0);
  /* four apart: more than blocks arriving late explains */
  fake_set(&x.fake[0], false, B0 "/blocks/tip/height", 200, "329435");
  fake_set(&x.fake[0], false, B0 "/block-height/329435", 200,
           "1111111111111111111111111111111111111111111111111111111111111111");
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_DISAGREE);
  CHECK(tip.height == 0);
  CHECK(rep->verdict == GZ_CHAIN_DISAGREE);
  CHECK(rep->answers[0].u.tip.height == 329435 && rep->answers[1].u.tip.height == 329439);

  /* one block apart, but the server ahead is on a different chain: its
   * block at the lower height is not the lower server's tip */
  fake_set(&x.fake[0], false, B0 "/blocks/tip/height", 200, "329438");
  fake_set(&x.fake[1], false, B1 "/block-height/329438", 200, HASH_329437);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_DISAGREE);
  /* ...or it claims to be ahead yet has no block at the lower height */
  fake_set(&x.fake[1], false, B1 "/block-height/329438", 404, "Block not found");
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_DISAGREE);
  fake_set(&x.fake[1], false, B1 "/block-height/329438", 200, HASH_329438);

  /* one block apart, and the server ahead cannot be asked about the lower
   * height: nothing was compared */
  fake_once(&x.fake[1], false, B1 "/block-height/329438", GZ_HTTP_E_CONNECT, 0, "", 3);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_NO_QUORUM);

  /* same height, different block */
  fake_set(&x.fake[0], false, B0 "/blocks/tip/height", 200, "329439");
  fake_set(&x.fake[1], false, B1 "/block-height/329439", 200, HASH_329437);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_DISAGREE);
  mfx_close(&x);
}

/* ---- contradictions about confirmed data ---- */

static void test_disagree_block_hash_and_header(test_state *T) {
  mfx x;
  uint8_t h[GZ_HASH_LEN], hdr[GZ_HEADER_LEN];
  gz_block_summary sum;
  mfx_open(&x, 2);
  /* server two serves a different (self-consistent) block at 329438 */
  fake_set(&x.fake[1], false, B1 "/block-height/329438", 200, HASH_329437);
  CHECK_RESULT(gz_chain_block_hash(&x.multi, 329438, h), GZ_CHAIN_DISAGREE);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);
  CHECK(rep->answers[0].result == GZ_CHAIN_OK && rep->answers[1].result == GZ_CHAIN_OK);
  CHECK(memcmp(rep->answers[0].u.block_hash, rep->answers[1].u.block_hash, GZ_HASH_LEN) != 0);
  CHECK_RESULT(gz_chain_block_header(&x.multi, 329438, hdr), GZ_CHAIN_DISAGREE);
  CHECK(memcmp(rep->answers[0].u.header, rep->answers[1].u.header, GZ_HEADER_LEN) != 0);
  fake_set(&x.fake[1], false, B1 "/block-height/329438", 200, HASH_329438);

  /* the block summary: a different transaction count, a different first txid */
  size_t len;
  char *json = test_read_data("block_329438.json", &len);
  char *at = strstr(json, "\"tx_count\":243");
  if (at != NULL) memcpy(at, "\"tx_count\":244", 14);
  fake_set(&x.fake[1], false, B1 "/block/" HASH_329438, 200, json);
  free(json);
  CHECK_RESULT(gz_chain_block_summary(&x.multi, 329438, &sum), GZ_CHAIN_DISAGREE);
  CHECK(sum.tx_count == 0);
  fake_set_file(&x.fake[1], B1 "/block/" HASH_329438, 200, "block_329438.json");
  fake_set(&x.fake[1], false, B1 "/block/" HASH_329438 "/txid/0", 200, TX_B);
  CHECK_RESULT(gz_chain_block_summary(&x.multi, 329438, &sum), GZ_CHAIN_DISAGREE);

  /* one has the block, the other says there is none, and both claim the
   * same tip: that is not lag */
  fake_set(&x.fake[1], false, B1 "/block-height/329438", 404, "Block not found");
  CHECK_RESULT(gz_chain_block_hash(&x.multi, 329438, h), GZ_CHAIN_DISAGREE);
  CHECK(rep->answers[1].result == GZ_CHAIN_NOT_FOUND);
  mfx_close(&x);
}

static void test_disagree_tx_status(test_state *T) {
  mfx x;
  ids k;
  gz_tx_status st;
  mfx_open(&x, 2);
  ids_init(&k);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);

  /* confirmed on one, never seen on the other, both at the same tip: a
   * server is hiding it (or inventing it) */
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/status", 200, "{\"confirmed\":false}");
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/hex", 404, "Transaction not found");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_DISAGREE);
  CHECK(st.state == GZ_TX_UNKNOWN && st.claimed_confirmations == 0); /* caller gets nothing */
  CHECK(rep->answers[0].u.tx_status.state == GZ_TX_CONFIRMED);
  CHECK(rep->answers[1].u.tx_status.state == GZ_TX_UNKNOWN);

  /* confirmed on one, in the mempool on the other, same tip */
  fake_set_file(&x.fake[1], B1 "/tx/" TX_A "/hex", 200, "tx_a_hex.txt");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_DISAGREE);
  CHECK(rep->answers[1].u.tx_status.state == GZ_TX_MEMPOOL);

  /* confirmed on both, in different blocks */
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/status", 200,
           "{\"confirmed\":true,\"block_height\":329438,\"block_hash\":\"" HASH_329437
           "\",\"block_time\":1793823982}");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_DISAGREE);
  CHECK(rep->answers[0].result == GZ_CHAIN_OK && rep->answers[1].result == GZ_CHAIN_OK);
  /* confirmed on both, same hash, different heights */
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/status", 200,
           "{\"confirmed\":true,\"block_height\":329437,\"block_hash\":\"" HASH_329438
           "\",\"block_time\":1793823982}");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_DISAGREE);

  /* agreement again, with different claimed tips: the lower claim is passed on */
  fake_set_file(&x.fake[1], B1 "/tx/" TX_A "/status", 200, "tx_a_status.json");
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329445");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_OK);
  CHECK(st.claimed_confirmations == 2 && st.tip_height == TIP_HEIGHT);
  CHECK(rep->answers[1].u.tx_status.claimed_confirmations == 8);
  mfx_close(&x);
}

/* ---- lag has its own result ---- */

static void test_lag_is_not_disagreement(test_state *T) {
  mfx x;
  ids k;
  gz_tx_status st;
  gz_outspend o;
  gz_merkle_proof p;
  gz_chain_output outs[4];
  uint8_t h[GZ_HASH_LEN];
  size_t n;
  mfx_open(&x, 2);
  ids_init(&k);
  /* Server two has not yet seen block 329439. It reports tip 329438, has
   * the spender only in its mempool, and has no block at 329439. */
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329438");
  fake_set(&x.fake[1], false, B1 "/block-height/329439", 404, "Block not found");
  fake_set(&x.fake[1], false, B1 "/tx/" TX_SPENDER "/status", 200, "{\"confirmed\":false}");
  fake_set(&x.fake[1], false, B1 "/tx/" TX_SPENDER "/merkle-proof", 404,
           "Transaction not found or is unconfirmed");
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/outspend/0", 200,
           "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":0,\"status\":{\"confirmed\":false}}");

  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_LAG);
  CHECK(st.state == GZ_TX_UNKNOWN); /* still not an answer */
  CHECK(gz_multi_last_report(&x.multi)->verdict == GZ_CHAIN_LAG);
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_LAG);
  CHECK(!o.spent);
  CHECK_RESULT(gz_chain_block_hash(&x.multi, 329439, h), GZ_CHAIN_LAG);
  CHECK_RESULT(gz_chain_merkle_proof(&x.multi, k.spender, &p), GZ_CHAIN_LAG);
  /* an output confirmed in the new block, which the slower server still
   * lists as unconfirmed */
  fake_set(&x.fake[0], false, B0 "/scripthash/" SCRIPT_A2_HASH "/utxo", 200,
           "[{\"txid\":\"" TX_SPENDER "\",\"vout\":0,\"status\":" CONFIRMED_39 ",\"value\":7}]");
  fake_set(&x.fake[1], false, B1 "/scripthash/" SCRIPT_A2_HASH "/utxo", 200,
           "[{\"txid\":\"" TX_SPENDER "\",\"vout\":0,\"status\":{\"confirmed\":false},\"value\":7}]");
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_LAG);
  CHECK(n == 0);
  /* things from before the new block are unaffected */
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_CONFIRMED);

  /* Two blocks behind is still lag (up to GZ_MULTI_LAG_MAX_BLOCKS)... */
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329437");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_LAG);
  /* ...four behind is not. */
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329435");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_DISAGREE);
  /* A server "one behind" on a different chain is not lagging either. */
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329438");
  fake_set(&x.fake[1], false, B1 "/block-height/329438", 200, HASH_329437);
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_DISAGREE);
  mfx_close(&x);
}

/* A backend that is not a network server: block 0 is signet's, nothing else. */
typedef struct stub {
  int broadcasts;
} stub;

static gz_chain_result stub_block_hash(void *ctx, uint32_t height, uint8_t out[GZ_HASH_LEN]) {
  (void)ctx;
  if (height != 0) return GZ_CHAIN_NOT_FOUND;
  test_hash(GENESIS_SIGNET, out);
  return GZ_CHAIN_OK;
}

/* ---- lag is only lag when the item is above the lower tip (review B) ---- */

static void test_lag_needs_the_item_above_the_lower_tip(test_state *T) {
  mfx x;
  ids k;
  gz_tx_status st;
  gz_outspend o;
  uint8_t h[GZ_HASH_LEN];
  gz_chain_output outs[4];
  size_t n;
  mfx_open(&x, 2);
  ids_init(&k);
  /* R2: server two names the block before the honest tip as its own tip,
   * and denies transaction A, confirmed at 329438: a block it claims to
   * have. That is a contradiction, not lag. */
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329438");
  fake_set(&x.fake[1], false, B1 "/block-height/329439", 404, "Block not found");
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/status", 200, "{\"confirmed\":false}");
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/hex", 404, "Transaction not found");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_DISAGREE);
  CHECK(st.state == GZ_TX_UNKNOWN);
  /* the block at 329439 itself, which that server has not seen: lag */
  CHECK_RESULT(gz_chain_block_hash(&x.multi, 329439, h), GZ_CHAIN_LAG);
  /* R2b, the genuine shape: the spend of A:0 is in block 329439, above the
   * tip of the server that does not report it */
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/outspend/0", 200, "{\"spent\":false}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_LAG);
  /* ...and a spend in block 329438 hidden by that server is not */
  fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/0", 200,
           "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":0,\"status\":" CONFIRMED_38 "}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_DISAGREE);
  fake_set_file(&x.fake[0], B0 "/tx/" TX_A "/outspend/0", 200, "tx_a_outspend_0.json");
  /* a confirmed output at 329438 that the server at 329438 does not list */
  fake_set(&x.fake[1], false, B1 "/scripthash/" SCRIPT_A2_HASH "/utxo", 200, "[]");
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_DISAGREE);
  mfx_close(&x);

  /* R2c: honest server at 329440, the other at 329439 denies a transaction
   * confirmed at 329438 */
  mfx_open(&x, 2);
  fake_set(&x.fake[0], false, B0 "/blocks/tip/height", 200, "329440");
  fake_set(&x.fake[0], false, B0 "/block-height/329440", 200,
           "1111111111111111111111111111111111111111111111111111111111111111");
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/status", 200, "{\"confirmed\":false}");
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/hex", 404, "Transaction not found");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_DISAGREE);
  /* while block 329440, which it has not seen, is lag */
  CHECK_RESULT(gz_chain_block_hash(&x.multi, 329440, h), GZ_CHAIN_LAG);
  mfx_close(&x);
}

static void test_lag_for_output_lists(test_state *T) {
  mfx x;
  ids k;
  gz_chain_output outs[4];
  size_t n;
  mfx_open(&x, 2);
  ids_init(&k);
  const char *url0 = B0 "/scripthash/" SCRIPT_A2_HASH "/utxo";
  const char *url1 = B1 "/scripthash/" SCRIPT_A2_HASH "/utxo";
  /* Output A:0 was spent in block 329439. Server two, at 329438, still
   * lists it; server one, at 329439, no longer does and shows the spend. */
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329438");
  fake_set(&x.fake[1], false, B1 "/block-height/329439", 404, "Block not found");
  fake_set(&x.fake[0], false, url0, 200, "[]");
  fake_set(&x.fake[1], false, url1, 200,
           "[{\"txid\":\"" TX_A "\",\"vout\":0,\"status\":" CONFIRMED_38 ",\"value\":5000}]");
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_LAG);
  /* the same, but the higher server shows no such spend: it hides an output */
  fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/0", 200, "{\"spent\":false}");
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_DISAGREE);
  /* ...or shows it spent in a block the lower server has already seen */
  fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/0", 200,
           "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":0,\"status\":" CONFIRMED_38 "}");
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_DISAGREE);
  /* ...or spent by a transaction still in its mempool */
  fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/0", 200,
           "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":0,\"status\":{\"confirmed\":false}}");
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_DISAGREE);
  fake_set_file(&x.fake[0], B0 "/tx/" TX_A "/outspend/0", 200, "tx_a_outspend_0.json");
  /* the same outpoint confirmed on both with different amounts: never lag */
  fake_set(&x.fake[0], false, url0, 200,
           "[{\"txid\":\"" TX_A "\",\"vout\":0,\"status\":" CONFIRMED_38 ",\"value\":5001}]");
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_DISAGREE);
  /* the servers level again, one still listing the spent output */
  fake_set(&x.fake[0], false, url0, 200, "[]");
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329439");
  fake_set_file(&x.fake[1], B1 "/block-height/329439", 200, "block_hash_329439.txt");
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_DISAGREE);
  /* a new output confirmed at 329439 listed only by the server at 329438 */
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329438");
  fake_set(&x.fake[1], false, B1 "/block-height/329439", 404, "Block not found");
  fake_set(&x.fake[1], false, url1, 200,
           "[{\"txid\":\"" TX_SPENDER "\",\"vout\":0,\"status\":" CONFIRMED_39 ",\"value\":7}]");
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_DISAGREE);
  mfx_close(&x);
}

static void test_lag_has_limits(test_state *T) {
  mfx x;
  ids k;
  gz_tx_status st;
  gz_chain_tip tip;
  mfx_open(&x, 2);
  ids_init(&k);
  /* server two has not seen block 329439, which holds the spender */
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329438");
  fake_set(&x.fake[1], false, B1 "/block-height/329439", 404, "Block not found");
  fake_set(&x.fake[1], false, B1 "/tx/" TX_SPENDER "/status", 200, "{\"confirmed\":false}");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_LAG);
  /* still lag just inside GZ_MULTI_LAG_MAX_MS of when it was first seen */
  clock_now_ms += GZ_MULTI_LAG_MAX_MS;
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_LAG);
  /* one millisecond more and it is disagreement */
  clock_now_ms += 1;
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_DISAGREE);
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_DISAGREE);
  /* the lagging server catches up: the servers are seen level, the period ends */
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329439");
  fake_set_file(&x.fake[1], B1 "/block-height/329439", 200, "block_hash_329439.txt");
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  /* behind again later: a new period starts, lag again */
  clock_now_ms += 60000;
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329438");
  fake_set(&x.fake[1], false, B1 "/block-height/329439", 404, "Block not found");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_LAG);
  /* a period also ends when a comparison finds the tips level */
  clock_now_ms += GZ_MULTI_LAG_MAX_MS + 1;
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329439");
  fake_set_file(&x.fake[1], B1 "/block-height/329439", 200, "block_hash_329439.txt");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_DISAGREE); /* same tip */
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329438");
  fake_set(&x.fake[1], false, B1 "/block-height/329439", 404, "Block not found");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_LAG);

  /* the block limit: three behind is lag, four is not */
  static const char *const far[] = {"329436", "329435"};
  static const char *const far_hash =
      "1111111111111111111111111111111111111111111111111111111111111111";
  fake_set(&x.fake[0], false, B0 "/block-height/329436", 200, far_hash);
  fake_set(&x.fake[1], false, B1 "/block-height/329436", 200, far_hash);
  fake_set(&x.fake[0], false, B0 "/block-height/329435", 200, far_hash);
  fake_set(&x.fake[1], false, B1 "/block-height/329435", 200, far_hash);
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, far[0]);
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_LAG);
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, far[1]);
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_DISAGREE);
  mfx_close(&x);
}

/* ---- review D: one server a block ahead does not stall a confirmation ---- */

static void test_confirmation_counts_to_the_agreed_tip(test_state *T) {
  mfx x;
  ids k;
  gz_confirmation conf;
  uint8_t hdr[GZ_HEADER_LEN], hh[GZ_HASH_LEN];
  char hex[65], hdrhex[2 * GZ_HEADER_LEN + 1], url[FAKE_URL_MAX];
  mfx_open(&x, 2);
  ids_init(&k);
  CHECK_RESULT(gz_chain_confirm_tx(&x.multi, GZ_NET_SIGNET, k.a, 6, &conf), GZ_CHAIN_OK);
  CHECK(conf.checked_confirmations == 2);
  /* server one learns of block 329440 first (R5) */
  memset(hdr, 0x5a, sizeof hdr);
  memcpy(hdr + 4, k.h39, GZ_HASH_LEN);
  gz_header_hash(hdr, hh);
  gz_hash_to_hex(hh, hex);
  for (int i = 0; i < GZ_HEADER_LEN; i++) snprintf(hdrhex + 2 * i, 3, "%02x", hdr[i]);
  fake_set(&x.fake[0], false, B0 "/blocks/tip/height", 200, "329440");
  fake_set(&x.fake[0], false, B0 "/block-height/329440", 200, hex);
  snprintf(url, sizeof url, B0 "/block/%s/header", hex);
  fake_set(&x.fake[0], false, url, 200, hdrhex);
  CHECK_RESULT(gz_chain_confirm_tx(&x.multi, GZ_NET_SIGNET, k.a, 6, &conf), GZ_CHAIN_OK);
  CHECK(conf.checked_confirmations == 2);
  CHECK(fake_hits(&x.fake[0], false, url) == 0); /* the header above the agreed tip: not asked */
  CHECK_RESULT(gz_chain_confirm_tx(&x.multi, GZ_NET_SIGNET, k.a, 2, &conf), GZ_CHAIN_OK);
  CHECK(conf.checked_confirmations == 2);
  /* the servers disagree about a header at or below the agreed tip: not
   * confirmed (it is not lag either) */
  fake_set(&x.fake[1], false, B1 "/block-height/329439", 404, "Block not found");
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "329439");
  CHECK(gz_chain_confirm_tx(&x.multi, GZ_NET_SIGNET, k.a, 6, &conf) != GZ_CHAIN_OK);
  CHECK(conf.checked_confirmations == 0);
  mfx_close(&x);
}

/* ---- review C: a server that leaves fee targets out ---- */

static void open_mainnet(mfx *x, size_t n) {
  mfx_open(x, n);
  gz_chain_destroy(&x->multi);
  gz_multi_config mc;
  gz_multi_config_default(&mc, GZ_NET_MAINNET);
  mc.now_ms = test_clock;
  fake_set(&x->fake[0], false, B0 "/block-height/0", 200, GENESIS_MAINNET);
  fake_set(&x->fake[1], false, B1 "/block-height/0", 200, GENESIS_MAINNET);
  if (n > 2) fake_set(&x->fake[2], false, B2 "/block-height/0", 200, GENESIS_MAINNET);
  if (gz_multi_create(&mc, x->server, n, &x->multi) != GZ_CHAIN_OK) exit(2);
}

static void test_fee_targets_left_out(test_state *T) {
  mfx x;
  gz_fee_estimates f;
  gz_fee_choice c;
  static const char *const honest = "{\"1\":60,\"2\":55,\"3\":50,\"6\":40,\"144\":10,\"1008\":2}";
  static const char *const honest2 = "{\"1\":61,\"2\":55,\"3\":50,\"6\":39,\"144\":10,\"1008\":2}";
  open_mainnet(&x, 2);
  /* R3: two honest servers: 40 sat/vB for 6 blocks */
  fake_set(&x.fake[0], false, B0 "/fee-estimates", 200, honest);
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, honest2);
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.multi, GZ_NET_MAINNET, 6, 200000, &c), GZ_CHAIN_OK);
  CHECK(c.sat_per_kvb == 39000);
  /* R3b, the reviewer's case: one server answers only {"1008":2}. It does
   * not answer for 6 blocks, so there is no agreed 6-block rate: no rate,
   * and certainly not its 2 sat/vB. */
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, "{\"1008\":2}");
  CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_OK);
  CHECK(f.count == 1 && f.entries[0].target == 1008 && f.entries[0].sat_per_kvb == 2000);
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.multi, GZ_NET_MAINNET, 6, 200000, &c), GZ_CHAIN_NOT_FOUND);
  CHECK(c.sat_per_kvb == 0 && c.source == GZ_FEE_FROM_NONE);
  /* ...the rate it does answer for is still usable for that target */
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.multi, GZ_NET_MAINNET, 1008, 200000, &c), GZ_CHAIN_OK);
  CHECK(c.sat_per_kvb == 2000);
  /* a server listing one fast target answers for every slower one with it,
   * and is then held to the rule against the others: 2 against 40 */
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, "{\"1\":2}");
  CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_DISAGREE);
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.multi, GZ_NET_MAINNET, 6, 200000, &c), GZ_CHAIN_DISAGREE);
  /* at the edge of the documented limit: 40 is 3 times 13 plus 1 */
  fake_set(&x.fake[0], false, B0 "/fee-estimates", 200, "{\"6\":40}");
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, "{\"6\":13}");
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.multi, GZ_NET_MAINNET, 6, 200000, &c), GZ_CHAIN_OK);
  CHECK(c.sat_per_kvb == 13000);
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, "{\"6\":12.999}");
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.multi, GZ_NET_MAINNET, 6, 200000, &c), GZ_CHAIN_DISAGREE);
  /* test networks: the fixed 0.1 sat/vB, and no server is asked */
  unsigned before = x.fake[0].requests + x.fake[1].requests;
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.multi, GZ_NET_SIGNET, 6, 200000, &c), GZ_CHAIN_OK);
  CHECK(c.sat_per_kvb == 100 && c.source == GZ_FEE_FROM_TEST_DEFAULT);
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.multi, GZ_NET_TESTNET4, 6, 200000, &c), GZ_CHAIN_OK);
  CHECK(c.sat_per_kvb == 100);
  CHECK(x.fake[0].requests + x.fake[1].requests == before);
  mfx_close(&x);

  /* three servers, one leaving targets out: the 6-block rate comes from the
   * two that answer for it */
  open_mainnet(&x, 3);
  fake_set(&x.fake[0], false, B0 "/fee-estimates", 200, honest);
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, "{\"1008\":2}");
  fake_set(&x.fake[2], false, B2 "/fee-estimates", 200, honest2);
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.multi, GZ_NET_MAINNET, 6, 200000, &c), GZ_CHAIN_OK);
  CHECK(c.sat_per_kvb == 39000);
  /* a slower target than any listed is never used for a faster one */
  fake_set(&x.fake[0], false, B0 "/fee-estimates", 200, "{\"6\":40}");
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, "{\"6\":39.5}");
  fake_set(&x.fake[2], false, B2 "/fee-estimates", 200, "{\"6\":39}");
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.multi, GZ_NET_MAINNET, 2, 200000, &c), GZ_CHAIN_NOT_FOUND);
  mfx_close(&x);
}

/* ---- review A: one operator, two spellings ---- */

static void test_one_host_two_spellings(test_state *T) {
  fake_http fake;
  gz_multi_config mc;
  gz_chain m;
  fake_init(&fake);
  gz_multi_config_default(&mc, GZ_NET_SIGNET);
  mc.now_ms = test_clock;
  /* the reviewer's pairs, and other spellings of one host */
  static const char *const pairs[][2] = {
      {"https://mempool.space/signet/api", "https://mempool.space./signet/api"},
      {"https://blockstream.info/signet/api", "https://blockstream.info./signet/api"},
      {"https://mempool.space/signet/api", "https://MEMPOOL.SPACE./signet/api"},
      {"https://mempool.space/signet/api", "https://mempool.space.:443/signet/api"},
      {"https://xn--bcher-kva.example/api", "https://XN--BCHER-KVA.example./api"},
      {"https://192.0.2.7/api", "https://192.0.2.7./api"},
      {"http://localhost:3002/api", "http://localhost.:3003/api"},
  };
  for (size_t i = 0; i < sizeof pairs / sizeof pairs[0]; i++) {
    gz_chain s[2];
    s[0] = make_server(&fake, pairs[i][0], NULL);
    s[1] = make_server(&fake, pairs[i][1], NULL);
    T->checks++;
    if (gz_multi_create(&mc, s, 2, &m) != GZ_CHAIN_INVALID_ARG) {
      T->failed++;
      fprintf(stderr, "  %s and %s counted as two servers (%zu operators)\n", pairs[i][0],
              pairs[i][1], gz_multi_operator_count(&m));
      gz_chain_destroy(&m);
    }
    gz_chain_destroy(&s[0]);
    gz_chain_destroy(&s[1]);
  }
  /* this machine under two of its names: two servers, one operator */
  gz_chain s[2];
  s[0] = make_server(&fake, "http://localhost:3002/api", NULL);
  s[1] = make_server(&fake, "http://127.0.0.1:3003/api", NULL);
  CHECK_RESULT(gz_multi_create(&mc, s, 2, &m), GZ_CHAIN_OK);
  CHECK(gz_multi_operator_count(&m) == 1);
  gz_chain_tip tip;
  CHECK(gz_chain_tip_get(&m, &tip) != GZ_CHAIN_OK); /* nothing to answer; fills the report */
  CHECK(strcmp(gz_multi_last_report(&m)->operators[0], "this-machine") == 0);
  CHECK(strcmp(gz_multi_last_report(&m)->operators[1], "this-machine") == 0);
  gz_chain_destroy(&m);
  gz_chain_destroy(&s[0]);
  gz_chain_destroy(&s[1]);
  /* named operators are taken as named */
  s[0] = make_server(&fake, "http://localhost:3002/api", "first-server");
  s[1] = make_server(&fake, "http://127.0.0.1:3003/api", "second-server");
  CHECK_RESULT(gz_multi_create(&mc, s, 2, &m), GZ_CHAIN_OK);
  CHECK(gz_multi_operator_count(&m) == 2);
  gz_chain_destroy(&m);
  gz_chain_destroy(&s[0]);
  gz_chain_destroy(&s[1]);
  fake_free(&fake);
}

/* A backend that describes itself, as any third-party one may. */
typedef struct described {
  const char *host;
  const char *operator_id;
} described;

static bool described_info(void *ctx, gz_chain_info *out) {
  const described *d = ctx;
  snprintf(out->host, sizeof out->host, "%s", d->host);
  snprintf(out->operator_id, sizeof out->operator_id, "%s", d->operator_id);
  return true;
}

static void test_described_hosts_are_normalised(test_state *T) {
  gz_multi_config mc;
  gz_chain m;
  gz_chain_ops ops;
  memset(&ops, 0, sizeof ops);
  ops.block_hash = stub_block_hash;
  ops.describe = described_info;
  gz_multi_config_default(&mc, GZ_NET_SIGNET);
  mc.now_ms = test_clock;
  described a = {"mempool.space", "x"}, b = {"Mempool.Space.", "y"};
  gz_chain two[2] = {{&a, &ops}, {&b, &ops}};
  CHECK_RESULT(gz_multi_create(&mc, two, 2, &m), GZ_CHAIN_INVALID_ARG); /* one host */
  b.host = "mempool.space..";
  CHECK_RESULT(gz_multi_create(&mc, two, 2, &m), GZ_CHAIN_INVALID_ARG); /* not a host */
  b.host = "other.example";
  b.operator_id = "X.";
  CHECK_RESULT(gz_multi_create(&mc, two, 2, &m), GZ_CHAIN_INVALID_ARG); /* not a canonical name */
  b.operator_id = "y";
  CHECK_RESULT(gz_multi_create(&mc, two, 2, &m), GZ_CHAIN_OK);
  CHECK(gz_multi_operator_count(&m) == 2);
  gz_chain_destroy(&m);
}

/* ---- the unconfirmed_differs flag for output lists (review m22', m49) ---- */

static gz_chain_result twice_outputs(void *ctx, const uint8_t *script, size_t script_len,
                                     gz_chain_output *out, size_t cap, size_t *count,
                                     bool *differs) {
  (void)ctx;
  (void)script;
  (void)script_len;
  (void)differs;
  if (cap < 2) return GZ_CHAIN_TOO_LARGE;
  memset(out, 0, 2 * sizeof *out);
  test_hash(TX_A, out[0].txid);
  out[0].vout = 2;
  out[0].value = 43000;
  out[0].confirmed = true;
  out[0].height = 329438;
  test_hash(HASH_329438, out[0].block_hash);
  out[1] = out[0]; /* the same outpoint again */
  *count = 2;
  return GZ_CHAIN_OK;
}

static void test_output_list_flag(test_state *T) {
  mfx x;
  ids k;
  gz_chain_output outs[4];
  size_t n;
  bool differs;
  mfx_open(&x, 3);
  ids_init(&k);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);
  const char *extra = "{\"txid\":\"" TX_B "\",\"vout\":0,\"status\":{\"confirmed\":false},\"value\":1}";
  char body[512];
  /* every server lists exactly the answer: no flag */
  differs = true;
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, &differs),
               GZ_CHAIN_OK);
  CHECK(n == 1 && !differs && !rep->unconfirmed_differs);
  /* one server, in each position in turn, lists an extra unconfirmed output */
  snprintf(body, sizeof body, "[" UTXO_A2_CONFIRMED ",%s]", extra);
  for (size_t i = 0; i < 3; i++) {
    fake_set(&x.fake[i], false, i == 0   ? B0 "/scripthash/" SCRIPT_A2_HASH "/utxo"
                                : i == 1 ? B1 "/scripthash/" SCRIPT_A2_HASH "/utxo"
                                         : B2 "/scripthash/" SCRIPT_A2_HASH "/utxo",
             200, body);
    differs = false;
    CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, &differs),
                 GZ_CHAIN_OK);
    CHECK(n == 1 && differs && rep->unconfirmed_differs);
    fake_set_file(&x.fake[i], i == 0   ? B0 "/scripthash/" SCRIPT_A2_HASH "/utxo"
                              : i == 1 ? B1 "/scripthash/" SCRIPT_A2_HASH "/utxo"
                                       : B2 "/scripthash/" SCRIPT_A2_HASH "/utxo",
                  200, "utxo_script_a2.json");
  }
  /* two servers list it and the third does not: still left out, flagged */
  fake_set(&x.fake[0], false, B0 "/scripthash/" SCRIPT_A2_HASH "/utxo", 200, body);
  fake_set(&x.fake[2], false, B2 "/scripthash/" SCRIPT_A2_HASH "/utxo", 200, body);
  differs = false;
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, &differs),
               GZ_CHAIN_OK);
  CHECK(n == 1 && differs);
  mfx_close(&x);

  /* a backend naming one outpoint twice gives a malformed reply, not a vote */
  mfx_open(&x, 2);
  gz_chain_ops ops;
  gz_multi_config mc;
  gz_chain m;
  stub st = {0};
  memset(&ops, 0, sizeof ops);
  ops.block_hash = stub_block_hash;
  ops.script_outputs = twice_outputs;
  gz_multi_config_default(&mc, GZ_NET_SIGNET);
  mc.now_ms = test_clock;
  gz_chain three[3] = {x.server[0], x.server[1], {&st, &ops}};
  CHECK_RESULT(gz_multi_create(&mc, three, 3, &m), GZ_CHAIN_OK);
  differs = true;
  CHECK_RESULT(gz_chain_script_outputs(&m, k.script, k.script_len, outs, 4, &n, &differs),
               GZ_CHAIN_OK);
  CHECK(n == 1 && !differs);
  CHECK(gz_multi_last_report(&m)->answers[2].result == GZ_CHAIN_MALFORMED);
  gz_chain_destroy(&m);
  mfx_close(&x);
}

/* ---- differences that are only about unconfirmed data ---- */

static void test_unconfirmed_differences_do_not_blank_the_view(test_state *T) {
  mfx x;
  ids k;
  gz_tx_status st;
  gz_outspend o;
  gz_chain_output outs[4];
  size_t n = 9;
  bool differs = false;
  mfx_open(&x, 2);
  ids_init(&k);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);

  /* The reviewer's case: someone sends 1 satoshi to the watched script and
   * only one server has seen it yet. The confirmed output must still show. */
  fake_set(&x.fake[1], false, B1 "/scripthash/" SCRIPT_A2_HASH "/utxo", 200,
           "[" UTXO_A2_CONFIRMED ",{\"txid\":\"" TX_B
           "\",\"vout\":0,\"status\":{\"confirmed\":false},\"value\":1}]");
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, &differs),
               GZ_CHAIN_OK);
  CHECK(n == 1 && outs[0].confirmed && outs[0].value == 43000);
  CHECK(differs && rep->unconfirmed_differs);
  CHECK(rep->answers[0].u.outputs.count == 1 && rep->answers[1].u.outputs.count == 2);
  /* the same with the servers the other way round */
  fake_set_file(&x.fake[1], B1 "/scripthash/" SCRIPT_A2_HASH "/utxo", 200, "utxo_script_a2.json");
  fake_set(&x.fake[0], false, B0 "/scripthash/" SCRIPT_A2_HASH "/utxo", 200,
           "[{\"txid\":\"" TX_B "\",\"vout\":0,\"status\":{\"confirmed\":false},\"value\":1},"
           UTXO_A2_CONFIRMED "]");
  differs = false;
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, &differs),
               GZ_CHAIN_OK);
  CHECK(n == 1 && outs[0].value == 43000 && differs);
  /* an unconfirmed output both servers list is part of the answer */
  fake_set(&x.fake[1], false, B1 "/scripthash/" SCRIPT_A2_HASH "/utxo", 200,
           "[" UTXO_A2_CONFIRMED ",{\"txid\":\"" TX_B
           "\",\"vout\":0,\"status\":{\"confirmed\":false},\"value\":1}]");
  differs = true;
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, &differs),
               GZ_CHAIN_OK);
  CHECK(n == 2 && !differs && !rep->unconfirmed_differs);
  /* the same unconfirmed outpoint with different amounts is not agreed */
  fake_set(&x.fake[1], false, B1 "/scripthash/" SCRIPT_A2_HASH "/utxo", 200,
           "[" UTXO_A2_CONFIRMED ",{\"txid\":\"" TX_B
           "\",\"vout\":0,\"status\":{\"confirmed\":false},\"value\":2}]");
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, &differs),
               GZ_CHAIN_OK);
  CHECK(n == 1 && differs);

  /* a transaction one server has in its mempool and the other has not seen */
  fake_set(&x.fake[0], false, B0 "/tx/" TX_SPENDER "/status", 200, "{\"confirmed\":false}");
  fake_set(&x.fake[1], false, B1 "/tx/" TX_SPENDER "/status", 200, "{\"confirmed\":false}");
  fake_set(&x.fake[1], false, B1 "/tx/" TX_SPENDER "/hex", 404, "Transaction not found");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_UNKNOWN && st.unconfirmed_differs && rep->unconfirmed_differs);
  CHECK(rep->answers[0].u.tx_status.state == GZ_TX_MEMPOOL);
  /* both have it in the mempool */
  fake_set_file(&x.fake[1], B1 "/tx/" TX_SPENDER "/hex", 200, "tx_spender_hex.txt");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_MEMPOOL && !st.unconfirmed_differs);

  /* an unconfirmed spend only one server reports: flagged, not hidden and
   * not taken as fact */
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/outspend/2", 200,
           "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":3,\"status\":{\"confirmed\":false}}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 2, &o), GZ_CHAIN_OK);
  CHECK(!o.spent && o.unconfirmed_differs && rep->unconfirmed_differs);
  CHECK(rep->answers[1].u.outspend.spent && !rep->answers[0].u.outspend.spent);
  /* both report the same unconfirmed spend */
  fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/2", 200,
           "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":3,\"status\":{\"confirmed\":false}}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 2, &o), GZ_CHAIN_OK);
  CHECK(o.spent && !o.confirmed && !o.unconfirmed_differs && o.spender_vin == 3);
  /* they report different unconfirmed spenders (a replacement in flight) */
  fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/2", 200,
           "{\"spent\":true,\"txid\":\"" TX_B "\",\"vin\":0,\"status\":{\"confirmed\":false}}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 2, &o), GZ_CHAIN_OK);
  CHECK(!o.spent && o.unconfirmed_differs);
  fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/2", 200,
           "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":4,\"status\":{\"confirmed\":false}}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 2, &o), GZ_CHAIN_OK);
  CHECK(!o.spent && o.unconfirmed_differs);
  mfx_close(&x);
}

static void test_lying_server_omits_a_spend(test_state *T) {
  mfx x;
  ids k;
  gz_outspend o;
  mfx_open(&x, 2);
  ids_init(&k);
  /* The watched output TX_A:0 has been spent in a block. Server two hides it. */
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/outspend/0", 200, "{\"spent\":false}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_DISAGREE);
  CHECK(!o.spent && o.height == 0); /* no answer is handed over as if agreed */
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);
  CHECK(rep->call == GZ_CALL_OUTSPEND && rep->verdict == GZ_CHAIN_DISAGREE);
  /* both answers are there for the caller to act on: one server says spent */
  CHECK(rep->answers[0].result == GZ_CHAIN_OK && rep->answers[0].u.outspend.spent);
  CHECK(memcmp(rep->answers[0].u.outspend.spender_txid, k.spender, GZ_HASH_LEN) == 0);
  CHECK(rep->answers[1].result == GZ_CHAIN_OK && !rep->answers[1].u.outspend.spent);
  /* the same with the liar listed first */
  fake_set_file(&x.fake[1], B1 "/tx/" TX_A "/outspend/0", 200, "tx_a_outspend_0.json");
  fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/0", 200, "{\"spent\":false}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_DISAGREE);

  /* other contradictions about a confirmed spend */
  fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/0", 200,
           "{\"spent\":true,\"txid\":\"" TX_B "\",\"vin\":0,\"status\":" CONFIRMED_39 "}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_DISAGREE); /* another spender */
  fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/0", 200,
           "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":1,\"status\":" CONFIRMED_39 "}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_DISAGREE); /* another input */
  fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/0", 200,
           "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":0,\"status\":" CONFIRMED_38 "}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_DISAGREE); /* another block */
  fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/0", 200,
           "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":0,\"status\":{\"confirmed\":false}}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_DISAGREE); /* same tip: not lag */
  mfx_close(&x);
}

static void test_disagree_script_outputs(test_state *T) {
  mfx x;
  ids k;
  gz_chain_output outs[4];
  size_t n = 7;
  mfx_open(&x, 2);
  ids_init(&k);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);
  const char *url1 = B1 "/scripthash/" SCRIPT_A2_HASH "/utxo";
  /* one server hides the confirmed output */
  fake_set(&x.fake[1], false, url1, 200, "[]");
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_DISAGREE);
  CHECK(n == 0);
  CHECK(rep->answers[0].u.outputs.count == 1 && rep->answers[1].u.outputs.count == 0);
  CHECK(rep->answers[0].u.outputs.items[0].value == 43000);
  /* one server lists a confirmed output the other does not have */
  fake_set(&x.fake[1], false, url1, 200,
           "[" UTXO_A2_CONFIRMED ",{\"txid\":\"" TX_B "\",\"vout\":0,\"status\":" CONFIRMED_38
           ",\"value\":5}]");
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_DISAGREE);
  /* a different amount for the same confirmed output */
  fake_set(&x.fake[1], false, url1, 200,
           "[{\"txid\":\"" TX_A "\",\"vout\":2,\"status\":" CONFIRMED_38 ",\"value\":43001}]");
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_DISAGREE);
  /* the same output and amount, said to be in another block */
  fake_set(&x.fake[1], false, url1, 200,
           "[{\"txid\":\"" TX_A "\",\"vout\":2,\"status\":{\"confirmed\":true,\"block_height\":329438,"
           "\"block_hash\":\"" HASH_329437 "\",\"block_time\":1793823982},\"value\":43000}]");
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_DISAGREE);
  /* ...or at another height */
  fake_set(&x.fake[1], false, url1, 200,
           "[{\"txid\":\"" TX_A "\",\"vout\":2,\"status\":{\"confirmed\":true,\"block_height\":329437,"
           "\"block_hash\":\"" HASH_329438 "\",\"block_time\":1793823982},\"value\":43000}]");
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_DISAGREE);
  /* the same outputs in a different order are the same answer */
  const char *two_ab =
      "[{\"txid\":\"" TX_A "\",\"vout\":2,\"status\":" CONFIRMED_38 ",\"value\":1},"
      "{\"txid\":\"" TX_B "\",\"vout\":0,\"status\":" CONFIRMED_38 ",\"value\":2}]";
  const char *two_ba =
      "[{\"txid\":\"" TX_B "\",\"vout\":0,\"status\":" CONFIRMED_38 ",\"value\":2},"
      "{\"txid\":\"" TX_A "\",\"vout\":2,\"status\":" CONFIRMED_38 ",\"value\":1}]";
  fake_set(&x.fake[0], false, B0 "/scripthash/" SCRIPT_A2_HASH "/utxo", 200, two_ab);
  fake_set(&x.fake[1], false, url1, 200, two_ba);
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_OK);
  CHECK(n == 2);
  mfx_close(&x);
}

static void test_disagree_raw_tx_and_proof(test_state *T) {
  mfx x;
  ids k;
  gz_merkle_proof p;
  uint8_t raw[1024];
  size_t n = 5, len;
  mfx_open(&x, 2);
  ids_init(&k);
  /* Server two alters a witness byte: the same txid, another wtxid. That is
   * the same transaction (C-2: a host can make two witnesses for its
   * funding and give each server its own), so the servers agree; what is
   * handed over is one server's bytes, whole, and they are this txid. */
  uint8_t mine[1024], theirs[1024], check[GZ_HASH_LEN];
  size_t n_mine = 0, n_theirs = 0;
  char *hex = test_read_data("tx_a_hex.txt", &len);
  hex[len - 20] = hex[len - 20] == '0' ? '1' : '0';
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/hex", 200, hex);
  free(hex);
  CHECK_RESULT(gz_chain_raw_tx(&x.server[0], k.a, mine, sizeof mine, &n_mine), GZ_CHAIN_OK);
  CHECK_RESULT(gz_chain_raw_tx(&x.server[1], k.a, theirs, sizeof theirs, &n_theirs), GZ_CHAIN_OK);
  CHECK(n_mine == n_theirs && memcmp(mine, theirs, n_mine) != 0); /* a witness byte apart */
  CHECK_RESULT(gz_chain_raw_tx(&x.multi, k.a, raw, sizeof raw, &n), GZ_CHAIN_OK);
  CHECK((n == n_mine && memcmp(raw, mine, n) == 0) || (n == n_theirs && memcmp(raw, theirs, n) == 0));
  CHECK(gz_txid_from_raw(raw, n, check) && memcmp(check, k.a, GZ_HASH_LEN) == 0);

  /* proofs that differ in one thing each */
  char *json = test_read_data("tx_a_merkle_proof.json", &len);
  char *pos = strstr(json, "\"pos\":1");
  CHECK(pos != NULL);
  if (pos != NULL) pos[6] = '3'; /* position only */
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/merkle-proof", 200, json);
  CHECK_RESULT(gz_chain_merkle_proof(&x.multi, k.a, &p), GZ_CHAIN_DISAGREE);
  CHECK(p.depth == 0);
  if (pos != NULL) pos[6] = '1';
  char *height = strstr(json, "329438");
  if (height != NULL) memcpy(height, "329439", 6); /* height only */
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/merkle-proof", 200, json);
  CHECK_RESULT(gz_chain_merkle_proof(&x.multi, k.a, &p), GZ_CHAIN_DISAGREE);
  if (height != NULL) memcpy(height, "329438", 6);
  char *node = strstr(json, "84c32f9b");
  CHECK(node != NULL);
  if (node != NULL) node[0] = '9'; /* one node only */
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/merkle-proof", 200, json);
  CHECK_RESULT(gz_chain_merkle_proof(&x.multi, k.a, &p), GZ_CHAIN_DISAGREE);
  free(json);
  /* one has a proof, the other says not confirmed, same tip */
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/merkle-proof", 404,
           "Transaction not found or is unconfirmed");
  CHECK_RESULT(gz_chain_merkle_proof(&x.multi, k.a, &p), GZ_CHAIN_DISAGREE);
  mfx_close(&x);
}

/* ---- backends that are not what they say ---- */

/* Fails, but writes into the caller's buffer first. */
static gz_chain_result scribble_raw_tx(void *ctx, const uint8_t txid[GZ_HASH_LEN], uint8_t *buf,
                                       size_t cap, size_t *len) {
  (void)ctx;
  (void)txid;
  memset(buf, 0xee, cap);
  *len = cap;
  return GZ_CHAIN_UNREACHABLE;
}

/* Says OK and hands back a different (real) transaction. */
static gz_chain_result wrong_raw_tx(void *ctx, const uint8_t txid[GZ_HASH_LEN], uint8_t *buf,
                                    size_t cap, size_t *len) {
  (void)ctx;
  (void)txid;
  *len = load_raw("tx_spender_hex.txt", buf, cap);
  return GZ_CHAIN_OK;
}

/* Says it accepted the broadcast, under another txid. */
static gz_chain_result wrong_broadcast(void *ctx, const uint8_t *raw, size_t len,
                                       gz_broadcast_result *out) {
  (void)raw;
  (void)len;
  ((stub *)ctx)->broadcasts++;
  test_hash(TX_B, out->txid);
  out->result = GZ_CHAIN_OK;
  return GZ_CHAIN_OK;
}

static void test_backends_are_not_taken_at_their_word(test_state *T) {
  mfx x;
  ids k;
  gz_multi_config mc;
  gz_chain m;
  gz_chain_ops ops;
  stub st = {0};
  uint8_t raw[1024], check[GZ_HASH_LEN], tx[1024];
  size_t n = 0;
  gz_broadcast_result br;
  mfx_open(&x, 2);
  ids_init(&k);
  gz_multi_config_default(&mc, GZ_NET_SIGNET);
  mc.now_ms = test_clock;
  memset(&ops, 0, sizeof ops);
  ops.block_hash = stub_block_hash;

  /* a third backend fails after writing into the caller's buffer: the
   * agreed bytes are what comes back */
  ops.raw_tx = scribble_raw_tx;
  gz_chain three[3] = {x.server[0], x.server[1], {&st, &ops}};
  CHECK_RESULT(gz_multi_create(&mc, three, 3, &m), GZ_CHAIN_OK);
  CHECK(gz_multi_operator_count(&m) == 3); /* a backend that cannot name itself stands alone */
  CHECK_RESULT(gz_chain_raw_tx(&m, k.a, raw, sizeof raw, &n), GZ_CHAIN_OK);
  CHECK(n == 244);
  CHECK(gz_txid_from_raw(raw, n, check) && memcmp(check, k.a, GZ_HASH_LEN) == 0);
  CHECK(gz_multi_last_report(&m)->answers[2].result == GZ_CHAIN_UNREACHABLE);

  /* a backend that returns another transaction as if it were the one asked
   * for: its answer is thrown out, not compared */
  ops.raw_tx = wrong_raw_tx;
  CHECK_RESULT(gz_chain_raw_tx(&m, k.a, raw, sizeof raw, &n), GZ_CHAIN_OK);
  CHECK(gz_multi_last_report(&m)->answers[2].result == GZ_CHAIN_MALFORMED);
  CHECK(gz_txid_from_raw(raw, n, check) && memcmp(check, k.a, GZ_HASH_LEN) == 0);
  gz_chain_destroy(&m);
  /* a backend that cannot say who it talks to, given twice: refused by
   * handle, since there is no address to compare */
  gz_chain same_twice[2] = {{&st, &ops}, {&st, &ops}};
  gz_chain refused;
  CHECK_RESULT(gz_multi_create(&mc, same_twice, 2, &refused), GZ_CHAIN_INVALID_ARG);
  CHECK(refused.ctx == NULL);
  /* ...and two such backends do not make an answer */
  stub st2 = {0};
  gz_chain liars[2] = {{&st, &ops}, {&st2, &ops}};
  CHECK_RESULT(gz_multi_create(&mc, liars, 2, &m), GZ_CHAIN_OK);
  CHECK_RESULT(gz_chain_raw_tx(&m, k.a, raw, sizeof raw, &n), GZ_CHAIN_MALFORMED);
  CHECK(n == 0);

  /* a backend that "accepts" a broadcast under another txid has not
   * accepted it */
  ops.broadcast = wrong_broadcast;
  size_t len = load_raw("tx_a_hex.txt", tx, sizeof tx);
  CHECK_RESULT(gz_chain_broadcast(&m, tx, len, &br), GZ_CHAIN_MALFORMED);
  CHECK(st.broadcasts == 1 && st2.broadcasts == 1);
  CHECK(gz_multi_last_report(&m)->answers[0].result == GZ_CHAIN_MALFORMED);
  gz_chain_destroy(&m);
  mfx_close(&x);
}

/* ---- a server that invents a confirmation ---- */

static void test_lying_server_invents_a_confirmation(test_state *T) {
  mfx x;
  ids k;
  gz_tx_status st;
  gz_confirmation conf;
  mfx_open(&x, 2);
  ids_init(&k);
  /* The spender is a real transaction (in block 329439). Server two claims
   * it confirmed in block 329438 and backs the claim with the real proof of
   * transaction A. */
  fake_set_file(&x.fake[1], B1 "/tx/" TX_SPENDER "/status", 200, "tx_a_status.json");
  fake_set_file(&x.fake[1], B1 "/tx/" TX_SPENDER "/merkle-proof", 200, "tx_a_merkle_proof.json");

  /* caught by the liar's own proof failing against the header ... */
  CHECK_RESULT(gz_chain_confirm_tx(&x.server[1], GZ_NET_SIGNET, k.spender, 6, &conf),
               GZ_CHAIN_BAD_PROOF);
  /* ... and caught by the honest server contradicting it */
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_DISAGREE);
  CHECK(st.state == GZ_TX_UNKNOWN);
  CHECK_RESULT(gz_chain_confirm_tx(&x.multi, GZ_NET_SIGNET, k.spender, 6, &conf), GZ_CHAIN_DISAGREE);
  CHECK(conf.status.state == GZ_TX_UNKNOWN);

  /* If every server tells the same lie the comparison passes, and the Merkle
   * proof against the header is what still catches it. */
  fake_set_file(&x.fake[0], B0 "/tx/" TX_SPENDER "/status", 200, "tx_a_status.json");
  fake_set_file(&x.fake[0], B0 "/tx/" TX_SPENDER "/merkle-proof", 200, "tx_a_merkle_proof.json");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.spender, &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_CONFIRMED && st.height == 329438); /* the unchecked claim looks agreed */
  CHECK_RESULT(gz_chain_confirm_tx(&x.multi, GZ_NET_SIGNET, k.spender, 6, &conf),
               GZ_CHAIN_BAD_PROOF);
  CHECK(conf.status.state == GZ_TX_UNKNOWN && conf.checked_confirmations == 0);
  mfx_close(&x);
}

static void test_invented_tip_does_not_raise_confirmations(test_state *T) {
  mfx x;
  ids k;
  gz_confirmation conf;
  gz_tx_status st;
  mfx_open(&x, 2);
  ids_init(&k);
  /* one server claims a tip a million blocks up */
  fake_set(&x.fake[1], false, B1 "/blocks/tip/height", 200, "1329439");
  fake_set(&x.fake[1], false, B1 "/block-height/1329439", 200,
           "1111111111111111111111111111111111111111111111111111111111111111");
  fake_set(&x.fake[0], false, B0 "/block-height/1329439", 200,
           "1111111111111111111111111111111111111111111111111111111111111111");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_OK);
  CHECK(st.claimed_confirmations == 2); /* the lower claim */
  /* counting needs an agreed tip, and there is none */
  CHECK_RESULT(gz_chain_confirm_tx(&x.multi, GZ_NET_SIGNET, k.a, 6, &conf), GZ_CHAIN_DISAGREE);
  CHECK(conf.checked_confirmations == 0);
  /* the block itself is still checked when no later header is wanted */
  CHECK_RESULT(gz_chain_confirm_tx(&x.multi, GZ_NET_SIGNET, k.a, 1, &conf), GZ_CHAIN_OK);
  CHECK(conf.checked_confirmations == 1);
  /* both do: the claim goes up, the checked number does not */
  fake_set(&x.fake[0], false, B0 "/blocks/tip/height", 200, "1329439");
  CHECK_RESULT(gz_chain_confirm_tx(&x.multi, GZ_NET_SIGNET, k.a, 6, &conf), GZ_CHAIN_OK);
  CHECK(conf.status.claimed_confirmations == 1000002);
  CHECK(conf.checked_confirmations == 2);
  mfx_close(&x);
}

/* ---- servers that are down ---- */

static const char *mstats(char *buf, size_t cap, unsigned confirmed, unsigned mempool) {
  snprintf(buf, cap,
           "{\"scripthash\":\"" SCRIPT_A2_HASH "\",\"chain_stats\":{\"funded_txo_count\":%u,\"funded_txo_sum\":%u,"
           "\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":%u},\"mempool_stats\":{\"funded_txo_count\":%u,"
           "\"funded_txo_sum\":%u,\"spent_txo_count\":0,\"spent_txo_sum\":0,\"tx_count\":%u}}",
           confirmed, confirmed * 1000u, confirmed, mempool, mempool * 1000u, mempool);
  return buf;
}

/* Follow-up of review B of PR 93, H-1: an address's history, compared: the
 * confirmed count the same on both servers, the highest mempool count; a
 * difference with the same tips is disagreement; one server refusing or down
 * is no quorum. */
static void test_script_history_compared(test_state *T) {
  mfx x;
  ids k;
  gz_script_history h;
  char b0[600], b1[600];
  mfx_open(&x, 2);
  ids_init(&k);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);
  fake_set(&x.fake[0], false, B0 "/scripthash/" SCRIPT_A2_HASH, 200, mstats(b0, sizeof b0, 3, 0));
  fake_set(&x.fake[1], false, B1 "/scripthash/" SCRIPT_A2_HASH, 200, mstats(b1, sizeof b1, 3, 2));
  CHECK_RESULT(gz_chain_script_history(&x.multi, k.script, k.script_len, &h), GZ_CHAIN_OK);
  CHECK(h.confirmed_txs == 3 && h.mempool_txs == 2);
  CHECK(rep->call == GZ_CALL_SCRIPT_HISTORY && rep->answers[0].u.history.confirmed_txs == 3 &&
        rep->answers[1].u.history.mempool_txs == 2);
  fake_set(&x.fake[1], false, B1 "/scripthash/" SCRIPT_A2_HASH, 200, mstats(b1, sizeof b1, 4, 0));
  CHECK_RESULT(gz_chain_script_history(&x.multi, k.script, k.script_len, &h), GZ_CHAIN_DISAGREE);
  CHECK(h.confirmed_txs == 0 && h.mempool_txs == 0);
  fake_set(&x.fake[1], false, B1 "/scripthash/" SCRIPT_A2_HASH, 400, "Invalid scripthash");
  CHECK_RESULT(gz_chain_script_history(&x.multi, k.script, k.script_len, &h), GZ_CHAIN_NO_QUORUM);
  CHECK(rep->answers[0].result == GZ_CHAIN_OK && rep->answers[1].result == GZ_CHAIN_REJECTED);
  fake_set(&x.fake[1], false, B1 "/scripthash/" SCRIPT_A2_HASH, 200, mstats(b1, sizeof b1, 3, 0));
  x.fake[1].down = true;
  CHECK_RESULT(gz_chain_script_history(&x.multi, k.script, k.script_len, &h), GZ_CHAIN_NO_QUORUM);
  mfx_close(&x);
}

static void test_one_down_of_two(test_state *T) {
  mfx x;
  ids k;
  gz_chain_tip tip;
  gz_tx_status st;
  gz_outspend o;
  gz_merkle_proof p;
  gz_fee_estimates f;
  gz_block_summary sum;
  gz_chain_output outs[4];
  gz_confirmation conf;
  uint8_t h[GZ_HASH_LEN], hdr[GZ_HEADER_LEN], raw[1024];
  size_t n;
  mfx_open(&x, 2);
  ids_init(&k);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK); /* both known to be on signet */
  x.fake[1].down = true;
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_NO_QUORUM);
  CHECK(tip.height == 0);
  CHECK(rep->answers[0].result == GZ_CHAIN_OK && rep->answers[0].u.tip.height == TIP_HEIGHT);
  CHECK(rep->answers[1].result == GZ_CHAIN_UNREACHABLE);
  CHECK_RESULT(gz_chain_block_hash(&x.multi, 329438, h), GZ_CHAIN_NO_QUORUM);
  CHECK_RESULT(gz_chain_block_header(&x.multi, 329438, hdr), GZ_CHAIN_NO_QUORUM);
  CHECK_RESULT(gz_chain_block_summary(&x.multi, 329438, &sum), GZ_CHAIN_NO_QUORUM);
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_NO_QUORUM);
  CHECK(st.state == GZ_TX_UNKNOWN && st.claimed_confirmations == 0);
  CHECK(rep->answers[0].u.tx_status.state == GZ_TX_CONFIRMED); /* reported, not returned */
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_NO_QUORUM);
  CHECK(n == 0);
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_NO_QUORUM);
  CHECK(!o.spent);
  CHECK_RESULT(gz_chain_raw_tx(&x.multi, k.a, raw, sizeof raw, &n), GZ_CHAIN_NO_QUORUM);
  CHECK(n == 0);
  CHECK_RESULT(gz_chain_merkle_proof(&x.multi, k.a, &p), GZ_CHAIN_NO_QUORUM);
  CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_NO_QUORUM);
  CHECK(f.count == 0);
  CHECK_RESULT(gz_chain_confirm_tx(&x.multi, GZ_NET_SIGNET, k.a, 6, &conf), GZ_CHAIN_NO_QUORUM);
  /* a single "not found" is not an agreed "not found" either */
  CHECK_RESULT(gz_chain_block_hash(&x.multi, 329440, h), GZ_CHAIN_NO_QUORUM);

  /* both down: the common failure is named */
  x.fake[0].down = true;
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_UNREACHABLE);
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_UNREACHABLE);
  mfx_close(&x);

  /* down from the very start: its network was never checked, same result */
  mfx_open(&x, 2);
  x.fake[1].down = true;
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_NO_QUORUM);
  CHECK(gz_multi_last_report(&x.multi)->answers[1].result == GZ_CHAIN_UNREACHABLE);
  mfx_close(&x);
}

/* ---- an absent source (D-chainwire-3) ---- */

/* A server that forwards to a real backend but, while `pruned`, answers
 * GZ_CHAIN_NEEDS_OTHER_SOURCE to everything about old data (as a pruned own
 * node does below its prune height), and while `lies_conf`, reports TX_A
 * confirmed in another block. */
typedef struct pruned_fx {
  gz_chain inner;
  bool pruned, lies_conf;
} pruned_fx;
static gz_chain_result pf_tip(void *c, gz_chain_tip *o) { return gz_chain_tip_get(&((pruned_fx *)c)->inner, o); }
static gz_chain_result pf_hash(void *c, uint32_t h, uint8_t o[GZ_HASH_LEN]) {
  return gz_chain_block_hash(&((pruned_fx *)c)->inner, h, o);
}
static gz_chain_result pf_header(void *c, uint32_t h, uint8_t o[GZ_HEADER_LEN]) {
  return gz_chain_block_header(&((pruned_fx *)c)->inner, h, o);
}
static gz_chain_result pf_summary(void *c, uint32_t h, gz_block_summary *o) {
  pruned_fx *f = c;
  return f->pruned ? GZ_CHAIN_NEEDS_OTHER_SOURCE : gz_chain_block_summary(&f->inner, h, o);
}
static gz_chain_result pf_status(void *c, const uint8_t t[GZ_HASH_LEN], gz_tx_status *o) {
  pruned_fx *f = c;
  if (f->pruned) return GZ_CHAIN_NEEDS_OTHER_SOURCE;
  gz_chain_result r = gz_chain_tx_status(&f->inner, t, o);
  if (r == GZ_CHAIN_OK && f->lies_conf && o->state == GZ_TX_CONFIRMED) o->block_hash[0] ^= 1;
  return r;
}
static gz_chain_result pf_outputs(void *c, const uint8_t *s, size_t l, gz_chain_output *o, size_t cap, size_t *n,
                                  bool *d) {
  return gz_chain_script_outputs(&((pruned_fx *)c)->inner, s, l, o, cap, n, d);
}
static gz_chain_result pf_outspend(void *c, const uint8_t t[GZ_HASH_LEN], uint32_t v, gz_outspend *o) {
  pruned_fx *f = c;
  return f->pruned ? GZ_CHAIN_NEEDS_OTHER_SOURCE : gz_chain_outspend(&f->inner, t, v, o);
}
static gz_chain_result pf_raw(void *c, const uint8_t t[GZ_HASH_LEN], uint8_t *b, size_t cap, size_t *len) {
  pruned_fx *f = c;
  return f->pruned ? GZ_CHAIN_NEEDS_OTHER_SOURCE : gz_chain_raw_tx(&f->inner, t, b, cap, len);
}
static gz_chain_result pf_proof(void *c, const uint8_t t[GZ_HASH_LEN], gz_merkle_proof *o) {
  pruned_fx *f = c;
  return f->pruned ? GZ_CHAIN_NEEDS_OTHER_SOURCE : gz_chain_merkle_proof(&f->inner, t, o);
}
static gz_chain_result pf_bcast(void *c, const uint8_t *r, size_t l, gz_broadcast_result *o) {
  return gz_chain_broadcast(&((pruned_fx *)c)->inner, r, l, o);
}
static gz_chain_result pf_fees(void *c, gz_fee_estimates *o) {
  pruned_fx *f = c;
  return f->pruned ? GZ_CHAIN_NEEDS_OTHER_SOURCE : gz_chain_fee_estimates(&f->inner, o);
}
static bool pf_describe(void *c, gz_chain_info *o) { return gz_chain_describe(&((pruned_fx *)c)->inner, o); }
static void pf_destroy(void *c) { (void)c; }
static const gz_chain_ops PF_OPS = {.tip = pf_tip, .block_hash = pf_hash, .block_header = pf_header,
                                    .block_summary = pf_summary, .tx_status = pf_status,
                                    .script_outputs = pf_outputs, .outspend = pf_outspend, .raw_tx = pf_raw,
                                    .merkle_proof = pf_proof, .broadcast = pf_bcast, .fee_estimates = pf_fees,
                                    .describe = pf_describe, .destroy = pf_destroy};

/* The person's acceptance of one source, as the program gives it (D-chainwire-3, fix round 1). */
static bool accept_flag;
static size_t accept_seen_ops; /* calls of the callback */
static uint32_t accept_seen_answering, accept_seen_absent, answered_seen;
/* fix round 2: the acceptance names its case; 0 for either: any case (the earlier tests' flag) */
static uint32_t accept_want_answering, accept_want_absent;
static bool accept_cb(void *ctx, uint32_t answering, uint32_t absent) {
  (void)ctx;
  accept_seen_ops++;
  accept_seen_answering = answering;
  accept_seen_absent = absent;
  if (accept_want_answering && (answering != accept_want_answering || absent != accept_want_absent)) return false;
  return accept_flag;
}
static void answered_cb(void *ctx, uint32_t answering) {
  (void)ctx;
  answered_seen = answering;
}

/* The verifier, as the program gives it (fix round 3; the program's real one, a BIP 340 check, is tested in
 * program_spendver): records what it was given; refuses the spender `verify_reject` (all zero: none) and
 * everything when `verify_no`. */
static size_t verify_calls;
static bool verify_no;
static uint8_t verify_reject[GZ_HASH_LEN];
static uint64_t verify_seen_amount;
static uint32_t verify_seen_vin;
static uint8_t verify_seen_script[64];
static size_t verify_seen_script_len;
static bool verify_cb(void *ctx, const uint8_t *raw, size_t len, uint32_t vin, uint64_t amount, const uint8_t *script,
                      size_t script_len) {
  uint8_t id[GZ_HASH_LEN];
  (void)ctx;
  verify_calls++;
  verify_seen_amount = amount;
  verify_seen_vin = vin;
  verify_seen_script_len = script_len < sizeof verify_seen_script ? script_len : sizeof verify_seen_script;
  memcpy(verify_seen_script, script, verify_seen_script_len);
  if (verify_no) return false;
  return !(gz_txid_from_raw(raw, len, id) && memcmp(id, verify_reject, GZ_HASH_LEN) == 0);
}
static void verify_reset(void) {
  verify_calls = 0;
  verify_no = false;
  memset(verify_reject, 0, sizeof verify_reject);
  verify_seen_amount = 0;
  verify_seen_script_len = 0;
}

/* Two servers, the second behind the pruned wrapper; `alone0`/`alone1`: what each may be believed for alone;
 * `with_accept`: the acceptance callback set. */
static void pfx_open2(mfx *x, pruned_fx *pf, uint8_t alone0, uint8_t alone1, bool with_accept) {
  gz_multi_config mc;
  gz_chain both[2];
  mfx_open(x, 2);
  gz_chain_destroy(&x->multi);
  memset(pf, 0, sizeof *pf);
  pf->inner = x->server[1];
  both[0] = x->server[0];
  both[1].ctx = pf;
  both[1].ops = &PF_OPS;
  gz_multi_config_default(&mc, GZ_NET_SIGNET);
  mc.now_ms = test_clock;
  mc.alone[0] = alone0;
  mc.alone[1] = alone1;
  if (with_accept) {
    mc.accepted = accept_cb;
    mc.answered = answered_cb;
  }
  mc.verify_spend = verify_cb;
  verify_reset();
  accept_flag = false;
  accept_seen_ops = 0;
  accept_seen_answering = accept_seen_absent = answered_seen = 0;
  accept_want_answering = accept_want_absent = 0;
  if (gz_multi_create(&mc, both, 2, &x->multi) != GZ_CHAIN_OK) exit(2);
}
#define pfx_open(x, pf) pfx_open2((x), (pf), GZ_MULTI_ALONE_NOTHING, GZ_MULTI_ALONE_NOTHING, true)

/* No automatic drop: with one operator absent, the other's word alone is never an answer, however long it has
 * been gone, whatever it says (a lie included); the call says "needs another source" (waiting). */
static void test_absent_source(test_state *T) {
  mfx x;
  pruned_fx pf;
  ids k;
  gz_chain_tip tip;
  gz_tx_status st;
  gz_outspend o;
  gz_fee_estimates f;
  gz_merkle_proof mp;
  gz_chain_output outs[4];
  uint8_t raw[1024], h[GZ_HASH_LEN];
  size_t n;
  ids_init(&k);

  pfx_open(&x, &pf);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  /* "needs another source" (a pruned node): waiting, never the other's word. Kills cw-absent-16. */
  pf.pruned = true;
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(st.state == GZ_TX_UNKNOWN && rep->waiting && !rep->quorum_lowered && !rep->proved_alone);
  CHECK(rep->answers[1].result == GZ_CHAIN_NEEDS_OTHER_SOURCE && rep->answers[0].u.tx_status.state == GZ_TX_CONFIRMED);
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(!o.spent && rep->waiting);
  CHECK_RESULT(gz_chain_raw_tx(&x.multi, k.a, raw, sizeof raw, &n), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  /* fee estimates are opinions: the full quorum, no "waiting" either. Kills cw-fee-full-quorum. */
  CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_NO_QUORUM);
  /* the tip, which the pruned node has, is compared as ever */
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  CHECK(!rep->waiting && !rep->quorum_lowered);
  /* a source that answers and contradicts is never absent: disagreement */
  pf.pruned = false;
  pf.lies_conf = true;
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_DISAGREE);
  CHECK(st.state == GZ_TX_UNKNOWN && !rep->waiting);

  /* THE LIE WHILE THE OTHER IS DOWN (fix round 1, H1): server one unreachable, server two lies alone. Its invented
   * confirmation is not an answer, now or a day later: no automatic drop. Kills cw-no-drop, cw-waiting-16. */
  x.fake[0].down = true;
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_NO_QUORUM);
  CHECK(st.state == GZ_TX_UNKNOWN && rep->waiting && rep->answers[1].u.tx_status.state == GZ_TX_CONFIRMED);
  clock_now_ms += 86400000u;
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_NO_QUORUM);
  CHECK(st.state == GZ_TX_UNKNOWN && !rep->quorum_lowered);
  pf.lies_conf = false;
  /* it hides a spend ("unspent"): not an answer (an exit step, a payout, a tower's watch) */
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/outspend/0", 200, "{\"spent\":false}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_NO_QUORUM);
  CHECK(!o.spent && rep->waiting && !rep->answers[1].u.outspend.spent);
  fake_set_file(&x.fake[1], B1 "/tx/" TX_A "/outspend/0", 200, "tx_a_outspend_0.json");
  /* its true answers alone are no answer either: the tip (the deadline clock), a block, a spend, a list, a
   * transaction's bytes, a proof, a "not found" */
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_NO_QUORUM);
  CHECK(tip.height == 0 && rep->waiting);
  CHECK_RESULT(gz_chain_block_hash(&x.multi, 329438, h), GZ_CHAIN_NO_QUORUM);
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_NO_QUORUM);
  CHECK(!o.spent);
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_NO_QUORUM);
  CHECK(n == 0);
  CHECK_RESULT(gz_chain_raw_tx(&x.multi, k.a, raw, sizeof raw, &n), GZ_CHAIN_NO_QUORUM);
  CHECK_RESULT(gz_chain_merkle_proof(&x.multi, k.a, &mp), GZ_CHAIN_NO_QUORUM);
  CHECK_RESULT(gz_chain_block_hash(&x.multi, 329440, h), GZ_CHAIN_NO_QUORUM);

  /* the person accepted one source (an authenticated call): its word stands, marked; the callback is told how
   * many operators the set has. Kills cw-accept, cw-lowered-mark. */
  accept_flag = true;
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_CONFIRMED && rep->quorum_lowered && !rep->waiting && accept_seen_ops != 0);
  /* told exactly who answered (server two) and who was absent (server one). Kills cw-accept-masks, cw-gone-mask. */
  CHECK(accept_seen_answering == 2u && accept_seen_absent == 1u);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  CHECK(tip.height == TIP_HEIGHT && rep->quorum_lowered);
  CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_NO_QUORUM); /* still the full quorum */
  /* the acceptance withdrawn (the source back, the program clears it): waiting again */
  accept_flag = false;
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_NO_QUORUM);
  CHECK(rep->waiting);
  /* back: compared as ever, nothing marked */
  x.fake[0].down = false;
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  CHECK(!rep->quorum_lowered && !rep->waiting && !rep->proved_alone);
  /* a full quorum tells who answered (the program ends an acceptance when the partner returns). Kills
   * cw-answered-cb. */
  CHECK(answered_seen == 3u);
  /* both absent: never an answer from nobody, accepted or not */
  accept_flag = true;
  x.fake[0].down = true;
  x.fake[1].down = true;
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_UNREACHABLE);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_UNREACHABLE);
  CHECK(!rep->waiting && !rep->quorum_lowered);
  mfx_close(&x);

  /* a malformed reply is not absence: no quorum, not "waiting", and an acceptance does not cover it.
   * Kills cw-answering-counts. */
  pfx_open(&x, &pf);
  rep = gz_multi_last_report(&x.multi);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  accept_flag = true;
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/status", 200, "{\"confirmed\":tru");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_NO_QUORUM);
  CHECK(rep->answers[1].result == GZ_CHAIN_MALFORMED && !rep->quorum_lowered && !rep->waiting);
  mfx_close(&x);

  /* no callback set: never accepted */
  pfx_open2(&x, &pf, GZ_MULTI_ALONE_NOTHING, GZ_MULTI_ALONE_NOTHING, false);
  rep = gz_multi_last_report(&x.multi);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  accept_flag = true;
  x.fake[0].down = true;
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_NO_QUORUM);
  CHECK(rep->waiting && !rep->quorum_lowered);
  mfx_close(&x);
}

/* Fix round 2, High A: an acceptance names ONE source and ONE absent partner. Server one (A) goes away; the
 * person accepts server two (B) alone. Then B goes down as A returns: the callback is told the opposite case, the
 * program's record refuses it, and A alone is never believed (absences and confirmations included). Both up: the
 * full quorum, and `answered` names the partner (the program ends the acceptance). */
static void test_acceptance_bound(test_state *T) {
  mfx x;
  pruned_fx pf;
  ids k;
  gz_chain_tip tip;
  gz_tx_status st;
  gz_outspend o;
  ids_init(&k);
  pfx_open(&x, &pf);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  /* A down, B alone accepted (B answering = bit 1, A absent = bit 0) */
  x.fake[0].down = true;
  accept_flag = true;
  accept_want_answering = 2u;
  accept_want_absent = 1u;
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_CONFIRMED && rep->quorum_lowered);
  /* B down, A back, A lies (a confirmation, then "unspent"): told the opposite case, refused, waiting */
  x.fake[0].down = false;
  x.fake[1].down = true;
  fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/0", 200, "{\"spent\":false}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_NO_QUORUM);
  CHECK(!o.spent && rep->waiting && !rep->quorum_lowered);
  CHECK(accept_seen_answering == 1u && accept_seen_absent == 2u);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_NO_QUORUM);
  CHECK(tip.height == 0 && rep->waiting);
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_NO_QUORUM);
  CHECK(st.state == GZ_TX_UNKNOWN && rep->waiting);
  /* both up: the full quorum; `answered` names both (the partner is back) */
  x.fake[1].down = false;
  answered_seen = 0;
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  CHECK(answered_seen == 3u && !rep->quorum_lowered);
  mfx_close(&x);
}

static void to_hex(const uint8_t *b, size_t n, char *out) {
  static const char d[] = "0123456789abcdef";
  for (size_t i = 0; i < n; i++) {
    out[2 * i] = d[b[i] >> 4];
    out[2 * i + 1] = d[b[i] & 15];
  }
  out[2 * n] = 0;
}

/* The witness-less form of a segwit transaction (the same txid, nothing that authorises its inputs). */
static size_t strip_witness(const uint8_t *raw, size_t len, uint8_t *out) {
  /* one input, an empty scriptSig, three outputs: copy all but the marker, the flag and the witness */
  size_t off = 6, start;
  memcpy(out, raw, 4);
  start = off;
  off += 1 + 36 + 1 + 4; /* count, outpoint, empty scriptSig, sequence */
  size_t n_out = raw[off++];
  for (size_t i = 0; i < n_out; i++) off += 8 + 1 + raw[off + 8];
  memcpy(out + 4, raw + start, off - start);
  memcpy(out + 4 + (off - start), raw + len - 4, 4);
  return 4 + (off - start) + 4;
}

/* A minimal segwit transaction: one input prev:vout with `items` witness items, one output paying `spk`. */
static size_t build_tx(uint8_t *o, const uint8_t prev[GZ_HASH_LEN], uint32_t vout, const uint8_t *spk,
                       size_t spk_len, const uint8_t *const *items, const size_t *item_len, size_t items_n) {
  size_t p = 0;
  o[p++] = 2; o[p++] = 0; o[p++] = 0; o[p++] = 0;
  o[p++] = 0; o[p++] = 1; /* marker, flag */
  o[p++] = 1;
  memcpy(o + p, prev, GZ_HASH_LEN); p += GZ_HASH_LEN;
  o[p++] = (uint8_t)vout; o[p++] = (uint8_t)(vout >> 8); o[p++] = 0; o[p++] = 0;
  o[p++] = 0;                             /* empty scriptSig */
  o[p++] = 0xff; o[p++] = 0xff; o[p++] = 0xff; o[p++] = 0xff;
  o[p++] = 1;
  memset(o + p, 0, 8); o[p] = 0x10; p += 8;
  o[p++] = (uint8_t)spk_len;
  memcpy(o + p, spk, spk_len); p += spk_len;
  o[p++] = (uint8_t)items_n;
  for (size_t i = 0; i < items_n; i++) {
    o[p++] = (uint8_t)item_len[i];
    memcpy(o + p, items[i], item_len[i]); p += item_len[i];
  }
  memset(o + p, 0, 4); p += 4;
  return p;
}

/* Display order (reversed) hex of a txid, for the fake server's paths. */
static void txid_hex(const uint8_t id[GZ_HASH_LEN], char out[2 * GZ_HASH_LEN + 1]) {
  uint8_t r[GZ_HASH_LEN];
  for (size_t i = 0; i < GZ_HASH_LEN; i++) r[i] = id[GZ_HASH_LEN - 1 - i];
  to_hex(r, GZ_HASH_LEN, out);
}

/* Fix round 3 (High, Medium; D-chainwire-17, -18): a spend ONE source reports is reported in seen[] only once
 * its bytes and the spent transaction's (both fetched from that source) are the ones named and the verifier
 * accepts its signature against the spent output's real amount and script; never as `spent`. A source that
 * withholds either transaction, or a spender the verifier refuses, gives nothing; with no verifier nothing is
 * ever reported. Every distinct verified spender is kept: a liar's refused spender never takes the place of an
 * honest server's. */
static void test_lone_spender(test_state *T) {
  mfx x;
  pruned_fx pf;
  ids k;
  gz_outspend o;
  uint8_t raw[1024], bare[1024], prev[1024];
  char hex[2100], fhex[2 * GZ_HASH_LEN + 1];
  size_t n, nb, np;
  ids_init(&k);
  n = load_raw("tx_spender_hex.txt", raw, sizeof raw);
  np = load_raw("tx_a_hex.txt", prev, sizeof prev);
  verify_reset();

  /* the direct checks. Kills cw-seen-hash, cw-seen-input, cw-seen-prev-hash, cw-seen-null-verify, cw-seen-verify. */
  CHECK(gz_multi_spender_checks(raw, n, k.spender, 0, k.a, 0, prev, np, verify_cb, NULL));
  CHECK(verify_calls == 1 && verify_seen_vin == 0 && verify_seen_script_len == 22 && verify_seen_script[0] == 0x00 &&
        verify_seen_script[1] == 0x14 && verify_seen_amount != 0); /* TX_A's output 0, a P2WPKH */
  verify_calls = 0;
  CHECK(!gz_multi_spender_checks(raw, n, k.spender, 0, k.a, 0, NULL, 0, verify_cb, NULL)); /* prev withheld */
  CHECK(!gz_multi_spender_checks(raw, n, k.spender, 0, k.a, 0, prev, np, NULL, NULL));     /* no verifier */
  CHECK(!gz_multi_spender_checks(raw, n, k.b, 0, k.a, 0, prev, np, verify_cb, NULL));      /* named another txid */
  CHECK(!gz_multi_spender_checks(raw, n, k.spender, 0, k.a, 1, prev, np, verify_cb, NULL)); /* another output */
  CHECK(!gz_multi_spender_checks(raw, n, k.spender, 0, k.b, 0, prev, np, verify_cb, NULL)); /* another tx's output */
  CHECK(!gz_multi_spender_checks(raw, n, k.spender, 1, k.a, 0, prev, np, verify_cb, NULL)); /* no input 1 */
  CHECK(!gz_multi_spender_checks(raw, n, k.spender, 0, k.a, 0, raw, n, verify_cb, NULL));   /* "spent tx" not TX_A */
  CHECK(verify_calls == 0); /* none of those reached the verifier */
  verify_no = true;          /* the verifier refuses the signature: nothing */
  CHECK(!gz_multi_spender_checks(raw, n, k.spender, 0, k.a, 0, prev, np, verify_cb, NULL));
  CHECK(verify_calls == 1);
  verify_reset();
  nb = strip_witness(raw, n, bare);
  {
    uint8_t id[GZ_HASH_LEN];
    CHECK(gz_txid_from_raw(bare, nb, id) && memcmp(id, k.spender, GZ_HASH_LEN) == 0); /* the same txid */
  }
  {
    /* the amount and script given are the spent output's own, read from the spent transaction. Kills
     * cw-seen-amount. */
    uint8_t tr[34] = {0x51, 0x20, 1, 2, 3}, fund[256], spend[256], fid[GZ_HASH_LEN], sid[GZ_HASH_LEN];
    static const uint8_t sig[64] = {7};
    size_t fl = build_tx(fund, k.none, 1, tr, sizeof tr, (const uint8_t *const[]){sig}, (size_t[]){64}, 1);
    CHECK(gz_txid_from_raw(fund, fl, fid));
    size_t sl = build_tx(spend, fid, 0, tr, sizeof tr, (const uint8_t *const[]){sig}, (size_t[]){64}, 1);
    CHECK(gz_txid_from_raw(spend, sl, sid));
    CHECK(gz_multi_spender_checks(spend, sl, sid, 0, fid, 0, fund, fl, verify_cb, NULL));
    CHECK(verify_seen_amount == 0x10 && verify_seen_script_len == 34 && memcmp(verify_seen_script, tr, 34) == 0);
    verify_reset();
  }

  /* through the comparing backend: server one down, server two shows TX_A:0 spent by TX_SPENDER */
  pfx_open(&x, &pf);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);
  x.fake[0].down = true;
  fake_set_file(&x.fake[1], B1 "/tx/" TX_SPENDER "/hex", 200, "tx_spender_hex.txt");
  fake_set_file(&x.fake[1], B1 "/tx/" TX_A "/hex", 200, "tx_a_hex.txt");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_NO_QUORUM);
  CHECK(!o.spent && o.n_seen == 1 && memcmp(o.seen[0].txid, k.spender, GZ_HASH_LEN) == 0 && o.seen[0].vin == 0);
  CHECK(rep->waiting && rep->n_seen == 1 && rep->seen_server[0] == 1);
  /* the source withholds the spent transaction: nothing can be verified, nothing reported (the reviewers' bypass:
   * the shape checks of round 2 were skipped then). */
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/hex", 404, "Transaction not found");
  verify_calls = 0;
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_NO_QUORUM);
  CHECK(!o.spent && o.n_seen == 0 && rep->n_seen == 0 && verify_calls == 0);
  fake_set_file(&x.fake[1], B1 "/tx/" TX_A "/hex", 200, "tx_a_hex.txt");
  /* ... or the spender's own bytes */
  fake_set(&x.fake[1], false, B1 "/tx/" TX_SPENDER "/hex", 404, "Transaction not found");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_NO_QUORUM);
  CHECK(o.n_seen == 0 && verify_calls == 0);
  fake_set_file(&x.fake[1], B1 "/tx/" TX_SPENDER "/hex", 200, "tx_spender_hex.txt");
  /* the verifier refuses the signature (a made-up one): nothing */
  verify_no = true;
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_NO_QUORUM);
  CHECK(!o.spent && o.n_seen == 0 && rep->n_seen == 0 && verify_calls == 1);
  verify_reset();
  /* a false report: the spender's bytes are another transaction's */
  fake_set_file(&x.fake[1], B1 "/tx/" TX_SPENDER "/hex", 200, "tx_b_hex.txt");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_NO_QUORUM);
  CHECK(!o.spent && o.n_seen == 0);
  /* a false report: the same txid without a witness: the verifier is given it, refuses it in the real program
   * (program_spendver); here the point is only that it is asked */
  to_hex(bare, nb, hex);
  fake_set(&x.fake[1], false, B1 "/tx/" TX_SPENDER "/hex", 200, hex);
  verify_no = true;
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_NO_QUORUM);
  CHECK(o.n_seen == 0);
  verify_reset();
  /* a false report: it names a spender that does not spend this output */
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/outspend/0", 200,
           "{\"spent\":true,\"txid\":\"" TX_B "\",\"vin\":0,\"status\":{\"confirmed\":false}}");
  fake_set_file(&x.fake[1], B1 "/tx/" TX_B "/hex", 200, "tx_b_hex.txt");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_NO_QUORUM);
  CHECK(o.n_seen == 0 && verify_calls == 0);
  /* the lone server's spender in its mempool only: reported the same way (unconfirmed) */
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/outspend/0", 200,
           "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":0,\"status\":{\"confirmed\":false}}");
  fake_set_file(&x.fake[1], B1 "/tx/" TX_SPENDER "/hex", 200, "tx_spender_hex.txt");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_NO_QUORUM);
  CHECK(!o.spent && o.n_seen == 1);
  /* both up, server one says "unspent" (it hides the spend), server two shows it confirmed: a disagreement, as
   * ever, and the verified spender beside it. Kills cw-seen-disagree. */
  x.fake[0].down = false;
  fake_set_file(&x.fake[1], B1 "/tx/" TX_A "/outspend/0", 200, "tx_a_outspend_0.json");
  fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/0", 200, "{\"spent\":false}");
  gz_chain_result r = gz_chain_outspend(&x.multi, k.a, 0, &o);
  CHECK(r == GZ_CHAIN_DISAGREE || r == GZ_CHAIN_LAG);
  CHECK(!o.spent && o.n_seen == 1 && rep->seen_server[0] == 1);
  /* THE MEDIUM: both up; server one (first in order) lies with a made-up spender F of TX_A:0 in its mempool, server
   * two shows the real spender. F is refused by the verifier and takes no place: the real one is reported. With
   * both verified (two signed double-spends) both are reported, each once. Kills cw-seen-liar-first, cw-seen-first,
   * cw-seen-dup. */
  {
    uint8_t f[256], fid[GZ_HASH_LEN];
    static const uint8_t junk[64] = {0x5a, 0x5a};
    char url[200];
    size_t fl = build_tx(f, k.a, 0, (const uint8_t[34]){0x51, 0x20, 1}, 34, (const uint8_t *const[]){junk},
                         (size_t[]){64}, 1);
    CHECK(gz_txid_from_raw(f, fl, fid));
    txid_hex(fid, fhex);
    to_hex(f, fl, hex);
    snprintf(url, sizeof url, B0 "/tx/%s/hex", fhex);
    fake_set(&x.fake[0], false, url, 200, hex);
    fake_set_file(&x.fake[0], B0 "/tx/" TX_A "/hex", 200, "tx_a_hex.txt");
    snprintf(url, sizeof url, "{\"spent\":true,\"txid\":\"%s\",\"vin\":0,\"status\":{\"confirmed\":false}}", fhex);
    fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/0", 200, url);
    memcpy(verify_reject, fid, GZ_HASH_LEN);
    verify_calls = 0;
    r = gz_chain_outspend(&x.multi, k.a, 0, &o);
    CHECK(r == GZ_CHAIN_DISAGREE || r == GZ_CHAIN_LAG);
    CHECK(!o.spent && o.n_seen == 1 && memcmp(o.seen[0].txid, k.spender, GZ_HASH_LEN) == 0);
    CHECK(rep->n_seen == 1 && rep->seen_server[0] == 1 && verify_calls == 2);
    memset(verify_reject, 0, sizeof verify_reject);
    r = gz_chain_outspend(&x.multi, k.a, 0, &o);
    CHECK(!o.spent && o.n_seen == 2 && memcmp(o.seen[0].txid, fid, GZ_HASH_LEN) == 0 &&
          memcmp(o.seen[1].txid, k.spender, GZ_HASH_LEN) == 0 && rep->seen_server[0] == 0 && rep->seen_server[1] == 1);
    /* both servers name the same unconfirmed spender while differing otherwise: kept once */
    fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/0", 200,
             "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":0,\"status\":{\"confirmed\":false}}");
    fake_set_file(&x.fake[0], B0 "/tx/" TX_SPENDER "/hex", 200, "tx_spender_hex.txt");
    r = gz_chain_outspend(&x.multi, k.a, 0, &o);
    CHECK(!o.spent && o.n_seen == 1 && memcmp(o.seen[0].txid, k.spender, GZ_HASH_LEN) == 0);
  }
  /* both agree it is unspent: nothing */
  fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/0", 200, "{\"spent\":false}");
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/outspend/0", 200, "{\"spent\":false}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_OK);
  CHECK(!o.spent && o.n_seen == 0 && rep->n_seen == 0);
  /* both agree on the spend: a settled answer, nothing beside it */
  fake_set_file(&x.fake[0], B0 "/tx/" TX_A "/outspend/0", 200, "tx_a_outspend_0.json");
  fake_set_file(&x.fake[1], B1 "/tx/" TX_A "/outspend/0", 200, "tx_a_outspend_0.json");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_OK);
  CHECK(o.spent && o.n_seen == 0);
  mfx_close(&x);

  /* no verifier configured (mfx_open sets none): a lone spender is never reported (cw-seen-noverify, not listed:
   * the checks refuse a NULL verifier). */
  mfx_open(&x, 2);
  rep = gz_multi_last_report(&x.multi);
  fake_set(&x.fake[0], false, B0 "/tx/" TX_A "/outspend/0", 200, "{\"spent\":false}");
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/outspend/0", 200,
           "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":0,\"status\":{\"confirmed\":false}}");
  fake_set_file(&x.fake[1], B1 "/tx/" TX_SPENDER "/hex", 200, "tx_spender_hex.txt");
  fake_set_file(&x.fake[1], B1 "/tx/" TX_A "/hex", 200, "tx_a_hex.txt");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_OK);
  CHECK(!o.spent && o.unconfirmed_differs && o.n_seen == 0 && rep->n_seen == 0);
  mfx_close(&x);
}

/* A server that may be believed alone for an inclusion (the person's own node, chain_multi.h `alone`): with the
 * other operator absent, what it can stand behind stands, and no absence does. An Esplora or Electrum server
 * (GZ_MULTI_ALONE_NOTHING) alone is believed for nothing. */
static void test_alone_inclusion(test_state *T) {
  mfx x;
  pruned_fx pf;
  ids k;
  gz_chain_tip tip;
  gz_tx_status st;
  gz_outspend o;
  gz_chain_output outs[4];
  uint8_t raw[1024], h[GZ_HASH_LEN];
  size_t n;
  ids_init(&k);

  /* server two (the wrapper) is the own node; server one goes away */
  pfx_open2(&x, &pf, GZ_MULTI_ALONE_NOTHING, GZ_MULTI_ALONE_INCLUSION, true);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  CHECK(!rep->proved_alone);
  x.fake[0].down = true;
  /* inclusions: the tip and its blocks, a confirmation, a confirmed spend, a transaction's bytes.
   * Kills cw-alone-inclusion, cw-alone-mark. */
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  CHECK(tip.height == TIP_HEIGHT && rep->proved_alone && !rep->quorum_lowered && !rep->waiting);
  CHECK_RESULT(gz_chain_block_hash(&x.multi, 329438, h), GZ_CHAIN_OK);
  CHECK(memcmp(h, k.h38, GZ_HASH_LEN) == 0 && rep->proved_alone);
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_OK);
  CHECK(st.state == GZ_TX_CONFIRMED && st.height == 329438 && rep->proved_alone);
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_OK);
  CHECK(o.spent && o.confirmed && rep->proved_alone);
  CHECK_RESULT(gz_chain_raw_tx(&x.multi, k.a, raw, sizeof raw, &n), GZ_CHAIN_OK);
  /* absences: "not found", "unspent", "not confirmed", a list. Kills cw-alone-absence, cw-claim-tx, cw-claim-spend. */
  CHECK_RESULT(gz_chain_block_hash(&x.multi, 329440, h), GZ_CHAIN_NO_QUORUM);
  CHECK(rep->waiting && !rep->proved_alone);
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/outspend/0", 200, "{\"spent\":false}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_NO_QUORUM);
  CHECK(!o.spent && rep->waiting);
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/outspend/0", 200,
           "{\"spent\":true,\"txid\":\"" TX_SPENDER "\",\"vin\":0,\"status\":{\"confirmed\":false}}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_NO_QUORUM); /* unconfirmed */
  fake_set(&x.fake[1], false, B1 "/tx/" TX_A "/status", 200, "{\"confirmed\":false}");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_NO_QUORUM);
  CHECK(st.state == GZ_TX_UNKNOWN && rep->waiting);
  CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
               GZ_CHAIN_NO_QUORUM);
  mfx_close(&x);

  /* the other way round: the own node goes away, the Esplora server alone is believed for nothing */
  pfx_open2(&x, &pf, GZ_MULTI_ALONE_NOTHING, GZ_MULTI_ALONE_INCLUSION, true);
  rep = gz_multi_last_report(&x.multi);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
  pf.pruned = true; /* the node answers "needs another source" for old data */
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_NEEDS_OTHER_SOURCE);
  CHECK(rep->waiting && !rep->proved_alone);
  x.fake[1].down = true;
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_NO_QUORUM);
  CHECK(rep->waiting && !rep->proved_alone);
  mfx_close(&x);

  /* two answering, one of them not believed alone: compared as ever (both must agree) */
  pfx_open2(&x, &pf, GZ_MULTI_ALONE_INCLUSION, GZ_MULTI_ALONE_NOTHING, true);
  rep = gz_multi_last_report(&x.multi);
  pf.lies_conf = true;
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_DISAGREE);
  CHECK(!rep->proved_alone);
  mfx_close(&x);
}

static void test_one_down_of_three(test_state *T) {
  mfx x;
  ids k;
  gz_chain_tip tip;
  gz_tx_status st;
  gz_outspend o;
  gz_merkle_proof p;
  gz_fee_estimates f;
  gz_block_summary sum;
  gz_chain_output outs[4];
  gz_confirmation conf;
  uint8_t h[GZ_HASH_LEN], hdr[GZ_HEADER_LEN], raw[1024];
  size_t n;
  mfx_open(&x, 3);
  ids_init(&k);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);

  for (size_t down = 0; down < 3; down++) {
    x.fake[0].down = x.fake[1].down = x.fake[2].down = false;
    x.fake[down].down = true;
    CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
    CHECK(tip.height == TIP_HEIGHT);
    CHECK(rep->server_count == 3 && rep->answers[down].result == GZ_CHAIN_UNREACHABLE);
    CHECK_RESULT(gz_chain_block_hash(&x.multi, 329438, h), GZ_CHAIN_OK);
    CHECK_RESULT(gz_chain_block_header(&x.multi, 329438, hdr), GZ_CHAIN_OK);
    CHECK_RESULT(gz_chain_block_summary(&x.multi, 329438, &sum), GZ_CHAIN_OK);
    CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_OK);
    CHECK(st.state == GZ_TX_CONFIRMED && st.claimed_confirmations == 2);
    CHECK_RESULT(gz_chain_script_outputs(&x.multi, k.script, k.script_len, outs, 4, &n, NULL),
                 GZ_CHAIN_OK);
    CHECK(n == 1);
    CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_OK);
    CHECK(o.spent);
    CHECK_RESULT(gz_chain_raw_tx(&x.multi, k.a, raw, sizeof raw, &n), GZ_CHAIN_OK);
    CHECK(n == 244 && gz_txid_from_raw(raw, n, h) && memcmp(h, k.a, GZ_HASH_LEN) == 0);
    CHECK_RESULT(gz_chain_merkle_proof(&x.multi, k.a, &p), GZ_CHAIN_OK);
    CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_OK);
    CHECK_RESULT(gz_chain_confirm_tx(&x.multi, GZ_NET_SIGNET, k.a, 6, &conf), GZ_CHAIN_OK);
    CHECK(conf.checked_confirmations == 2);
  }
  /* two down of three: no answer */
  x.fake[0].down = true;
  x.fake[1].down = false;
  x.fake[2].down = true;
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_NO_QUORUM);
  mfx_close(&x);
}

static void test_three_servers_one_wrong(test_state *T) {
  mfx x;
  ids k;
  gz_tx_status st;
  gz_outspend o;
  mfx_open(&x, 3);
  ids_init(&k);
  /* a server sending rubbish counts as down: the other two still answer */
  fake_set(&x.fake[2], false, B2 "/tx/" TX_A "/status", 200, "<html>busy</html>");
  CHECK_RESULT(gz_chain_tx_status(&x.multi, k.a, &st), GZ_CHAIN_OK);
  CHECK(gz_multi_last_report(&x.multi)->answers[2].result == GZ_CHAIN_MALFORMED);
  /* a server giving a well-formed contradiction about a confirmed spend
   * withholds the answer, even though two others agree: there is no vote */
  fake_set(&x.fake[2], false, B2 "/tx/" TX_A "/outspend/0", 200, "{\"spent\":false}");
  CHECK_RESULT(gz_chain_outspend(&x.multi, k.a, 0, &o), GZ_CHAIN_DISAGREE);
  CHECK(!o.spent);
  mfx_close(&x);
}

/* ---- broadcast ---- */

static void test_broadcast(test_state *T) {
  mfx x;
  ids k;
  gz_broadcast_result br;
  gz_chain_tip tip;
  uint8_t raw[1024];
  mfx_open(&x, 3);
  ids_init(&k);
  size_t len = load_raw("tx_a_hex.txt", raw, sizeof raw);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);
  const char *refusal = "sendrawtransaction RPC error -26: min relay fee not met";
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);

  /* all accept; all were sent it */
  fake_set(&x.fake[0], true, B0 "/tx", 200, TX_A);
  fake_set(&x.fake[1], true, B1 "/tx", 200, TX_A);
  fake_set(&x.fake[2], true, B2 "/tx", 200, TX_A);
  CHECK_RESULT(gz_chain_broadcast(&x.multi, raw, len, &br), GZ_CHAIN_OK);
  CHECK(memcmp(br.txid, k.a, GZ_HASH_LEN) == 0);
  CHECK(fake_hits(&x.fake[0], true, B0 "/tx") == 1 && fake_hits(&x.fake[1], true, B1 "/tx") == 1 &&
        fake_hits(&x.fake[2], true, B2 "/tx") == 1);

  /* one accepts, one refuses, one is down: success, with each result kept */
  fake_set(&x.fake[0], true, B0 "/tx", 400, refusal);
  x.fake[2].down = true;
  CHECK_RESULT(gz_chain_broadcast(&x.multi, raw, len, &br), GZ_CHAIN_OK);
  CHECK(br.result == GZ_CHAIN_OK && memcmp(br.txid, k.a, GZ_HASH_LEN) == 0);
  CHECK(rep->call == GZ_CALL_BROADCAST && rep->verdict == GZ_CHAIN_OK);
  CHECK(rep->answers[0].result == GZ_CHAIN_REJECTED);
  CHECK(strcmp(rep->answers[0].u.broadcast.reason, refusal) == 0);
  CHECK(rep->answers[1].result == GZ_CHAIN_OK);
  CHECK(rep->answers[2].result == GZ_CHAIN_UNREACHABLE);

  /* none accepts, one refuses: refused, with the reason */
  fake_set(&x.fake[1], true, B1 "/tx", 200, TX_B); /* "accepts" something else: malformed */
  CHECK_RESULT(gz_chain_broadcast(&x.multi, raw, len, &br), GZ_CHAIN_REJECTED);
  CHECK(strcmp(br.reason, refusal) == 0 && br.server_status == 400);
  CHECK(rep->answers[1].result == GZ_CHAIN_MALFORMED);

  /* a server that already has the transaction counts as having taken it */
  char *known = test_read_data("post_known_blockstream.txt", NULL);
  fake_set(&x.fake[1], true, B1 "/tx", 400, known);
  free(known);
  CHECK_RESULT(gz_chain_broadcast(&x.multi, raw, len, &br), GZ_CHAIN_OK);
  CHECK(br.already_known && memcmp(br.txid, k.a, GZ_HASH_LEN) == 0);

  /* nobody reachable */
  x.fake[0].down = x.fake[1].down = true;
  CHECK_RESULT(gz_chain_broadcast(&x.multi, raw, len, &br), GZ_CHAIN_UNREACHABLE);

  /* not a transaction: nothing is sent to anyone */
  x.fake[0].down = x.fake[1].down = x.fake[2].down = false;
  unsigned before = x.fake[0].requests + x.fake[1].requests + x.fake[2].requests;
  CHECK_RESULT(gz_chain_broadcast(&x.multi, raw, len - 3, &br), GZ_CHAIN_INVALID_ARG);
  CHECK(x.fake[0].requests + x.fake[1].requests + x.fake[2].requests == before);
  mfx_close(&x);
}

/* ---- packages ---- */

/* as the real servers' electrs writes Core's answer: every key, absent
 * ones null (D-pkgfix-1) */
#define PKG_OK(id)                                                                              \
  "\"" id "\":{\"txid\":\"" id "\",\"other-wtxid\":null,\"vsize\":61,\"fees\":{\"base\":2.4e-6," \
  "\"effective-feerate\":null,\"effective-includes\":null},\"error\":null}"
#define PKG_ERR(id, why)                                                                       \
  "\"" id "\":{\"txid\":\"" id "\",\"other-wtxid\":null,\"vsize\":null,\"fees\":null,\"error\":\"" why \
  "\"}"
#define PKG_ANSWER(msg, entries) \
  "{\"package_msg\":\"" msg "\",\"tx-results\":{" entries "},\"replaced-transactions\":[]}"
#define PKG_SUCCESS PKG_ANSWER("success", PKG_OK(TX_A) "," PKG_OK(TX_SPENDER))
#define PKG_FAILED(why_parent)                                                 \
  PKG_ANSWER("transaction failed", PKG_ERR(TX_A, why_parent) "," PKG_ERR(TX_SPENDER, \
                                                                         "package-not-validated"))

/* Sent to both servers; each server's whole result is in the report, and
 * the two may disagree. */
static void test_package_to_every_server(test_state *T) {
  mfx x;
  ids k;
  gz_package_result pr;
  gz_chain_tip tip;
  uint8_t parent[1024], child[1024], spender[GZ_HASH_LEN];
  mfx_open(&x, 2);
  ids_init(&k);
  test_hash(TX_SPENDER, spender);
  size_t plen = load_raw("tx_a_hex.txt", parent, sizeof parent);
  size_t clen = load_raw("tx_spender_hex.txt", child, sizeof child);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);
  CHECK_RESULT(gz_chain_tip_get(&x.multi, &tip), GZ_CHAIN_OK);
#define SEND() gz_chain_broadcast_package(&x.multi, parent, plen, child, clen, &pr)

  /* both accept: each was sent it once */
  fake_set(&x.fake[0], true, B0 "/txs/package", 200, PKG_SUCCESS);
  fake_set(&x.fake[1], true, B1 "/txs/package", 200, PKG_SUCCESS);
  CHECK_RESULT(SEND(), GZ_CHAIN_OK);
  CHECK(fake_hits(&x.fake[0], true, B0 "/txs/package") == 1);
  CHECK(fake_hits(&x.fake[1], true, B1 "/txs/package") == 1);
  CHECK(rep->call == GZ_CALL_BROADCAST && rep->package && rep->verdict == GZ_CHAIN_OK);
  for (size_t i = 0; i < 2; i++) {
    const gz_package_result *s = &rep->answers[i].package;
    CHECK(rep->answers[i].result == GZ_CHAIN_OK && s->result == GZ_CHAIN_OK);
    CHECK(s->parent.result == GZ_CHAIN_OK && memcmp(s->parent.txid, k.a, GZ_HASH_LEN) == 0);
    CHECK(s->child.result == GZ_CHAIN_OK && memcmp(s->child.txid, spender, GZ_HASH_LEN) == 0);
  }

  /* the servers disagree: one takes it, one refuses it. Taken by one is
   * success, as for a single transaction, and the refusal is kept with its
   * words for each transaction */
  fake_set(&x.fake[1], true, B1 "/txs/package", 200, PKG_FAILED("min relay fee not met, 0 < 61"));
  CHECK_RESULT(SEND(), GZ_CHAIN_OK);
  CHECK(pr.parent.result == GZ_CHAIN_OK && pr.child.result == GZ_CHAIN_OK);
  CHECK(rep->answers[0].result == GZ_CHAIN_OK && rep->answers[0].package.result == GZ_CHAIN_OK);
  CHECK(rep->answers[1].result == GZ_CHAIN_REJECTED);
  CHECK(rep->answers[1].package.result == GZ_CHAIN_REJECTED);
  CHECK(rep->answers[1].package.server_status == 200);
  CHECK(strcmp(rep->answers[1].package.reason, "transaction failed") == 0);
  CHECK(strcmp(rep->answers[1].package.parent.reason, "min relay fee not met, 0 < 61") == 0);
  CHECK(strcmp(rep->answers[1].package.child.reason, "package-not-validated") == 0);
  /* the single-transaction view of the report still holds the child's */
  CHECK(rep->answers[1].u.broadcast.result == GZ_CHAIN_REJECTED);
  CHECK(strcmp(rep->answers[1].u.broadcast.reason, "package-not-validated") == 0);

  /* the same the other way round: the first server's refusal does not hide
   * the second's acceptance */
  fake_set(&x.fake[0], true, B0 "/txs/package", 400, "package topology disallowed");
  fake_set(&x.fake[1], true, B1 "/txs/package", 200, PKG_SUCCESS);
  CHECK_RESULT(SEND(), GZ_CHAIN_OK);
  CHECK(rep->answers[0].package.result == GZ_CHAIN_REJECTED);
  CHECK(strcmp(rep->answers[0].package.reason, "package topology disallowed") == 0);
  CHECK(rep->answers[1].package.result == GZ_CHAIN_OK);

  /* both refuse, for different reasons: refused, each reason kept */
  fake_set(&x.fake[1], true, B1 "/txs/package", 200, PKG_FAILED("mempool full"));
  CHECK_RESULT(SEND(), GZ_CHAIN_REJECTED);
  CHECK(strcmp(pr.reason, "package topology disallowed") == 0);
  CHECK(strcmp(rep->answers[0].package.reason, "package topology disallowed") == 0);
  CHECK(strcmp(rep->answers[1].package.parent.reason, "mempool full") == 0);

  /* one has no endpoint, the other takes it: success, and the first is
   * reported as having none */
  fake_set(&x.fake[0], true, B0 "/txs/package", 404, "Not Found");
  fake_set(&x.fake[0], true, B0 "/v1/txs/package", 404, "Not Found");
  fake_set(&x.fake[1], true, B1 "/txs/package", 200, PKG_SUCCESS);
  CHECK_RESULT(SEND(), GZ_CHAIN_OK);
  CHECK(rep->answers[0].result == GZ_CHAIN_UNSUPPORTED);
  CHECK(rep->answers[0].package.result == GZ_CHAIN_UNSUPPORTED);
  CHECK(rep->answers[0].package.server_status == 404);
  CHECK(rep->answers[1].package.result == GZ_CHAIN_OK);

  /* one has no endpoint, the other refuses: the refusal */
  fake_set(&x.fake[1], true, B1 "/txs/package", 200, PKG_FAILED("min relay fee not met, 0 < 61"));
  CHECK_RESULT(SEND(), GZ_CHAIN_REJECTED);
  CHECK(strcmp(pr.parent.reason, "min relay fee not met, 0 < 61") == 0);

  /* neither has an endpoint: unsupported, never mistaken for "down" */
  fake_set(&x.fake[1], true, B1 "/txs/package", 405, "");
  fake_set(&x.fake[1], true, B1 "/v1/txs/package", 404, "");
  CHECK_RESULT(SEND(), GZ_CHAIN_UNSUPPORTED);
  CHECK(pr.parent.result == GZ_CHAIN_UNSUPPORTED && pr.child.result == GZ_CHAIN_UNSUPPORTED);
  CHECK(rep->answers[0].package.result == GZ_CHAIN_UNSUPPORTED);
  CHECK(rep->answers[1].package.result == GZ_CHAIN_UNSUPPORTED);

  /* one has no endpoint, the other is down: down, not "unsupported" */
  x.fake[1].down = true;
  CHECK_RESULT(SEND(), GZ_CHAIN_UNREACHABLE);
  CHECK(rep->answers[1].package.result == GZ_CHAIN_UNREACHABLE);
  x.fake[1].down = false;

  /* a malformed answer from one, success from the other: success, and the
   * malformed answer is reported as such */
  fake_set(&x.fake[0], true, B0 "/txs/package", 200, PKG_ANSWER("success", PKG_OK(TX_A)));
  fake_set(&x.fake[1], true, B1 "/txs/package", 200, PKG_SUCCESS);
  CHECK_RESULT(SEND(), GZ_CHAIN_OK);
  CHECK(rep->answers[0].result == GZ_CHAIN_MALFORMED);
  CHECK(rep->answers[0].package.result == GZ_CHAIN_MALFORMED);
  CHECK(rep->answers[1].package.result == GZ_CHAIN_OK);

  /* an oversized answer from one, a refusal from the other: the refusal */
  static char huge[20000];
  memset(huge, 'A', sizeof huge - 1);
  huge[sizeof huge - 1] = '\0';
  fake_set(&x.fake[0], true, B0 "/txs/package", 400, huge);
  fake_set(&x.fake[1], true, B1 "/txs/package", 400, "package topology disallowed");
  CHECK_RESULT(SEND(), GZ_CHAIN_REJECTED);
  CHECK(rep->answers[0].package.result == GZ_CHAIN_TOO_LARGE);

  /* a single-transaction broadcast afterwards is not reported as a package */
  fake_set(&x.fake[0], true, B0 "/tx", 200, TX_A);
  fake_set(&x.fake[1], true, B1 "/tx", 200, TX_A);
  gz_broadcast_result br;
  CHECK_RESULT(gz_chain_broadcast(&x.multi, parent, plen, &br), GZ_CHAIN_OK);
  CHECK(rep->call == GZ_CALL_BROADCAST && !rep->package);
#undef SEND
  mfx_close(&x);
}

/* Says it took the package, with the child under another txid. */
static gz_chain_result wrong_package_child(void *ctx, const uint8_t *parent, size_t parent_len,
                                           const uint8_t *child, size_t child_len,
                                           gz_package_result *out) {
  (void)child;
  (void)child_len;
  ((stub *)ctx)->broadcasts++;
  memset(out, 0, sizeof *out);
  if (!gz_txid_from_raw(parent, parent_len, out->parent.txid)) return GZ_CHAIN_INVALID_ARG;
  test_hash(TX_B, out->child.txid);
  out->result = out->parent.result = out->child.result = GZ_CHAIN_OK;
  return GZ_CHAIN_OK;
}

/* Says it took the package, with the parent under another txid. */
static gz_chain_result wrong_package_parent(void *ctx, const uint8_t *parent, size_t parent_len,
                                            const uint8_t *child, size_t child_len,
                                            gz_package_result *out) {
  (void)parent;
  (void)parent_len;
  ((stub *)ctx)->broadcasts++;
  memset(out, 0, sizeof *out);
  if (!gz_txid_from_raw(child, child_len, out->child.txid)) return GZ_CHAIN_INVALID_ARG;
  test_hash(TX_B, out->parent.txid);
  out->result = out->parent.result = out->child.result = GZ_CHAIN_OK;
  return GZ_CHAIN_OK;
}

/* A backend that "takes" a package under other txids has not taken it: its
 * answer is malformed, as for a single transaction (review L2 of #109). */
static void test_package_backend_not_taken_at_its_word(test_state *T) {
  mfx x;
  gz_multi_config mc;
  gz_chain m;
  gz_chain_ops ops;
  stub st = {0};
  gz_package_result pr;
  uint8_t parent[1024], child[1024];
  mfx_open(&x, 2);
  size_t plen = load_raw("tx_a_hex.txt", parent, sizeof parent);
  size_t clen = load_raw("tx_spender_hex.txt", child, sizeof child);
  gz_multi_config_default(&mc, GZ_NET_SIGNET);
  mc.now_ms = test_clock;
  memset(&ops, 0, sizeof ops);
  ops.block_hash = stub_block_hash;
  /* an honest server that refuses it, and a backend that lies */
  fake_set(&x.fake[0], true, B0 "/txs/package", 400, "package topology disallowed");
  gz_chain two[2] = {x.server[0], {&st, &ops}};
  CHECK_RESULT(gz_multi_create(&mc, two, 2, &m), GZ_CHAIN_OK);
  const gz_multi_report *rep = gz_multi_last_report(&m);
  ops.broadcast_package = wrong_package_child;
  CHECK_RESULT(gz_chain_broadcast_package(&m, parent, plen, child, clen, &pr), GZ_CHAIN_REJECTED);
  CHECK(st.broadcasts == 1);
  CHECK(rep->answers[1].result == GZ_CHAIN_MALFORMED);
  CHECK(rep->answers[1].package.result == GZ_CHAIN_MALFORMED);
  CHECK(rep->answers[1].u.broadcast.result == GZ_CHAIN_MALFORMED);
  ops.broadcast_package = wrong_package_parent;
  CHECK_RESULT(gz_chain_broadcast_package(&m, parent, plen, child, clen, &pr), GZ_CHAIN_REJECTED);
  CHECK(rep->answers[1].result == GZ_CHAIN_MALFORMED);
  CHECK(rep->answers[1].package.result == GZ_CHAIN_MALFORMED);
  /* the honest server down: nothing was taken */
  x.fake[0].down = true;
  CHECK_RESULT(gz_chain_broadcast_package(&m, parent, plen, child, clen, &pr), GZ_CHAIN_UNREACHABLE);
  CHECK(pr.result != GZ_CHAIN_OK);
  x.fake[0].down = false;
  gz_chain_destroy(&m);
  mfx_close(&x);
}

/* ---- fees ---- */

static void test_fee_rule(test_state *T) {
  mfx x;
  gz_fee_estimates f;
  gz_fee_choice choice;
  mfx_open(&x, 2);
  const gz_multi_report *rep = gz_multi_last_report(&x.multi);

  /* Every target listed; for each, the LOWER rate of the servers answering
   * for it. A server answers for a target with its estimate for the
   * highest target it lists not above it: for 144, server two's 6-block
   * rate; for 1008, server one's 144-block rate. */
  fake_set(&x.fake[0], false, B0 "/fee-estimates", 200, "{\"1\":5.5,\"6\":2,\"144\":1}");
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, "{\"1\":4,\"6\":3.25,\"1008\":1}");
  CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_OK);
  CHECK(f.count == 4);
  CHECK(f.entries[0].target == 1 && f.entries[0].sat_per_kvb == 4000);
  CHECK(f.entries[1].target == 6 && f.entries[1].sat_per_kvb == 2000);
  CHECK(f.entries[2].target == 144 && f.entries[2].sat_per_kvb == 1000);
  CHECK(f.entries[3].target == 1008 && f.entries[3].sat_per_kvb == 1000);
  /* a target only one server can answer for is left out */
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, "{\"6\":3.25}");
  CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_OK);
  CHECK(f.count == 2 && f.entries[0].target == 6 && f.entries[1].target == 144);
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, "{\"1\":4,\"6\":3.25,\"1008\":1}");
  CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_OK);
  CHECK(rep->answers[0].u.fees.count == 3 && rep->answers[1].u.fees.entries[0].sat_per_kvb == 4000);

  /* The reviewer's case: one server at 0.1 sat/vB, one at 2000. No single
   * server sets the rate: this is a disagreement, not "2000". */
  fake_set(&x.fake[0], false, B0 "/fee-estimates", 200, "{\"1\":0.1,\"6\":0.1}");
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, "{\"1\":2000,\"6\":2000}");
  CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_DISAGREE);
  CHECK(f.count == 0);
  CHECK(rep->answers[0].result == GZ_CHAIN_OK && rep->answers[1].result == GZ_CHAIN_OK);
  /* and no rate comes out of it on mainnet rules */
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.multi, GZ_NET_MAINNET, 6, 200000, &choice),
               GZ_CHAIN_DISAGREE);
  CHECK(choice.sat_per_kvb == 0);
  /* while on a test network the fixed rate is used and nobody is asked */
  unsigned before = x.fake[0].requests + x.fake[1].requests;
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.multi, GZ_NET_SIGNET, 6, 200000, &choice), GZ_CHAIN_OK);
  CHECK(choice.sat_per_kvb == 100 && choice.source == GZ_FEE_FROM_TEST_DEFAULT);
  CHECK(x.fake[0].requests + x.fake[1].requests == before);

  /* the recorded signet answers of the two operators (1 against 10 sat/vB
   * for the next block) are too far apart as well */
  fake_set_file(&x.fake[0], B0 "/fee-estimates", 203, "fee_estimates_mempool.json");
  fake_set_file(&x.fake[1], B1 "/fee-estimates", 200, "fee_estimates_blockstream.json");
  CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_DISAGREE);

  /* the edge of the rule: factor 3 plus 1 sat/vB of slack */
  fake_set(&x.fake[0], false, B0 "/fee-estimates", 200, "{\"1\":10}");
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, "{\"1\":31}"); /* = 3 * 10 + 1 */
  CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_OK);
  CHECK(f.entries[0].sat_per_kvb == 10000);
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, "{\"1\":31.001}");
  CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_DISAGREE);
  /* small rates: within the slack whatever the ratio */
  fake_set(&x.fake[0], false, B0 "/fee-estimates", 200, "{\"1\":0.1}");
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, "{\"1\":1}");
  CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_OK);
  CHECK(f.entries[0].sat_per_kvb == 100);

  /* servers that agree on a high rate: cut at the ceiling (200 sat/vB) */
  fake_set(&x.fake[0], false, B0 "/fee-estimates", 200, "{\"1\":900}");
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, "{\"1\":950}");
  CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_OK);
  CHECK(f.entries[0].sat_per_kvb == 200000);
  CHECK_RESULT(gz_chain_choose_fee_rate(&x.multi, GZ_NET_MAINNET, 1, 50000, &choice), GZ_CHAIN_OK);
  CHECK(choice.sat_per_kvb == 50000 && choice.capped); /* the caller's own, lower ceiling */

  /* one server down: no estimate from a single operator */
  x.fake[1].down = true;
  CHECK_RESULT(gz_chain_fee_estimates(&x.multi, &f), GZ_CHAIN_NO_QUORUM);
  mfx_close(&x);

  /* the caller's ceiling and the rule's numbers are checked at creation */
  mfx_open(&x, 2);
  gz_multi_config mc;
  gz_chain m;
  gz_multi_config_default(&mc, GZ_NET_SIGNET);
  mc.now_ms = test_clock;
  CHECK(mc.fee_ceiling_sat_per_kvb == 200000 && mc.fee_disagree_factor == 3);
  mc.fee_ceiling_sat_per_kvb = 0;
  CHECK_RESULT(gz_multi_create(&mc, x.server, 2, &m), GZ_CHAIN_INVALID_ARG);
  mc.fee_ceiling_sat_per_kvb = GZ_FEE_MAX_SAT_PER_KVB + 1;
  CHECK_RESULT(gz_multi_create(&mc, x.server, 2, &m), GZ_CHAIN_INVALID_ARG);
  mc.fee_ceiling_sat_per_kvb = 2000;
  mc.fee_disagree_factor = 0;
  CHECK_RESULT(gz_multi_create(&mc, x.server, 2, &m), GZ_CHAIN_INVALID_ARG);
  mc.fee_disagree_factor = 1;
  mc.fee_disagree_slack_sat_per_kvb = 0;
  CHECK_RESULT(gz_multi_create(&mc, x.server, 2, &m), GZ_CHAIN_OK);
  /* a caller-chosen ceiling of 2 sat/vB, and the strictest rule: equal or nothing */
  fake_set(&x.fake[0], false, B0 "/fee-estimates", 200, "{\"1\":7}");
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, "{\"1\":7}");
  CHECK_RESULT(gz_chain_fee_estimates(&m, &f), GZ_CHAIN_OK);
  CHECK(f.entries[0].sat_per_kvb == 2000);
  fake_set(&x.fake[1], false, B1 "/fee-estimates", 200, "{\"1\":7.001}");
  CHECK_RESULT(gz_chain_fee_estimates(&m, &f), GZ_CHAIN_DISAGREE);
  gz_chain_destroy(&m);
  mfx_close(&x);
}

/* ---- creation ---- */

static void test_create_and_single_server(test_state *T) {
  mfx x;
  ids k;
  gz_multi_config mc;
  gz_chain m;
  gz_tx_status st;
  mfx_open(&x, 2);
  ids_init(&k);
  gz_multi_config_default(&mc, GZ_NET_SIGNET);
  mc.now_ms = test_clock;
  CHECK(mc.quorum == 2 && mc.tip_slack == GZ_MULTI_LAG_MAX_BLOCKS && mc.network == GZ_NET_SIGNET);
  CHECK_RESULT(gz_multi_create(&mc, x.server, 0, &m), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(gz_multi_create(&mc, NULL, 2, &m), GZ_CHAIN_INVALID_ARG);
  mc.quorum = 1; /* an "agreement" of one server is refused outright */
  CHECK_RESULT(gz_multi_create(&mc, x.server, 2, &m), GZ_CHAIN_INVALID_ARG);
  CHECK(m.ctx == NULL);
  mc.quorum = 2;
  mc.tip_slack = GZ_MULTI_LAG_MAX_BLOCKS + 1; /* "the same chain" has a bound */
  CHECK_RESULT(gz_multi_create(&mc, x.server, 2, &m), GZ_CHAIN_INVALID_ARG);
  mc.tip_slack = GZ_MULTI_LAG_MAX_BLOCKS;
  mc.now_ms = NULL; /* lag must be timed */
  CHECK_RESULT(gz_multi_create(&mc, x.server, 2, &m), GZ_CHAIN_INVALID_ARG);
  mc.now_ms = test_clock;
  gz_chain empty[2] = {{NULL, NULL}, {NULL, NULL}};
  CHECK_RESULT(gz_multi_create(&mc, empty, 2, &m), GZ_CHAIN_INVALID_ARG);

  /* more servers than the backend has room for: nine real, distinct ones */
  fake_http fake;
  gz_chain nine[GZ_MULTI_MAX_SERVERS + 1];
  fake_init(&fake);
  for (int i = 0; i <= GZ_MULTI_MAX_SERVERS; i++) {
    char url[64];
    snprintf(url, sizeof url, "https://host%d.test/api", i);
    nine[i] = make_server(&fake, url, NULL);
  }
  CHECK_RESULT(gz_multi_create(&mc, nine, GZ_MULTI_MAX_SERVERS + 1, &m), GZ_CHAIN_INVALID_ARG);
  CHECK(m.ctx == NULL);
  CHECK_RESULT(gz_multi_create(&mc, nine, GZ_MULTI_MAX_SERVERS, &m), GZ_CHAIN_OK);
  CHECK(gz_multi_operator_count(&m) == GZ_MULTI_MAX_SERVERS);
  gz_chain_destroy(&m);
  for (int i = 0; i <= GZ_MULTI_MAX_SERVERS; i++) gz_chain_destroy(&nine[i]);
  fake_free(&fake);

  /* one server only: allowed so its answer can be shown, never returned */
  CHECK_RESULT(gz_multi_create(&mc, x.server, 1, &m), GZ_CHAIN_OK);
  CHECK(gz_multi_operator_count(&m) == 1);
  CHECK_RESULT(gz_chain_tx_status(&m, k.a, &st), GZ_CHAIN_NO_QUORUM);
  CHECK(st.state == GZ_TX_UNKNOWN);
  CHECK(gz_multi_last_report(&m)->server_count == 1);
  CHECK(gz_multi_last_report(&m)->answers[0].u.tx_status.state == GZ_TX_CONFIRMED);
  gz_chain_destroy(&m);
  CHECK(gz_multi_last_report(&m) == NULL);

  /* a quorum of three over three servers needs all three */
  mfx_close(&x);
  mfx_open(&x, 3);
  mc.quorum = 3;
  CHECK_RESULT(gz_multi_create(&mc, x.server, 3, &m), GZ_CHAIN_OK);
  CHECK_RESULT(gz_chain_tx_status(&m, k.a, &st), GZ_CHAIN_OK);
  x.fake[2].down = true;
  CHECK_RESULT(gz_chain_tx_status(&m, k.a, &st), GZ_CHAIN_NO_QUORUM);
  gz_chain_destroy(&m);
  mfx_close(&x);
}

int main(void) {
  test_state state = {0, 0, 0}, *T = &state;
  RUN(test_two_servers_agree_on_everything);
  RUN(test_duplicate_servers_refused);
  RUN(test_one_operator_is_not_two);
  RUN(test_wrong_network_server_never_counts);
  RUN(test_tip_rule);
  RUN(test_disagree_block_hash_and_header);
  RUN(test_disagree_tx_status);
  RUN(test_lag_is_not_disagreement);
  RUN(test_lag_needs_the_item_above_the_lower_tip);
  RUN(test_lag_for_output_lists);
  RUN(test_lag_has_limits);
  RUN(test_confirmation_counts_to_the_agreed_tip);
  RUN(test_fee_targets_left_out);
  RUN(test_one_host_two_spellings);
  RUN(test_described_hosts_are_normalised);
  RUN(test_output_list_flag);
  RUN(test_unconfirmed_differences_do_not_blank_the_view);
  RUN(test_lying_server_omits_a_spend);
  RUN(test_disagree_script_outputs);
  RUN(test_disagree_raw_tx_and_proof);
  RUN(test_backends_are_not_taken_at_their_word);
  RUN(test_lying_server_invents_a_confirmation);
  RUN(test_invented_tip_does_not_raise_confirmations);
  RUN(test_one_down_of_two);
  RUN(test_absent_source);
  RUN(test_acceptance_bound);
  RUN(test_lone_spender);
  RUN(test_alone_inclusion);
  RUN(test_script_history_compared);
  RUN(test_one_down_of_three);
  RUN(test_three_servers_one_wrong);
  RUN(test_broadcast);
  RUN(test_package_to_every_server);
  RUN(test_package_backend_not_taken_at_its_word);
  RUN(test_fee_rule);
  RUN(test_create_and_single_server);
  TEST_MAIN_END("test_multi");
}

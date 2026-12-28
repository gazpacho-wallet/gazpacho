/* See fairsim.h. */
#include "fairsim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/chain_electrum.h"
#include "gazpacho/chain_ownnode.h"

#define TX_MAX 100
#define TIPS_MAX 4096
#define LATENCY 100u
#define SLOW_MS 14000u
#define SLOWEST_MS 19500u /* the time limit is 20 s */
#define PACE_MS 2000u /* the program's pace of a public server */
#define BLOCK_MS 600000u
#define WARM_MS (2u * FS_HOUR)

typedef struct tx {
  uint8_t raw[TX_MAX], id[GZ_HASH_LEN];
  size_t len;
} tx;

static struct {
  fs_opts o;
  fs_result *r;
  gz_watch *e;
  uint64_t now;
  uint8_t hdr[TIPS_MAX][GZ_HEADER_LEN], id[TIPS_MAX][GZ_HASH_LEN];
  uint32_t top;
  tx prev[FS_MAX_WATCHES], spender, answer;
  bool armed, due, spent, told, flip;
  uint64_t spent_at, last_ask[FS_MAX_WATCHES], bad_ask[FS_MAX_WATCHES], tip_at, last_req[2], next_id;
  uint32_t spent_height, burst_top;
} S;

const char *fs_mode_name(int mode) {
  static const char *const n[] = {"ok", "429", "503", "14 s", "hang", "garbage", "refuse", "hang and answer", "19.5 s", "glitch"};
  return n[mode];
}

static void die(const char *why) {
  fprintf(stderr, "fairsim: %s\n", why);
  exit(2);
}

/* ---- the chain ----------------------------------------------------------- */

static void mine(void) {
  static const uint8_t genesis[GZ_HEADER_LEN] = {
      1,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,
      0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,
      0,    0,    0,    0,    0x3b, 0xa3, 0xed, 0xfd, 0x7a, 0x7b, 0x12, 0xb2, 0x7a, 0xc7, 0x2c, 0x3e,
      0x67, 0x76, 0x8f, 0x61, 0x7f, 0xc8, 0x1b, 0xc3, 0x88, 0x8a, 0x51, 0x32, 0x3a, 0x9f, 0xb8, 0xaa,
      0x4b, 0x1e, 0x5e, 0x4a, 0xda, 0xe5, 0x49, 0x4d, 0xff, 0xff, 0x7f, 0x20, 0x02, 0,    0,    0};
  uint32_t h = S.top + 1;
  if (S.last_req[0] == 0 && S.top == 0 && S.id[0][0] == 0) {
    memcpy(S.hdr[0], genesis, GZ_HEADER_LEN);
    gz_header_hash(genesis, S.id[0]);
  }
  if (h >= TIPS_MAX) die("chain too long");
  uint8_t *p = S.hdr[h];
  memset(p, 0, GZ_HEADER_LEN);
  p[3] = 0x20;
  memcpy(p + 4, S.id[h - 1], GZ_HASH_LEN);
  memcpy(p + 36, &h, 4);
  memcpy(p + 72, "\xff\xff\x7f\x20", 4);
  for (uint32_t n = 0;; n++) {
    memcpy(p + 76, &n, 4);
    if (gz_header_check_pow(p, GZ_NET_REGTEST) == GZ_POW_OK) break;
  }
  gz_header_hash(p, S.id[h]);
  S.top = h;
}

static void advance(uint64_t ms) {
  uint64_t before = S.now / BLOCK_MS;
  S.now += ms;
  for (uint64_t k = S.now / BLOCK_MS; before < k; before++) mine();
}

static void tx_make(tx *t, const uint8_t from[GZ_HASH_LEN], uint32_t amount) {
  static const uint8_t tail[] = {0, 0, 0, 0, 0, 0xff, 0xff, 0xff, 0xff, 1};
  size_t n = 0;
  memset(t, 0, sizeof *t);
  t->raw[0] = 2;
  t->raw[4] = 1;
  n = 5;
  memcpy(t->raw + n, from, GZ_HASH_LEN);
  n += GZ_HASH_LEN;
  memcpy(t->raw + n, tail, sizeof tail);
  n += sizeof tail;
  memcpy(t->raw + n, &amount, 4);
  n += 8;
  t->raw[n++] = 1;
  t->raw[n++] = 0x51;
  t->len = n + 4;
  if (!gz_txid_from_raw(t->raw, t->len, t->id)) die("not a transaction");
}

static uint64_t clock_now(void *ctx) {
  (void)ctx;
  return S.now;
}
static void clock_sleep(void *ctx, uint32_t ms) {
  (void)ctx;
  advance(ms);
}

/* ---- the servers --------------------------------------------------------- */

static const tx *tx_by_hex(const char *hex) {
  uint8_t id[GZ_HASH_LEN];
  if (!gz_hash_from_hex(hex, 2 * GZ_HASH_LEN, id)) return NULL;
  for (size_t i = 0; i < S.o.watches; i++)
    if (memcmp(S.prev[i].id, id, GZ_HASH_LEN) == 0) return &S.prev[i];
  return S.spent && memcmp(S.spender.id, id, GZ_HASH_LEN) == 0 ? &S.spender : NULL;
}

static void put_hex(const uint8_t *b, size_t n, char *out) {
  for (size_t i = 0; i < n; i++) sprintf(out + 2 * i, "%02x", b[i]);
}

static bool watch_0(const char *path) { return strncmp(path, "/tx/", 4) == 0 && tx_by_hex(path + 4) == &S.prev[0]; }

/* The honest answer of either server. */
static long honest(bool good, const gz_http_request *q, const char *path, char *out) {
  char hex[2 * GZ_HASH_LEN + 1];
  const tx *t;
  out[0] = 0;
  if (q->post) {
    uint8_t raw[TX_MAX], id[GZ_HASH_LEN];
    size_t n = 0;
    if (!gz_hex_decode((const char *)q->body, q->body_len, raw, sizeof raw, &n) || !gz_txid_from_raw(raw, n, id))
      die("a body that is no transaction");
    if (memcmp(id, S.answer.id, GZ_HASH_LEN) == 0) {
      if (good && !S.r->answered) {
        S.r->answered = true;
        S.r->answered_ms = S.now - S.spent_at;
      }
      if (!good) S.r->bad_posts++;
    }
    gz_hash_to_hex(id, hex);
    strcpy(out, hex);
    return 200;
  }
  if (strcmp(path, "/blocks/tip/height") == 0) {
    sprintf(out, "%u", S.top);
    return 200;
  }
  if (strncmp(path, "/block-height/", 14) == 0) {
    uint32_t h = (uint32_t)strtoul(path + 14, NULL, 10);
    if (h > S.top) return 404;
    gz_hash_to_hex(S.id[h], hex);
    strcpy(out, hex);
    return 200;
  }
  if (strncmp(path, "/block/", 7) == 0) {
    for (uint32_t h = S.top + 1; h-- > 0;) {
      gz_hash_to_hex(S.id[h], hex);
      if (strncmp(path + 7, hex, 2 * GZ_HASH_LEN) != 0) continue;
      put_hex(S.hdr[h], GZ_HEADER_LEN, out);
      return 200;
    }
    return 404;
  }
  if (strncmp(path, "/tx/", 4) != 0 || (t = tx_by_hex(path + 4)) == NULL) return 404;
  if (strstr(path, "/hex") != NULL) {
    put_hex(t->raw, t->len, out);
    return 200;
  }
  if (strstr(path, "/outspend/") == NULL) return 404;
  size_t i = (size_t)(t - S.prev);
  if (i == 0 && S.spent) {
    gz_hash_to_hex(S.spender.id, hex);
    int w = sprintf(out, "{\"spent\":true,\"txid\":\"%s\",\"vin\":0,\"status\":{\"confirmed\":", hex);
    if (S.spent_height != 0 && S.top >= S.spent_height) {
      gz_hash_to_hex(S.id[S.spent_height], hex);
      sprintf(out + w, "true,\"block_height\":%u,\"block_hash\":\"%s\",\"block_time\":1}}", S.spent_height, hex);
    } else {
      strcpy(out + w, "false}}");
    }
  } else {
    strcpy(out, "{\"spent\":false}");
  }
  if (good) {
    uint64_t gap = S.now - S.last_ask[i];
    if (S.last_ask[i] >= WARM_MS / 2) {
      if (gap > S.r->gap_ms) S.r->gap_ms = gap;
      if (i < 4 && gap > S.r->first_gap_ms) S.r->first_gap_ms = gap;
    }
    S.last_ask[i] = S.now;
    if (i == 0 && S.armed) S.due = true;
  } else {
    S.bad_ask[i] = S.now;
  }
  return 200;
}

static gz_http_result fs_request(void *ctx, const gz_http_request *q, uint8_t *buf, size_t cap,
                                 gz_http_response *resp) {
  static char out[4096];
  bool good = strncmp(q->url, "https://good.test", 17) == 0;
  const char *path = strstr(q->url, ".test") + 5;
  int mode = good ? FS_OK : S.o.mode;
  bool tip = strncmp(path, "/block", 6) == 0, bytes = strstr(path, "/hex") != NULL;
  (void)ctx;
  /* its block 0 is read right: it takes part */
  if (strcmp(path, "/block-height/0") == 0 || (S.o.scope == FS_NOT_TIP && tip) || (S.o.scope == FS_TIP && !tip) ||
      (S.o.scope == FS_BYTES && !bytes))
    mode = FS_OK;
  /* the worst moment: right after both servers were asked about output 0 and it was unspent */
  if (S.due && !S.spent && !watch_0(path)) {
    S.spent = true;
    S.spent_at = S.now;
    S.spent_height = S.o.late ? S.top + 1 : 0;
    if (S.o.late) mine();
  }
  if (S.last_req[good] != 0 && S.now - S.last_req[good] < S.r->least_apart_ms)
    S.r->least_apart_ms = S.now - S.last_req[good];
  S.last_req[good] = S.now;
  if (good) S.r->good_requests++;
  else S.r->bad_requests++;
  if (mode == FS_FLIP) mode = (S.flip = !S.flip) ? FS_HANG : FS_OK;
  if (mode == FS_GLITCH) mode = S.r->bad_requests % 16 == 0 ? FS_503 : FS_OK;
  if (mode == FS_REFUSE) return GZ_HTTP_E_CONNECT;
  if (mode == FS_HANG) {
    advance(q->timeout_ms);
    return GZ_HTTP_E_TIMEOUT;
  }
  advance(mode == FS_SLOW ? SLOW_MS : mode == FS_SLOWEST ? SLOWEST_MS : LATENCY);
  if (mode == FS_429) strcpy(out, "slow down");
  else if (mode == FS_503) strcpy(out, "busy");
  else if (mode == FS_GARBAGE) strcpy(out, "<html>");
  resp->status = mode == FS_429 ? 429 : mode == FS_503 ? 503 : mode == FS_GARBAGE ? 200 : honest(good, q, path, out);
  resp->len = strlen(out);
  if (resp->len > cap) return GZ_HTTP_E_TOO_LARGE;
  memcpy(buf, out, resp->len);
  return GZ_HTTP_OK;
}

/* An Electrum server and an own node that cannot be reached, or never answer. */
static gz_stream_result el_open(void *ctx, const gz_stream_target *to, uint32_t timeout_ms, void **conn,
                                uint8_t key[GZ_HASH_LEN], bool *seen) {
  (void)ctx;
  (void)to;
  (void)key;
  S.r->bad_requests++;
  if (seen != NULL) *seen = false;
  *conn = NULL;
  if (S.o.mode == FS_REFUSE) return GZ_STREAM_E_CONNECT;
  advance(timeout_ms);
  return GZ_STREAM_E_TIMEOUT;
}
static gz_stream_result el_write(void *ctx, void *conn, const uint8_t *d, size_t n, uint32_t t) {
  (void)ctx; (void)conn; (void)d; (void)n; (void)t;
  return GZ_STREAM_E_CLOSED;
}
static gz_stream_result el_read(void *ctx, void *conn, uint8_t *b, size_t cap, size_t *got, uint32_t t) {
  (void)ctx; (void)conn; (void)b; (void)cap; (void)t;
  *got = 0;
  return GZ_STREAM_E_CLOSED;
}
static void el_close(void *ctx, void *conn) { (void)ctx; (void)conn; }

static gz_rpc_io_result on_post(void *ctx, const gz_rpc_target *t, const char *auth, const uint8_t *body, size_t n,
                                uint8_t *buf, size_t cap, size_t *got, long *status, uint32_t timeout_ms) {
  (void)ctx; (void)t; (void)auth; (void)body; (void)n; (void)buf; (void)cap;
  *got = 0;
  *status = 0;
  S.r->bad_requests++;
  if (S.o.mode == FS_REFUSE) return GZ_RPC_IO_CONNECT;
  advance(timeout_ms);
  return GZ_RPC_IO_FAILED;
}

/* ---- the run ------------------------------------------------------------- */

static bool verify_yes(void *ctx, const uint8_t *raw, size_t len, uint32_t vin, uint64_t amount,
                       const uint8_t *script, size_t script_len) {
  (void)ctx; (void)raw; (void)len; (void)vin; (void)amount; (void)script; (void)script_len;
  return true;
}

static void post(const tx *t) {
  uint8_t *copy = malloc(t->len);
  if (copy == NULL) die("memory");
  memcpy(copy, t->raw, t->len);
  (void)gz_watch_broadcast(S.e, ++S.next_id, NULL, 0, copy, t->len);
}

static uint32_t owed; /* resends waiting for a place, as in the program's backlog */

static void on_between(void *ctx) {
  (void)ctx;
  while (owed > 0 && gz_watch_broadcasts(S.e) < GZ_CHAINW_MAX_BROADCASTS) {
    tx t;
    uint8_t from[GZ_HASH_LEN] = {0x99};
    from[1] = (uint8_t)owed;
    from[2] = (uint8_t)(owed >> 8);
    tx_make(&t, from, 700);
    post(&t);
    owed--;
  }
}

static void on_event(void *ctx, const gz_chainw_event *ev) {
  (void)ctx;
  if (ev->kind == GZ_CHAINW_TIP) {
    owed = S.o.resends;
    S.tip_at = S.now;
    if (S.burst_top != 0 && ev->height >= S.burst_top) S.r->caught_up++;
  }
  if (ev->kind == GZ_CHAINW_TIP_SYNCED) {
    bool early = false;
    S.r->synced++;
    /* but the output spent, whose confirmed report is only counted along the headers */
    for (size_t i = 1; i < S.o.watches; i++) early = early || S.last_ask[i] < S.tip_at || S.bad_ask[i] < S.tip_at;
    if (early) S.r->synced_early++;
  }
  if ((ev->kind == GZ_CHAINW_OUTPOINT_SPENT || ev->kind == GZ_CHAINW_SPEND_ONE_SOURCE) && S.spent &&
      memcmp(ev->txid, S.spender.id, GZ_HASH_LEN) == 0 && !S.told) {
    S.told = true;
    S.r->seen = true;
    S.r->seen_ms = S.now - S.spent_at;
    post(&S.answer);
  }
}

static gz_chain esplora(const char *url, const char *op, const gz_http *h, gz_esplora_pacer *p) {
  gz_esplora_config c;
  gz_chain out;
  gz_esplora_config_default(&c);
  c.base_url = url;
  c.operator_id = op;
  c.throttle_waits = 6; /* as the program */
  if (!gz_esplora_pacer_init(p, PACE_MS)) die("pacer");
  c.pacer = p;
  if (gz_esplora_create(&c, h, &out) != GZ_CHAIN_OK) die("esplora");
  return out;
}

void fs_run(const fs_opts *o, fs_result *r) {
  static const uint8_t zero[GZ_HASH_LEN];
  gz_http h = {NULL, fs_request, clock_now, clock_sleep};
  gz_stream st = {NULL, el_open, el_write, el_read, el_close, clock_now, clock_sleep};
  gz_rpc_transport rt = {NULL, on_post, clock_now, clock_sleep};
  gz_esplora_pacer p[2];
  gz_chain server[2], multi;
  size_t good = o->bad_first ? 1 : 0, bad = 1 - good;
  memset(&S, 0, sizeof S);
  memset(r, 0, sizeof *r);
  r->least_apart_ms = UINT64_MAX;
  owed = 0;
  S.o = *o;
  S.r = r;
  gz_network_allow_regtest(true);
  S.now = 1000;
  for (int i = 0; i < 5; i++) mine();
  for (size_t i = 0; i < o->watches; i++) {
    uint8_t from[GZ_HASH_LEN] = {0x77};
    memcpy(from + 1, &i, 4);
    tx_make(&S.prev[i], from, 1000);
  }
  tx_make(&S.spender, S.prev[0].id, 900);
  tx_make(&S.answer, S.spender.id, 800);

  server[good] = esplora("https://good.test", "good", &h, &p[0]);
  if (o->kind == FS_ESPLORA) {
    server[bad] = esplora("https://bad.test", "bad", &h, &p[1]);
  } else if (o->kind == FS_ELECTRUM) {
    gz_electrum_config c;
    gz_electrum_config_default(&c);
    c.host = "bad.test";
    c.port = 50002;
    c.tls = true;
    c.operator_id = "bad";
    c.network = GZ_NET_REGTEST;
    if (gz_electrum_create(&c, &st, &server[bad]) != GZ_CHAIN_OK) die("electrum");
  } else {
    gz_ownnode_config c;
    gz_ownnode_config_default(&c);
    c.host = "127.0.0.1";
    c.port = 18443;
    c.rpc_user = "u";
    c.rpc_password = "p";
    c.operator_id = "bad";
    c.network = GZ_NET_REGTEST;
    if (gz_ownnode_create(&c, &rt, &server[bad]) != GZ_CHAIN_OK) die("own node");
  }
  gz_multi_config mc;
  gz_multi_config_default(&mc, GZ_NET_REGTEST);
  mc.now_ms = clock_now;
  mc.verify_spend = verify_yes;
  if (o->kind == FS_OWN_NODE) mc.alone[bad] = GZ_MULTI_ALONE_INCLUSION;
  if (gz_multi_create(&mc, server, 2, &multi) != GZ_CHAIN_OK) die("multi");
#ifndef FS_MAIN
  gz_multi_set_fair(&multi, !o->plain);
#endif

  gz_watch_config wc;
  memset(&wc, 0, sizeof wc);
  wc.chain = &multi;
  wc.network = GZ_NET_REGTEST;
  wc.tip_poll_ms = 60000;
  wc.retry_ms = 5000;
  wc.retry_max_ms = 300000;
  wc.burial_depth = 3;
  wc.max_watches = FS_MAX_WATCHES;
  wc.broadcast_attempts = 6;
  wc.broadcast_backoff_ms = 2000;
  wc.broadcast_backoff_max_ms = 60000;
  wc.header_window = 2 * GZ_CHAINW_MAX_DEPTH;
  wc.max_catchup = GZ_CHAINW_MAX_DEPTH;
  wc.max_link = 52560;
  wc.link_step = 4;
  wc.report_synced = true;
  wc.now_ms = clock_now;
  wc.between = on_between;
  wc.emit = on_event;
  S.e = gz_watch_new(&wc);
  if (S.e == NULL) die("engine");
  for (size_t i = 0; i < o->watches; i++) {
    unsigned flags = 0;
#ifndef FS_MAIN
    if (i < 4) flags = GZ_CHAINW_FIRST;
#endif
    if (gz_watch_outpoint(S.e, S.prev[i].id, 0, 6, flags) != GZ_CHAINW_OK) die("watch");
  }
  while (S.now < o->run_ms && !(S.told && r->answered && S.now > S.spent_at + 2u * FS_HOUR && o->run_ms != 0)) {
    uint32_t wait = gz_watch_wait_ms(S.e);
    on_between(NULL);
    if (wait > 0) advance(gz_watch_broadcasts(S.e) > 0 && wait > 1000 ? 1000 : wait);
    if (S.now >= WARM_MS) S.armed = true;
    if (S.now >= WARM_MS / 2 && S.burst_top == 0 && o->burst != 0) {
      for (uint32_t i = 0; i < o->burst; i++) mine();
      S.burst_top = S.top;
    }
    (void)gz_watch_step(S.e);
  }
  /* a watch not asked again by the end waited at least this long */
  for (size_t i = 0; i < o->watches; i++) {
    uint64_t gap = S.now - S.last_ask[i];
    if (gap > r->gap_ms) r->gap_ms = gap;
    if (i < 4 && gap > r->first_gap_ms) r->first_gap_ms = gap;
  }
  if (!r->answered && S.spent) r->answered_ms = S.now - S.spent_at;
  if (!r->seen && S.spent) r->seen_ms = S.now - S.spent_at;
  (void)zero;
  gz_watch_free(S.e);
  gz_chain_destroy(&multi);
  gz_chain_destroy(&server[0]);
  gz_chain_destroy(&server[1]);
  gz_esplora_pacer_destroy(&p[0]);
  if (o->kind == FS_ESPLORA) gz_esplora_pacer_destroy(&p[1]);
}

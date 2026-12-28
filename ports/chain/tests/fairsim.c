/* See fairsim.h. */
#include "fairsim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/chain_electrum.h"
#include "gazpacho/chain_ownnode.h"

#define TX_MAX 100
#define TIPS_MAX 50000
#define LATENCY 100u
#define SLOW_MS 14000u
#define SLOWEST_MS 14900u /* the time limit is 15 s */
#define PACE_MS 2000u /* the program's pace of a public server */
#define BLOCK_MS 600000u
#define WARM_MS (2u * FS_HOUR)
#define DECOYS 200
#define LONG_CHAIN 46000u /* 23 requests of headers: more than one question has time for at 14 s each */
#define CHUNK 2016u
#define SERVERS (FS_MAX_BAD + 1)

/* An Electrum server's side of its connection: the reply to the last request. */
typedef struct wire {
  char out[2 * GZ_HEADER_LEN * CHUNK + 512];
  size_t len, at;
  bool pending; /* it takes its time before the first byte */
} wire;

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
  tx prev[FS_MAX_WATCHES], decoy[DECOYS], coinbase, spender, answer;
  uint8_t script[FS_MAX_WATCHES][GZ_HASH_LEN]; /* the script hash of each */
  bool due, spent, told, flip[SERVERS];
  uint64_t spent_at, last_ask[SERVERS][FS_MAX_WATCHES], tip_at, last_req[SERVERS], next_id;
  uint64_t asked_tip, requests[SERVERS];
  uint32_t spent_height, burst_top;
  uint64_t alone_at;
  uint32_t times[FS_MAX_WATCHES]; /* the bad server was asked about each since the tip told */
  uint64_t told_at, again_at; /* the spend told; its last telling, or the end of the tip */
  wire *w[SERVERS]; /* 0 is the honest server */
} S;

/* The long chain, made once. */
static uint8_t (*L)[GZ_HEADER_LEN];

const char *fs_mode_name(int mode) {
  static const char *const n[] = {"ok", "429", "503", "14 s", "hang", "garbage", "refuse", "hang and answer", "14.9 s", "glitch"};
  return n[mode];
}

static void die(const char *why) {
  fprintf(stderr, "fairsim: %s\n", why);
  exit(2);
}

/* ---- the chain ----------------------------------------------------------- */

static void grind(uint8_t p[GZ_HEADER_LEN], uint8_t id[GZ_HASH_LEN]) {
  for (uint32_t n = 0;; n++) {
    memcpy(p + 76, &n, 4);
    if (gz_header_check_pow(p, GZ_NET_REGTEST) == GZ_POW_OK) break;
  }
  gz_header_hash(p, id);
}

static void mine(void) {
  static const uint8_t genesis[GZ_HEADER_LEN] = {
      1,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,
      0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,
      0,    0,    0,    0,    0x3b, 0xa3, 0xed, 0xfd, 0x7a, 0x7b, 0x12, 0xb2, 0x7a, 0xc7, 0x2c, 0x3e,
      0x67, 0x76, 0x8f, 0x61, 0x7f, 0xc8, 0x1b, 0xc3, 0x88, 0x8a, 0x51, 0x32, 0x3a, 0x9f, 0xb8, 0xaa,
      0x4b, 0x1e, 0x5e, 0x4a, 0xda, 0xe5, 0x49, 0x4d, 0xff, 0xff, 0x7f, 0x20, 0x02, 0,    0,    0};
  uint32_t h = S.top + 1;
  if (h == 1) {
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
  if (S.spent_height == h) { /* the block of the coinbase and the spender */
    uint8_t two[2 * GZ_HASH_LEN];
    memcpy(two, S.coinbase.id, GZ_HASH_LEN);
    memcpy(two + GZ_HASH_LEN, S.spender.id, GZ_HASH_LEN);
    gz_sha256d(two, sizeof two, p + 36);
  }
  grind(p, S.id[h]);
  S.top = h;
}

static void make_long(void) {
  if (L != NULL) return;
  uint8_t id[GZ_HASH_LEN];
  if ((L = malloc((LONG_CHAIN + 1u) * sizeof *L)) == NULL) die("memory");
  memcpy(L[0], S.hdr[0], GZ_HEADER_LEN);
  memcpy(id, S.id[0], GZ_HASH_LEN);
  for (uint32_t h = 1; h <= LONG_CHAIN; h++) {
    memset(L[h], 0, GZ_HEADER_LEN);
    L[h][3] = 0x20;
    memcpy(L[h] + 4, id, GZ_HASH_LEN);
    memcpy(L[h] + 36, &h, 4);
    L[h][40] = 1; /* not the honest chain */
    memcpy(L[h] + 72, "\xff\xff\x7f\x20", 4);
    grind(L[h], id);
  }
}

static void advance(uint64_t ms) {
  uint64_t before = S.now / BLOCK_MS;
  S.now += ms;
  for (uint64_t k = S.now / BLOCK_MS; before < k; before++) mine();
}

/* It pays its own script: each output has one. */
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
  t->raw[n++] = 22;
  t->raw[n++] = 0;
  t->raw[n++] = 20;
  memcpy(t->raw + n, from, 20);
  n += 20;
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

/* Server k is asked who spends output i. */
static void asked(size_t k, size_t i) {
  if (k == 0) {
    uint64_t gap = S.now - S.last_ask[0][i];
    if (S.last_ask[0][i] >= WARM_MS / 2) {
      if (gap > S.r->gap_ms) S.r->gap_ms = gap;
      if (i < 4 && gap > S.r->first_gap_ms) S.r->first_gap_ms = gap;
    }
    if (i == 0 && S.now >= WARM_MS) S.due = true;
  }
  S.last_ask[k][i] = S.now;
}

/* The worst moment for the breach: right after the honest server was asked about output 0, and it was unspent. */
static void breach(bool about_0) {
  if (!S.due || S.spent || about_0) return;
  S.spent = true;
  S.spent_at = S.now;
  S.spent_height = S.o.late ? S.top + 1 : 0;
  if (S.o.late) mine();
}

static void posted(size_t k, const uint8_t id[GZ_HASH_LEN]) {
  if (memcmp(id, S.answer.id, GZ_HASH_LEN) != 0) return;
  if (k != 0) S.r->bad_posts++;
  else if (!S.r->answered) {
    S.r->answered = true;
    S.r->answered_ms = S.now - S.spent_at;
  }
}

/* What server k's mode makes of its next request. */
static int mode_of(size_t k, bool about_tip, bool about_bytes) {
  if (k == 0) return S.o.good_ms != 0 ? FS_SLOW : FS_OK;
  const fs_server *b = &S.o.bad[k - 1];
  int mode = b->mode;
  if (S.o.tip_ends && about_tip && S.told && S.now >= S.told_at + FS_HOUR / 2) return FS_503;
  if ((b->scope == FS_NOT_TIP && about_tip) || (b->scope == FS_TIP && !about_tip) ||
      (b->scope == FS_BYTES && !about_bytes))
    mode = FS_OK;
  if (mode == FS_FLIP) mode = (S.flip[k] = !S.flip[k]) ? FS_HANG : FS_OK;
  if (mode == FS_GLITCH) mode = S.requests[k] % 16 == 0 ? FS_503 : FS_OK;
  return mode;
}
static uint32_t time_of(size_t k, int mode) {
  uint32_t ms = k == 0 ? S.o.good_ms : S.o.bad[k - 1].ms;
  return mode == FS_SLOW ? (ms != 0 ? ms : SLOW_MS) : mode == FS_SLOWEST ? SLOWEST_MS : LATENCY;
}
static void count(size_t k) {
  S.requests[k]++;
  if (k == 0) S.r->good_requests++;
  else S.r->bad_requests++;
}

/* The answer of an Esplora server. */
static long honest(size_t k, const gz_http_request *q, const char *path, char *out) {
  char hex[2 * GZ_HASH_LEN + 1];
  const tx *t;
  out[0] = 0;
  if (q->post) {
    uint8_t raw[TX_MAX], id[GZ_HASH_LEN];
    size_t n = 0;
    if (!gz_hex_decode((const char *)q->body, q->body_len, raw, sizeof raw, &n) || !gz_txid_from_raw(raw, n, id))
      die("a body that is no transaction");
    posted(k, id);
    gz_hash_to_hex(id, hex);
    strcpy(out, hex);
    return 200;
  }
  if (strcmp(path, "/blocks/tip/height") == 0) {
    if (k == 0) {
      if (S.asked_tip >= WARM_MS / 2 && S.now - S.asked_tip > S.r->tip_ask_gap_ms) S.r->tip_ask_gap_ms = S.now - S.asked_tip;
      S.asked_tip = S.now;
    }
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
  if (k != 0 && S.o.bad[k - 1].lie == FS_ONE_A_ROUND && S.times[i]++ < i) {
    strcpy(out, "{}");
  } else if (i == 0 && S.spent && !(k == 0 ? S.o.unseen : S.o.bad[k - 1].lie == FS_UNSPENT)) {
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
  asked(k, i);
  return 200;
}

static gz_http_result fs_request(void *ctx, const gz_http_request *q, uint8_t *buf, size_t cap,
                                 gz_http_response *resp) {
  static char out[4096];
  size_t k = (size_t)(q->url[9] - '0'); /* https://sK.test */
  const char *path = strstr(q->url, ".test") + 5;
  (void)ctx;
  breach(watch_0(path));
  if (S.last_req[k] != 0 && S.now - S.last_req[k] < S.r->least_apart_ms) S.r->least_apart_ms = S.now - S.last_req[k];
  S.last_req[k] = S.now;
  count(k);
  /* its block 0 is read right: it takes part */
  int mode = strcmp(path, "/block-height/0") == 0 ? FS_OK
                                                  : mode_of(k, strncmp(path, "/block", 6) == 0, strstr(path, "/hex") != NULL);
  if (mode == FS_REFUSE) return GZ_HTTP_E_CONNECT;
  if (mode == FS_HANG) {
    advance(q->timeout_ms);
    return GZ_HTTP_E_TIMEOUT;
  }
  uint32_t takes = time_of(k, mode);
  if (takes > q->timeout_ms) {
    advance(q->timeout_ms);
    return GZ_HTTP_E_TIMEOUT;
  }
  advance(takes);
  if (mode == FS_429) strcpy(out, "slow down");
  else if (mode == FS_503) strcpy(out, "busy");
  else if (mode == FS_GARBAGE) strcpy(out, "<html>");
  resp->status = mode == FS_429 ? 429 : mode == FS_503 ? 503 : mode == FS_GARBAGE ? 200 : honest(k, q, path, out);
  resp->len = strlen(out);
  if (resp->len > cap) return GZ_HTTP_E_TOO_LARGE;
  memcpy(buf, out, resp->len);
  return GZ_HTTP_OK;
}

/* ---- an Electrum server -------------------------------------------------- */

static void say(wire *w, const char *text) {
  size_t n = strlen(text);
  if (w->len + n > sizeof w->out) die("a reply too long");
  memcpy(w->out + w->len, text, n);
  w->len += n;
}
static void say_hash(wire *w, const uint8_t id[GZ_HASH_LEN]) {
  char hex[2 * GZ_HASH_LEN + 1];
  gz_hash_to_hex(id, hex);
  say(w, hex);
}
static void say_bytes(wire *w, const uint8_t *b, size_t n) {
  static const char d[] = "0123456789abcdef";
  if (w->len + 2 * n > sizeof w->out) die("a reply too long");
  for (size_t i = 0; i < n; i++) {
    w->out[w->len++] = d[b[i] >> 4];
    w->out[w->len++] = d[b[i] & 15];
  }
}
static void say_u32(wire *w, uint32_t v) {
  char num[16];
  sprintf(num, "%u", v);
  say(w, num);
}
static void say_seen(wire *w, const uint8_t id[GZ_HASH_LEN], uint32_t height, bool first) {
  say(w, first ? "{\"tx_hash\":\"" : ",{\"tx_hash\":\"");
  say_hash(w, id);
  say(w, "\",\"height\":");
  say_u32(w, height);
  say(w, height == 0 ? ",\"fee\":200}" : "}");
}

static const tx *any_tx(const char *hex) {
  uint8_t id[GZ_HASH_LEN];
  const tx *t = tx_by_hex(hex);
  if (t != NULL || !gz_hash_from_hex(hex, 2 * GZ_HASH_LEN, id)) return t;
  if (memcmp(S.coinbase.id, id, GZ_HASH_LEN) == 0) return &S.coinbase;
  for (size_t i = 0; i < DECOYS; i++)
    if (memcmp(S.decoy[i].id, id, GZ_HASH_LEN) == 0) return &S.decoy[i];
  return NULL;
}

static size_t by_script(const char *hex) {
  uint8_t sh[GZ_HASH_LEN];
  if (!gz_hash_from_hex(hex, 2 * GZ_HASH_LEN, sh)) die("a bad script hash");
  for (size_t i = 0; i < S.o.watches; i++)
    if (memcmp(S.script[i], sh, GZ_HASH_LEN) == 0) return i;
  return S.o.watches; /* the spender's own output, or a decoy's: unspent, and of no interest */
}

/* The result, or false: an error. */
static bool el_answer(size_t k, wire *w, const char *method, const char *p) {
  int lie = S.o.bad[k - 1].lie;
  bool longer = lie == FS_HEADERS_SILENT || lie == FS_HEADERS_WRONG;
  uint32_t top = longer ? LONG_CHAIN : S.top;
  uint8_t(*hdr)[GZ_HEADER_LEN] = longer ? L : S.hdr;
  if (strcmp(method, "server.version") == 0) {
    say(w, "[\"sim\",\"1.4\"]");
  } else if (strcmp(method, "blockchain.headers.subscribe") == 0) {
    say(w, "{\"height\":");
    say_u32(w, top);
    say(w, ",\"hex\":\"");
    say_bytes(w, hdr[top], GZ_HEADER_LEN);
    say(w, "\"}");
  } else if (strcmp(method, "blockchain.block.headers") == 0) {
    char *end;
    uint32_t from = (uint32_t)strtoul(p + 1, &end, 10), n = (uint32_t)strtoul(end + 1, NULL, 10);
    if (from > top) n = 0;
    else if (n > top - from + 1u) n = top - from + 1u;
    if (n > CHUNK) n = CHUNK;
    say(w, "{\"count\":");
    say_u32(w, n);
    say(w, ",\"hex\":\"");
    for (uint32_t i = 0; i < n; i++) {
      uint8_t h[GZ_HEADER_LEN];
      memcpy(h, hdr[from + i], sizeof h);
      if (lie == FS_HEADERS_WRONG && from + i == top) h[4] ^= 1;
      say_bytes(w, h, sizeof h);
    }
    say(w, "\",\"max\":2016}");
  } else if (strcmp(method, "blockchain.block.header") == 0) {
    uint32_t h = (uint32_t)strtoul(p + 1, NULL, 10);
    if (h > top) return false;
    say(w, "\"");
    say_bytes(w, hdr[h], GZ_HEADER_LEN);
    say(w, "\"");
  } else if (strcmp(method, "blockchain.scripthash.listunspent") == 0) {
    size_t i = by_script(p + 2);
    if (i < S.o.watches) asked(k, i);
    say(w, "[");
    if (i < S.o.watches && (lie == FS_TRUE || lie == FS_UNSPENT || longer) && !(i == 0 && S.spent && lie != FS_UNSPENT)) {
      say(w, "{\"tx_hash\":\"");
      say_hash(w, S.prev[i].id);
      say(w, "\",\"tx_pos\":0,\"height\":1,\"value\":1000}");
    }
    say(w, "]");
  } else if (strcmp(method, "blockchain.scripthash.get_history") == 0) {
    size_t i = by_script(p + 2);
    say(w, "[");
    say_seen(w, i < S.o.watches ? S.prev[i].id : S.spender.id,
             i < S.o.watches ? 1 : S.spent_height != 0 && S.top >= S.spent_height ? S.spent_height : 0, true);
    for (size_t d = 0; (lie == FS_DECOYS || lie == FS_DECOYS_SPENT) && d + 1 < DECOYS; d++) say_seen(w, S.decoy[d].id, 0, false);
    if (i == 0 && S.spent && lie != FS_DECOYS && lie != FS_UNSPENT)
      say_seen(w, S.spender.id, S.spent_height != 0 && S.top >= S.spent_height ? S.spent_height : 0, false);
    say(w, "]");
  } else if (strcmp(method, "blockchain.transaction.get") == 0) {
    const tx *t = any_tx(p + 2);
    if (t == NULL) return false;
    say(w, "\"");
    say_bytes(w, t->raw, t->len);
    say(w, "\"");
  } else if (strcmp(method, "blockchain.transaction.get_merkle") == 0) {
    if (S.spent_height == 0 || any_tx(p + 2) != &S.spender) return false;
    say(w, "{\"block_height\":");
    say_u32(w, S.spent_height);
    say(w, ",\"merkle\":[\"");
    say_hash(w, S.coinbase.id);
    say(w, "\"],\"pos\":1}");
  } else if (strcmp(method, "blockchain.transaction.id_from_pos") == 0) {
    if (S.spent_height == 0) return false;
    say(w, "{\"tx_hash\":\"");
    say_hash(w, S.coinbase.id);
    say(w, "\",\"merkle\":[\"");
    say_hash(w, S.spender.id);
    say(w, "\"]}");
  } else if (strcmp(method, "blockchain.transaction.broadcast") == 0) {
    uint8_t raw[TX_MAX], id[GZ_HASH_LEN];
    size_t n = 0;
    if (!gz_hex_decode(p + 2, strcspn(p + 2, "\""), raw, sizeof raw, &n) || !gz_txid_from_raw(raw, n, id))
      die("a body that is no transaction");
    posted(k, id);
    say(w, "\"");
    say_hash(w, id);
    say(w, "\"");
  } else {
    return false;
  }
  return true;
}

static gz_stream_result el_open(void *ctx, const gz_stream_target *to, uint32_t timeout_ms, void **conn,
                                uint8_t key[GZ_HASH_LEN], bool *seen) {
  size_t k = (size_t)(to->host[1] - '0');
  (void)ctx;
  (void)key;
  count(k);
  if (seen != NULL) *seen = false;
  *conn = NULL;
  int mode = mode_of(k, true, false);
  if (mode == FS_REFUSE) return GZ_STREAM_E_CONNECT;
  if (mode == FS_HANG) {
    advance(timeout_ms);
    return GZ_STREAM_E_TIMEOUT;
  }
  if (S.w[k] == NULL && (S.w[k] = malloc(sizeof **S.w)) == NULL) die("memory");
  S.w[k]->len = S.w[k]->at = 0;
  *conn = &S.w[k];
  return GZ_STREAM_OK;
}

static gz_stream_result el_write(void *ctx, void *conn, const uint8_t *d, size_t n, uint32_t t) {
  static char line[1024];
  static size_t len;
  size_t k = (size_t)((wire **)conn - S.w);
  wire *w = S.w[k];
  (void)ctx;
  (void)t;
  if (len + n >= sizeof line) die("a request too long");
  memcpy(line + len, d, n);
  len += n;
  line[len] = 0;
  if (line[len - 1] != '\n') return GZ_STREAM_OK;
  len = 0;
  char method[64], id[32];
  if (sscanf(line, "{\"jsonrpc\":\"2.0\",\"id\":%31[0-9],\"method\":\"%63[^\"]", id, method) != 2) die("a bad request");
  breach(false);
  count(k);
  w->len = w->at = 0;
  w->pending = true;
  say(w, "{\"jsonrpc\":\"2.0\",\"id\":");
  say(w, id);
  say(w, ",\"result\":");
  if (!el_answer(k, w, method, strstr(line, "\"params\":") + 9)) {
    w->len = 0;
    say(w, "{\"jsonrpc\":\"2.0\",\"id\":");
    say(w, id);
    say(w, ",\"error\":{\"code\":1,\"message\":\"no\"}");
  }
  say(w, "}\n");
  /* the last headers never come */
  if (S.o.bad[k - 1].lie == FS_HEADERS_SILENT && strcmp(method, "blockchain.block.headers") == 0 &&
      (uint32_t)strtoul(strstr(line, "\"params\":") + 10, NULL, 10) + CHUNK > LONG_CHAIN)
    w->len = 0;
  return GZ_STREAM_OK;
}

static gz_stream_result el_read(void *ctx, void *conn, uint8_t *b, size_t cap, size_t *got, uint32_t t) {
  size_t k = (size_t)((wire **)conn - S.w);
  wire *w = S.w[k];
  (void)ctx;
  *got = 0;
  if (w->pending) {
    int mode = mode_of(k, false, false);
    uint32_t takes = time_of(k, mode);
    if (mode == FS_REFUSE || mode == FS_429 || mode == FS_503) return GZ_STREAM_E_CLOSED;
    if (mode == FS_HANG || takes > t || w->len == 0) {
      advance(t);
      return GZ_STREAM_E_TIMEOUT;
    }
    advance(takes);
    w->pending = false;
  }
  size_t n = w->len - w->at < cap ? w->len - w->at : cap;
  if (n == 0) return GZ_STREAM_E_CLOSED;
  memcpy(b, w->out + w->at, n);
  w->at += n;
  *got = n;
  return GZ_STREAM_OK;
}
static void el_close(void *ctx, void *conn) { (void)ctx; (void)conn; }

/* An own node that cannot be reached, or never answers. */
static gz_rpc_io_result on_post(void *ctx, const gz_rpc_target *t, const char *auth, const uint8_t *body, size_t n,
                                uint8_t *buf, size_t cap, size_t *got, long *status, uint32_t timeout_ms) {
  (void)t; (void)auth; (void)body; (void)n; (void)buf; (void)cap;
  *got = 0;
  *status = 0;
  S.r->bad_requests++;
  if (S.o.bad[(size_t)(intptr_t)ctx].mode == FS_REFUSE) return GZ_RPC_IO_CONNECT;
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
  if (ev->kind == GZ_CHAINW_SPEND_ONE_SOURCE && memcmp(ev->txid, S.spender.id, GZ_HASH_LEN) == 0) {
    if (S.r->alone++ != 0 && S.now - S.alone_at < S.r->alone_apart_ms) S.r->alone_apart_ms = S.now - S.alone_at;
    S.alone_at = S.now;
  }
  if (S.o.tip_ends && S.told && S.now >= S.told_at + FS_HOUR / 2 && ev->kind == GZ_CHAINW_SPEND_ONE_SOURCE &&
      memcmp(ev->txid, S.spender.id, GZ_HASH_LEN) == 0 && memcmp(ev->outpoint_txid, S.prev[0].id, GZ_HASH_LEN) == 0) {
    S.r->told_again++;
    if (S.now - S.again_at > S.r->again_gap_ms) S.r->again_gap_ms = S.now - S.again_at;
    S.again_at = S.now;
  }
  if (ev->kind == GZ_CHAINW_TIP) {
    owed = S.o.resends;
    memset(S.times, 0, sizeof S.times);
    if (S.tip_at >= WARM_MS / 2 && S.now - S.tip_at > S.r->tip_gap_ms) S.r->tip_gap_ms = S.now - S.tip_at;
    S.r->tips++;
    S.tip_at = S.now;
    if (S.burst_top != 0 && ev->height >= S.burst_top) S.r->caught_up++;
  }
  if (ev->kind == GZ_CHAINW_TIP_SYNCED) {
    bool early = false;
    S.r->synced++;
    /* but the output spent, whose confirmed report is only counted along the headers */
    for (size_t i = 1; i < S.o.watches; i++) {
      int by = 0;
      for (size_t k = 0; k < SERVERS; k++) by += S.last_ask[k][i] >= S.tip_at;
      early = early || by < 2;
    }
    if (early) S.r->synced_early++;
  }
  if ((ev->kind == GZ_CHAINW_OUTPOINT_SPENT || ev->kind == GZ_CHAINW_SPEND_ONE_SOURCE) && S.spent &&
      memcmp(ev->txid, S.spender.id, GZ_HASH_LEN) == 0 && !S.told) {
    S.told = true;
    S.told_at = S.now;
    S.again_at = S.now + FS_HOUR / 2;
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
  gz_esplora_pacer p[SERVERS];
  gz_chain server[SERVERS], multi;
  size_t n = 1 + (o->n_bad != 0 ? o->n_bad : 1);
  memset(&S, 0, sizeof S);
  memset(r, 0, sizeof *r);
  r->least_apart_ms = UINT64_MAX;
  r->alone_apart_ms = UINT64_MAX;
  owed = 0;
  S.o = *o;
  S.r = r;
  gz_network_allow_regtest(true);
  S.now = 1000;
  for (uint32_t i = 0; i < (o->height != 0 ? o->height : 5); i++) mine();
  for (size_t i = 0; i < o->watches; i++) {
    uint8_t from[GZ_HASH_LEN] = {0x77};
    memcpy(from + 1, &i, 4);
    tx_make(&S.prev[i], from, 1000);
    gz_script_hash(S.prev[i].raw + 56, 22, S.script[i]);
  }
  for (size_t i = 0; i < DECOYS; i++) {
    uint8_t from[GZ_HASH_LEN] = {0x55};
    memcpy(from + 1, &i, 4);
    tx_make(&S.decoy[i], from, 600);
  }
  tx_make(&S.coinbase, zero, 500);
  memset(S.coinbase.raw + 5 + GZ_HASH_LEN, 0xff, 4);
  if (!gz_txid_from_raw(S.coinbase.raw, S.coinbase.len, S.coinbase.id)) die("no coinbase");
  tx_make(&S.spender, S.prev[0].id, 900);
  tx_make(&S.answer, S.spender.id, 800);

  gz_multi_config mc;
  gz_multi_config_default(&mc, GZ_NET_REGTEST);
  for (size_t k = 0; k < n; k++) {
    char name[16], url[32];
    size_t at = o->bad_first ? n - 1 - k : k;
    int kind = k == 0 ? FS_ESPLORA : o->bad[k - 1].kind;
    sprintf(name, "s%u.test", (unsigned)k);
    sprintf(url, "https://%s", name);
    if (k != 0 && o->bad[k - 1].lie >= FS_HEADERS_SILENT && o->bad[k - 1].lie <= FS_HEADERS_WRONG) make_long();
    if (kind == FS_ESPLORA) {
      server[at] = esplora(url, name, &h, &p[k]);
    } else if (kind == FS_ELECTRUM) {
      gz_electrum_config c;
      gz_electrum_config_default(&c);
      c.host = name;
      c.port = 50002;
      c.tls = true;
      c.operator_id = name;
      c.network = GZ_NET_REGTEST;
      if (gz_electrum_create(&c, &st, &server[at]) != GZ_CHAIN_OK) die("electrum");
    } else {
      gz_rpc_transport rt = {(void *)(intptr_t)(k - 1), on_post, clock_now, clock_sleep};
      gz_ownnode_config c;
      gz_ownnode_config_default(&c);
      c.host = "127.0.0.1";
      c.port = 18443;
      c.rpc_user = "u";
      c.rpc_password = "p";
      c.operator_id = name;
      c.network = GZ_NET_REGTEST;
      if (gz_ownnode_create(&c, &rt, &server[at]) != GZ_CHAIN_OK) die("own node");
      mc.alone[at] = GZ_MULTI_ALONE_INCLUSION;
    }
  }
  mc.now_ms = clock_now;
  mc.verify_spend = verify_yes;
  if (gz_multi_create(&mc, server, n, &multi) != GZ_CHAIN_OK) die("multi");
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
  while (S.now < o->run_ms && !(!o->whole && S.told && r->answered && S.now > S.spent_at + 2u * FS_HOUR)) {
    uint32_t wait = gz_watch_wait_ms(S.e);
    on_between(NULL);
    if (wait > 0) advance(gz_watch_broadcasts(S.e) > 0 && wait > 1000 ? 1000 : wait);
    if (S.now >= WARM_MS / 2 && S.burst_top == 0 && o->burst != 0) {
      for (uint32_t i = 0; i < o->burst; i++) mine();
      S.burst_top = S.top;
    }
    (void)gz_watch_step(S.e);
  }
  if (o->tip_ends && S.now - S.again_at > r->again_gap_ms) r->again_gap_ms = S.now - S.again_at;
  /* a watch not asked again by the end waited at least this long */
  for (size_t i = 0; i < o->watches; i++) {
    uint64_t gap = S.now - S.last_ask[0][i];
    if (gap > r->gap_ms) r->gap_ms = gap;
    if (i < 4 && gap > r->first_gap_ms) r->first_gap_ms = gap;
  }
  if (S.now - S.tip_at > r->tip_gap_ms) r->tip_gap_ms = S.now - S.tip_at;
  if (S.now - S.asked_tip > r->tip_ask_gap_ms) r->tip_ask_gap_ms = S.now - S.asked_tip;
  if (!r->answered && S.spent) r->answered_ms = S.now - S.spent_at;
  if (!r->seen && S.spent) r->seen_ms = S.now - S.spent_at;
  gz_watch_free(S.e);
  gz_chain_destroy(&multi);
  for (size_t k = 0; k < n; k++) {
    gz_chain_destroy(&server[k]);
    if (k == 0 || o->bad[k - 1].kind == FS_ESPLORA) gz_esplora_pacer_destroy(&p[k]);
    free(S.w[k]);
  }
}

/* See guardsim.h. */
#define _POSIX_C_SOURCE 200809L
#include "guardsim.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/chain_electrum.h"

#define TX_MAX 100
#define TIPS_MAX 8000
#define LATENCY 100u
#define PACE_MS 2000u /* the program's pace of a public server */
#define BLOCK_MS 600000u
#define DECOYS 200
#define LONG_CHAIN 20000u
#define CHUNK 2016u
#define SERVERS (GS_MAX_BAD + 1)
#define ACTORS (SERVERS + 1)
#define GUARDED 4u /* a wallet's most */
#define QUEUE 256

/* One Electrum connection: its server, and the reply to the last request. */
typedef struct wire {
  size_t k;
  char line[1024];
  size_t in;
  char out[2 * GZ_HEADER_LEN * CHUNK + 512];
  size_t len, at;
  bool pending; /* it takes its time before the first byte */
} wire;

typedef struct tx {
  uint8_t raw[TX_MAX], id[GZ_HASH_LEN];
  size_t len;
} tx;

/* Whoever acts holds the baton; all of S is its own meanwhile. */
typedef struct actor {
  pthread_t thread;
  pthread_cond_t cv;
  uint64_t wake;
  bool idle; /* it waits for work, not for a server */
  bool gone;
  bool turn;
} actor;
static pthread_mutex_t baton = PTHREAD_MUTEX_INITIALIZER;
static _Thread_local size_t me; /* 0: the engine; k + 1: the guard of server k */

static struct {
  gs_opts o;
  gs_result *r;
  gz_watch *e;
  gz_guards *g;
  size_t n; /* servers */
  uint64_t now;
  bool done;
  actor a[ACTORS];
  uint8_t hdr[TIPS_MAX][GZ_HEADER_LEN], id[TIPS_MAX][GZ_HASH_LEN];
  uint32_t top, spent_height;
  tx prev[GS_MAX_WATCHES], decoy[DECOYS], coinbase, spender, answer[GS_MAX_ANSWERS];
  uint8_t script[GS_MAX_WATCHES][GZ_HASH_LEN]; /* the script hash of each */
  bool due, spent, flip[SERVERS], in[GS_MAX_ANSWERS];
  size_t n_in;
  uint64_t spent_at, last_ask[GS_MAX_WATCHES], tip_at, synced_at, last_req[SERVERS], requests[SERVERS];
  uint64_t first_in_at, again_at;
  /* the program's backlog of broadcasts for the engine */
  tx queue[QUEUE];
  size_t q_head, q_n;
  uint64_t next_id;
} S;

/* The long chain, made once. */
static uint8_t (*L)[GZ_HEADER_LEN];

const char *gs_mode_name(int mode) {
  static const char *const n[] = {"ok", "429", "503", "slow", "hang", "garbage", "refuse", "hang and answer", "glitch"};
  return n[mode];
}

static void die(const char *why) {
  fprintf(stderr, "guardsim: %s\n", why);
  exit(2);
}

/* ---- the bounds ---------------------------------------------------------- */

/* A question is one request (q = 1), or three with the bytes that verify a spender; a look and a copy alternate:
 * 120 s + C(q+1)r + (q+2)r + (q+1)r. Then one copy after another, each perhaps after a look. */
static uint64_t longest(uint32_t ms) { return (ms != 0 ? ms : LATENCY) + 2u * PACE_MS; }
uint64_t gs_bound_first(uint32_t ms, uint32_t outputs) {
  return GZ_CHAINW_LOOK_MS + (2u * outputs + 3u + 2u) * longest(ms);
}
uint64_t gs_bound_all(uint32_t ms, uint32_t outputs, uint32_t answers) {
  return gs_bound_first(ms, outputs) + 2u * (answers - 1u) * longest(ms);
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


/* ---- time ----------------------------------------------------------------- */

static void mine(void);

/* Hands over to the actor that wakes next, and returns when it is this one's turn again. */
static void hand_over(void) {
  size_t next = 0;
  for (size_t i = 1; i <= S.n && S.g != NULL; i++)
    if (!S.a[i].gone && (S.a[next].gone || S.a[i].wake < S.a[next].wake)) next = i;
  if (S.a[next].wake > S.now) {
    uint64_t before = S.now / BLOCK_MS;
    S.now = S.a[next].wake;
    for (uint64_t k = S.now / BLOCK_MS; before < k; before++) mine();
  }
  if (next == me) return;
  pthread_mutex_lock(&baton);
  S.a[next].turn = true;
  pthread_cond_signal(&S.a[next].cv);
  while (!S.a[me].turn) pthread_cond_wait(&S.a[me].cv, &baton);
  S.a[me].turn = false;
  pthread_mutex_unlock(&baton);
}

static void advance(uint64_t ms) {
  if (S.done) return; /* the run is over: everybody leaves */
  S.a[me].wake = S.now + ms;
  hand_over();
}

static void idle(uint64_t ms) {
  S.a[me].idle = true;
  advance(ms);
  S.a[me].idle = false;
}

/* There is new work: whoever only waits for some looks now. */
static void poke(void) {
  for (size_t i = 0; i < ACTORS; i++)
    if (S.a[i].idle && S.a[i].wake > S.now) S.a[i].wake = S.now;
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

static uint64_t mix(uint64_t x) {
  x += 0x9e3779b97f4a7c15u;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9u;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebu;
  return x ^ (x >> 31);
}

/* What server k is now. With a seed, by the time alone, not by what it is asked: the same for main and for the guards. */
static gs_server now_is(size_t k) {
  gs_server b = k == 0 ? (gs_server){.ms = S.o.good_ms} : S.o.bad[k - 1];
  if (S.o.seed == 0) return b;
  uint64_t base = mix(S.o.seed * 31 + k), slot = S.now / ((2 + base % 59) * GS_MIN), h = mix(base + slot);
  if (k == 0) {
    b.ms = 100 + (uint32_t)(base >> 8) % S.o.good_ms;
    return b;
  }
  b.mode = (int)(h % GS_MODES);
  b.scope = (int)((h >> 8) % GS_SCOPES);
  b.ms = 100 + (uint32_t)(h >> 16) % 14800u;
  /* lies about headers are left to the scenes: they take too long to simulate by the thousand */
  b.lie = (int)((h >> 48) % (b.kind == GS_ELECTRUM ? GS_DECOYS_SPENT + 1 : GS_EARLY + 1));
  return b;
}

static const tx *tx_by_hex(size_t k, const char *hex) {
  uint8_t id[GZ_HASH_LEN];
  if (!gz_hash_from_hex(hex, 2 * GZ_HASH_LEN, id)) return NULL;
  for (size_t i = 0; i < S.o.watches; i++)
    if (memcmp(S.prev[i].id, id, GZ_HASH_LEN) == 0) return &S.prev[i];
  if ((S.spent || now_is(k).lie == GS_EARLY) && memcmp(S.spender.id, id, GZ_HASH_LEN) == 0) return &S.spender;
  for (size_t i = 0; i < DECOYS && k != 0; i++)
    if (memcmp(S.decoy[i].id, id, GZ_HASH_LEN) == 0) return &S.decoy[i];
  return k != 0 && memcmp(S.coinbase.id, id, GZ_HASH_LEN) == 0 ? &S.coinbase : NULL;
}

static void put_hex(const uint8_t *b, size_t n, char *out) {
  for (size_t i = 0; i < n; i++) sprintf(out + 2 * i, "%02x", b[i]);
}

/* The truthful server has said of output i who spends it. */
static void asked(size_t i) {
  uint64_t gap = S.now - S.last_ask[i];
  if (i >= GUARDED && gap > S.r->gap_ms) S.r->gap_ms = gap;
  S.last_ask[i] = S.now;
  /* the worst moment for the breach: right after the one who is to find it was told "unspent" */
  if (i == 0 && S.now >= S.o.warm_ms && me == (S.g != NULL ? 1u : 0u)) S.due = true;
}

static void breach(void) {
  if (!S.due || S.spent) return;
  S.spent = true;
  S.spent_at = S.now;
  S.spent_height = S.o.late ? S.top + 1 : 0;
  if (S.o.late) mine();
}

/* False: the truthful server cannot take it, what it spends is not there. */
static bool posted(size_t k, const uint8_t id[GZ_HASH_LEN]) {
  if (k == 0) S.r->good_posts++;
  for (uint32_t i = 0; i < S.o.answers; i++) {
    if (memcmp(id, S.answer[i].id, GZ_HASH_LEN) != 0) continue;
    if (k != 0 || S.in[i]) return true;
    if (!S.spent) return false;
    S.in[i] = true;
    if (S.n_in++ == 0) {
      S.r->answered = true;
      S.r->answered_ms = S.now - S.spent_at;
      S.first_in_at = S.now;
      S.again_at = S.now + GS_HOUR / 2;
    }
    if (S.n_in == S.o.answers) {
      S.r->all = true;
      S.r->all_ms = S.now - S.spent_at;
    }
  }
  return true;
}

/* What server k's mode makes of its next request. */
static int mode_of(size_t k, const gs_server *b, bool tip, bool bytes, bool outputs) {
  int mode = b->mode;
  if (k == 0) return GS_SLOW;
  if (S.o.tip_ends && tip && S.r->answered && S.now >= S.first_in_at + GS_HOUR / 2) return GS_503;
  if ((b->scope == GS_NOT_TIP && tip) || (b->scope == GS_TIP && !tip) || (b->scope == GS_BYTES && !bytes) ||
      (b->scope == GS_OUTPUTS && !outputs))
    mode = GS_OK;
  if (mode == GS_FLIP) mode = (S.flip[k] = !S.flip[k]) ? GS_HANG : GS_SLOW;
  if (mode == GS_GLITCH) mode = S.requests[k] % 16 == 0 ? GS_503 : GS_SLOW;
  return mode;
}
static uint32_t time_of(const gs_server *b, int mode) { return mode == GS_SLOW && b->ms != 0 ? b->ms : LATENCY; }

static void count(size_t k) {
  S.requests[k]++;
  if (k == 0) S.r->good_requests++;
}

static size_t confirmed_at(void) { return S.spent && S.spent_height != 0 && S.top >= S.spent_height ? S.spent_height : 0; }

/* The answer of an Esplora server. */
static long esplora_says(size_t k, const gz_http_request *q, const char *path, char *out) {
  char hex[2 * GZ_HASH_LEN + 1];
  int lie = now_is(k).lie;
  const tx *t;
  out[0] = 0;
  if (q->post) {
    uint8_t raw[TX_MAX], id[GZ_HASH_LEN];
    size_t n = 0;
    if (!gz_hex_decode((const char *)q->body, q->body_len, raw, sizeof raw, &n) || !gz_txid_from_raw(raw, n, id))
      die("a body that is no transaction");
    if (!posted(k, id)) {
      strcpy(out, "bad-txns-inputs-missingorspent");
      return 400;
    }
    gz_hash_to_hex(id, out);
    return 200;
  }
  if (strcmp(path, "/blocks/tip/height") == 0) {
    sprintf(out, "%u", S.top);
    return 200;
  }
  if (strncmp(path, "/block-height/", 14) == 0) {
    uint32_t h = (uint32_t)strtoul(path + 14, NULL, 10);
    if (h > S.top) return 404;
    gz_hash_to_hex(S.id[h], out);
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
  if (strncmp(path, "/tx/", 4) != 0 || (t = tx_by_hex(k, path + 4)) == NULL) return 404;
  if (strstr(path, "/hex") != NULL) {
    put_hex(t->raw, t->len, out);
    return 200;
  }
  if (strstr(path, "/outspend/") == NULL || t < S.prev || t >= S.prev + S.o.watches) return 404;
  size_t i = (size_t)(t - S.prev);
  if (lie == GS_DECOYS || (i == 0 && lie != GS_UNSPENT && (S.spent || lie == GS_EARLY))) {
    size_t at = confirmed_at();
    gz_hash_to_hex(lie == GS_DECOYS ? S.decoy[i % DECOYS].id : S.spender.id, hex);
    int w = sprintf(out, "{\"spent\":true,\"txid\":\"%s\",\"vin\":0,\"status\":{\"confirmed\":", hex);
    if (at != 0 && lie != GS_DECOYS) {
      gz_hash_to_hex(S.id[at], hex);
      sprintf(out + w, "true,\"block_height\":%u,\"block_hash\":\"%s\",\"block_time\":1}}", (unsigned)at, hex);
    } else {
      strcpy(out + w, "false}}");
    }
  } else {
    strcpy(out, "{\"spent\":false}");
  }
  if (k == 0) asked(i);
  return 200;
}

static gz_http_result on_request(void *ctx, const gz_http_request *q, uint8_t *buf, size_t cap, gz_http_response *resp) {
  char out[4096];
  size_t k = (size_t)(q->url[9] - '0'); /* https://sK.test */
  const char *path = strstr(q->url, ".test") + 5;
  gs_server b;
  (void)ctx;
  if (S.done) return GZ_HTTP_E_FAILED;
  breach();
  if (S.last_req[k] != 0 && S.now - S.last_req[k] < S.r->least_apart_ms) S.r->least_apart_ms = S.now - S.last_req[k];
  S.last_req[k] = S.now;
  count(k);
  b = now_is(k);
  /* its block 0 is read right: it takes part */
  int mode = strcmp(path, "/block-height/0") == 0
                 ? (k == 0 ? GS_SLOW : GS_OK)
                 : mode_of(k, &b, strncmp(path, "/block", 6) == 0, strstr(path, "/hex") != NULL, strstr(path, "/outspend/") != NULL);
  if (mode == GS_REFUSE) return GZ_HTTP_E_CONNECT;
  uint32_t takes = mode == GS_HANG ? UINT32_MAX : time_of(&b, mode);
  if (takes > q->timeout_ms) {
    advance(q->timeout_ms);
    return GZ_HTTP_E_TIMEOUT;
  }
  advance(takes);
  if (S.done) return GZ_HTTP_E_FAILED;
  if (mode == GS_429) strcpy(out, "slow down");
  else if (mode == GS_503) strcpy(out, "busy");
  else if (mode == GS_GARBAGE) strcpy(out, "<html>");
  resp->status = mode == GS_429 ? 429 : mode == GS_503 ? 503 : mode == GS_GARBAGE ? 200 : esplora_says(k, q, path, out);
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

static size_t by_script(const char *hex) {
  uint8_t sh[GZ_HASH_LEN];
  if (!gz_hash_from_hex(hex, 2 * GZ_HASH_LEN, sh)) die("a bad script hash");
  for (size_t i = 0; i < S.o.watches; i++)
    if (memcmp(S.script[i], sh, GZ_HASH_LEN) == 0) return i;
  return S.o.watches; /* the spender's own output, or a decoy's: unspent, and of no interest */
}

/* The result, or false: an error. */
static bool el_answer(wire *w, int lie, const char *method, const char *p) {
  bool longer = lie == GS_HEADERS_SILENT || lie == GS_HEADERS_WRONG;
  uint32_t top = longer ? LONG_CHAIN : S.top;
  uint8_t(*hdr)[GZ_HEADER_LEN] = longer ? L : S.hdr;
  uint32_t at = (uint32_t)confirmed_at();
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
      if (lie == GS_HEADERS_WRONG && from + i == top) h[4] ^= 1;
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
    bool gone = lie == GS_DECOYS || lie == GS_DECOYS_SPENT || (i == 0 && lie != GS_UNSPENT && (S.spent || lie == GS_EARLY));
    say(w, "[");
    if (i < S.o.watches && !gone) {
      say(w, "{\"tx_hash\":\"");
      say_hash(w, S.prev[i].id);
      say(w, "\",\"tx_pos\":0,\"height\":1,\"value\":1000}");
    }
    say(w, "]");
  } else if (strcmp(method, "blockchain.scripthash.get_history") == 0) {
    size_t i = by_script(p + 2);
    say(w, "[");
    say_seen(w, i < S.o.watches ? S.prev[i].id : S.spender.id, i < S.o.watches ? 1 : at, true);
    for (size_t d = 0; (lie == GS_DECOYS || lie == GS_DECOYS_SPENT) && d + 1 < DECOYS; d++) say_seen(w, S.decoy[d].id, 0, false);
    if (i == 0 && (S.spent || lie == GS_EARLY) && lie != GS_DECOYS && lie != GS_UNSPENT) say_seen(w, S.spender.id, at, false);
    say(w, "]");
  } else if (strcmp(method, "blockchain.transaction.get") == 0) {
    const tx *t = tx_by_hex(w->k, p + 2);
    if (t == NULL) return false;
    say(w, "\"");
    say_bytes(w, t->raw, t->len);
    say(w, "\"");
  } else if (strcmp(method, "blockchain.transaction.get_merkle") == 0) {
    if (at == 0 || tx_by_hex(w->k, p + 2) != &S.spender) return false;
    say(w, "{\"block_height\":");
    say_u32(w, at);
    say(w, ",\"merkle\":[\"");
    say_hash(w, S.coinbase.id);
    say(w, "\"],\"pos\":1}");
  } else if (strcmp(method, "blockchain.transaction.id_from_pos") == 0) {
    if (at == 0) return false;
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
    if (!posted(w->k, id)) return false;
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
  gs_server b;
  wire *w;
  (void)ctx;
  (void)key;
  if (seen != NULL) *seen = false;
  *conn = NULL;
  if (S.done) return GZ_STREAM_E_CONNECT;
  breach();
  count(k);
  b = now_is(k);
  int mode = mode_of(k, &b, true, false, false);
  if (mode == GS_REFUSE) return GZ_STREAM_E_CONNECT;
  if (mode == GS_HANG) {
    advance(timeout_ms);
    return GZ_STREAM_E_TIMEOUT;
  }
  if ((w = malloc(sizeof *w)) == NULL) die("memory");
  w->k = k;
  w->in = w->len = w->at = 0;
  w->pending = false;
  *conn = w;
  return GZ_STREAM_OK;
}

static gz_stream_result el_write(void *ctx, void *conn, const uint8_t *d, size_t n, uint32_t t) {
  wire *w = conn;
  (void)ctx;
  (void)t;
  if (S.done) return GZ_STREAM_E_CLOSED;
  if (w->in + n >= sizeof w->line) die("a request too long");
  memcpy(w->line + w->in, d, n);
  w->in += n;
  w->line[w->in] = 0;
  if (w->line[w->in - 1] == '\n') {
    breach();
    count(w->k);
    w->in = w->len = w->at = 0;
    w->pending = true;
  }
  return GZ_STREAM_OK;
}

/* The reply as the server is when it gives it. */
static void el_reply(wire *w, int lie) {
  char method[64], id[32];
  if (sscanf(w->line, "{\"jsonrpc\":\"2.0\",\"id\":%31[0-9],\"method\":\"%63[^\"]", id, method) != 2) die("a bad request");
  const char *params = strstr(w->line, "\"params\":") + 9;
  say(w, "{\"jsonrpc\":\"2.0\",\"id\":");
  say(w, id);
  say(w, ",\"result\":");
  if (!el_answer(w, lie, method, params)) {
    w->len = 0;
    say(w, "{\"jsonrpc\":\"2.0\",\"id\":");
    say(w, id);
    say(w, ",\"error\":{\"code\":1,\"message\":\"no\"}");
  }
  say(w, "}\n");
}

static gz_stream_result el_read(void *ctx, void *conn, uint8_t *b, size_t cap, size_t *got, uint32_t t) {
  wire *w = conn;
  (void)ctx;
  *got = 0;
  if (S.done) return GZ_STREAM_E_CLOSED;
  if (w->pending) {
    gs_server s = now_is(w->k);
    const char *m = strstr(w->line, "\"method\":\"");
    int mode = mode_of(w->k, &s, m != NULL && (strstr(m, "headers") != NULL || strstr(m, "block.header") != NULL),
                       m != NULL && strstr(m, "transaction.get\"") != NULL, m != NULL && strstr(m, "scripthash") != NULL);
    uint32_t takes = mode == GS_HANG ? UINT32_MAX : time_of(&s, mode);
    /* the last headers never come */
    if (s.lie == GS_HEADERS_SILENT && m != NULL && strstr(m, "block.headers") != NULL &&
        (uint32_t)strtoul(strstr(w->line, "\"params\":") + 10, NULL, 10) + CHUNK > LONG_CHAIN)
      takes = UINT32_MAX;
    if (mode == GS_REFUSE || mode == GS_429 || mode == GS_503) return GZ_STREAM_E_CLOSED;
    if (takes > t) {
      advance(t);
      return GZ_STREAM_E_TIMEOUT;
    }
    advance(takes);
    if (S.done) return GZ_STREAM_E_CLOSED;
    if (mode == GS_GARBAGE) say(w, "<html>\n");
    else el_reply(w, s.lie);
    w->pending = false;
  }
  size_t n = w->len - w->at < cap ? w->len - w->at : cap;
  if (n == 0) return GZ_STREAM_E_CLOSED;
  memcpy(b, w->out + w->at, n);
  w->at += n;
  *got = n;
  return GZ_STREAM_OK;
}
static void el_close(void *ctx, void *conn) {
  (void)ctx;
  free(conn);
}

/* ---- the program's loop --------------------------------------------------- */

/* The signature stands for the true spender's alone. */
static bool verify_spender(void *ctx, const uint8_t *raw, size_t len, uint32_t vin, uint64_t amount, const uint8_t *script,
                           size_t script_len) {
  (void)ctx;
  (void)vin;
  (void)amount;
  (void)script;
  (void)script_len;
  return len == S.spender.len && memcmp(raw, S.spender.raw, len) == 0;
}

/* As gzp_chain_broadcast: a copy to every guard now, and the engine's when it has a place; one that waits is not
 * queued twice. */
static void broadcast(const tx *t) {
  if (S.g != NULL) {
    gz_chainw_copy_info info;
    gz_guard_tx *c = gz_guard_tx_new(t->raw, t->len);
    if (c == NULL) die("a copy");
    gz_guards_copy(S.g, c, &info);
  }
  for (size_t i = 0; i < S.q_n; i++)
    if (memcmp(S.queue[(S.q_head + i) % QUEUE].id, t->id, GZ_HASH_LEN) == 0) return;
  if (S.q_n == QUEUE) die("the backlog is full");
  S.queue[(S.q_head + S.q_n++) % QUEUE] = *t;
}

static void on_between(void *ctx) {
  (void)ctx;
  while (S.q_n > 0 && gz_watch_broadcasts(S.e) < GZ_CHAINW_MAX_BROADCASTS) {
    const tx *t = &S.queue[S.q_head];
    uint8_t *copy = malloc(t->len);
    if (copy == NULL) die("memory");
    memcpy(copy, t->raw, t->len);
    (void)gz_watch_broadcast(S.e, ++S.next_id, NULL, 0, copy, t->len);
    S.q_head = (S.q_head + 1) % QUEUE;
    S.q_n--;
  }
  if (S.g != NULL) gz_guards_tip_read(S.g, gz_watch_tip_read(S.e));
}

static void loop_takes(const gz_chainw_event *ev) {
  if (ev->kind == GZ_CHAINW_TIP) {
    if (S.now - S.tip_at > S.r->tip_gap_ms) S.r->tip_gap_ms = S.now - S.tip_at;
    S.r->tips++;
    S.tip_at = S.now;
    for (uint32_t i = 0; i < S.o.others; i++) {
      tx t;
      uint8_t from[GZ_HASH_LEN] = {0x99};
      from[1] = (uint8_t)i;
      tx_make(&t, from, 700);
      broadcast(&t);
    }
  }
  if (ev->kind == GZ_CHAINW_TIP_SYNCED) {
    if (S.now - S.synced_at > S.r->synced_gap_ms) S.r->synced_gap_ms = S.now - S.synced_at;
    S.r->synced++;
    S.synced_at = S.now;
  }
  if (ev->kind == GZ_CHAINW_SPEND_ONE_SOURCE || ev->kind == GZ_CHAINW_OUTPOINT_SPENT) {
    bool true_one = memcmp(ev->txid, S.spender.id, GZ_HASH_LEN) == 0 && memcmp(ev->outpoint_txid, S.prev[0].id, GZ_HASH_LEN) == 0;
    if (!true_one) {
      S.r->false_told++;
      return;
    }
    if (ev->kind == GZ_CHAINW_SPEND_ONE_SOURCE) S.r->told++;
    if (S.o.tip_ends && S.r->answered && S.now >= S.first_in_at + GS_HOUR / 2) {
      S.r->told_again++;
      if (S.now - S.again_at > S.r->again_gap_ms) S.r->again_gap_ms = S.now - S.again_at;
      S.again_at = S.now;
    }
    for (uint32_t i = 0; i < S.o.answers; i++) broadcast(&S.answer[i]);
  }
  poke();
}

static void on_engine_event(void *ctx, const gz_chainw_event *ev) {
  (void)ctx;
  if (S.g != NULL) gz_guards_note(S.g, ev);
  loop_takes(ev);
}
static int on_guard_event(void *ctx, const gz_chainw_event *ev) {
  (void)ctx;
  if (ev->kind != GZ_CHAINW_SPEND_ONE_SOURCE) die("a guard told something else");
  loop_takes(ev);
  return 1;
}

/* ---- the run ------------------------------------------------------------- */

static gz_chain a_client(size_t k, gz_esplora_pacer *p) {
  static const gz_http h = {NULL, on_request, clock_now, clock_sleep};
  static const gz_stream st = {NULL, el_open, el_write, el_read, el_close, clock_now, clock_sleep};
  char name[16], url[32];
  gz_chain out;
  sprintf(name, "s%u.test", (unsigned)k);
  sprintf(url, "https://%s", name);
  if (k == 0 || S.o.bad[k - 1].kind == GS_ESPLORA) {
    gz_esplora_config c;
    gz_esplora_config_default(&c);
    c.base_url = url;
    c.operator_id = name;
    c.throttle_waits = 6; /* as the program */
    c.pacer = p;
    if (gz_esplora_create(&c, &h, &out) != GZ_CHAIN_OK) die("esplora");
  } else {
    gz_electrum_config c;
    gz_electrum_config_default(&c);
    c.host = name;
    c.port = 50002;
    c.tls = true;
    c.operator_id = name;
    c.network = GZ_NET_REGTEST;
    if (gz_electrum_create(&c, &st, &out) != GZ_CHAIN_OK) die("electrum");
  }
  return out;
}

static void *guard_actor(void *arg) {
  me = (size_t)(uintptr_t)arg;
  pthread_mutex_lock(&baton);
  while (!S.a[me].turn) pthread_cond_wait(&S.a[me].cv, &baton);
  S.a[me].turn = false;
  pthread_mutex_unlock(&baton);
  while (!S.done) {
    uint32_t wait = gz_guard_wait_ms(S.g, me - 1);
    if (wait == 0) gz_guard_step(S.g, me - 1);
    else idle(wait);
  }
  S.a[me].gone = true;
  pthread_mutex_lock(&baton);
  S.a[0].turn = true;
  pthread_cond_signal(&S.a[0].cv);
  pthread_mutex_unlock(&baton);
  return NULL;
}

void gs_run(const gs_opts *o, gs_result *r) {
  static const uint8_t zero[GZ_HASH_LEN];
  static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
  gz_esplora_pacer p[SERVERS];
  gz_chain server[SERVERS], own[SERVERS], multi;
  gz_chainw_guard_source src[SERVERS];
  memset(&S, 0, sizeof S);
  memset(r, 0, sizeof *r);
  r->least_apart_ms = UINT64_MAX;
  S.o = *o;
  if (S.o.warm_ms == 0) S.o.warm_ms = GS_HOUR;
  if (S.o.answers == 0) S.o.answers = 1;
  if (S.o.answers > GS_MAX_ANSWERS || o->watches > GS_MAX_WATCHES || o->watches == 0) die("too many");
  S.r = r;
  S.n = 1 + (o->n_bad != 0 ? o->n_bad : 1);
  me = 0;
  gz_network_allow_regtest(true);
  S.now = 1000;
  S.tip_at = S.synced_at = S.now;
  for (uint32_t i = 0; i < 5; i++) mine();
  for (size_t i = 0; i < o->watches; i++) {
    uint8_t from[GZ_HASH_LEN] = {0x77};
    memcpy(from + 1, &i, 4);
    tx_make(&S.prev[i], from, 1000);
    gz_script_hash(S.prev[i].raw + 56, 22, S.script[i]);
    S.last_ask[i] = S.now;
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
  for (uint32_t i = 0; i < S.o.answers; i++) tx_make(&S.answer[i], S.spender.id, 800 - i);
  for (size_t k = 1; k < S.n; k++)
    if (o->bad[k - 1].kind == GS_ELECTRUM) make_long();

  gz_multi_config mc;
  gz_multi_config_default(&mc, GZ_NET_REGTEST);
  for (size_t k = 0; k < S.n; k++) {
    if (!gz_esplora_pacer_init(&p[k], PACE_MS)) die("pacer");
    server[o->bad_first ? S.n - 1 - k : k] = a_client(k, &p[k]);
  }
  mc.now_ms = clock_now;
  mc.verify_spend = verify_spender;
  if (gz_multi_create(&mc, server, S.n, &multi) != GZ_CHAIN_OK) die("multi");

  gz_watch_config wc;
  memset(&wc, 0, sizeof wc);
  wc.chain = &multi;
  wc.network = GZ_NET_REGTEST;
  wc.tip_poll_ms = 60000;
  wc.retry_ms = 5000;
  wc.retry_max_ms = 300000;
  wc.burial_depth = 3;
  wc.max_watches = GS_MAX_WATCHES;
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
  wc.emit = on_engine_event;
  S.e = gz_watch_new(&wc);
  if (S.e == NULL) die("engine");

  for (size_t i = 0; i < ACTORS; i++) {
    if (pthread_cond_init(&S.a[i].cv, NULL) != 0) die("a condition");
    S.a[i].wake = S.now;
  }
  if (o->guards) {
    gz_guards_config gc;
    memset(&gc, 0, sizeof gc);
    memset(src, 0, sizeof src);
    for (size_t k = 0; k < S.n; k++) {
      own[k] = a_client(k, &p[k]);
      src[k].chain = &own[k];
    }
    gc.sources = src;
    gc.n = S.n;
    gc.network = GZ_NET_REGTEST;
    gc.verify = verify_spender;
    gc.attempts = 6;
    gc.backoff_ms = 2000;
    gc.backoff_max_ms = 60000;
    gc.now_ms = clock_now;
    gc.mu = &mu;
    gc.put = on_guard_event;
    S.g = gz_guards_new(&gc);
    if (S.g == NULL) die("guards");
  }
  for (size_t i = 0; i < o->watches; i++) {
    if (gz_watch_outpoint(S.e, S.prev[i].id, 0, 6, 0) != GZ_CHAINW_OK) die("watch");
    if (S.g != NULL && i < GUARDED && !gz_guards_watch(S.g, S.prev[i].id, 0, false)) die("guarded");
  }
  for (size_t k = 0; k < S.n && S.g != NULL; k++)
    if (pthread_create(&S.a[k + 1].thread, NULL, guard_actor, (void *)(uintptr_t)(k + 1)) != 0) die("a thread");

  while (S.now < o->run_ms && (o->whole || !r->all)) {
    uint32_t wait = gz_watch_wait_ms(S.e);
    on_between(NULL);
    if (wait > 0) {
      idle(gz_watch_broadcasts(S.e) > 0 && wait > 1000 ? 1000 : wait);
      on_between(NULL);
    }
    (void)gz_watch_step(S.e);
  }
  /* everybody leaves, one at a time */
  S.done = true;
  for (size_t k = 0; k < S.n && S.g != NULL; k++) {
    pthread_mutex_lock(&baton);
    S.a[k + 1].turn = true;
    pthread_cond_signal(&S.a[k + 1].cv);
    while (!S.a[0].turn) pthread_cond_wait(&S.a[0].cv, &baton);
    S.a[0].turn = false;
    pthread_mutex_unlock(&baton);
    pthread_join(S.a[k + 1].thread, NULL);
  }
  /* what was not asked or told again by the end waited at least this long */
  for (size_t i = GUARDED; i < o->watches; i++)
    if (S.now - S.last_ask[i] > r->gap_ms) r->gap_ms = S.now - S.last_ask[i];
  if (S.now - S.tip_at > r->tip_gap_ms) r->tip_gap_ms = S.now - S.tip_at;
  if (S.now - S.synced_at > r->synced_gap_ms) r->synced_gap_ms = S.now - S.synced_at;
  if (o->tip_ends && S.now - S.again_at > r->again_gap_ms) r->again_gap_ms = S.now - S.again_at;
  if (!r->answered && S.spent) r->answered_ms = S.now - S.spent_at;
  if (!r->all && S.spent) r->all_ms = S.now - S.spent_at;
  gz_guards_free(S.g);
  gz_watch_free(S.e);
  gz_chain_destroy(&multi);
  for (size_t k = 0; k < S.n; k++) {
    gz_chain_destroy(&server[k]);
    if (o->guards) gz_chain_destroy(&own[k]);
    gz_esplora_pacer_destroy(&p[k]);
  }
  for (size_t i = 0; i < ACTORS; i++) pthread_cond_destroy(&S.a[i].cv);
}

/*
 * The Electrum-protocol backend. See chain_electrum.h and README.md.
 *
 * One connection, one request at a time: a request is one line of JSON-RPC,
 * its reply one line. Notifications the server sends for the subscriptions
 * (new tips, script status changes) arrive between replies and are read on
 * the way. Any reply that is late, too long, malformed or for another
 * request ends the connection, so a stale reply can never be read as the
 * answer to a later question; the next call connects again, negotiates the
 * version again and renews every subscription.
 */
#include "gazpacho/chain_electrum.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../esplora_parse.h" /* gz_es_reason_is_already_known: the same phrases */
#include "../watch.h"         /* gz_watch_tx_input */
#include "electrum_parse.h"

#define EL_MAX_BACKOFF_MS 30000u
#define EL_CAP_SMALL 4096u    /* version, tip, header, hash, status, fee, error replies */
#define EL_CAP_MERKLE 8192u   /* 32 hashes of 66 characters and the envelope */
#define EL_CAP_ITEM 160u      /* one list entry, generously */
#define EL_TOKENS (16u * 1024u)
#define EL_NOTIFY_MAX 1000u   /* notifications read while waiting for one reply */
#define EL_VCACHE 128u        /* confirmations whose Merkle branch was checked */
#define EL_HCACHE 16u         /* headers kept within one call */
#define EL_PARAMS_MAX 256u
/* The JSON-RPC code for "no such method". */
#define EL_METHOD_NOT_FOUND (-32601)

typedef struct el_sub {
  uint8_t sh[GZ_HASH_LEN];
  bool has_status;
  uint8_t status[GZ_HASH_LEN];
  bool changed;
} el_sub;

typedef struct el_hc {
  uint32_t height;
  uint8_t header[GZ_HEADER_LEN];
  uint8_t hash[GZ_HASH_LEN];
} el_hc;

typedef struct el_vc {
  uint8_t txid[GZ_HASH_LEN];
  uint8_t block[GZ_HASH_LEN];
  uint32_t height;
  bool used;
} el_vc;

typedef struct electrum {
  gz_stream net;
  gz_electrum_config cfg;
  gz_chain_info info;
  char host[GZ_HOST_MAX];
  void *conn;
  /* received bytes not yet consumed; the last line read sits at rx[0..) */
  uint8_t *rx;
  size_t rx_cap, rx_len, consumed;
  gz_json_tok *toks;
  uint64_t next_id;
  uint32_t connections, minor;
  char software[GZ_EL_SOFTWARE_MAX];
  bool has_last;
  uint64_t last_ms;
  bool maybe_acted; /* the last request's bytes may have reached the server */
  el_sub *subs;
  size_t nsubs;
  el_sub spare; /* a script answered while the table is full: not kept */
  uint32_t notified_height;
  el_vc vc[EL_VCACHE];
  size_t vc_next;
  /* within one call */
  bool has_tip;
  gz_chain_tip tip;
  el_hc hc[EL_HCACHE];
  size_t nhc;
  /* scratch */
  gz_el_hist *hist;
  gz_el_utxo *utxos;
  uint8_t *tx;
  size_t tx_cap;
} electrum;

static const gz_chain_ops el_ops;

static void hex_plain(const uint8_t *in, size_t len, char *out) {
  static const char digits[] = "0123456789abcdef";
  for (size_t i = 0; i < len; i++) {
    out[2 * i] = digits[in[i] >> 4];
    out[2 * i + 1] = digits[in[i] & 15];
  }
  out[2 * len] = '\0';
}

static void el_begin(electrum *el) {
  el->has_tip = false;
  el->nhc = 0;
}

static void el_drop(electrum *el) {
  if (el->conn != NULL) el->net.close(el->net.ctx, el->conn);
  el->conn = NULL;
  el->rx_len = 0;
  el->consumed = 0;
  el->minor = 0;
}

static el_sub *find_sub(electrum *el, const uint8_t sh[GZ_HASH_LEN]) {
  for (size_t i = 0; i < el->nsubs; i++)
    if (memcmp(el->subs[i].sh, sh, GZ_HASH_LEN) == 0) return &el->subs[i];
  return NULL;
}

static void sub_status(el_sub *s, bool has, const uint8_t status[GZ_HASH_LEN]) {
  if (s->has_status != has || (has && memcmp(s->status, status, GZ_HASH_LEN) != 0)) s->changed = true;
  s->has_status = has;
  memcpy(s->status, status, GZ_HASH_LEN);
}

/* A notification. False if it is malformed or not one the backend asked for. */
static bool el_notify(electrum *el, const char *line, const gz_el_msg *m) {
  if (strcmp(m->method, "blockchain.headers.subscribe") == 0) {
    uint32_t h;
    uint8_t header[GZ_HEADER_LEN];
    if (!gz_el_parse_header_params(line, el->toks, m->value, &h, header)) return false;
    el->notified_height = h; /* a hint only: tips are read with their headers checked */
    return true;
  }
  if (strcmp(m->method, "blockchain.scripthash.subscribe") == 0) {
    uint8_t sh[GZ_HASH_LEN], status[GZ_HASH_LEN];
    bool has;
    if (!gz_el_parse_script_params(line, el->toks, m->value, sh, &has, status)) return false;
    el_sub *s = find_sub(el, sh);
    if (s == NULL) return false; /* never subscribed */
    sub_status(s, has, status);
    return true;
  }
  return false;
}

/*
 * Reads one line (without its newline) into rx[0..*len) by the deadline.
 * Lines longer than `cap` are GZ_CHAIN_TOO_LARGE.
 */
static gz_chain_result el_read_line(electrum *el, size_t cap, uint64_t deadline, size_t *len) {
  if (el->consumed > 0) {
    memmove(el->rx, el->rx + el->consumed, el->rx_len - el->consumed);
    el->rx_len -= el->consumed;
    el->consumed = 0;
  }
  size_t scanned = 0;
  for (;;) {
    for (; scanned < el->rx_len; scanned++) {
      if (el->rx[scanned] == '\n') {
        if (scanned > cap) return GZ_CHAIN_TOO_LARGE;
        *len = scanned;
        el->consumed = scanned + 1;
        return GZ_CHAIN_OK;
      }
    }
    if (el->rx_len > cap || el->rx_len >= el->rx_cap) return GZ_CHAIN_TOO_LARGE;
    uint64_t now = el->net.now_ms(el->net.ctx);
    if (now >= deadline) return GZ_CHAIN_UNREACHABLE;
    uint64_t left = deadline - now;
    size_t got = 0;
    gz_stream_result r = el->net.read(el->net.ctx, el->conn, el->rx + el->rx_len,
                                      el->rx_cap - el->rx_len, &got,
                                      (uint32_t)(left > UINT32_MAX ? UINT32_MAX : left));
    if (r != GZ_STREAM_OK) return GZ_CHAIN_UNREACHABLE;
    if (got == 0 || got > el->rx_cap - el->rx_len) return GZ_CHAIN_MALFORMED; /* a broken transport */
    el->rx_len += got;
  }
}

static gz_chain_result el_write(electrum *el, const char *s, size_t n) {
  return el->net.write(el->net.ctx, el->conn, (const uint8_t *)s, n, el->cfg.timeout_ms) ==
                 GZ_STREAM_OK
             ? GZ_CHAIN_OK
             : GZ_CHAIN_UNREACHABLE;
}

/*
 * One request on the open connection and its reply. `params` is a JSON
 * array written by the backend itself. On GZ_CHAIN_OK *m is the reply and
 * *line the text its tokens point into (valid until the next request).
 * Anything else drops the connection.
 */
static gz_chain_result el_roundtrip(electrum *el, const char *method, const char *params,
                                    size_t params_len, size_t cap, gz_el_msg *m, const char **line) {
  char head[EL_PARAMS_MAX];
  uint64_t id = ++el->next_id;
  if (cap < EL_CAP_SMALL) cap = EL_CAP_SMALL; /* room for any notification on the way */
  if (cap > el->rx_cap) cap = el->rx_cap;
  int w = snprintf(head, sizeof head, "{\"jsonrpc\":\"2.0\",\"id\":%llu,\"method\":\"%s\",\"params\":",
                   (unsigned long long)id, method);
  if (w < 0 || (size_t)w >= sizeof head) return GZ_CHAIN_INVALID_ARG;

  /* keep the request rate polite */
  uint64_t now = el->net.now_ms(el->net.ctx);
  if (el->has_last && now >= el->last_ms && now - el->last_ms < el->cfg.min_interval_ms) {
    el->net.sleep_ms(el->net.ctx, (uint32_t)(el->cfg.min_interval_ms - (now - el->last_ms)));
    now = el->net.now_ms(el->net.ctx);
  }
  el->last_ms = now;
  el->has_last = true;
  uint64_t deadline = now + el->cfg.timeout_ms;

  el->maybe_acted = true; /* from the first byte written, the server may act on it */
  gz_chain_result r = el_write(el, head, (size_t)w);
  if (r == GZ_CHAIN_OK) r = el_write(el, params, params_len);
  if (r == GZ_CHAIN_OK) r = el_write(el, "}\n", 2);
  if (r != GZ_CHAIN_OK) {
    el_drop(el);
    return r;
  }
  for (unsigned notes = 0;; notes++) {
    size_t len = 0;
    r = el_read_line(el, cap, deadline, &len);
    if (r != GZ_CHAIN_OK) break;
    size_t ntok;
    const char *text = (const char *)el->rx;
    if (!gz_el_parse_msg(text, len, el->toks, EL_TOKENS, &ntok, m)) {
      r = GZ_CHAIN_MALFORMED;
      break;
    }
    if (m->kind == GZ_EL_NOTIFY) {
      if (notes >= EL_NOTIFY_MAX || !el_notify(el, text, m)) {
        r = GZ_CHAIN_MALFORMED;
        break;
      }
      continue;
    }
    if (m->id != id) {
      r = GZ_CHAIN_MALFORMED; /* a reply to a question not asked */
      break;
    }
    *line = text;
    return GZ_CHAIN_OK;
  }
  el_drop(el);
  return r;
}

static gz_chain_result el_subscribe_one(electrum *el, el_sub *s);

/* Connects, negotiates the version and renews the subscriptions. */
static gz_chain_result el_connect(electrum *el) {
  gz_el_msg m;
  const char *line;
  void *conn = NULL;
  gz_stream_result sr =
      el->net.open(el->net.ctx, el->host, el->cfg.port, el->cfg.tls, el->cfg.timeout_ms, &conn);
  if (sr != GZ_STREAM_OK) return GZ_CHAIN_UNREACHABLE;
  el->conn = conn;
  el->rx_len = 0;
  el->consumed = 0;
  el->connections++;
  /* The client name is empty: it says nothing about the program (as the
   * HTTP transport's User-Agent does not). Versions 1.4 to 1.6 offered. */
  static const char version_params[] = "[\"\",[\"1.4\",\"1.6\"]]";
  gz_chain_result r = el_roundtrip(el, "server.version", version_params, sizeof version_params - 1,
                                   EL_CAP_SMALL, &m, &line);
  if (r != GZ_CHAIN_OK) return r;
  uint32_t minor = 0;
  if (m.kind != GZ_EL_RESULT || !gz_el_parse_version(line, el->toks, m.value, el->software, &minor)) {
    el_drop(el);
    return m.kind == GZ_EL_ERROR ? GZ_CHAIN_REJECTED : GZ_CHAIN_MALFORMED;
  }
  el->minor = minor;
  /* the tip subscription: its notifications are hints, read on the way */
  r = el_roundtrip(el, "blockchain.headers.subscribe", "[]", 2, EL_CAP_SMALL, &m, &line);
  if (r != GZ_CHAIN_OK) return r;
  uint32_t h;
  uint8_t header[GZ_HEADER_LEN];
  if (m.kind != GZ_EL_RESULT || !gz_el_parse_header_note(line, el->toks, m.value, &h, header)) {
    el_drop(el);
    return GZ_CHAIN_MALFORMED;
  }
  el->notified_height = h;
  for (size_t i = 0; i < el->nsubs; i++) {
    r = el_subscribe_one(el, &el->subs[i]);
    if (r != GZ_CHAIN_OK) return r;
  }
  return GZ_CHAIN_OK;
}

/*
 * A request with the retries. Retries go over a new connection, only when
 * the server could not be reached, closed the connection or did not answer
 * in time; a request that must not be repeated (a broadcast) is retried only
 * if none of it was sent.
 */
static gz_chain_result el_call(electrum *el, const char *method, const char *params,
                               size_t params_len, size_t cap, bool repeatable, gz_el_msg *m,
                               const char **line) {
  gz_chain_result r = GZ_CHAIN_UNREACHABLE;
  for (uint32_t attempt = 0; attempt < el->cfg.max_attempts; attempt++) {
    if (attempt > 0) {
      uint64_t wait = (uint64_t)el->cfg.backoff_ms << (attempt - 1 > 16 ? 16 : attempt - 1);
      if (wait > EL_MAX_BACKOFF_MS) wait = EL_MAX_BACKOFF_MS;
      el->net.sleep_ms(el->net.ctx, (uint32_t)wait);
    }
    el->maybe_acted = false;
    if (el->conn == NULL) {
      r = el_connect(el);
      if (r != GZ_CHAIN_OK) {
        el_drop(el);
        if (r == GZ_CHAIN_UNREACHABLE) continue;
        return r;
      }
      el->maybe_acted = false; /* the handshake's own requests act on nothing */
    }
    r = el_roundtrip(el, method, params, params_len, cap, m, line);
    if (r != GZ_CHAIN_UNREACHABLE) return r;
    if (!repeatable && el->maybe_acted) return r; /* the server may have acted on it */
  }
  return r;
}

static void params_hash(char *out, size_t cap, const uint8_t hash[GZ_HASH_LEN]) {
  char hex[2 * GZ_HASH_LEN + 1];
  gz_hash_to_hex(hash, hex);
  snprintf(out, cap, "[\"%s\"]", hex);
}

static gz_chain_result el_subscribe_one(electrum *el, el_sub *s) {
  char params[EL_PARAMS_MAX];
  gz_el_msg m;
  const char *line;
  uint8_t status[GZ_HASH_LEN];
  bool has;
  params_hash(params, sizeof params, s->sh); /* script hashes are written reversed */
  gz_chain_result r = el_roundtrip(el, "blockchain.scripthash.subscribe", params, strlen(params),
                                   EL_CAP_SMALL, &m, &line);
  if (r != GZ_CHAIN_OK) return r;
  if (m.kind != GZ_EL_RESULT || !gz_el_parse_status(line, &el->toks[m.value], &has, status)) {
    el_drop(el);
    return m.kind == GZ_EL_ERROR ? GZ_CHAIN_REJECTED : GZ_CHAIN_MALFORMED;
  }
  sub_status(s, has, status);
  return GZ_CHAIN_OK;
}

/* Subscribes to a script the port watches (once; renewed on reconnection),
 * then asks for its status again, so *sub holds the server's status now. */
static gz_chain_result el_watch(electrum *el, const uint8_t sh[GZ_HASH_LEN], el_sub **sub) {
  char params[EL_PARAMS_MAX];
  gz_el_msg m;
  const char *line;
  uint8_t status[GZ_HASH_LEN];
  bool has;
  el_sub *s = find_sub(el, sh);
  bool fresh = s == NULL;
  el_sub scratch;
  if (fresh) {
    memset(&scratch, 0, sizeof scratch);
    memcpy(scratch.sh, sh, GZ_HASH_LEN);
    s = &scratch;
  }
  params_hash(params, sizeof params, sh);
  gz_chain_result r = el_call(el, "blockchain.scripthash.subscribe", params, strlen(params),
                              EL_CAP_SMALL, true, &m, &line);
  if (r != GZ_CHAIN_OK) return r;
  if (m.kind != GZ_EL_RESULT || !gz_el_parse_status(line, &el->toks[m.value], &has, status)) {
    el_drop(el);
    return m.kind == GZ_EL_ERROR ? GZ_CHAIN_REJECTED : GZ_CHAIN_MALFORMED;
  }
  if (fresh) {
    if (el->nsubs < el->cfg.max_subscriptions) {
      s = &el->subs[el->nsubs++];
      *s = scratch;
      s->has_status = has;
      memcpy(s->status, status, GZ_HASH_LEN);
    } else {
      /* the table is full: this one is answered but not kept */
      scratch.has_status = has;
      memcpy(scratch.status, status, GZ_HASH_LEN);
      el->spare = scratch;
      s = &el->spare;
    }
  } else {
    sub_status(s, has, status);
  }
  *sub = s;
  return GZ_CHAIN_OK;
}

/* A header by height, checked: 80 bytes of lowercase hex, proof of work
 * within the network's limit and meeting its own target. */
static gz_chain_result el_header(electrum *el, uint32_t height, uint8_t header[GZ_HEADER_LEN],
                                 uint8_t hash[GZ_HASH_LEN]) {
  char params[EL_PARAMS_MAX];
  gz_el_msg m;
  const char *line;
  for (size_t i = 0; i < el->nhc; i++) {
    if (el->hc[i].height == height) {
      memcpy(header, el->hc[i].header, GZ_HEADER_LEN);
      memcpy(hash, el->hc[i].hash, GZ_HASH_LEN);
      return GZ_CHAIN_OK;
    }
  }
  snprintf(params, sizeof params, "[%lu]", (unsigned long)height);
  gz_chain_result r =
      el_call(el, "blockchain.block.header", params, strlen(params), EL_CAP_SMALL, true, &m, &line);
  if (r != GZ_CHAIN_OK) return r;
  if (m.kind == GZ_EL_ERROR) return GZ_CHAIN_NOT_FOUND;
  /* read into a buffer of our own: nothing reaches the caller unless it passes */
  uint8_t got[GZ_HEADER_LEN], got_hash[GZ_HASH_LEN];
  if (!gz_el_parse_header_hex(line, &el->toks[m.value], got)) {
    el_drop(el);
    return GZ_CHAIN_MALFORMED;
  }
  if (gz_header_check_pow(got, el->cfg.network) != GZ_POW_OK) return GZ_CHAIN_BAD_PROOF;
  gz_header_hash(got, got_hash);
  memcpy(header, got, GZ_HEADER_LEN);
  memcpy(hash, got_hash, GZ_HASH_LEN);
  if (el->nhc < EL_HCACHE) {
    el_hc *c = &el->hc[el->nhc++];
    c->height = height;
    memcpy(c->header, got, GZ_HEADER_LEN);
    memcpy(c->hash, got_hash, GZ_HASH_LEN);
  }
  return GZ_CHAIN_OK;
}

/* The tip, from blockchain.headers.subscribe, its header checked the same way. */
static gz_chain_result el_tip_get(electrum *el, gz_chain_tip *out) {
  gz_el_msg m;
  const char *line;
  uint8_t header[GZ_HEADER_LEN];
  uint32_t h;
  if (el->has_tip) {
    *out = el->tip;
    return GZ_CHAIN_OK;
  }
  gz_chain_result r =
      el_call(el, "blockchain.headers.subscribe", "[]", 2, EL_CAP_SMALL, true, &m, &line);
  if (r != GZ_CHAIN_OK) return r;
  if (m.kind != GZ_EL_RESULT || !gz_el_parse_header_note(line, el->toks, m.value, &h, header)) {
    el_drop(el);
    return m.kind == GZ_EL_ERROR ? GZ_CHAIN_REJECTED : GZ_CHAIN_MALFORMED;
  }
  if (gz_header_check_pow(header, el->cfg.network) != GZ_POW_OK) return GZ_CHAIN_BAD_PROOF;
  el->notified_height = h;
  out->height = h;
  gz_header_hash(header, out->hash);
  el->tip = *out;
  el->has_tip = true;
  if (el->nhc < EL_HCACHE) {
    el_hc *c = &el->hc[el->nhc++];
    c->height = h;
    memcpy(c->header, header, GZ_HEADER_LEN);
    memcpy(c->hash, out->hash, GZ_HASH_LEN);
  }
  return GZ_CHAIN_OK;
}

static gz_chain_result el_tip(void *ctx, gz_chain_tip *out) {
  electrum *el = ctx;
  el_begin(el);
  return el_tip_get(el, out);
}

static gz_chain_result el_block_hash(void *ctx, uint32_t height, uint8_t out[GZ_HASH_LEN]) {
  electrum *el = ctx;
  uint8_t header[GZ_HEADER_LEN];
  el_begin(el);
  return el_header(el, height, header, out);
}

static gz_chain_result el_block_header(void *ctx, uint32_t height, uint8_t out[GZ_HEADER_LEN]) {
  electrum *el = ctx;
  uint8_t hash[GZ_HASH_LEN];
  el_begin(el);
  return el_header(el, height, out, hash);
}

/* Fetches a transaction into buf; OK only if it parses and hashes to txid. */
static gz_chain_result el_fetch_tx(electrum *el, const uint8_t txid[GZ_HASH_LEN], uint8_t *buf,
                                   size_t cap, size_t *len) {
  char params[EL_PARAMS_MAX];
  gz_el_msg m;
  const char *line;
  uint8_t check[GZ_HASH_LEN];
  params_hash(params, sizeof params, txid);
  gz_chain_result r = el_call(el, "blockchain.transaction.get", params, strlen(params),
                              2 * cap + EL_CAP_SMALL, true, &m, &line);
  if (r != GZ_CHAIN_OK) return r;
  if (m.kind == GZ_EL_ERROR) return GZ_CHAIN_NOT_FOUND;
  const gz_json_tok *t = &el->toks[m.value];
  if (t->type == GZ_JSON_STRING && (size_t)(t->end - t->start) > 2 * cap) return GZ_CHAIN_TOO_LARGE;
  if (!gz_el_parse_tx_hex(line, t, buf, cap, len) || !gz_txid_from_raw(buf, *len, check) ||
      memcmp(check, txid, GZ_HASH_LEN) != 0) {
    /* what was decoded is not handed on */
    size_t written = (size_t)(t->end - t->start) / 2;
    memset(buf, 0, written < cap ? written : cap);
    *len = 0;
    return GZ_CHAIN_MALFORMED;
  }
  return GZ_CHAIN_OK;
}

/* As el_fetch_tx with a temporary receive buffer large enough for `cap`. */
static gz_chain_result el_fetch_tx_large(electrum *el, const uint8_t txid[GZ_HASH_LEN],
                                         uint8_t *buf, size_t cap, size_t *len) {
  size_t need = 2 * cap + EL_CAP_SMALL + 1;
  if (need <= el->rx_cap) return el_fetch_tx(el, txid, buf, cap, len);
  uint8_t *big = malloc(need);
  if (big == NULL) return GZ_CHAIN_NO_MEMORY;
  uint8_t *keep = el->rx;
  size_t keep_cap = el->rx_cap;
  memcpy(big, el->rx, el->rx_len);
  el->rx = big;
  el->rx_cap = need;
  gz_chain_result r = el_fetch_tx(el, txid, buf, cap, len);
  /* back to the ordinary buffer; bytes past the reply that do not fit it
   * end the connection rather than be cut */
  size_t rest = el->rx_len - el->consumed;
  if (el->conn != NULL && rest <= keep_cap) {
    memcpy(keep, big + el->consumed, rest);
    el->rx_len = rest;
    el->consumed = 0;
  } else {
    el->rx = keep;
    el->rx_cap = keep_cap;
    el_drop(el);
  }
  el->rx = keep;
  el->rx_cap = keep_cap;
  free(big);
  return r;
}

/* A script's history (into el->hist), refused above GZ_ELECTRUM_MAX_ITEMS. */
static gz_chain_result el_history(electrum *el, const uint8_t sh[GZ_HASH_LEN], size_t *count) {
  char params[EL_PARAMS_MAX];
  gz_el_msg m;
  const char *line;
  params_hash(params, sizeof params, sh);
  gz_chain_result r = el_call(el, "blockchain.scripthash.get_history", params, strlen(params),
                              GZ_ELECTRUM_MAX_ITEMS * EL_CAP_ITEM + 64, true, &m, &line);
  if (r != GZ_CHAIN_OK) return r;
  if (m.kind == GZ_EL_ERROR) return GZ_CHAIN_REJECTED;
  switch (gz_el_parse_history(line, el->toks, m.value, el->hist, GZ_ELECTRUM_MAX_ITEMS, count)) {
    case GZ_EL_LIST_OK: return GZ_CHAIN_OK;
    case GZ_EL_LIST_TOO_MANY: return GZ_CHAIN_TOO_LARGE;
    case GZ_EL_LIST_MALFORMED: break;
  }
  return GZ_CHAIN_MALFORMED;
}

/*
 * The history of a script the port watches, held to the status the server
 * gave for it: the protocol defines the status as a hash of the history, so
 * a history that does not hash to it contradicts the server's own word. A
 * notification may land between the two; the pair is asked once more before
 * the answer is refused.
 */
static gz_chain_result el_watched_history(electrum *el, const uint8_t sh[GZ_HASH_LEN],
                                          size_t *count) {
  gz_chain_result r = GZ_CHAIN_MALFORMED;
  for (int round = 0; round < 2; round++) {
    el_sub *s = NULL;
    uint8_t mine[GZ_HASH_LEN];
    r = el_watch(el, sh, &s);
    if (r != GZ_CHAIN_OK) return r;
    bool has = s->has_status;
    uint8_t status[GZ_HASH_LEN];
    memcpy(status, s->status, GZ_HASH_LEN);
    r = el_history(el, sh, count);
    if (r != GZ_CHAIN_OK) return r;
    if (!has) {
      if (*count == 0) return GZ_CHAIN_OK;
    } else {
      gz_el_history_status(el->hist, *count, mine);
      if (*count > 0 && memcmp(mine, status, GZ_HASH_LEN) == 0) return GZ_CHAIN_OK;
    }
    r = GZ_CHAIN_MALFORMED;
  }
  return r;
}

static bool vc_has(const electrum *el, const uint8_t txid[GZ_HASH_LEN], uint32_t height,
                   const uint8_t block[GZ_HASH_LEN]) {
  for (size_t i = 0; i < EL_VCACHE; i++) {
    const el_vc *v = &el->vc[i];
    if (v->used && v->height == height && memcmp(v->txid, txid, GZ_HASH_LEN) == 0 &&
        memcmp(v->block, block, GZ_HASH_LEN) == 0)
      return true;
  }
  return false;
}

static void vc_add(electrum *el, const uint8_t txid[GZ_HASH_LEN], uint32_t height,
                   const uint8_t block[GZ_HASH_LEN]) {
  el_vc *v = &el->vc[el->vc_next];
  el->vc_next = (el->vc_next + 1) % EL_VCACHE;
  v->used = true;
  v->height = height;
  memcpy(v->txid, txid, GZ_HASH_LEN);
  memcpy(v->block, block, GZ_HASH_LEN);
}

/* The Merkle branch of txid in the block at `height`, as the server gives it. */
static gz_chain_result el_get_merkle(electrum *el, const uint8_t txid[GZ_HASH_LEN], uint32_t height,
                                     gz_merkle_proof *proof) {
  char params[EL_PARAMS_MAX], hex[2 * GZ_HASH_LEN + 1];
  gz_el_msg m;
  const char *line;
  gz_hash_to_hex(txid, hex);
  snprintf(params, sizeof params, "[\"%s\",%lu]", hex, (unsigned long)height);
  gz_chain_result r = el_call(el, "blockchain.transaction.get_merkle", params, strlen(params),
                              EL_CAP_MERKLE, true, &m, &line);
  if (r != GZ_CHAIN_OK) return r;
  if (m.kind == GZ_EL_ERROR) return GZ_CHAIN_NOT_FOUND;
  if (!gz_el_parse_merkle(line, el->toks, m.value, proof)) return GZ_CHAIN_MALFORMED;
  if (proof->block_height != height) return GZ_CHAIN_MALFORMED; /* not the block asked about */
  return GZ_CHAIN_OK;
}

/*
 * A confirmation claimed by the server at `height`, checked before it is
 * believed: the height is not above the server's own tip, the header there
 * passes its proof-of-work checks, and the Merkle branch the server gives
 * leads from the txid to that header's root. Writes the block hash.
 * GZ_CHAIN_BAD_PROOF if the branch does not reach the root.
 */
static gz_chain_result el_check_confirmed(electrum *el, const uint8_t txid[GZ_HASH_LEN],
                                          uint32_t height, uint8_t block[GZ_HASH_LEN],
                                          uint32_t *tip_height, gz_merkle_proof *proof_out) {
  gz_chain_tip tip;
  uint8_t header[GZ_HEADER_LEN];
  gz_merkle_proof proof;
  gz_chain_result r = el_tip_get(el, &tip);
  if (r != GZ_CHAIN_OK) return r;
  if (height == 0 || height > tip.height) return GZ_CHAIN_MALFORMED; /* above its own tip */
  r = el_header(el, height, header, block);
  if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_MALFORMED; /* no block where it says */
  if (r != GZ_CHAIN_OK) return r;
  if (tip_height != NULL) *tip_height = tip.height;
  if (proof_out == NULL && vc_has(el, txid, height, block)) return GZ_CHAIN_OK;
  r = el_get_merkle(el, txid, height, &proof);
  if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_MALFORMED; /* confirmed, yet no branch */
  if (r != GZ_CHAIN_OK) return r;
  if (!gz_merkle_verify(txid, &proof, header)) return GZ_CHAIN_BAD_PROOF;
  vc_add(el, txid, height, block);
  if (proof_out != NULL) *proof_out = proof;
  return GZ_CHAIN_OK;
}

typedef enum { EL_TX_UNKNOWN = 0, EL_TX_MEMPOOL = 1, EL_TX_CONFIRMED = 2 } el_tx_where;

/*
 * Where the server says a transaction is. The protocol has no call that
 * gives a transaction's height by its id, so the transaction is fetched (its
 * id recomputed from the bytes), and the height is read from the history of
 * the script of one of its outputs, which lists it.
 */
static gz_chain_result el_locate(electrum *el, const uint8_t txid[GZ_HASH_LEN], el_tx_where *where,
                                 uint32_t *height) {
  size_t len = 0;
  uint8_t *raw = el->tx;
  bool owned = false;
  *where = EL_TX_UNKNOWN;
  *height = 0;
  gz_chain_result r = el_fetch_tx(el, txid, raw, el->tx_cap, &len);
  if (r == GZ_CHAIN_TOO_LARGE) {
    raw = malloc(GZ_TX_CONSENSUS_MAX_BYTES);
    if (raw == NULL) return GZ_CHAIN_NO_MEMORY;
    owned = true;
    r = el_fetch_tx_large(el, txid, raw, GZ_TX_CONSENSUS_MAX_BYTES, &len);
  }
  if (r == GZ_CHAIN_NOT_FOUND) {
    if (owned) free(raw);
    return GZ_CHAIN_OK; /* unknown to the server */
  }
  if (r != GZ_CHAIN_OK) {
    if (owned) free(raw);
    return r;
  }
  /* the scripts to ask about, copied out: the buffer is reused below */
  uint8_t sh[GZ_ELECTRUM_MAX_OUTPUTS_TRIED][GZ_HASH_LEN];
  size_t nsh = 0;
  uint32_t nout = 0;
  if (!gz_el_tx_output_count(raw, len, &nout)) nout = 0;
  for (uint32_t i = 0; i < nout && nsh < GZ_ELECTRUM_MAX_OUTPUTS_TRIED; i++) {
    const uint8_t *script;
    size_t script_len;
    uint64_t value;
    if (!gz_el_tx_output(raw, len, i, &script, &script_len, &value)) break;
    if (script_len == 0 || script[0] == 0x6a) continue; /* unspendable: servers do not index it */
    gz_script_hash(script, script_len, sh[nsh++]);
  }
  if (owned) free(raw);
  bool too_large = false;
  for (size_t k = 0; k < nsh; k++) {
    size_t count = 0;
    r = el_history(el, sh[k], &count);
    if (r == GZ_CHAIN_TOO_LARGE) {
      too_large = true;
      continue;
    }
    if (r != GZ_CHAIN_OK) return r;
    for (size_t i = 0; i < count; i++) {
      if (memcmp(el->hist[i].txid, txid, GZ_HASH_LEN) != 0) continue;
      if (el->hist[i].height > 0) {
        *where = EL_TX_CONFIRMED;
        *height = (uint32_t)el->hist[i].height;
      } else {
        *where = EL_TX_MEMPOOL;
      }
      return GZ_CHAIN_OK;
    }
  }
  /* it has the transaction but lists it under none of its scripts */
  return too_large ? GZ_CHAIN_TOO_LARGE : GZ_CHAIN_MALFORMED;
}

static gz_chain_result el_tx_status(void *ctx, const uint8_t txid[GZ_HASH_LEN], gz_tx_status *out) {
  electrum *el = ctx;
  el_tx_where where;
  uint32_t height, tip_height = 0;
  el_begin(el);
  gz_chain_result r = el_locate(el, txid, &where, &height);
  if (r != GZ_CHAIN_OK) return r;
  if (where == EL_TX_UNKNOWN) {
    out->state = GZ_TX_UNKNOWN;
    return GZ_CHAIN_OK;
  }
  if (where == EL_TX_MEMPOOL) {
    out->state = GZ_TX_MEMPOOL;
    return GZ_CHAIN_OK;
  }
  r = el_check_confirmed(el, txid, height, out->block_hash, &tip_height, NULL);
  if (r != GZ_CHAIN_OK) {
    memset(out->block_hash, 0, GZ_HASH_LEN);
    return r;
  }
  out->state = GZ_TX_CONFIRMED;
  out->height = height;
  out->tip_height = tip_height;
  out->claimed_confirmations = tip_height - height + 1; /* a claim: the tip is not checked */
  return GZ_CHAIN_OK;
}

static gz_chain_result el_merkle_proof(void *ctx, const uint8_t txid[GZ_HASH_LEN],
                                       gz_merkle_proof *out) {
  electrum *el = ctx;
  el_tx_where where;
  uint32_t height;
  uint8_t block[GZ_HASH_LEN];
  el_begin(el);
  gz_chain_result r = el_locate(el, txid, &where, &height);
  if (r != GZ_CHAIN_OK) return r;
  if (where != EL_TX_CONFIRMED) return GZ_CHAIN_NOT_FOUND;
  return el_check_confirmed(el, txid, height, block, NULL, out);
}

static gz_chain_result el_raw_tx(void *ctx, const uint8_t txid[GZ_HASH_LEN], uint8_t *buf,
                                 size_t cap, size_t *len) {
  electrum *el = ctx;
  el_begin(el);
  if (cap > GZ_TX_CONSENSUS_MAX_BYTES) cap = GZ_TX_CONSENSUS_MAX_BYTES;
  if (2 * cap + EL_CAP_SMALL + 1 > el->rx_cap) {
    /* the room of a proof: the ordinary buffer first, a large one only for a
     * transaction that needs it (as the Esplora backend does) */
    size_t small = (el->rx_cap - EL_CAP_SMALL - 1) / 2;
    gz_chain_result first = el_fetch_tx(el, txid, buf, small, len);
    if (first != GZ_CHAIN_TOO_LARGE) return first;
    return el_fetch_tx_large(el, txid, buf, cap, len);
  }
  return el_fetch_tx(el, txid, buf, cap, len);
}

static int output_cmp(const void *a, const void *b) {
  const gz_chain_output *x = a, *y = b;
  int c = memcmp(x->txid, y->txid, GZ_HASH_LEN);
  if (c != 0) return c;
  return (x->vout > y->vout) - (x->vout < y->vout);
}

static gz_chain_result el_listunspent(electrum *el, const uint8_t sh[GZ_HASH_LEN], size_t cap,
                                      size_t *count) {
  char params[EL_PARAMS_MAX];
  gz_el_msg m;
  const char *line;
  params_hash(params, sizeof params, sh);
  gz_chain_result r = el_call(el, "blockchain.scripthash.listunspent", params, strlen(params),
                              cap * EL_CAP_ITEM + 64, true, &m, &line);
  if (r != GZ_CHAIN_OK) return r;
  if (m.kind == GZ_EL_ERROR) return GZ_CHAIN_REJECTED;
  switch (gz_el_parse_utxos(line, el->toks, m.value, el->utxos, cap, count)) {
    case GZ_EL_LIST_OK: return GZ_CHAIN_OK;
    case GZ_EL_LIST_TOO_MANY: return GZ_CHAIN_TOO_LARGE;
    case GZ_EL_LIST_MALFORMED: break;
  }
  return GZ_CHAIN_MALFORMED;
}

static gz_chain_result el_script_outputs(void *ctx, const uint8_t *script, size_t script_len,
                                         gz_chain_output *out, size_t cap, size_t *count,
                                         bool *unconfirmed_differs) {
  electrum *el = ctx;
  uint8_t sh[GZ_HASH_LEN];
  size_t nh = 0, nu = 0;
  el_begin(el);
  *unconfirmed_differs = false; /* one server cannot differ from itself */
  if (cap > GZ_ELECTRUM_MAX_ITEMS) cap = GZ_ELECTRUM_MAX_ITEMS;
  gz_script_hash(script, script_len, sh);
  /* the history, held to the subscription's status, then the unspent
   * outputs, each of which must be in that history at the same height */
  gz_chain_result r = el_watched_history(el, sh, &nh);
  if (r != GZ_CHAIN_OK) return r;
  r = el_listunspent(el, sh, cap, &nu);
  if (r != GZ_CHAIN_OK) return r;
  for (size_t i = 0; i < nu; i++) {
    const gz_el_utxo *u = &el->utxos[i];
    bool listed = false;
    for (size_t k = 0; k < nh && !listed; k++) {
      const gz_el_hist *h = &el->hist[k];
      if (memcmp(h->txid, u->txid, GZ_HASH_LEN) != 0) continue;
      listed = u->height == 0 ? h->height <= 0 : h->height == (int32_t)u->height;
    }
    if (!listed) return GZ_CHAIN_MALFORMED;
  }
  /* every confirmation checked against its header before it is believed */
  for (size_t i = 0; i < nu; i++) {
    const gz_el_utxo *u = &el->utxos[i];
    gz_chain_output *o = &out[i];
    memset(o, 0, sizeof *o);
    memcpy(o->txid, u->txid, GZ_HASH_LEN);
    o->vout = u->vout;
    o->value = u->value;
    if (u->height == 0) continue;
    r = el_check_confirmed(el, u->txid, u->height, o->block_hash, NULL, NULL);
    if (r != GZ_CHAIN_OK) {
      memset(out, 0, nu * sizeof *out);
      return r;
    }
    o->confirmed = true;
    o->height = u->height;
  }
  qsort(out, nu, sizeof *out, output_cmp);
  *count = nu;
  return GZ_CHAIN_OK;
}

static gz_chain_result el_script_history(void *ctx, const uint8_t *script, size_t script_len,
                                         gz_script_history *out) {
  electrum *el = ctx;
  uint8_t sh[GZ_HASH_LEN];
  size_t n = 0;
  el_begin(el);
  gz_script_hash(script, script_len, sh);
  gz_chain_result r = el_watched_history(el, sh, &n);
  if (r != GZ_CHAIN_OK) return r;
  for (size_t i = 0; i < n; i++) {
    if (el->hist[i].height > 0) {
      out->confirmed_txs++;
    } else {
      out->mempool_txs++;
    }
  }
  return GZ_CHAIN_OK;
}

static gz_chain_result el_outspend(void *ctx, const uint8_t txid[GZ_HASH_LEN], uint32_t vout,
                                   gz_outspend *out) {
  electrum *el = ctx;
  size_t len = 0, nu = 0, nh = 0;
  uint8_t sh[GZ_HASH_LEN];
  el_begin(el);
  gz_chain_result r = el_fetch_tx(el, txid, el->tx, el->tx_cap, &len);
  /* as Esplora answers: an output the server does not know is "not spent" */
  if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_OK;
  if (r != GZ_CHAIN_OK) return r;
  const uint8_t *script;
  size_t script_len;
  uint64_t value;
  if (!gz_el_tx_output(el->tx, len, vout, &script, &script_len, &value)) return GZ_CHAIN_OK;
  if (script_len == 0 || script[0] == 0x6a) return GZ_CHAIN_OK; /* unspendable */
  gz_script_hash(script, script_len, sh);
  /* listed unspent: not spent */
  r = el_listunspent(el, sh, GZ_ELECTRUM_MAX_ITEMS, &nu);
  if (r != GZ_CHAIN_OK) return r;
  for (size_t i = 0; i < nu; i++)
    if (memcmp(el->utxos[i].txid, txid, GZ_HASH_LEN) == 0 && el->utxos[i].vout == vout)
      return GZ_CHAIN_OK;
  /* not listed: the spender must be in the script's history */
  r = el_history(el, sh, &nh);
  if (r != GZ_CHAIN_OK) return r;
  size_t scanned = 0;
  for (size_t i = 0; i < nh; i++) {
    gz_el_hist h = el->hist[i]; /* copied: the list is reused by the calls below */
    if (memcmp(h.txid, txid, GZ_HASH_LEN) == 0) continue;
    if (++scanned > GZ_ELECTRUM_MAX_SPEND_SCAN) return GZ_CHAIN_TOO_LARGE;
    size_t slen = 0;
    r = el_fetch_tx(el, h.txid, el->tx, el->tx_cap, &slen);
    if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_MALFORMED; /* in its history, yet unknown */
    if (r != GZ_CHAIN_OK) return r;
    for (uint32_t vin = 0;; vin++) {
      uint8_t prev[GZ_HASH_LEN];
      uint32_t pvout;
      if (!gz_watch_tx_input(el->tx, slen, vin, prev, &pvout)) break;
      if (pvout != vout || memcmp(prev, txid, GZ_HASH_LEN) != 0) continue;
      gz_outspend o;
      memset(&o, 0, sizeof o);
      o.spent = true;
      memcpy(o.spender_txid, h.txid, GZ_HASH_LEN);
      o.spender_vin = vin;
      if (h.height > 0) {
        r = el_check_confirmed(el, h.txid, (uint32_t)h.height, o.block_hash, NULL, NULL);
        if (r != GZ_CHAIN_OK) return r;
        o.confirmed = true;
        o.height = (uint32_t)h.height;
      }
      *out = o;
      return GZ_CHAIN_OK;
    }
  }
  /* neither unspent nor spent by anything it lists */
  return GZ_CHAIN_MALFORMED;
}

/*
 * The block's hash, its coinbase and its number of transactions. The
 * protocol has no call for the count; it is found from the tree itself: the
 * coinbase's branch gives the depth d, the last position that exists is
 * found between 2^(d-1) and 2^d - 1, and that position's own branch must
 * reach the header's root with the shape only the last transaction of a
 * block has (at every level where it is a left node, its right neighbour is
 * the copy of itself that Bitcoin makes for an odd row). So the count is
 * held to the header, not just stated.
 */
static gz_chain_result el_id_from_pos(electrum *el, uint32_t height, uint32_t pos, bool merkle,
                                      uint8_t txid[GZ_HASH_LEN], gz_merkle_proof *proof) {
  char params[EL_PARAMS_MAX];
  gz_el_msg m;
  const char *line;
  snprintf(params, sizeof params, "[%lu,%lu%s]", (unsigned long)height, (unsigned long)pos,
           merkle ? ",true" : "");
  gz_chain_result r = el_call(el, "blockchain.transaction.id_from_pos", params, strlen(params),
                              EL_CAP_MERKLE, true, &m, &line);
  if (r != GZ_CHAIN_OK) return r;
  if (m.kind == GZ_EL_ERROR) return GZ_CHAIN_NOT_FOUND;
  bool ok = merkle ? gz_el_parse_id_from_pos(line, el->toks, m.value, txid, proof)
                   : gz_el_parse_hash(line, &el->toks[m.value], txid);
  return ok ? GZ_CHAIN_OK : GZ_CHAIN_MALFORMED;
}

static bool last_shape(const uint8_t txid[GZ_HASH_LEN], const gz_merkle_proof *p) {
  uint8_t h[GZ_HASH_LEN], pair[2 * GZ_HASH_LEN];
  memcpy(h, txid, GZ_HASH_LEN);
  for (uint32_t k = 0; k < p->depth; k++) {
    if ((p->pos >> k) & 1u) {
      memcpy(pair, p->nodes[k], GZ_HASH_LEN);
      memcpy(pair + GZ_HASH_LEN, h, GZ_HASH_LEN);
    } else {
      if (memcmp(p->nodes[k], h, GZ_HASH_LEN) != 0) return false; /* a real right neighbour */
      memcpy(pair, h, GZ_HASH_LEN);
      memcpy(pair + GZ_HASH_LEN, p->nodes[k], GZ_HASH_LEN);
    }
    gz_sha256d(pair, sizeof pair, h);
  }
  return true;
}

static gz_chain_result el_block_summary(void *ctx, uint32_t height, gz_block_summary *out) {
  electrum *el = ctx;
  uint8_t header[GZ_HEADER_LEN], hash[GZ_HASH_LEN], cb[GZ_HASH_LEN], id[GZ_HASH_LEN];
  gz_merkle_proof proof;
  el_begin(el);
  gz_chain_result r = el_header(el, height, header, hash);
  if (r != GZ_CHAIN_OK) return r;
  memset(&proof, 0, sizeof proof);
  r = el_id_from_pos(el, height, 0, true, cb, &proof);
  if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_MALFORMED; /* a block with no coinbase */
  if (r != GZ_CHAIN_OK) return r;
  proof.block_height = height;
  proof.pos = 0;
  if (!gz_merkle_verify(cb, &proof, header)) return GZ_CHAIN_BAD_PROOF;
  uint32_t d = proof.depth, count = 1;
  if (d > 0) {
    if (d > 20) return GZ_CHAIN_MALFORMED; /* 2^19 + 1 transactions at least: above any block */
    uint32_t lo = UINT32_C(1) << (d - 1), hi = UINT32_C(1) << d;
    r = el_id_from_pos(el, height, lo, false, id, NULL);
    if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_BAD_PROOF; /* fewer than the depth says */
    if (r != GZ_CHAIN_OK) return r;
    while (hi - lo > 1) {
      uint32_t mid = lo + (hi - lo) / 2;
      r = el_id_from_pos(el, height, mid, false, id, NULL);
      if (r == GZ_CHAIN_OK) {
        lo = mid;
      } else if (r == GZ_CHAIN_NOT_FOUND) {
        hi = mid;
      } else {
        return r;
      }
    }
    gz_merkle_proof last;
    memset(&last, 0, sizeof last);
    r = el_id_from_pos(el, height, lo, true, id, &last);
    if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_MALFORMED; /* there a moment ago */
    if (r != GZ_CHAIN_OK) return r;
    last.block_height = height;
    last.pos = lo;
    if (last.depth != d || !gz_merkle_verify(id, &last, header) || !last_shape(id, &last))
      return GZ_CHAIN_BAD_PROOF;
    count = lo + 1;
    if (count > GZ_MAX_BLOCK_TXS) return GZ_CHAIN_MALFORMED;
  }
  memcpy(out->hash, hash, GZ_HASH_LEN);
  memcpy(out->coinbase_txid, cb, GZ_HASH_LEN);
  out->tx_count = count;
  return GZ_CHAIN_OK;
}

static gz_chain_result el_broadcast(void *ctx, const uint8_t *raw, size_t raw_len,
                                    gz_broadcast_result *out) {
  electrum *el = ctx;
  uint8_t want[GZ_HASH_LEN], got[GZ_HASH_LEN];
  gz_el_msg m;
  const char *line;
  el_begin(el);
  memset(out, 0, sizeof *out);
  /* gz_chain_broadcast has already refused anything over GZ_TX_MAX_BYTES */
  if (el->cfg.network == GZ_NET_MAINNET || !gz_txid_from_raw(raw, raw_len, want)) {
    out->result = GZ_CHAIN_INVALID_ARG;
    return out->result;
  }
  char *params = malloc(2 * raw_len + 5); /* sized by our own transaction */
  if (params == NULL) {
    out->result = GZ_CHAIN_NO_MEMORY;
    return out->result;
  }
  params[0] = '[';
  params[1] = '"';
  hex_plain(raw, raw_len, params + 2);
  memcpy(params + 2 + 2 * raw_len, "\"]", 3);
  gz_chain_result r = el_call(el, "blockchain.transaction.broadcast", params, 2 * raw_len + 4,
                              EL_CAP_SMALL, false, &m, &line);
  free(params);
  if (r != GZ_CHAIN_OK) {
    out->result = r;
    return r;
  }
  if (m.kind == GZ_EL_RESULT) {
    /* accepted: the answer must be the txid of what was sent */
    if (!gz_el_parse_hash(line, &el->toks[m.value], got) || memcmp(got, want, GZ_HASH_LEN) != 0) {
      out->result = GZ_CHAIN_MALFORMED;
      return out->result;
    }
    memcpy(out->txid, want, GZ_HASH_LEN);
    out->result = GZ_CHAIN_OK;
    return out->result;
  }
  memcpy(out->reason, m.error_message, sizeof out->reason);
  out->result = GZ_CHAIN_REJECTED;
  /* "I already have it": believed only if the server then shows it */
  if (gz_es_reason_is_already_known(out->reason)) {
    gz_tx_status st;
    memset(&st, 0, sizeof st);
    if (el_tx_status(el, want, &st) == GZ_CHAIN_OK &&
        (st.state == GZ_TX_MEMPOOL || st.state == GZ_TX_CONFIRMED)) {
      memcpy(out->txid, want, GZ_HASH_LEN);
      out->already_known = true;
      out->result = GZ_CHAIN_OK;
    }
  }
  return out->result;
}

static void package_set(gz_package_result *out, gz_chain_result r) {
  out->result = out->parent.result = out->child.result = r;
}

#define EL_NO_PACKAGE "package relay unavailable: the server's protocol version has no package call"

static gz_chain_result el_broadcast_package(void *ctx, const uint8_t *parent, size_t parent_len,
                                            const uint8_t *child, size_t child_len,
                                            gz_package_result *out) {
  electrum *el = ctx;
  uint8_t ptx[GZ_HASH_LEN], ctx_id[GZ_HASH_LEN];
  gz_el_msg m;
  const char *line;
  el_begin(el);
  memset(out, 0, sizeof *out);
  if (el->cfg.network == GZ_NET_MAINNET || !gz_txid_from_raw(parent, parent_len, ptx) ||
      !gz_txid_from_raw(child, child_len, ctx_id)) {
    package_set(out, GZ_CHAIN_INVALID_ARG);
    return out->result;
  }
  /* the version decides; it is known once connected */
  if (el->conn == NULL) {
    gz_chain_result r = GZ_CHAIN_UNREACHABLE;
    for (uint32_t attempt = 0; attempt < el->cfg.max_attempts && el->conn == NULL; attempt++) {
      if (attempt > 0) el->net.sleep_ms(el->net.ctx, el->cfg.backoff_ms);
      r = el_connect(el);
      if (r != GZ_CHAIN_OK) el_drop(el);
      if (r != GZ_CHAIN_OK && r != GZ_CHAIN_UNREACHABLE) break;
    }
    if (el->conn == NULL) {
      package_set(out, r);
      return out->result;
    }
  }
  if (el->minor < GZ_EL_PROTO_PACKAGE_MINOR) {
    /* never sent one after the other instead: nothing is sent */
    package_set(out, GZ_CHAIN_UNSUPPORTED);
    snprintf(out->reason, sizeof out->reason, "%s", EL_NO_PACKAGE);
    return out->result;
  }
  size_t plen = 2 * parent_len + 2 * child_len + 9;
  char *params = malloc(plen + 1);
  if (params == NULL) {
    package_set(out, GZ_CHAIN_NO_MEMORY);
    return out->result;
  }
  size_t p = 0;
  memcpy(params, "[[\"", 3);
  p = 3;
  hex_plain(parent, parent_len, params + p);
  p += 2 * parent_len;
  memcpy(params + p, "\",\"", 3);
  p += 3;
  hex_plain(child, child_len, params + p);
  p += 2 * child_len;
  memcpy(params + p, "\"]]", 4);
  p += 3;
  gz_chain_result r = el_call(el, "blockchain.transaction.broadcast_package", params, p,
                              EL_CAP_MERKLE, false, &m, &line);
  free(params);
  if (r != GZ_CHAIN_OK) {
    package_set(out, r);
    return out->result;
  }
  if (m.kind == GZ_EL_ERROR) {
    if (m.error_code == EL_METHOD_NOT_FOUND) {
      /* it named a version with the call but does not have it */
      package_set(out, GZ_CHAIN_UNSUPPORTED);
      snprintf(out->reason, sizeof out->reason, "%s", EL_NO_PACKAGE);
      return out->result;
    }
    package_set(out, GZ_CHAIN_REJECTED);
    memcpy(out->reason, m.error_message, sizeof out->reason);
    return out->result;
  }
  gz_el_package pk;
  if (!gz_el_parse_package(line, el->toks, m.value, ptx, ctx_id, &pk)) {
    package_set(out, GZ_CHAIN_MALFORMED);
    return out->result;
  }
  if (pk.success) {
    package_set(out, GZ_CHAIN_OK);
    memcpy(out->parent.txid, ptx, GZ_HASH_LEN);
    memcpy(out->child.txid, ctx_id, GZ_HASH_LEN);
    return out->result;
  }
  /* refused: a transaction not named in the errors is not known to be in */
  out->result = GZ_CHAIN_REJECTED;
  out->parent.result = GZ_CHAIN_REJECTED;
  out->child.result = GZ_CHAIN_REJECTED;
  memcpy(out->parent.reason, pk.parent_error, sizeof out->parent.reason);
  memcpy(out->child.reason, pk.child_error, sizeof out->child.reason);
  snprintf(out->reason, sizeof out->reason, "package refused");
  return out->result;
}

static gz_chain_result el_fee_estimates(void *ctx, gz_fee_estimates *out) {
  electrum *el = ctx;
  static const uint16_t targets[] = GZ_ELECTRUM_FEE_TARGETS;
  gz_fee_estimates f;
  memset(&f, 0, sizeof f);
  el_begin(el);
  for (size_t i = 0; i < sizeof targets / sizeof targets[0]; i++) {
    char params[EL_PARAMS_MAX];
    gz_el_msg m;
    const char *line;
    bool has;
    uint64_t rate;
    snprintf(params, sizeof params, "[%u]", (unsigned)targets[i]);
    gz_chain_result r =
        el_call(el, "blockchain.estimatefee", params, strlen(params), EL_CAP_SMALL, true, &m, &line);
    if (r != GZ_CHAIN_OK) return r;
    if (m.kind == GZ_EL_ERROR) return GZ_CHAIN_REJECTED;
    if (!gz_el_parse_fee(line, &el->toks[m.value], &has, &rate)) return GZ_CHAIN_MALFORMED;
    if (!has) continue;
    f.entries[f.count].target = targets[i];
    f.entries[f.count].sat_per_kvb = rate;
    f.count++;
  }
  *out = f; /* in target order already */
  return GZ_CHAIN_OK;
}

static bool el_describe(void *ctx, gz_chain_info *out) {
  const electrum *el = ctx;
  *out = el->info;
  return true;
}

static void el_destroy(void *ctx) {
  electrum *el = ctx;
  if (el == NULL) return;
  el_drop(el);
  free(el->rx);
  free(el->toks);
  free(el->subs);
  free(el->hist);
  free(el->utxos);
  free(el->tx);
  free(el);
}

static const gz_chain_ops el_ops = {
    .tip = el_tip,
    .block_hash = el_block_hash,
    .block_header = el_block_header,
    .block_summary = el_block_summary,
    .tx_status = el_tx_status,
    .script_outputs = el_script_outputs,
    .script_history = el_script_history,
    .outspend = el_outspend,
    .raw_tx = el_raw_tx,
    .merkle_proof = el_merkle_proof,
    .broadcast = el_broadcast,
    .fee_estimates = el_fee_estimates,
    .broadcast_package = el_broadcast_package,
    .mempool_min = NULL, /* the protocol's relay fee is not the mempool minimum */
    .describe = el_describe,
    .destroy = el_destroy,
};

void gz_electrum_config_default(gz_electrum_config *cfg) {
  if (cfg == NULL) return;
  memset(cfg, 0, sizeof *cfg);
  cfg->tls = true;
  cfg->timeout_ms = 15000;
  cfg->max_attempts = 3;
  cfg->backoff_ms = 500;
  cfg->min_interval_ms = 100;
  cfg->max_response_bytes = 512u * 1024u;
  cfg->max_subscriptions = 1024;
}

gz_chain_result gz_electrum_create(const gz_electrum_config *cfg, const gz_stream *net,
                                   gz_chain *out) {
  if (out != NULL) {
    out->ctx = NULL;
    out->ops = NULL;
  }
  if (cfg == NULL || net == NULL || out == NULL || cfg->host == NULL) return GZ_CHAIN_INVALID_ARG;
  if (net->open == NULL || net->write == NULL || net->read == NULL || net->close == NULL ||
      net->now_ms == NULL || net->sleep_ms == NULL)
    return GZ_CHAIN_INVALID_ARG;
  if (!gz_network_valid(cfg->network) || cfg->port == 0 || cfg->timeout_ms == 0 ||
      cfg->max_attempts == 0 || cfg->max_attempts > 10 ||
      cfg->max_response_bytes < 4 * EL_CAP_MERKLE ||
      cfg->max_response_bytes > GZ_ELECTRUM_MAX_REPLY_BYTES || cfg->max_subscriptions == 0 ||
      cfg->max_subscriptions > GZ_ELECTRUM_MAX_SUBSCRIPTIONS)
    return GZ_CHAIN_INVALID_ARG;
  char host[GZ_HOST_MAX];
  if (!gz_host_normalise(cfg->host, strlen(cfg->host), host)) return GZ_CHAIN_INVALID_ARG;
  /* plain TCP only to this machine, as plain http for the Esplora backend */
  if (!cfg->tls && !gz_host_is_loopback(host)) return GZ_CHAIN_INVALID_ARG;
  char op[GZ_OPERATOR_MAX];
  if (cfg->operator_id != NULL) {
    if (!gz_operator_name_valid(cfg->operator_id)) return GZ_CHAIN_INVALID_ARG;
    snprintf(op, sizeof op, "%s", cfg->operator_id);
  } else if (!gz_operator_from_host(host, op)) {
    return GZ_CHAIN_INVALID_ARG;
  }

  electrum *el = calloc(1, sizeof *el);
  if (el == NULL) return GZ_CHAIN_NO_MEMORY;
  el->net = *net;
  el->cfg = *cfg;
  el->cfg.host = NULL;
  el->cfg.operator_id = NULL;
  memcpy(el->host, host, sizeof host);
  snprintf(el->info.endpoint, sizeof el->info.endpoint, "%s://%s:%u", cfg->tls ? "ssl" : "tcp", host,
           (unsigned)cfg->port);
  memcpy(el->info.host, host, sizeof host);
  memcpy(el->info.operator_id, op, sizeof op);
  el->rx_cap = cfg->max_response_bytes + 1; /* the line and its newline */
  el->tx_cap = cfg->max_response_bytes / 2;
  el->rx = malloc(el->rx_cap);
  el->toks = malloc(EL_TOKENS * sizeof *el->toks);
  el->subs = calloc(cfg->max_subscriptions, sizeof *el->subs);
  el->hist = malloc(GZ_ELECTRUM_MAX_ITEMS * sizeof *el->hist);
  el->utxos = malloc(GZ_ELECTRUM_MAX_ITEMS * sizeof *el->utxos);
  el->tx = malloc(el->tx_cap);
  if (el->rx == NULL || el->toks == NULL || el->subs == NULL || el->hist == NULL ||
      el->utxos == NULL || el->tx == NULL) {
    el_destroy(el);
    return GZ_CHAIN_NO_MEMORY;
  }
  out->ctx = el;
  out->ops = &el_ops;
  return GZ_CHAIN_OK;
}

bool gz_electrum_get_state(const gz_chain *c, gz_electrum_state *out) {
  if (out != NULL) memset(out, 0, sizeof *out);
  if (c == NULL || c->ops != &el_ops || c->ctx == NULL || out == NULL) return false;
  const electrum *el = c->ctx;
  out->connected = el->conn != NULL;
  out->connections = el->connections;
  out->protocol_minor = el->minor;
  memcpy(out->server_software, el->software, sizeof out->server_software);
  out->package_relay = el->conn != NULL && el->minor >= GZ_EL_PROTO_PACKAGE_MINOR;
  out->subscriptions = el->nsubs;
  for (size_t i = 0; i < el->nsubs; i++)
    if (el->subs[i].changed) out->changed++;
  out->notified_height = el->notified_height;
  return true;
}

size_t gz_electrum_take_changes(const gz_chain *c, uint8_t (*out)[GZ_HASH_LEN], size_t cap) {
  if (c == NULL || c->ops != &el_ops || c->ctx == NULL || (out == NULL && cap > 0)) return 0;
  electrum *el = c->ctx;
  size_t n = 0;
  for (size_t i = 0; i < el->nsubs && n < cap; i++) {
    if (!el->subs[i].changed) continue;
    memcpy(out[n++], el->subs[i].sh, GZ_HASH_LEN);
    el->subs[i].changed = false;
  }
  return n;
}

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

#include <openssl/bn.h>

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
#define EL_DCACHE 16u         /* blocks whose tree depth the coinbase pinned */
#define EL_HEADER_HEX (2u * GZ_HEADER_LEN)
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

/* A block whose tree depth was pinned by its coinbase: a real coinbase
 * transaction at position 0 whose branch reaches the block's root. Every
 * transaction of a block sits at that depth, so a branch of another depth
 * is refused: a shorter one could only start from an inner node. */
typedef struct el_dc {
  uint8_t block[GZ_HASH_LEN];
  uint8_t coinbase[GZ_HASH_LEN];
  uint32_t depth;
  bool used;
} el_dc;

/* The held header chain: the hash and the bits of each height from `base`,
 * linked from the checkpoint at `anchor` (never replaced) through headers
 * that each met their proof of work. */
typedef struct el_chain {
  uint32_t base, anchor;
  size_t n, cap;
  uint8_t (*hash)[GZ_HASH_LEN];
  uint32_t *bits;
} el_chain;

typedef struct el_vc {
  uint8_t txid[GZ_HASH_LEN];
  uint8_t block[GZ_HASH_LEN];
  uint32_t height;
  bool used;
} el_vc;

/* The part of a branch of headers a question cut short had read, from the
 * height after `from` (whose hash is `prev`): each linked to the one before
 * and met its proof of work. Not held, and nothing is judged by it, until the
 * branch reaches the server's tip (el_fetch_branch). */
typedef struct el_part {
  uint32_t from;
  uint8_t prev[GZ_HASH_LEN];
  size_t n, cap;
  uint8_t (*hash)[GZ_HASH_LEN];
  uint32_t *bits;
} el_part;

/* Transactions of an output's script history that were fetched and do not
 * spend it, which cannot change: a long history, which anybody can make by
 * paying the script, is read once (el_outspend). */
#define EL_SCANS 16
#define EL_SCAN_FROM 4 /* a history shorter than this is not worth a place */
typedef struct el_scan {
  uint8_t txid[GZ_HASH_LEN];
  uint32_t vout;
  uint64_t used; /* 0: free */
  size_t n;
  uint8_t (*not_it)[GZ_HASH_LEN]; /* GZ_ELECTRUM_MAX_SPEND_SCAN of them */
} el_scan;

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
  uint64_t polled; /* asks answered by polling: the table was full */
  uint32_t notified_height;
  el_vc vc[EL_VCACHE];
  size_t vc_next;
  el_dc dc[EL_DCACHE];
  size_t dc_next;
  el_chain chain;
  bool in_connect; /* the handshake's requests: no retries, no nested connect */
  uint8_t (*hbuf)[GZ_HEADER_LEN]; /* one blockchain.block.headers reply */
  size_t hchunk;                  /* headers asked for at once */
  bool cert_refused, cert_seen_known;
  uint8_t cert_seen[GZ_HASH_LEN];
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
  bool one_try;         /* gz_chain_ops.by_turns */
  gz_chain_turns turns; /* while one_try */
  el_part part;
  el_scan scan[EL_SCANS];
  uint64_t scan_uses;
  uint64_t paced_total; /* gz_chain_ops.paced_ms */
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

/* The longest one request may take: writing it and reading its reply together. */
static uint32_t el_limit(const electrum *el) {
  return el->one_try && el->turns.most_ms != 0 && el->turns.most_ms < el->cfg.timeout_ms ? el->turns.most_ms
                                                                                         : el->cfg.timeout_ms;
}

static gz_chain_result el_write(electrum *el, const char *s, size_t n, uint64_t deadline) {
  uint64_t now = el->net.now_ms(el->net.ctx);
  if (now >= deadline) return GZ_CHAIN_UNREACHABLE;
  return el->net.write(el->net.ctx, el->conn, (const uint8_t *)s, n, (uint32_t)(deadline - now)) == GZ_STREAM_OK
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
  /* the question's time is up: nothing was sent, and the connection stays good for the next question */
  if (el->one_try && el->turns.go_on != NULL && !el->turns.go_on(el->turns.ctx)) return GZ_CHAIN_UNREACHABLE;
  uint64_t id = ++el->next_id;
  if (cap < EL_CAP_SMALL) cap = EL_CAP_SMALL; /* room for any notification on the way */
  if (cap > el->rx_cap) cap = el->rx_cap;
  int w = snprintf(head, sizeof head, "{\"jsonrpc\":\"2.0\",\"id\":%llu,\"method\":\"%s\",\"params\":",
                   (unsigned long long)id, method);
  if (w < 0 || (size_t)w >= sizeof head) return GZ_CHAIN_INVALID_ARG;

  /* keep the request rate polite */
  uint64_t now = el->net.now_ms(el->net.ctx);
  if (el->has_last && now >= el->last_ms && now - el->last_ms < el->cfg.min_interval_ms) {
    uint64_t from = now;
    el->net.sleep_ms(el->net.ctx, (uint32_t)(el->cfg.min_interval_ms - (now - el->last_ms)));
    now = el->net.now_ms(el->net.ctx);
    el->paced_total += now - from; /* as long as it was: an interrupt cuts it short */
  }
  el->last_ms = now;
  el->has_last = true;
  uint64_t deadline = now + el_limit(el);

  el->maybe_acted = true; /* from the first byte written, the server may act on it */
  gz_chain_result r = el_write(el, head, (size_t)w, deadline);
  if (r == GZ_CHAIN_OK) r = el_write(el, params, params_len, deadline);
  if (r == GZ_CHAIN_OK) r = el_write(el, "}\n", 2, deadline);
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
static gz_chain_result el_chain_sync(electrum *el, uint32_t height, const uint8_t tip[GZ_HEADER_LEN]);
static gz_chain_result el_genesis_check(electrum *el);

/*
 * Connects, negotiates the version, holds the server to the network's
 * genesis block and its tip to the held header chain, and only then renews
 * the subscriptions: no script of the wallet is sent to a server before its
 * chain checks out.
 */
static gz_chain_result el_connect_steps(electrum *el) {
  gz_el_msg m;
  const char *line;
  void *conn = NULL;
  gz_stream_target to;
  memset(&to, 0, sizeof to);
  to.host = el->host;
  to.port = el->cfg.port;
  to.tls = el->cfg.tls;
  to.pinned = el->cfg.cert_pinned;
  memcpy(to.pin, el->cfg.cert_pin, GZ_HASH_LEN);
  uint8_t seen[GZ_HASH_LEN];
  bool seen_ok = false;
  memset(seen, 0, sizeof seen);
  gz_stream_result sr = el->net.open(el->net.ctx, &to, el_limit(el), &conn, seen, &seen_ok);
  if (sr == GZ_STREAM_E_CERT) {
    /* refused before anything was sent; retrying cannot change it */
    el->cert_refused = true;
    el->cert_seen_known = seen_ok;
    memcpy(el->cert_seen, seen, GZ_HASH_LEN);
    return GZ_CHAIN_BAD_PROOF;
  }
  if (sr != GZ_STREAM_OK) return GZ_CHAIN_UNREACHABLE;
  /* the key of an accepted TLS server is kept too, for the person to pin
   * on first use (D-electrum2-3) */
  el->cert_refused = false;
  el->cert_seen_known = to.tls && seen_ok; /* Kills el2-cert-seen-ok. */
  memcpy(el->cert_seen, seen, GZ_HASH_LEN);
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
  r = el_genesis_check(el);
  if (r != GZ_CHAIN_OK) return r;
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
  if (gz_header_check_pow(header, el->cfg.network) != GZ_POW_OK) return GZ_CHAIN_BAD_PROOF;
  r = el_chain_sync(el, h, header);
  if (r != GZ_CHAIN_OK) return r;
  for (size_t i = 0; i < el->nsubs; i++) {
    r = el_subscribe_one(el, &el->subs[i]);
    if (r != GZ_CHAIN_OK) return r;
  }
  return GZ_CHAIN_OK;
}

static gz_chain_result el_connect(electrum *el) {
  el->in_connect = true;
  gz_chain_result r = el_connect_steps(el);
  el->in_connect = false;
  if (r != GZ_CHAIN_OK) el_drop(el);
  return r;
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
  if (el->in_connect) return el_roundtrip(el, method, params, params_len, cap, m, line);
  for (uint32_t attempt = 0; attempt < (el->one_try ? 1 : el->cfg.max_attempts); attempt++) {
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
 * then asks for its status again, so *sub holds the server's status now.
 * With the table full, a script not in it is not subscribed at all (*sub is
 * NULL): the caller polls it, and the server never sends a notification for
 * it. */
static gz_chain_result el_watch(electrum *el, const uint8_t sh[GZ_HASH_LEN], el_sub **sub) {
  char params[EL_PARAMS_MAX];
  gz_el_msg m;
  const char *line;
  uint8_t status[GZ_HASH_LEN];
  bool has;
  el_sub *s = find_sub(el, sh);
  *sub = NULL;
  if (s == NULL && el->nsubs >= el->cfg.max_subscriptions) return GZ_CHAIN_OK;
  params_hash(params, sizeof params, sh);
  gz_chain_result r = el_call(el, "blockchain.scripthash.subscribe", params, strlen(params),
                              EL_CAP_SMALL, true, &m, &line);
  if (r != GZ_CHAIN_OK) return r;
  if (m.kind != GZ_EL_RESULT || !gz_el_parse_status(line, &el->toks[m.value], &has, status)) {
    el_drop(el);
    return m.kind == GZ_EL_ERROR ? GZ_CHAIN_REJECTED : GZ_CHAIN_MALFORMED;
  }
  if (s == NULL) {
    /* kept from now on; a reconnection in the call above renewed only the
     * others, and this one was just subscribed on the new connection */
    s = &el->subs[el->nsubs++];
    memset(s, 0, sizeof *s);
    memcpy(s->sh, sh, GZ_HASH_LEN);
    s->has_status = has;
    memcpy(s->status, status, GZ_HASH_LEN);
  } else {
    sub_status(s, has, status);
  }
  *sub = s;
  return GZ_CHAIN_OK;
}

/* ---- the held header chain ------------------------------------------------- */

static uint32_t chain_top(const el_chain *c) { return c->base + (uint32_t)c->n - 1u; }

static bool chain_reserve(el_chain *c, size_t n) {
  if (n <= c->cap) return true;
  if (n > GZ_ELECTRUM_MAX_HELD_HEADERS) return false;
  size_t cap = c->cap < 64 ? 64 : c->cap;
  while (cap < n) cap *= 2;
  if (cap > GZ_ELECTRUM_MAX_HELD_HEADERS) cap = GZ_ELECTRUM_MAX_HELD_HEADERS;
  uint8_t(*h)[GZ_HASH_LEN] = realloc(c->hash, cap * sizeof *c->hash);
  if (h == NULL) return false;
  c->hash = h;
  uint32_t *b = realloc(c->bits, cap * sizeof *c->bits);
  if (b == NULL) return false;
  c->bits = b;
  c->cap = cap;
  return true;
}

static uint32_t header_bits(const uint8_t header[GZ_HEADER_LEN]) {
  return (uint32_t)header[72] | (uint32_t)header[73] << 8 | (uint32_t)header[74] << 16 |
         (uint32_t)header[75] << 24;
}

/* sum += the work of a header with these bits: 2^256 / (target + 1). */
static bool add_work(BIGNUM *sum, uint32_t bits, BN_CTX *bc) {
  uint8_t t[GZ_HASH_LEN];
  if (!gz_bits_to_target(bits, t)) return false;
  BIGNUM *target = BN_bin2bn(t, GZ_HASH_LEN, NULL), *num = BN_new(), *w = BN_new();
  bool ok = target != NULL && num != NULL && w != NULL && BN_add_word(target, 1) == 1 &&
            BN_set_bit(num, 256) == 1 && BN_div(w, NULL, num, target, bc) == 1 &&
            BN_add(sum, sum, w) == 1;
  BN_free(target);
  BN_free(num);
  BN_free(w);
  return ok;
}

/*
 * Up to `count` headers from `start` (blockchain.block.headers) into
 * el->hbuf, each meeting its proof of work. *got may be below count only
 * where the server's chain ends; a reply longer than asked is malformed.
 */
static gz_chain_result el_fetch_headers(electrum *el, uint32_t start, uint32_t count, size_t *got) {
  char params[EL_PARAMS_MAX];
  gz_el_msg m;
  const char *line;
  if (count == 0 || count > el->hchunk) return GZ_CHAIN_INVALID_ARG;
  snprintf(params, sizeof params, "[%lu,%lu]", (unsigned long)start, (unsigned long)count);
  gz_chain_result r = el_call(el, "blockchain.block.headers", params, strlen(params),
                              (size_t)count * (EL_HEADER_HEX + 3u) + EL_CAP_SMALL, true, &m, &line);
  if (r != GZ_CHAIN_OK) return r;
  if (m.kind == GZ_EL_ERROR) return GZ_CHAIN_NOT_FOUND;
  switch (gz_el_parse_headers(line, el->toks, m.value, el->hbuf, count, got)) {
    case GZ_EL_LIST_OK: break;
    case GZ_EL_LIST_TOO_MANY:
    case GZ_EL_LIST_MALFORMED: el_drop(el); return GZ_CHAIN_MALFORMED;
  }
  for (size_t i = 0; i < *got; i++)
    if (gz_header_check_pow(el->hbuf[i], el->cfg.network) != GZ_POW_OK) return GZ_CHAIN_BAD_PROOF;
  return GZ_CHAIN_OK;
}

/* One header by height (blockchain.block.header), 80 bytes of hex, its
 * proof of work checked. Not yet held to the chain. */
static gz_chain_result el_fetch_header(electrum *el, uint32_t height, uint8_t out[GZ_HEADER_LEN]) {
  char params[EL_PARAMS_MAX];
  gz_el_msg m;
  const char *line;
  snprintf(params, sizeof params, "[%lu]", (unsigned long)height);
  gz_chain_result r =
      el_call(el, "blockchain.block.header", params, strlen(params), EL_CAP_SMALL, true, &m, &line);
  if (r != GZ_CHAIN_OK) return r;
  if (m.kind == GZ_EL_ERROR) return GZ_CHAIN_NOT_FOUND;
  if (!gz_el_parse_header_hex(line, &el->toks[m.value], out)) {
    el_drop(el);
    return GZ_CHAIN_MALFORMED;
  }
  if (gz_header_check_pow(out, el->cfg.network) != GZ_POW_OK) return GZ_CHAIN_BAD_PROOF;
  return GZ_CHAIN_OK;
}

/* The server's block 0 must be the network's genesis block; nothing else it
 * says is used otherwise. */
static gz_chain_result el_genesis_check(electrum *el) {
  uint8_t header[GZ_HEADER_LEN], hash[GZ_HASH_LEN], want[GZ_HASH_LEN];
  gz_chain_result r = el_fetch_header(el, 0, header);
  if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_MALFORMED; /* every chain has a block 0 */
  if (r == GZ_CHAIN_BAD_PROOF) return GZ_CHAIN_WRONG_NETWORK; /* too easy for this network */
  if (r != GZ_CHAIN_OK) return r;
  gz_header_hash(header, hash);
  if (!gz_network_genesis(el->cfg.network, want) || memcmp(hash, want, GZ_HASH_LEN) != 0)
    return GZ_CHAIN_WRONG_NETWORK;
  return GZ_CHAIN_OK;
}

static bool part_reserve(el_part *p, size_t n) {
  if (n <= p->cap) return true;
  uint8_t(*h)[GZ_HASH_LEN] = realloc(p->hash, n * sizeof *p->hash);
  if (h == NULL) return false;
  p->hash = h;
  uint32_t *b = realloc(p->bits, n * sizeof *p->bits);
  if (b == NULL) return false;
  p->bits = b;
  p->cap = n;
  return true;
}

/*
 * The server's headers from+1 .. to, fetched in chunks into fresh arrays;
 * the first must link to `prev` (the hash held at `from`), each to the one
 * before, each meeting its proof of work, and the last must be `tip_hash`.
 * If the server stops answering, or the question's time is up, what was read
 * is kept in el->part and the next question goes on from there.
 */
static gz_chain_result el_fetch_branch(electrum *el, uint32_t from, uint32_t to,
                                       const uint8_t prev[GZ_HASH_LEN],
                                       const uint8_t tip_hash[GZ_HASH_LEN],
                                       uint8_t (**hash_out)[GZ_HASH_LEN], uint32_t **bits_out) {
  size_t n = to - from;
  el_part *p = &el->part;
  /* what a question cut short left, if it began at the same block and is not longer than what is asked now */
  if (p->n > n || p->from != from || memcmp(p->prev, prev, GZ_HASH_LEN) != 0) p->n = 0;
  gz_chain_result r = part_reserve(p, n) ? GZ_CHAIN_OK : GZ_CHAIN_NO_MEMORY;
  uint8_t(*hash)[GZ_HASH_LEN] = p->hash;
  uint32_t *bits = p->bits;
  p->from = from;
  memcpy(p->prev, prev, GZ_HASH_LEN);
  uint8_t last[GZ_HASH_LEN];
  memcpy(last, p->n > 0 ? hash[p->n - 1] : prev, GZ_HASH_LEN);
  for (size_t done = p->n; r == GZ_CHAIN_OK && done < n;) {
    size_t want = n - done < el->hchunk ? n - done : el->hchunk, got = 0;
    r = el_fetch_headers(el, from + 1u + (uint32_t)done, (uint32_t)want, &got);
    if (r == GZ_CHAIN_NOT_FOUND || (r == GZ_CHAIN_OK && got != want)) r = GZ_CHAIN_MALFORMED;
    for (size_t i = 0; r == GZ_CHAIN_OK && i < got; i++) {
      if (memcmp(el->hbuf[i] + 4, last, GZ_HASH_LEN) != 0) {
        r = GZ_CHAIN_BAD_PROOF; /* does not link */
        break;
      }
      gz_header_hash(el->hbuf[i], last);
      memcpy(hash[done + i], last, GZ_HASH_LEN);
      bits[done + i] = header_bits(el->hbuf[i]);
    }
    done += got;
    if (r == GZ_CHAIN_OK) p->n = done;
  }
  if (r == GZ_CHAIN_OK && memcmp(last, tip_hash, GZ_HASH_LEN) != 0) r = GZ_CHAIN_BAD_PROOF;
  if (r != GZ_CHAIN_OK) {
    /* kept only when the server was not reached or its time was up; one that contradicts itself begins again */
    if (r != GZ_CHAIN_UNREACHABLE) p->n = 0;
    return r;
  }
  memset(p, 0, sizeof *p); /* the caller's now */
  *hash_out = hash;
  *bits_out = bits;
  return GZ_CHAIN_OK;
}

/* The highest height in [anchor, top] where the server's header is the one
 * held, searched downwards a chunk at a time. */
static gz_chain_result el_find_fork(electrum *el, uint32_t top, uint32_t *fork) {
  el_chain *c = &el->chain;
  uint32_t hi = top;
  for (;;) {
    uint32_t lo = hi - c->anchor + 1u > el->hchunk ? hi - (uint32_t)el->hchunk + 1u : c->anchor;
    size_t got = 0;
    gz_chain_result r = el_fetch_headers(el, lo, hi - lo + 1u, &got);
    if (r == GZ_CHAIN_NOT_FOUND || (r == GZ_CHAIN_OK && got != hi - lo + 1u)) return GZ_CHAIN_MALFORMED;
    if (r != GZ_CHAIN_OK) return r;
    for (size_t i = got; i-- > 0;) {
      uint8_t h[GZ_HASH_LEN];
      gz_header_hash(el->hbuf[i], h);
      if (memcmp(h, c->hash[lo + i - c->base], GZ_HASH_LEN) == 0) {
        *fork = lo + (uint32_t)i;
        return GZ_CHAIN_OK;
      }
    }
    if (lo == c->anchor) return GZ_CHAIN_BAD_PROOF; /* not even the checkpoint: another chain */
    hi = lo - 1u;
  }
}

/*
 * Holds the server's tip (height, header with its proof of work already
 * checked) to the held chain. On the held chain at or below its top: fine
 * (a server behind). Above: the headers in between must link it to the
 * held top. On another branch: the branch from the fork point must link and
 * carry more work than the held one above that point, and then replaces it;
 * with no more work, or forking below the checkpoint, nothing the server
 * says is believed (GZ_CHAIN_BAD_PROOF) and the held chain stays.
 */
static gz_chain_result el_chain_sync(electrum *el, uint32_t height, const uint8_t tip[GZ_HEADER_LEN]) {
  el_chain *c = &el->chain;
  uint8_t tip_hash[GZ_HASH_LEN];
  gz_header_hash(tip, tip_hash);
  if (height < c->anchor) return GZ_CHAIN_BAD_PROOF; /* its chain leaves out the checkpoint */
  if (height == c->anchor && memcmp(c->hash[height - c->base], tip_hash, GZ_HASH_LEN) != 0)
    return GZ_CHAIN_BAD_PROOF; /* another block at the checkpoint */
  if ((uint64_t)height - c->base + 1u > GZ_ELECTRUM_MAX_HELD_HEADERS) return GZ_CHAIN_TOO_LARGE;
  uint32_t top = chain_top(c);
  if (height <= top && memcmp(c->hash[height - c->base], tip_hash, GZ_HASH_LEN) == 0)
    return GZ_CHAIN_OK;
  uint32_t fork = top;
  bool extends = height > top;
  uint8_t(*hash)[GZ_HASH_LEN] = NULL;
  uint32_t *bits = NULL;
  gz_chain_result r = GZ_CHAIN_OK;
  if (extends) {
    r = el_fetch_branch(el, top, height, c->hash[top - c->base], tip_hash, &hash, &bits);
    if (r == GZ_CHAIN_BAD_PROOF) extends = false; /* perhaps another branch: look for the fork */
    else if (r != GZ_CHAIN_OK) return r;
  }
  if (!extends) {
    if (top == c->anchor) return GZ_CHAIN_BAD_PROOF; /* nothing above the checkpoint to replace */
    r = el_find_fork(el, height - 1u < top ? height - 1u : top, &fork);
    if (r != GZ_CHAIN_OK) return r;
    r = el_fetch_branch(el, fork, height, c->hash[fork - c->base], tip_hash, &hash, &bits);
    if (r != GZ_CHAIN_OK) return r;
    if (fork < top) {
      /* a branch replacing held headers must carry more work than they do */
      BN_CTX *bc = BN_CTX_new();
      BIGNUM *mine = BN_new(), *theirs = BN_new();
      bool ok = bc != NULL && mine != NULL && theirs != NULL;
      for (uint32_t h = fork + 1u; ok && h <= top; h++) ok = add_work(mine, c->bits[h - c->base], bc);
      for (uint32_t h = fork + 1u; ok && h <= height; h++) ok = add_work(theirs, bits[h - fork - 1u], bc);
      bool more = ok && BN_cmp(theirs, mine) > 0;
      BN_free(mine);
      BN_free(theirs);
      BN_CTX_free(bc);
      if (!ok) r = GZ_CHAIN_NO_MEMORY;
      else if (!more) r = GZ_CHAIN_BAD_PROOF; /* a branch with no more work: cannot know */
    }
  }
  size_t n = (size_t)(height - c->base) + 1u;
  if (r == GZ_CHAIN_OK && !chain_reserve(c, n)) r = GZ_CHAIN_NO_MEMORY;
  if (r == GZ_CHAIN_OK) {
    size_t at = (size_t)(fork - c->base) + 1u;
    memcpy(c->hash + at, hash, (n - at) * sizeof *hash);
    memcpy(c->bits + at, bits, (n - at) * sizeof *bits);
    c->n = n;
  }
  free(hash);
  free(bits);
  return r;
}

/* Extends the held chain down to `height` (below the checkpoint): each
 * header must be the one the header above it names. */
static gz_chain_result el_chain_down(electrum *el, uint32_t height) {
  el_chain *c = &el->chain;
  if ((uint64_t)chain_top(c) - height + 1u > GZ_ELECTRUM_MAX_HELD_HEADERS) return GZ_CHAIN_TOO_LARGE;
  uint8_t header[GZ_HEADER_LEN], h[GZ_HASH_LEN];
  gz_chain_result r = el_fetch_header(el, c->base, header);
  if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_MALFORMED;
  if (r != GZ_CHAIN_OK) return r;
  gz_header_hash(header, h);
  if (memcmp(h, c->hash[0], GZ_HASH_LEN) != 0) return GZ_CHAIN_BAD_PROOF;
  uint8_t want[GZ_HASH_LEN];
  memcpy(want, header + 4, GZ_HASH_LEN); /* the hash of the block below */
  while (c->base > height) {
    uint32_t lo = c->base - height > el->hchunk ? c->base - (uint32_t)el->hchunk : height;
    uint32_t count = c->base - lo;
    size_t got = 0;
    r = el_fetch_headers(el, lo, count, &got);
    if (r == GZ_CHAIN_NOT_FOUND || (r == GZ_CHAIN_OK && got != count)) return GZ_CHAIN_MALFORMED;
    if (r != GZ_CHAIN_OK) return r;
    for (size_t i = got; i-- > 0;) {
      gz_header_hash(el->hbuf[i], h);
      if (memcmp(h, want, GZ_HASH_LEN) != 0) return GZ_CHAIN_BAD_PROOF;
      memcpy(want, el->hbuf[i] + 4, GZ_HASH_LEN);
    }
    if (!chain_reserve(c, c->n + count)) return GZ_CHAIN_NO_MEMORY;
    memmove(c->hash + count, c->hash, c->n * sizeof *c->hash);
    memmove(c->bits + count, c->bits, c->n * sizeof *c->bits);
    for (size_t i = 0; i < got; i++) {
      gz_header_hash(el->hbuf[i], c->hash[i]);
      c->bits[i] = header_bits(el->hbuf[i]);
    }
    c->n += count;
    c->base = lo;
  }
  return GZ_CHAIN_OK;
}

static gz_chain_result el_tip_get(electrum *el, gz_chain_tip *out);

/*
 * A header by height, believed only if it is on the held chain: within the
 * held heights its hash must be the one held (the server's tip is read and
 * held first when the height is above them); below them the chain is first
 * extended down. Block 0 must be the network's genesis block.
 */
static gz_chain_result el_header(electrum *el, uint32_t height, uint8_t header[GZ_HEADER_LEN],
                                 uint8_t hash[GZ_HASH_LEN]) {
  for (size_t i = 0; i < el->nhc; i++) {
    if (el->hc[i].height == height) {
      memcpy(header, el->hc[i].header, GZ_HEADER_LEN);
      memcpy(hash, el->hc[i].hash, GZ_HASH_LEN);
      return GZ_CHAIN_OK;
    }
  }
  el_chain *c = &el->chain;
  gz_chain_tip tip;
  gz_chain_result r = el_tip_get(el, &tip);
  if (r != GZ_CHAIN_OK) return r;
  if (height > tip.height) return GZ_CHAIN_NOT_FOUND; /* above the server's own tip */
  if (height < c->base && height > 0) {
    r = el_chain_down(el, height);
    if (r != GZ_CHAIN_OK) return r;
  }
  /* read into a buffer of our own: nothing reaches the caller unless it passes */
  uint8_t got[GZ_HEADER_LEN], got_hash[GZ_HASH_LEN];
  r = el_fetch_header(el, height, got);
  if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_MALFORMED; /* below its tip, yet no block */
  if (r != GZ_CHAIN_OK) return r;
  gz_header_hash(got, got_hash);
  if (height < c->base) {
    uint8_t want[GZ_HASH_LEN];
    if (!gz_network_genesis(el->cfg.network, want) || memcmp(got_hash, want, GZ_HASH_LEN) != 0)
      return GZ_CHAIN_WRONG_NETWORK;
  } else if (memcmp(got_hash, c->hash[height - c->base], GZ_HASH_LEN) != 0) {
    return GZ_CHAIN_BAD_PROOF; /* not the block the held chain has there */
  }
  memcpy(header, got, GZ_HEADER_LEN);
  memcpy(hash, got_hash, GZ_HASH_LEN);
  if (el->nhc < EL_HCACHE) {
    el_hc *hc = &el->hc[el->nhc++];
    hc->height = height;
    memcpy(hc->header, got, GZ_HEADER_LEN);
    memcpy(hc->hash, got_hash, GZ_HASH_LEN);
  }
  return GZ_CHAIN_OK;
}

/* The tip, from blockchain.headers.subscribe: its header's proof of work
 * checked, and held to the held chain (el_chain_sync) before it is used. */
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
  r = el_chain_sync(el, h, header);
  if (r != GZ_CHAIN_OK) return r;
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

/* A transaction of any size up to the consensus limit: into el->tx if it
 * fits, else into a buffer of its own (*owned: free it). */
static gz_chain_result el_fetch_tx_any(electrum *el, const uint8_t txid[GZ_HASH_LEN], uint8_t **raw,
                                       size_t *len, bool *owned) {
  *raw = el->tx;
  *owned = false;
  *len = 0;
  gz_chain_result r = el_fetch_tx(el, txid, el->tx, el->tx_cap, len);
  if (r != GZ_CHAIN_TOO_LARGE) return r;
  uint8_t *big = malloc(GZ_TX_CONSENSUS_MAX_BYTES);
  if (big == NULL) return GZ_CHAIN_NO_MEMORY;
  r = el_fetch_tx_large(el, txid, big, GZ_TX_CONSENSUS_MAX_BYTES, len);
  if (r != GZ_CHAIN_OK) {
    free(big);
    return r;
  }
  *raw = big;
  *owned = true;
  return GZ_CHAIN_OK;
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
    if (s == NULL) {
      /* the table is full: polled, with no status to hold the history to
       * (each coin is still checked against its transaction and block) */
      el->polled++;
      return el_history(el, sh, count);
    }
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

static gz_chain_result el_id_from_pos(electrum *el, uint32_t height, uint32_t pos, bool merkle,
                                      uint8_t txid[GZ_HASH_LEN], gz_merkle_proof *proof);

/*
 * The depth of the block's Merkle tree, pinned by its coinbase: the
 * transaction at position 0 (id_from_pos with its branch) must reach the
 * header's root, and its bytes, fetched, must hash to that id and be a
 * coinbase (so it is no 64-byte "transaction" made of two inner nodes).
 * Every transaction of the block sits at that depth.
 */
static gz_chain_result el_block_depth(electrum *el, uint32_t height, const uint8_t header[GZ_HEADER_LEN],
                                      const uint8_t block[GZ_HASH_LEN], uint32_t *depth,
                                      uint8_t coinbase[GZ_HASH_LEN]) {
  for (size_t i = 0; i < EL_DCACHE; i++) {
    const el_dc *d = &el->dc[i];
    if (d->used && memcmp(d->block, block, GZ_HASH_LEN) == 0) {
      *depth = d->depth;
      memcpy(coinbase, d->coinbase, GZ_HASH_LEN);
      return GZ_CHAIN_OK;
    }
  }
  gz_merkle_proof proof;
  uint8_t cb[GZ_HASH_LEN];
  memset(&proof, 0, sizeof proof);
  gz_chain_result r = el_id_from_pos(el, height, 0, true, cb, &proof);
  if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_MALFORMED; /* a block with no coinbase */
  if (r != GZ_CHAIN_OK) return r;
  proof.block_height = height;
  proof.pos = 0;
  if (!gz_merkle_verify(cb, &proof, header)) return GZ_CHAIN_BAD_PROOF;
  uint8_t *raw;
  size_t len;
  bool owned;
  r = el_fetch_tx_any(el, cb, &raw, &len, &owned);
  if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_MALFORMED; /* in the block, yet withheld */
  if (r != GZ_CHAIN_OK) return r;
  bool is_cb = gz_tx_is_coinbase(raw, len);
  if (owned) free(raw);
  if (!is_cb) return GZ_CHAIN_BAD_PROOF; /* Kills el2-depth-coinbase. */
  el_dc *d = &el->dc[el->dc_next];
  el->dc_next = (el->dc_next + 1) % EL_DCACHE;
  d->used = true;
  d->depth = proof.depth;
  memcpy(d->block, block, GZ_HASH_LEN);
  memcpy(d->coinbase, cb, GZ_HASH_LEN);
  *depth = proof.depth;
  memcpy(coinbase, cb, GZ_HASH_LEN);
  return GZ_CHAIN_OK;
}

/*
 * A confirmation claimed by the server at `height`, checked before it is
 * believed: the height is not above the server's own tip; the header there
 * is on the held chain (linked to the checkpoint through headers that met
 * their proof of work); the Merkle branch the server gives leads from the
 * txid to that header's root; and the branch has the depth the block's
 * coinbase pinned, with the transaction at position 0 exactly when it is
 * that coinbase. `txid` must come from bytes fetched and hashed by the
 * caller (`is_coinbase` says what they were), so it is a real transaction,
 * never an inner node of the tree. Writes the block hash. GZ_CHAIN_BAD_PROOF
 * if a check fails.
 */
static gz_chain_result el_check_confirmed(electrum *el, const uint8_t txid[GZ_HASH_LEN],
                                          bool is_coinbase, uint32_t height,
                                          uint8_t block[GZ_HASH_LEN], uint32_t *tip_height,
                                          gz_merkle_proof *proof_out) {
  gz_chain_tip tip;
  uint8_t header[GZ_HEADER_LEN], cb[GZ_HASH_LEN];
  gz_merkle_proof proof;
  uint32_t depth = 0;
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
  r = el_block_depth(el, height, header, block, &depth, cb);
  if (r != GZ_CHAIN_OK) return r;
  if (proof.depth != depth) return GZ_CHAIN_BAD_PROOF; /* Kills el2-depth-pinned. */
  if (proof.pos == 0 ? memcmp(txid, cb, GZ_HASH_LEN) != 0 : is_coinbase)
    return GZ_CHAIN_BAD_PROOF; /* Kills el2-coinbase-pos. */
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
                                 uint32_t *height, bool *is_coinbase) {
  size_t len = 0;
  uint8_t *raw = NULL;
  bool owned = false;
  *where = EL_TX_UNKNOWN;
  *height = 0;
  *is_coinbase = false;
  gz_chain_result r = el_fetch_tx_any(el, txid, &raw, &len, &owned);
  if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_OK; /* unknown to the server */
  if (r != GZ_CHAIN_OK) return r;
  *is_coinbase = gz_tx_is_coinbase(raw, len);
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
  bool is_cb;
  el_begin(el);
  gz_chain_result r = el_locate(el, txid, &where, &height, &is_cb);
  if (r != GZ_CHAIN_OK) return r;
  if (where == EL_TX_UNKNOWN) {
    out->state = GZ_TX_UNKNOWN;
    return GZ_CHAIN_OK;
  }
  if (where == EL_TX_MEMPOOL) {
    out->state = GZ_TX_MEMPOOL;
    return GZ_CHAIN_OK;
  }
  r = el_check_confirmed(el, txid, is_cb, height, out->block_hash, &tip_height, NULL);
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
  bool is_cb;
  el_begin(el);
  gz_chain_result r = el_locate(el, txid, &where, &height, &is_cb);
  if (r != GZ_CHAIN_OK) return r;
  if (where != EL_TX_CONFIRMED) return GZ_CHAIN_NOT_FOUND;
  return el_check_confirmed(el, txid, is_cb, height, block, NULL, out);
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

/*
 * A coin as the server lists it, held to its transaction: the bytes are
 * fetched and must hash to the txid (gz_txid_from_raw, which also refuses a
 * 64-byte transaction), and output `vout` must exist, pay exactly this
 * script and exactly the value listed. A transaction the server lists but
 * withholds is no answer (GZ_CHAIN_MALFORMED); a coin that does not match
 * its transaction is GZ_CHAIN_BAD_PROOF.
 */
static gz_chain_result el_check_coin(electrum *el, const gz_el_utxo *u, const uint8_t *script,
                                     size_t script_len, bool *is_coinbase) {
  uint8_t *raw;
  size_t len;
  bool owned;
  gz_chain_result r = el_fetch_tx_any(el, u->txid, &raw, &len, &owned);
  if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_MALFORMED; /* Kills el2-coin-withheld. */
  if (r != GZ_CHAIN_OK) return r;
  const uint8_t *s;
  size_t slen;
  uint64_t value;
  bool ok = gz_el_tx_output(raw, len, u->vout, &s, &slen, &value) && /* Kills el2-coin-vout. */
            value == u->value &&                                    /* Kills el2-coin-value. */
            slen == script_len && memcmp(s, script, slen) == 0;     /* Kills el2-coin-script. */
  *is_coinbase = gz_tx_is_coinbase(raw, len);
  if (owned) free(raw);
  return ok ? GZ_CHAIN_OK : GZ_CHAIN_BAD_PROOF;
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
  /* every coin held to its transaction, and every confirmation to its
   * block on the held chain, before it is believed */
  for (size_t i = 0; i < nu; i++) {
    const gz_el_utxo *u = &el->utxos[i];
    gz_chain_output *o = &out[i];
    memset(o, 0, sizeof *o);
    memcpy(o->txid, u->txid, GZ_HASH_LEN);
    o->vout = u->vout;
    o->value = u->value;
    bool is_cb = false;
    r = el_check_coin(el, u, script, script_len, &is_cb);
    if (r == GZ_CHAIN_OK && u->height != 0)
      r = el_check_confirmed(el, u->txid, is_cb, u->height, o->block_hash, NULL, NULL);
    if (r != GZ_CHAIN_OK) {
      memset(out, 0, nu * sizeof *out);
      return r;
    }
    if (u->height == 0) continue;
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

/* The place of an output's scan: its own, or the one used longest ago, emptied. NULL: no memory, and nothing is kept. */
static el_scan *scan_of(electrum *el, const uint8_t txid[GZ_HASH_LEN], uint32_t vout) {
  el_scan *s = &el->scan[0];
  for (size_t i = 0; i < EL_SCANS; i++) {
    el_scan *x = &el->scan[i];
    if (x->used != 0 && x->vout == vout && memcmp(x->txid, txid, GZ_HASH_LEN) == 0) {
      x->used = ++el->scan_uses;
      return x;
    }
    if (x->used < s->used) s = x;
  }
  if (s->not_it == NULL && (s->not_it = malloc(GZ_ELECTRUM_MAX_SPEND_SCAN * sizeof *s->not_it)) == NULL) return NULL;
  s->used = ++el->scan_uses;
  s->n = 0;
  s->vout = vout;
  memcpy(s->txid, txid, GZ_HASH_LEN);
  return s;
}

static bool scan_has(const el_scan *s, const uint8_t txid[GZ_HASH_LEN]) {
  for (size_t i = 0; s != NULL && i < s->n; i++)
    if (memcmp(s->not_it[i], txid, GZ_HASH_LEN) == 0) return true;
  return false;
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
  el_scan *seen = nh >= EL_SCAN_FROM ? scan_of(el, txid, vout) : NULL;
  for (size_t i = 0; i < nh; i++) {
    gz_el_hist h = el->hist[i]; /* copied: the list is reused by the calls below */
    if (memcmp(h.txid, txid, GZ_HASH_LEN) == 0) continue;
    if (++scanned > GZ_ELECTRUM_MAX_SPEND_SCAN) return GZ_CHAIN_TOO_LARGE;
    if (scan_has(seen, h.txid)) continue;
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
        /* it spends an output, so it is no coinbase */
        r = el_check_confirmed(el, h.txid, false, (uint32_t)h.height, o.block_hash, NULL, NULL);
        if (r != GZ_CHAIN_OK) return r;
        o.confirmed = true;
        o.height = (uint32_t)h.height;
      }
      *out = o;
      return GZ_CHAIN_OK;
    }
    if (seen != NULL && seen->n < GZ_ELECTRUM_MAX_SPEND_SCAN) memcpy(seen->not_it[seen->n++], h.txid, GZ_HASH_LEN);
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
    for (uint32_t attempt = 0; attempt < (el->one_try ? 1 : el->cfg.max_attempts) && el->conn == NULL; attempt++) {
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

static void el_by_turns(void *ctx, const gz_chain_turns *t) {
  electrum *el = ctx;
  el->one_try = t != NULL;
  if (t != NULL) el->turns = *t;
}
static uint64_t el_paced_ms(void *ctx) { return ((electrum *)ctx)->paced_total; }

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
  free(el->hbuf);
  free(el->chain.hash);
  free(el->chain.bits);
  free(el->part.hash);
  free(el->part.bits);
  for (size_t i = 0; i < EL_SCANS; i++) free(el->scan[i].not_it);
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
    .by_turns = el_by_turns,
    .paced_ms = el_paced_ms,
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
      cfg->max_subscriptions > GZ_ELECTRUM_MAX_SUBSCRIPTIONS ||
      (cfg->has_checkpoint && cfg->checkpoint_height > GZ_MAX_HEIGHT) ||
      (cfg->cert_pinned && !cfg->tls))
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
  el->hchunk = (el->rx_cap - EL_CAP_SMALL - 1u) / (EL_HEADER_HEX + 3u);
  if (el->hchunk > GZ_EL_HEADERS_MAX) el->hchunk = GZ_EL_HEADERS_MAX;
  el->hbuf = malloc(el->hchunk * sizeof *el->hbuf);
  /* the held chain starts as the checkpoint alone (the genesis block if none) */
  el->chain.base = el->chain.anchor = cfg->has_checkpoint ? cfg->checkpoint_height : 0;
  el->chain.n = 1;
  bool chain_ok = chain_reserve(&el->chain, 1);
  if (chain_ok) {
    el->chain.bits[0] = 0; /* never compared: the checkpoint is never replaced */
    if (cfg->has_checkpoint)
      memcpy(el->chain.hash[0], cfg->checkpoint_hash, GZ_HASH_LEN);
    else
      chain_ok = gz_network_genesis(cfg->network, el->chain.hash[0]);
  }
  if (el->rx == NULL || el->toks == NULL || el->subs == NULL || el->hist == NULL ||
      el->utxos == NULL || el->tx == NULL || el->hbuf == NULL || !chain_ok) {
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
  out->polled = el->polled;
  out->held_base = el->chain.base;
  out->held_top = chain_top(&el->chain);
  out->cert_refused = el->cert_refused;
  out->cert_seen_known = el->cert_seen_known;
  memcpy(out->cert_seen, el->cert_seen, GZ_HASH_LEN);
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

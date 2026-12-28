/* The made-up chain and the scripted fake Electrum servers. See fake_electrum.h. */
#include "fake_electrum.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../json.h"

#define REGTEST_BITS 0x207fffffu

static void put32(uint8_t *p, uint32_t v) {
  for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static void plain_hex(const uint8_t *in, size_t len, char *out) {
  static const char digits[] = "0123456789abcdef";
  for (size_t i = 0; i < len; i++) {
    out[2 * i] = digits[in[i] >> 4];
    out[2 * i + 1] = digits[in[i] & 15];
  }
  out[2 * len] = '\0';
}

static void die(const char *why) {
  fprintf(stderr, "fake electrum: %s\n", why);
  exit(2);
}

/* ---- the world -------------------------------------------------------------- */

void fe_script_hash(const uint8_t *script, size_t len, uint8_t out[GZ_HASH_LEN]) {
  gz_script_hash(script, len, out); /* SHA-256 once, as the protocol defines */
}

void fw_merkle(const uint8_t (*ids)[GZ_HASH_LEN], int n, int pos, uint8_t (*branch)[GZ_HASH_LEN],
               int *depth, uint8_t root[GZ_HASH_LEN]) {
  uint8_t row[FW_BLOCK_TXS + 1][GZ_HASH_LEN];
  int len = n, d = 0;
  memcpy(row, ids, (size_t)n * GZ_HASH_LEN);
  while (len > 1) {
    if (len % 2) memcpy(row[len], row[len - 1], GZ_HASH_LEN); /* Bitcoin copies the last of an odd row */
    if (branch != NULL) memcpy(branch[d], row[pos ^ 1], GZ_HASH_LEN);
    d++;
    int next = (len + 1) / 2;
    for (int i = 0; i < next; i++) {
      uint8_t pair[64];
      memcpy(pair, row[2 * i], 32);
      memcpy(pair + 32, row[2 * i + 1], 32);
      gz_sha256d(pair, 64, row[i]);
    }
    len = next;
    pos /= 2;
  }
  if (depth != NULL) *depth = d;
  if (root != NULL) memcpy(root, row[0], GZ_HASH_LEN);
}

static void serialize(fw_tx *t, bool coinbase, uint32_t tag) {
  uint8_t *o = t->raw;
  size_t p = 0;
  put32(o + p, coinbase ? 1 : 2);
  p += 4;
  o[p++] = (uint8_t)t->nin;
  for (int i = 0; i < t->nin; i++) {
    memcpy(o + p, t->prev[i], GZ_HASH_LEN);
    p += 32;
    put32(o + p, t->prev_vout[i]);
    p += 4;
    if (coinbase) {
      o[p++] = 5;
      put32(o + p, tag);
      p += 4;
      o[p++] = 0x51;
    } else {
      o[p++] = 0;
    }
    memset(o + p, 0xff, 4);
    p += 4;
  }
  o[p++] = (uint8_t)t->nout;
  for (int i = 0; i < t->nout; i++) {
    for (int k = 0; k < 8; k++) o[p + (size_t)k] = (uint8_t)(t->value[i] >> (8 * k));
    p += 8;
    o[p++] = (uint8_t)t->script_len[i];
    memcpy(o + p, t->script[i], t->script_len[i]);
    p += t->script_len[i];
  }
  put32(o + p, 0);
  p += 4;
  t->len = p;
  if (!gz_txid_from_raw(t->raw, t->len, t->id)) die("a made-up transaction does not parse");
}

int fw_tx_new(fw_world *w, int nin, const uint8_t (*prev)[GZ_HASH_LEN], const uint32_t *vout,
              int nout, const fw_out *outs) {
  if (w->ntx >= FW_MAX_TXS || nin < 1 || nin > FW_MAX_IO || nout < 1 || nout > FW_MAX_IO)
    die("too many transactions");
  fw_tx *t = &w->tx[w->ntx];
  memset(t, 0, sizeof *t);
  t->nin = nin;
  t->nout = nout;
  for (int i = 0; i < nin; i++) {
    memcpy(t->prev[i], prev[i], GZ_HASH_LEN);
    t->prev_vout[i] = vout[i];
  }
  for (int i = 0; i < nout; i++) {
    if (outs[i].script_len > sizeof t->script[i]) die("script too long");
    memcpy(t->script[i], outs[i].script, outs[i].script_len);
    t->script_len[i] = outs[i].script_len;
    t->value[i] = outs[i].value;
  }
  serialize(t, false, 0);
  return w->ntx++;
}

static int coinbase_new(fw_world *w, uint32_t tag) {
  if (w->ntx >= FW_MAX_TXS) die("too many transactions");
  fw_tx *t = &w->tx[w->ntx];
  memset(t, 0, sizeof *t);
  t->nin = 1;
  t->nout = 1;
  memset(t->prev[0], 0, GZ_HASH_LEN);
  t->prev_vout[0] = 0xffffffffu;
  t->script[0][0] = 0x51;
  t->script_len[0] = 1;
  t->value[0] = 5000000000u;
  serialize(t, true, tag);
  return w->ntx++;
}

static void grind(uint8_t h[GZ_HEADER_LEN]) {
  for (uint32_t nonce = 0;; nonce++) {
    put32(h + 76, nonce);
    if (gz_header_check_pow(h, GZ_NET_REGTEST) == GZ_POW_OK) return;
  }
}

void fw_weaken(uint8_t h[GZ_HEADER_LEN]) {
  do {
    h[76]++;
  } while (gz_header_check_pow(h, GZ_NET_REGTEST) == GZ_POW_OK);
}

void fw_init(fw_world *w) {
  memset(w, 0, sizeof *w);
  /* the regtest genesis block: its header, byte for byte */
  static const char root[] = "4a5e1e4baab89f3a32518a88c31bc87f618f76673e2cc77ab2127b7afdeda33b";
  fw_block *g = &w->blk[0];
  put32(g->header, 1);
  if (!gz_hash_from_hex(root, 64, g->header + 36)) die("genesis root");
  put32(g->header + 68, 1296688602u);
  put32(g->header + 72, REGTEST_BITS);
  put32(g->header + 76, 2);
  gz_header_hash(g->header, g->id);
  uint8_t want[GZ_HASH_LEN];
  if (!gz_network_genesis(GZ_NET_REGTEST, want) || memcmp(want, g->id, GZ_HASH_LEN) != 0)
    die("the regtest genesis header does not hash to the regtest genesis (regtest allowed?)");
  g->ntx = 0; /* its coinbase is never asked for */
  w->nblk = 1;
  w->chain[0][0] = w->chain[1][0] = 0;
}

uint32_t fw_mine(fw_world *w, int branch, const int *txs, int ntx) {
  uint32_t height = w->top[branch] + 1;
  if (height > FW_MAX_HEIGHT || w->nblk >= FW_MAX_BLOCKS || ntx + 1 > FW_BLOCK_TXS) die("world full");
  fw_block *b = &w->blk[w->nblk];
  memset(b, 0, sizeof *b);
  b->height = height;
  b->tx[0] = coinbase_new(w, (uint32_t)w->nblk << 8 | (uint32_t)branch);
  for (int i = 0; i < ntx; i++) b->tx[i + 1] = txs[i];
  b->ntx = ntx + 1;
  uint8_t ids[FW_BLOCK_TXS][GZ_HASH_LEN];
  for (int i = 0; i < b->ntx; i++) memcpy(ids[i], w->tx[b->tx[i]].id, GZ_HASH_LEN);
  const fw_block *prev = &w->blk[w->chain[branch][height - 1]];
  put32(b->header, 0x20000000u);
  memcpy(b->header + 4, prev->id, GZ_HASH_LEN);
  fw_merkle((const uint8_t(*)[GZ_HASH_LEN])ids, b->ntx, 0, NULL, NULL, b->header + 36);
  put32(b->header + 68, 1296688602u + 600u * height + (uint32_t)branch);
  put32(b->header + 72, REGTEST_BITS);
  grind(b->header);
  gz_header_hash(b->header, b->id);
  w->chain[branch][height] = w->nblk++;
  w->top[branch] = height;
  return height;
}

void fw_fork(fw_world *w, uint32_t height) {
  for (uint32_t h = 0; h <= height; h++) w->chain[1][h] = w->chain[0][h];
  w->top[1] = height;
}

const fw_block *fw_block_at(const fw_world *w, int branch, uint32_t height) {
  if (height > w->top[branch]) return NULL;
  return &w->blk[w->chain[branch][height]];
}

/* ---- a server's view -------------------------------------------------------- */

void fe_server_init(fe_server *s, fw_world *w, const char *host, int branch, uint32_t tip) {
  memset(s, 0, sizeof *s);
  s->w = w;
  s->host = host;
  s->branch = branch;
  s->tip = tip;
  s->minor = 4;
  s->lie.cut_from = -1;
  memset(s->key, 0x5c, GZ_HASH_LEN);
  s->key[0] = (uint8_t)host[0];
  s->in = malloc(FE_IO_MAX);
  s->out = malloc(FE_IO_MAX);
  if (s->in == NULL || s->out == NULL) die("no memory");
}

void fe_server_free(fe_server *s) {
  free(s->in);
  free(s->out);
  s->in = s->out = NULL;
}

static uint32_t view_top(const fe_server *s) {
  return s->tip < s->w->top[s->branch] ? s->tip : s->w->top[s->branch];
}

static const fw_block *view_block(const fe_server *s, uint32_t h) {
  if (h > view_top(s)) return NULL;
  return fw_block_at(s->w, s->branch, h);
}

static int tx_index(const fw_world *w, const uint8_t id[GZ_HASH_LEN]) {
  for (int i = 0; i < w->ntx; i++)
    if (memcmp(w->tx[i].id, id, GZ_HASH_LEN) == 0) return i;
  return -1;
}

/* 2: confirmed at *height, position *pos in *blk; 1: mempool; 0: not shown. */
static int where(const fe_server *s, int idx, uint32_t *height, const fw_block **blk, int *pos,
                 bool for_history) {
  bool hidden = s->hide[idx] && (for_history || !s->hide_from_history);
  if (hidden) return 0;
  for (uint32_t h = 1; h <= view_top(s); h++) {
    const fw_block *b = view_block(s, h);
    for (int k = 0; k < b->ntx; k++) {
      if (b->tx[k] != idx) continue;
      if (height) *height = h;
      if (blk) *blk = b;
      if (pos) *pos = k;
      return 2;
    }
  }
  return s->mempool[idx] ? 1 : 0;
}

/* The transactions the view shows, in chain order then mempool order. */
static int view_txs(const fe_server *s, int *list, int32_t *heights, bool for_history) {
  int n = 0;
  for (uint32_t h = 1; h <= view_top(s); h++) {
    const fw_block *b = view_block(s, h);
    for (int k = 0; k < b->ntx; k++) {
      if (s->hide[b->tx[k]] && (for_history || !s->hide_from_history)) continue;
      list[n] = b->tx[k];
      heights[n++] = (int32_t)h;
    }
  }
  for (int i = 0; i < s->w->ntx; i++) {
    if (!s->mempool[i] || (s->hide[i] && (for_history || !s->hide_from_history))) continue;
    if (where(s, i, NULL, NULL, NULL, for_history) == 2) continue;
    int32_t h = 0;
    const fw_tx *t = &s->w->tx[i];
    for (int k = 0; k < t->nin; k++) {
      int p = tx_index(s->w, t->prev[k]);
      if (p >= 0 && where(s, p, NULL, NULL, NULL, for_history) == 1) h = -1;
    }
    list[n] = i;
    heights[n++] = h;
  }
  return n;
}

static bool pays(const fw_tx *t, int out, const uint8_t sh[GZ_HASH_LEN]) {
  uint8_t mine[GZ_HASH_LEN];
  fe_script_hash(t->script[out], t->script_len[out], mine);
  return memcmp(mine, sh, GZ_HASH_LEN) == 0;
}

static bool touches(const fw_world *w, const fw_tx *t, const uint8_t sh[GZ_HASH_LEN]) {
  for (int i = 0; i < t->nout; i++)
    if (pays(t, i, sh)) return true;
  for (int i = 0; i < t->nin; i++) {
    int p = tx_index(w, t->prev[i]);
    if (p >= 0 && t->prev_vout[i] < (uint32_t)w->tx[p].nout && pays(&w->tx[p], (int)t->prev_vout[i], sh))
      return true;
  }
  return false;
}

typedef struct hist_entry {
  int tx; /* -1: the lie */
  int32_t height;
} hist_entry;

static const uint8_t *entry_id(const fe_server *s, const hist_entry *h) {
  return h->tx < 0 ? s->lie.txid : s->w->tx[h->tx].id;
}

static int history(const fe_server *s, const uint8_t sh[GZ_HASH_LEN], hist_entry *out) {
  int list[FW_MAX_TXS * 2];
  int32_t heights[FW_MAX_TXS * 2];
  int n = view_txs(s, list, heights, true), m = 0;
  bool lie = s->lie.on && memcmp(s->lie.sh, sh, GZ_HASH_LEN) == 0;
  for (int i = 0; i < n; i++) {
    /* the lie goes where its height puts it: confirmed in height order, the mempool last */
    if (lie && s->lie.height > 0 && (heights[i] <= 0 || heights[i] > s->lie.height)) {
      out[m].tx = -1;
      out[m++].height = s->lie.height;
      lie = false;
    }
    if (!touches(s->w, &s->w->tx[list[i]], sh)) continue;
    out[m].tx = list[i];
    out[m++].height = heights[i];
  }
  if (lie) {
    out[m].tx = -1;
    out[m++].height = s->lie.height;
  }
  return m;
}

/* The status, written independently of the backend's code: SHA-256 of
 * "txid:height:" for each entry, hex in the order the hash produced it. */
static bool status_of(const fe_server *s, const uint8_t sh[GZ_HASH_LEN], char out[65]) {
  hist_entry h[FW_MAX_TXS * 2];
  int n = history(s, sh, h);
  if (n == 0) return false;
  char text[FW_MAX_TXS * 2 * 80];
  size_t p = 0;
  for (int i = 0; i < n; i++) {
    char hex[65];
    gz_hash_to_hex(entry_id(s, &h[i]), hex);
    int ht = (int)h[i].height + (s->hist_shift && h[i].height > 0 ? 1 : 0);
    p += (size_t)snprintf(text + p, sizeof text - p, "%s:%d:", hex, ht);
  }
  if (s->status_lie) p = (size_t)snprintf(text, sizeof text, "a status of nothing");
  uint8_t digest[GZ_HASH_LEN];
  gz_script_hash((const uint8_t *)text, p, digest);
  plain_hex(digest, GZ_HASH_LEN, out);
  return true;
}

/* ---- the connection ------------------------------------------------------------ */

static bool drip_mode; /* the reply being sent goes out a byte at a time (single-threaded tests) */

static void emit(fe_server *s, const char *text, size_t len) {
  if (s->out_len + len > FE_IO_MAX) die("output buffer full");
  memcpy(s->out + s->out_len, text, len);
  s->out_len += len;
}

static void emitf(fe_server *s, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

static void emitf(fe_server *s, const char *fmt, ...) {
  static char buf[1 << 16];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  if (n < 0 || (size_t)n >= sizeof buf) die("reply too long");
  emit(s, buf, (size_t)n);
}

static void log_method(fe_server *s, const char *method) {
  size_t n = strlen(method);
  if (s->log_len + n + 2 >= FE_LOG_MAX) return;
  memcpy(s->log + s->log_len, method, n);
  s->log_len += n;
  s->log[s->log_len++] = '\n';
  s->log[s->log_len] = '\0';
}

unsigned fe_count(const fe_server *s, const char *method) {
  unsigned c = 0;
  size_t n = strlen(method);
  const char *p = s->log;
  while ((p = strstr(p, method)) != NULL) {
    bool start = p == s->log || p[-1] == '\n';
    if (start && p[n] == '\n') c++;
    p += n;
  }
  return c;
}

void fe_log_clear(fe_server *s) {
  s->log_len = 0;
  s->log[0] = '\0';
}

static void header_of(const fe_server *s, uint32_t h, uint8_t out[GZ_HEADER_LEN]) {
  memcpy(out, view_block(s, h)->header, GZ_HEADER_LEN);
  if (h == 0 && s->genesis_lie) {
    out[68] ^= 1; /* another time: another block 0, still meeting the target */
    for (uint32_t nonce = 0; gz_header_check_pow(out, GZ_NET_REGTEST) != GZ_POW_OK; nonce++) put32(out + 76, nonce);
  }
  if (s->weak_height != 0 && h == s->weak_height) fw_weaken(out);
  if (s->graft_height != 0 && h == s->graft_height) memcpy(out, s->graft, GZ_HEADER_LEN);
}

void fe_notify_tip(fe_server *s) {
  uint8_t hd[GZ_HEADER_LEN];
  char hex[161];
  if (!s->connected || !s->tip_sub) return;
  header_of(s, view_top(s), hd);
  plain_hex(hd, GZ_HEADER_LEN, hex);
  emitf(s,
        "{\"jsonrpc\":\"2.0\",\"method\":\"blockchain.headers.subscribe\",\"params\":[{\"height\":%u,"
        "\"hex\":\"%s\"}]}\n",
        view_top(s), hex);
}

void fe_notify_script(fe_server *s, const uint8_t sh[GZ_HASH_LEN]) {
  char hex[65], st[65];
  bool subscribed = false;
  for (int i = 0; i < s->nsubs && !subscribed; i++) subscribed = memcmp(s->subs[i], sh, GZ_HASH_LEN) == 0;
  if (!s->connected || !subscribed) return; /* a server notifies only what was subscribed */
  gz_hash_to_hex(sh, hex);
  bool has = status_of(s, sh, st);
  emitf(s, "{\"jsonrpc\":\"2.0\",\"method\":\"blockchain.scripthash.subscribe\",\"params\":[\"%s\",%s%s%s]}\n",
        hex, has ? "\"" : "", has ? st : "null", has ? "\"" : "");
}

void fe_notify_scripts(fe_server *s) {
  if (!s->connected) return;
  for (int i = 0; i < s->nsubs; i++) {
    char hex[65], st[65];
    gz_hash_to_hex(s->subs[i], hex);
    bool has = status_of(s, s->subs[i], st);
    emitf(s,
          "{\"jsonrpc\":\"2.0\",\"method\":\"blockchain.scripthash.subscribe\",\"params\":[\"%s\",%s%s%s]}"
          "\n",
          hex, has ? "\"" : "", has ? st : "null", has ? "\"" : "");
  }
}

/* The honest answer: a result (JSON text) or an error. */
typedef struct answer {
  bool error;
  int code;
  char text[1 << 15];
} answer;

static void set_error(answer *a, int code, const char *msg) {
  a->error = true;
  a->code = code;
  snprintf(a->text, sizeof a->text, "%s", msg);
}

static bool param_hash(const char *line, const gz_json_tok *t, uint8_t out[GZ_HASH_LEN]) {
  return t->type == GZ_JSON_STRING && gz_hash_from_hex(line + t->start, t->end - t->start, out);
}

static bool param_u32(const char *line, const gz_json_tok *t, uint32_t *out) {
  uint64_t v;
  if (!gz_json_u64(line, t, &v) || v > 0xffffffffu) return false;
  *out = (uint32_t)v;
  return true;
}

static void answer_request(fe_server *s, const char *line, const gz_json_tok *toks, const char *method,
                           size_t params, answer *a) {
  const gz_json_tok *p = &toks[params];
  const gz_json_tok *p0 = p->size > 0 ? &toks[params + 1] : NULL;
  const gz_json_tok *p1 = p->size > 1 ? &toks[p0->next] : NULL;
  const gz_json_tok *p2 = p->size > 2 ? &toks[p1->next] : NULL;
  uint8_t id[GZ_HASH_LEN];
  char hex[2 * FW_TX_MAX + 1];
  a->error = false;
  a->text[0] = '\0';
  if (strcmp(method, "server.version") == 0) {
    snprintf(a->text, sizeof a->text, "[\"FakeServer 1.0\",\"1.%u\"]", s->minor);
  } else if (strcmp(method, "blockchain.headers.subscribe") == 0) {
    uint8_t hd[GZ_HEADER_LEN];
    uint32_t top = s->claim_tip != 0 ? s->claim_tip : view_top(s);
    header_of(s, top, hd);
    if (s->tip_lie) memcpy(hd, s->graft, GZ_HEADER_LEN);
    if (s->weak_tip) fw_weaken(hd);
    plain_hex(hd, GZ_HEADER_LEN, hex);
    s->tip_sub = true;
    snprintf(a->text, sizeof a->text, "{\"height\":%u,\"hex\":\"%s\"}", top, hex);
  } else if (strcmp(method, "blockchain.block.headers") == 0) {
    uint32_t start, count;
    if (p0 == NULL || p1 == NULL || !param_u32(line, p0, &start) || !param_u32(line, p1, &count))
      return set_error(a, 1, "bad request");
    uint32_t top = view_top(s);
    uint32_t n = start > top ? 0 : (top - start + 1 < count ? top - start + 1 : count);
    if (n > 2016) n = 2016;
    if (s->headers_short && n > 0) n--;
    size_t at = (size_t)snprintf(a->text, sizeof a->text, "{\"count\":%u,%s", n, s->headers_list ? "\"headers\":[" : "\"hex\":\"");
    for (uint32_t k = 0; k < n; k++) {
      uint8_t hd[GZ_HEADER_LEN];
      header_of(s, start + k, hd);
      if (s->headers_list) at += (size_t)snprintf(a->text + at, sizeof a->text - at, "%s\"", k ? "," : "");
      plain_hex(hd, GZ_HEADER_LEN, a->text + at);
      at += 2 * GZ_HEADER_LEN;
      if (s->headers_list) at += (size_t)snprintf(a->text + at, sizeof a->text - at, "\"");
    }
    snprintf(a->text + at, sizeof a->text - at, "%s,\"max\":2016}", s->headers_list ? "]" : "\"");
  } else if (strcmp(method, "blockchain.block.header") == 0) {
    uint32_t h;
    if (p0 == NULL || !param_u32(line, p0, &h)) return set_error(a, 1, "bad request");
    if (view_block(s, h) == NULL) return set_error(a, 1, "height out of range");
    uint8_t hd[GZ_HEADER_LEN];
    header_of(s, h, hd);
    plain_hex(hd, GZ_HEADER_LEN, hex);
    snprintf(a->text, sizeof a->text, "\"%s\"", hex);
  } else if (strcmp(method, "blockchain.scripthash.subscribe") == 0 ||
             strcmp(method, "blockchain.scripthash.get_history") == 0 ||
             strcmp(method, "blockchain.scripthash.listunspent") == 0) {
    uint8_t sh[GZ_HASH_LEN];
    if (p0 == NULL || !param_hash(line, p0, sh)) return set_error(a, 1, "bad script hash");
    if (strstr(method, "subscribe") != NULL) {
      char st[65];
      bool known = false;
      for (int i = 0; i < s->nsubs; i++) known = known || memcmp(s->subs[i], sh, GZ_HASH_LEN) == 0;
      if (!known && s->nsubs < FE_MAX_SUBS) memcpy(s->subs[s->nsubs++], sh, GZ_HASH_LEN);
      if (!s->status_null && status_of(s, sh, st)) {
        snprintf(a->text, sizeof a->text, "\"%s\"", st);
      } else {
        snprintf(a->text, sizeof a->text, "null");
      }
      return;
    }
    hist_entry h[FW_MAX_TXS * 2];
    int n = history(s, sh, h);
    size_t at = 0;
    at += (size_t)snprintf(a->text + at, sizeof a->text - at, "[");
    bool first = true;
    if (strstr(method, "get_history") != NULL) {
      for (int i = 0; i < n; i++) {
        char t[65];
        gz_hash_to_hex(entry_id(s, &h[i]), t);
        int ht = (int)h[i].height + (s->hist_shift && h[i].height > 0 ? 1 : 0);
        at += (size_t)snprintf(a->text + at, sizeof a->text - at, "%s{\"tx_hash\":\"%s\",\"height\":%d%s}",
                               first ? "" : ",", t, ht, h[i].height <= 0 ? ",\"fee\":200" : "");
        first = false;
      }
    } else {
      /* unspent: outputs paying the script that nothing shown spends */
      for (int ii = 0; ii < n; ii++) {
        int i = s->utxo_reverse ? n - 1 - ii : ii;
        if (h[i].tx < 0) {
          char tx[65];
          gz_hash_to_hex(s->lie.txid, tx);
          at += (size_t)snprintf(a->text + at, sizeof a->text - at,
                                 "%s{\"tx_hash\":\"%s\",\"tx_pos\":%u,\"height\":%d,\"value\":%llu}",
                                 first ? "" : ",", tx, s->lie.vout, (int)s->lie.height,
                                 (unsigned long long)s->lie.value);
          first = false;
          continue;
        }
        const fw_tx *t = &s->w->tx[h[i].tx];
        for (int o = 0; o < t->nout; o++) {
          if (!pays(t, o, sh)) continue;
          bool spent = false;
          int list[FW_MAX_TXS * 2];
          int32_t heights[FW_MAX_TXS * 2];
          int m = view_txs(s, list, heights, true);
          for (int k = 0; k < m && !spent; k++) {
            const fw_tx *c = &s->w->tx[list[k]];
            for (int q = 0; q < c->nin; q++)
              spent = spent || (memcmp(c->prev[q], t->id, GZ_HASH_LEN) == 0 && c->prev_vout[q] == (uint32_t)o);
          }
          if (spent) continue;
          char tx[65];
          gz_hash_to_hex(t->id, tx);
          at += (size_t)snprintf(a->text + at, sizeof a->text - at,
                                 "%s{\"tx_hash\":\"%s\",\"tx_pos\":%d,\"height\":%d,\"value\":%llu}",
                                 first ? "" : ",", tx, o + s->utxo_vout_delta, h[i].height > 0 ? (int)h[i].height : 0,
                                 (unsigned long long)((int64_t)t->value[o] + s->utxo_value_delta));
          first = false;
        }
      }
    }
    snprintf(a->text + at, sizeof a->text - at, "]");
  } else if (strcmp(method, "blockchain.transaction.get") == 0) {
    if (p0 == NULL || !param_hash(line, p0, id)) return set_error(a, 1, "bad txid");
    if (s->lie.on && memcmp(id, s->lie.txid, GZ_HASH_LEN) == 0) {
      if (s->lie.raw_len == 0) return set_error(a, 2, "daemon error: No such mempool or blockchain transaction");
      plain_hex(s->lie.raw, s->lie.raw_len, hex);
      snprintf(a->text, sizeof a->text, "\"%s\"", hex);
      return;
    }
    int i = tx_index(s->w, id);
    if (i < 0 || where(s, i, NULL, NULL, NULL, false) == 0 || s->withhold[i])
      return set_error(a, 2, "daemon error: No such mempool or blockchain transaction");
    plain_hex(s->w->tx[i].raw, s->w->tx[i].len, hex);
    snprintf(a->text, sizeof a->text, "\"%s\"", hex);
  } else if (strcmp(method, "blockchain.transaction.get_merkle") == 0) {
    uint32_t h, height = 0;
    const fw_block *b = NULL;
    int pos = 0;
    if (p0 == NULL || p1 == NULL || !param_hash(line, p0, id) || !param_u32(line, p1, &h))
      return set_error(a, 1, "bad request");
    int i = tx_index(s->w, id), cut = 0;
    if (s->lie.on && memcmp(id, s->lie.txid, GZ_HASH_LEN) == 0 && s->lie.cut_from >= 0) {
      i = s->lie.cut_from;
      cut = s->lie.cut;
    }
    if (i < 0 || where(s, i, &height, &b, &pos, false) != 2 || height != h)
      return set_error(a, 1, "tx not in block at height");
    uint8_t ids[FW_BLOCK_TXS][GZ_HASH_LEN], br[FW_BLOCK_TXS][GZ_HASH_LEN];
    int depth;
    for (int k = 0; k < b->ntx; k++) memcpy(ids[k], s->w->tx[b->tx[k]].id, GZ_HASH_LEN);
    fw_merkle((const uint8_t(*)[GZ_HASH_LEN])ids, b->ntx, pos, br, &depth, NULL);
    if ((s->bad_merkle || s->bad_tx_merkle) && depth > 0) br[0][5] ^= 0x40;
    size_t at = (size_t)snprintf(a->text, sizeof a->text, "{\"block_height\":%u,\"merkle\":[", h);
    pos >>= cut;
    for (int k = cut; k < depth; k++) {
      char t[65];
      gz_hash_to_hex(br[k], t);
      at += (size_t)snprintf(a->text + at, sizeof a->text - at, "%s\"%s\"", k > cut ? "," : "", t);
    }
    snprintf(a->text + at, sizeof a->text - at, "],\"pos\":%d}", pos);
  } else if (strcmp(method, "blockchain.transaction.id_from_pos") == 0) {
    uint32_t h, pos;
    bool merkle = p2 != NULL && p2->type == GZ_JSON_TRUE;
    if (p0 == NULL || p1 == NULL || !param_u32(line, p0, &h) || !param_u32(line, p1, &pos))
      return set_error(a, 1, "bad request");
    const fw_block *b = view_block(s, h);
    if (b == NULL) return set_error(a, 1, "height out of range");
    int count = b->ntx - (s->short_count && b->ntx > 1 ? 1 : 0);
    if (pos >= (uint32_t)count) return set_error(a, 1, "tx position out of range");
    uint8_t ids[FW_BLOCK_TXS][GZ_HASH_LEN], br[FW_BLOCK_TXS][GZ_HASH_LEN];
    int depth;
    char t[65];
    for (int k = 0; k < b->ntx; k++) memcpy(ids[k], s->w->tx[b->tx[k]].id, GZ_HASH_LEN);
    gz_hash_to_hex(ids[pos], t);
    if (!merkle) {
      snprintf(a->text, sizeof a->text, "\"%s\"", t);
      return;
    }
    fw_merkle((const uint8_t(*)[GZ_HASH_LEN])ids, b->ntx, (int)pos, br, &depth, NULL);
    if (s->bad_merkle && depth > 0) br[0][5] ^= 0x40;
    size_t at = (size_t)snprintf(a->text, sizeof a->text, "{\"tx_hash\":\"%s\",\"merkle\":[", t);
    for (int k = 0; k < depth; k++) {
      char n[65];
      gz_hash_to_hex(br[k], n);
      at += (size_t)snprintf(a->text + at, sizeof a->text - at, "%s\"%s\"", k ? "," : "", n);
    }
    snprintf(a->text + at, sizeof a->text - at, "]}");
  } else if (strcmp(method, "blockchain.transaction.broadcast") == 0) {
    uint8_t raw[FW_TX_MAX];
    size_t n = 0;
    s->broadcasts++;
    if (p0 == NULL || p0->type != GZ_JSON_STRING ||
        !gz_hex_decode(line + p0->start, p0->end - p0->start, raw, sizeof raw, &n) ||
        !gz_txid_from_raw(raw, n, id))
      return set_error(a, 1, "TX decode failed");
    if (s->reject != NULL) return set_error(a, 1, s->reject);
    int i = tx_index(s->w, id);
    if (i >= 0 && where(s, i, NULL, NULL, NULL, false) == 0) s->mempool[i] = true;
    char t[65];
    gz_hash_to_hex(id, t);
    snprintf(a->text, sizeof a->text, "\"%s\"", t);
  } else if (strcmp(method, "blockchain.transaction.broadcast_package") == 0) {
    s->packages++;
    if (s->minor < 6) return set_error(a, -32601, "unknown method");
    uint8_t ids[2][GZ_HASH_LEN];
    if (p0 == NULL || p0->type != GZ_JSON_ARRAY || p0->size != 2) return set_error(a, 1, "bad package");
    size_t q = params + 2;
    for (int k = 0; k < 2; k++) {
      uint8_t raw[FW_TX_MAX];
      size_t n = 0;
      const gz_json_tok *t = &toks[q];
      if (t->type != GZ_JSON_STRING || !gz_hex_decode(line + t->start, t->end - t->start, raw, sizeof raw, &n) ||
          !gz_txid_from_raw(raw, n, ids[k]))
        return set_error(a, 1, "bad package");
      q = t->next;
    }
    if (s->reject != NULL) {
      char t[65];
      gz_hash_to_hex(ids[0], t);
      snprintf(a->text, sizeof a->text, "{\"success\":false,\"errors\":[{\"txid\":\"%s\",\"error\":\"%s\"}]}", t,
               s->reject);
      return;
    }
    for (int k = 0; k < 2; k++) {
      int i = tx_index(s->w, ids[k]);
      if (i >= 0 && where(s, i, NULL, NULL, NULL, false) == 0) s->mempool[i] = true;
    }
    snprintf(a->text, sizeof a->text, "{\"success\":true}");
  } else if (strcmp(method, "blockchain.estimatefee") == 0) {
    uint32_t n;
    if (p0 == NULL || !param_u32(line, p0, &n)) return set_error(a, 1, "bad request");
    /* Python writes small floats with an exponent */
    const char *v = n <= 2 ? "2e-05" : n <= 6 ? "0.000015" : n <= 144 ? "1e-05" : "-1";
    snprintf(a->text, sizeof a->text, "%s", v);
  } else {
    set_error(a, -32601, "unknown method");
  }
}

static void handle_line(fe_net *net, fe_server *s, const char *line, size_t len) {
  static gz_json_tok toks[4096];
  size_t n;
  if (!gz_chain_json_parse(line, len, toks, 4096, &n) || toks[0].type != GZ_JSON_OBJECT) die("bad request line");
  uint64_t id = 0;
  char method[64] = "";
  size_t params = 0, i = 1;
  for (uint32_t m = 0; m < toks[0].size; m++) {
    const gz_json_tok *k = &toks[i], *v = &toks[i + 1];
    if (gz_json_str_eq(line, k, "id")) {
      if (!gz_json_u64(line, v, &id)) die("bad id");
    } else if (gz_json_str_eq(line, k, "method")) {
      size_t l = v->end - v->start;
      if (l >= sizeof method) die("method too long");
      memcpy(method, line + v->start, l);
      method[l] = '\0';
    } else if (gz_json_str_eq(line, k, "params")) {
      params = i + 1;
    } else if (!gz_json_str_eq(line, k, "jsonrpc")) {
      die("unexpected key in a request");
    }
    i = v->next;
  }
  if (params == 0 || toks[params].type != GZ_JSON_ARRAY) die("no params");
  s->requests++;
  log_method(s, method);

  bool faulty = s->fault != FE_NONE && (s->fault_method == NULL || strcmp(method, s->fault_method) == 0);
  if (faulty) {
    unsigned seen = s->fault_seen++;
    if (seen < s->fault_skip || (s->fault_times != 0 && seen - s->fault_skip >= s->fault_times)) faulty = false;
  }
  static answer a;
  answer_request(s, line, toks, method, params, &a);
  if (faulty) {
    switch (s->fault) {
      case FE_GARBAGE: {
        /* "%ID%" stands for the request's id, so a reply can be wrong in one way only */
        const char *g = s->garbage, *at;
        char num[24];
        snprintf(num, sizeof num, "%llu", (unsigned long long)id);
        while ((at = strstr(g, "%ID%")) != NULL) {
          emit(s, g, (size_t)(at - g));
          emit(s, num, strlen(num));
          g = at + 4;
        }
        emit(s, g, strlen(g));
        emit(s, "\n", 1);
        return;
      }
      case FE_HUGE: {
        emitf(s, "{\"jsonrpc\":\"2.0\",\"id\":%llu,\"result\":\"", (unsigned long long)id);
        for (size_t k = 0; k < s->huge; k++) emit(s, "0", 1);
        emit(s, "\"}\n", 3);
        return;
      }
      case FE_STALL: return;
      case FE_DRIP: drip_mode = true; break;
      case FE_WRONG_ID: id++; break;
      case FE_CLOSE: s->close_now = true; return;
      case FE_FLOOD:
        for (int k = 0; k < 2000; k++) {
          bool keep = s->tip_sub;
          s->tip_sub = true;
          fe_notify_tip(s);
          s->tip_sub = keep;
        }
        break;
      case FE_ERROR: set_error(&a, 1, "refused by the fault"); break;
      default: break;
    }
  }
  (void)net;
  if (a.error) {
    emitf(s, "{\"jsonrpc\":\"2.0\",\"error\":{\"code\":%d,\"message\":\"%s\"},\"id\":%llu}\n", a.code, a.text,
          (unsigned long long)id);
  } else {
    emitf(s, "{\"jsonrpc\":\"2.0\",\"result\":%s,\"id\":%llu}\n", a.text, (unsigned long long)id);
  }
}

/* ---- the gz_stream ------------------------------------------------------------- */

void fe_net_init(fe_net *n) {
  memset(n, 0, sizeof *n);
  n->now = 1000000;
}

void fe_net_add(fe_net *n, fe_server *s) {
  if (n->n >= FE_MAX_SERVERS) die("too many servers");
  n->srv[n->n++] = s;
}

static gz_stream_result fe_open(void *ctx, const gz_stream_target *to, uint32_t timeout_ms, void **conn,
                                uint8_t seen_key[GZ_HASH_LEN], bool *seen) {
  fe_net *n = ctx;
  *seen = false;
  for (int i = 0; i < n->n; i++) {
    fe_server *s = n->srv[i];
    if (strcmp(s->host, to->host) != 0) continue;
    if (s->down) {
      n->now += timeout_ms / 10; /* a refusal takes a little time */
      return GZ_STREAM_E_CONNECT;
    }
    /* the certificate rule of gz_stream_target, as the libcurl stream applies it */
    if (to->tls && (to->pinned ? memcmp(to->pin, s->key, GZ_HASH_LEN) != 0 : s->ca_invalid)) {
      memcpy(seen_key, s->key, GZ_HASH_LEN);
      *seen = true;
      s->cert_refusals++;
      return GZ_STREAM_E_CERT;
    }
    s->connected = true;
    s->in_len = s->out_len = s->out_off = 0;
    s->nsubs = 0;
    s->tip_sub = false;
    s->close_now = false;
    s->connections++;
    if (to->tls) {
      memcpy(seen_key, s->key, GZ_HASH_LEN);
      *seen = true;
    }
    *conn = s;
    return GZ_STREAM_OK;
  }
  return GZ_STREAM_E_CONNECT;
}

static gz_stream_result fe_write(void *ctx, void *conn, const uint8_t *data, size_t len, uint32_t timeout_ms) {
  fe_net *n = ctx;
  fe_server *s = conn;
  (void)timeout_ms;
  if (!s->connected || s->close_now) return GZ_STREAM_E_CLOSED;
  if (s->in_len + len > FE_IO_MAX) die("input buffer full");
  memcpy(s->in + s->in_len, data, len);
  s->in_len += len;
  size_t start = 0;
  for (size_t i = 0; i < s->in_len; i++) {
    if (s->in[i] != '\n') continue;
    handle_line(n, s, (const char *)s->in + start, i - start);
    start = i + 1;
  }
  memmove(s->in, s->in + start, s->in_len - start);
  s->in_len -= start;
  return GZ_STREAM_OK;
}

static gz_stream_result fe_read(void *ctx, void *conn, uint8_t *buf, size_t cap, size_t *got,
                                uint32_t timeout_ms) {
  fe_net *n = ctx;
  fe_server *s = conn;
  *got = 0;
  if (!s->connected) return GZ_STREAM_E_CLOSED;
  if (s->out_off < s->out_len) {
    size_t left = s->out_len - s->out_off, take = left < cap ? left : cap;
    if (drip_mode) {
      /* 700 ms a byte, whatever the read's limit: a slow socket can
       * overrun a wait by that much */
      take = 1;
      n->now += 700;
    }
    if (take > 7919) take = 7919; /* arrives in pieces, as from a socket */
    memcpy(buf, s->out + s->out_off, take);
    s->out_off += take;
    if (s->out_off == s->out_len) {
      s->out_off = s->out_len = 0;
      drip_mode = false;
    }
    *got = take;
    return GZ_STREAM_OK;
  }
  if (s->close_now) return GZ_STREAM_E_CLOSED;
  n->now += timeout_ms; /* nothing comes */
  return GZ_STREAM_E_TIMEOUT;
}

static void fe_close(void *ctx, void *conn) {
  (void)ctx;
  fe_server *s = conn;
  s->connected = false;
  s->in_len = s->out_len = s->out_off = 0;
  drip_mode = false;
}

static uint64_t fe_now(void *ctx) { return ((fe_net *)ctx)->now; }

static void fe_sleep(void *ctx, uint32_t ms) {
  fe_net *n = ctx;
  if (!n->cut) n->now += ms;
}

gz_stream fe_stream(fe_net *n) {
  gz_stream s;
  s.ctx = n;
  s.open = fe_open;
  s.write = fe_write;
  s.read = fe_read;
  s.close = fe_close;
  s.now_ms = fe_now;
  s.sleep_ms = fe_sleep;
  return s;
}

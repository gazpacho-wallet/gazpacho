/* The scripted fake Bitcoin Core. See fake_node.h. */
#define _GNU_SOURCE
#include "fake_node.h"

#include <stdlib.h>
#include <string.h>

static const char GENESIS_HEX[] =
    "0100000000000000000000000000000000000000000000000000000000000000000000003ba3edfd7a7b12b27ac72c3e"
    "67768f617fc81bc3888a51323a9fb8aa4b1e5e4adae5494dffff7f200200000001010000000100000000000000000000"
    "00000000000000000000000000000000000000000000ffffffff4d04ffff001d0104455468652054696d65732030332f"
    "4a616e2f32303039204368616e63656c6c6f72206f6e206272696e6b206f66207365636f6e64206261696c6f757420"
    "666f722062616e6b73ffffffff0100f2052a01000000434104678afdb0fe5548271967f1a67130b7105cd6a828e039"
    "09a67962e0ea1f61deb649f6bc3f4cef38c4f35504e51ec112de5c384df7ba0b8d578a4c702b6bf11d5fac00000000";

static const char *const METHODS[] = {
    "getnetworkinfo", "getblockchaininfo", "getblockhash", "getblockheader", "getblock",
    "getindexinfo", "getmempoolentry", "getrawtransaction", "gettxout", "gettxspendingprevout",
    "scantxoutset", "getrawmempool", "sendrawtransaction", "submitpackage", "estimatesmartfee",
    "getmempoolinfo", NULL};

static int method_index(const char *m) {
  for (int i = 0; METHODS[i] != NULL; i++)
    if (strcmp(METHODS[i], m) == 0) return i;
  return 31;
}

unsigned fn_calls(const fake_node *f, const char *method) { return f->calls_of[method_index(method)]; }

/* ---- bytes ------------------------------------------------------------------------ */

typedef struct wb {
  uint8_t *p;
  size_t len, cap;
} wb;

static void wb_put(wb *w, const void *d, size_t n) {
  if (n == 0) return; /* memcpy from or to NULL is undefined even for 0 bytes */
  if (w->len + n > w->cap) {
    size_t c = w->cap ? w->cap * 2 : 4096;
    while (c < w->len + n) c *= 2;
    w->p = realloc(w->p, c);
    if (w->p == NULL) abort();
    w->cap = c;
  }
  memcpy(w->p + w->len, d, n);
  w->len += n;
}

static void wb_str(wb *w, const char *s) { wb_put(w, s, strlen(s)); }

static void wb_fmt(wb *w, const char *fmt, unsigned long long v) {
  char t[1024];
  snprintf(t, sizeof t, fmt, v);
  wb_str(w, t);
}

static void wb_hex(wb *w, const uint8_t *d, size_t n) {
  static const char hx[] = "0123456789abcdef";
  for (size_t i = 0; i < n; i++) {
    char c[2] = {hx[d[i] >> 4], hx[d[i] & 15]};
    wb_put(w, c, 2);
  }
}

static void wb_hash(wb *w, const uint8_t h[32]) {
  char t[65];
  gz_hash_to_hex(h, t);
  wb_str(w, t);
}

static void wb_amount(wb *w, uint64_t sat) {
  char t[40];
  snprintf(t, sizeof t, "%llu.%08llu", (unsigned long long)(sat / 100000000u),
           (unsigned long long)(sat % 100000000u));
  wb_str(w, t);
}

static void put_u32(uint8_t *p, uint32_t v) {
  for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static void put_u64(uint8_t *p, uint64_t v) {
  for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i));
}

/* ---- building --------------------------------------------------------------------- */

size_t fn_script_p2wpkh(uint8_t tag, uint8_t out[22]) {
  out[0] = 0x00;
  out[1] = 0x14;
  memset(out + 2, tag, 20);
  return 22;
}

static void tx_serialize(fn_tx *t, const uint8_t *cb_script, size_t cb_len) {
  uint8_t *p = t->raw;
  size_t n = 0;
  put_u32(p + n, 2);
  n += 4;
  p[n++] = (uint8_t)(t->coinbase ? 1 : t->n_in);
  if (t->coinbase) {
    memset(p + n, 0, 32);
    n += 32;
    put_u32(p + n, 0xffffffffu);
    n += 4;
    p[n++] = (uint8_t)cb_len;
    memcpy(p + n, cb_script, cb_len);
    n += cb_len;
    put_u32(p + n, 0xffffffffu);
    n += 4;
  } else {
    for (size_t i = 0; i < t->n_in; i++) {
      memcpy(p + n, t->in_txid[i], 32);
      n += 32;
      put_u32(p + n, t->in_vout[i]);
      n += 4;
      p[n++] = 0;
      put_u32(p + n, 0xfffffffdu);
      n += 4;
    }
  }
  p[n++] = (uint8_t)t->n_out;
  for (size_t i = 0; i < t->n_out; i++) {
    put_u64(p + n, t->out[i].value);
    n += 8;
    p[n++] = (uint8_t)t->out[i].script_len;
    memcpy(p + n, t->out[i].script, t->out[i].script_len);
    n += t->out[i].script_len;
  }
  put_u32(p + n, 0);
  n += 4;
  t->len = n;
  if (!gz_txid_from_raw(t->raw, t->len, t->txid)) abort();
}

int fn_make_tx(fake_node *f, const uint8_t (*in_txid)[32], const uint32_t *in_vout, size_t n_in,
               const fn_out *outs, size_t n_out) {
  if (f->n_tx >= FN_MAX_TX || n_in > FN_MAX_IO || n_out > FN_MAX_IO) abort();
  fn_tx *t = &f->tx[f->n_tx];
  memset(t, 0, sizeof *t);
  t->n_in = n_in;
  for (size_t i = 0; i < n_in; i++) {
    memcpy(t->in_txid[i], in_txid[i], 32);
    t->in_vout[i] = in_vout[i];
  }
  t->n_out = n_out;
  for (size_t i = 0; i < n_out; i++) t->out[i] = outs[i];
  tx_serialize(t, NULL, 0);
  return (int)f->n_tx++;
}

static bool in_mempool_idx(const fake_node *f, int tx, size_t *at) {
  for (size_t i = 0; i < f->n_mempool; i++)
    if (f->mempool[i] == tx) {
      if (at) *at = i;
      return true;
    }
  return false;
}

void fn_mempool_add(fake_node *f, int tx) {
  if (!in_mempool_idx(f, tx, NULL)) f->mempool[f->n_mempool++] = tx;
}

void fn_mempool_drop(fake_node *f, int tx) {
  size_t at;
  if (!in_mempool_idx(f, tx, &at)) return;
  memmove(&f->mempool[at], &f->mempool[at + 1], (f->n_mempool - at - 1) * sizeof f->mempool[0]);
  f->n_mempool--;
}

static void block_finish(fake_node *f, fn_block *b, const uint8_t prev[32]) {
  uint8_t (*ids)[32] = malloc(b->n_tx * 32 + 32);
  for (size_t i = 0; i < b->n_tx; i++) memcpy(ids[i], f->tx[b->txs[i]].txid, 32);
  size_t n = b->n_tx;
  while (n > 1) {
    size_t m = 0;
    for (size_t i = 0; i < n; i += 2) {
      uint8_t pair[64];
      memcpy(pair, ids[i], 32);
      memcpy(pair + 32, ids[i + 1 < n ? i + 1 : i], 32);
      gz_sha256d(pair, 64, ids[m++]);
    }
    n = m;
  }
  uint8_t *h = b->header;
  put_u32(h, 0x20000000u);
  memcpy(h + 4, prev, 32);
  memcpy(h + 36, ids[0], 32);
  put_u32(h + 68, 1296688602u + b->height * 600u);
  put_u32(h + 72, 0x207fffffu);
  free(ids);
  for (uint32_t nonce = 0;; nonce++) {
    put_u32(h + 76, nonce);
    if (gz_header_check_pow(h, GZ_NET_REGTEST) == GZ_POW_OK) break;
  }
  gz_header_hash(h, b->hash);
}

uint32_t fn_mine(fake_node *f, uint8_t cb_tag, bool take_mempool, const int *extra, size_t n_extra) {
  if (f->n_blk >= FN_MAX_BLOCKS || f->n_tx >= FN_MAX_TX) abort();
  fn_block *b = &f->blk[f->n_blk];
  memset(b, 0, sizeof *b);
  b->height = f->tip + 1;
  /* the coinbase: the height and a counter, so every block's is unique */
  fn_tx *cb = &f->tx[f->n_tx];
  memset(cb, 0, sizeof *cb);
  cb->coinbase = true;
  cb->n_out = 1;
  cb->out[0].script_len = fn_script_p2wpkh(cb_tag, cb->out[0].script);
  cb->out[0].value = 5000000000u;
  uint8_t cs[8] = {4, (uint8_t)b->height, (uint8_t)(b->height >> 8), (uint8_t)f->n_blk,
                   (uint8_t)(f->n_blk >> 8)};
  tx_serialize(cb, cs, 5);
  b->txs[b->n_tx++] = (int)f->n_tx++;
  if (take_mempool) {
    for (size_t i = 0; i < f->n_mempool; i++) b->txs[b->n_tx++] = f->mempool[i];
    f->n_mempool = 0;
  }
  for (size_t i = 0; i < n_extra; i++) {
    fn_mempool_drop(f, extra[i]);
    b->txs[b->n_tx++] = extra[i];
  }
  block_finish(f, b, f->blk[f->active[f->tip]].hash);
  f->tip++;
  f->active[f->tip] = (int)f->n_blk++;
  return f->tip;
}

void fn_rewind(fake_node *f, uint32_t height) {
  while (f->tip > height) {
    fn_block *b = &f->blk[f->active[f->tip]];
    for (size_t i = 1; i < b->n_tx; i++) fn_mempool_add(f, b->txs[i]);
    f->tip--;
  }
}

fake_node *fn_new(void) {
  fake_node *f = calloc(1, sizeof *f);
  if (f == NULL) abort();
  snprintf(f->chain, sizeof f->chain, "regtest");
  f->version = 290200;
  f->package = true;
  snprintf(f->auth, sizeof f->auth, "Basic dTpw");
  snprintf(f->minfee_text, sizeof f->minfee_text, "0.00001000");
  /* block 0: the real regtest genesis */
  fn_tx *g = &f->tx[0];
  size_t glen = (sizeof GENESIS_HEX - 1) / 2;
  uint8_t raw[400];
  size_t n;
  if (!gz_hex_decode(GENESIS_HEX, sizeof GENESIS_HEX - 1, raw, sizeof raw, &n) || n != glen) abort();
  g->coinbase = true;
  g->len = n - 81;
  memcpy(g->raw, raw + 81, g->len);
  if (!gz_txid_from_raw(g->raw, g->len, g->txid)) abort();
  /* its output is not spendable: no outputs registered */
  f->n_tx = 1;
  fn_block *b = &f->blk[0];
  memcpy(b->header, raw, 80);
  gz_header_hash(b->header, b->hash);
  b->n_tx = 1;
  b->txs[0] = 0;
  f->n_blk = 1;
  f->active[0] = 0;
  return f;
}

void fn_free(fake_node *f) {
  fn_clear_scripts(f);
  free(f);
}

void fn_on(fake_node *f, const char *method, fn_kind kind, const char *text, long status, int count) {
  fn_script *s = &f->scripts[f->n_scripts++];
  snprintf(s->method, sizeof s->method, "%s", method);
  s->kind = kind;
  s->text = text ? strdup(text) : NULL;
  s->status = status;
  s->remaining = count;
}

void fn_clear_scripts(fake_node *f) {
  for (size_t i = 0; i < f->n_scripts; i++) free(f->scripts[i].text);
  f->n_scripts = 0;
}

/* ---- the chain's state ---------------------------------------------------------------- */

static int find_tx(const fake_node *f, const uint8_t txid[32]) {
  for (size_t i = 0; i < f->n_tx; i++)
    if (memcmp(f->tx[i].txid, txid, 32) == 0) return (int)i;
  return -1;
}

static int block_by_hash(const fake_node *f, const uint8_t h[32]) {
  for (size_t i = 0; i < f->n_blk; i++)
    if (memcmp(f->blk[i].hash, h, 32) == 0) return (int)i;
  return -1;
}

static bool block_active(const fake_node *f, int bi) {
  uint32_t h = f->blk[bi].height;
  return h <= f->tip && f->active[h] == bi;
}

/* the active height holding tx, or -1 */
static long confirmed_at(const fake_node *f, int tx) {
  for (uint32_t h = 0; h <= f->tip; h++) {
    const fn_block *b = &f->blk[f->active[h]];
    for (size_t i = 0; i < b->n_tx; i++)
      if (b->txs[i] == tx) return (long)h;
  }
  return -1;
}

static bool spent_by(const fake_node *f, int spender, const uint8_t txid[32], uint32_t vout, uint32_t *vin) {
  const fn_tx *t = &f->tx[spender];
  for (size_t i = 0; i < t->n_in; i++)
    if (t->in_vout[i] == vout && memcmp(t->in_txid[i], txid, 32) == 0) {
      if (vin) *vin = (uint32_t)i;
      return true;
    }
  return false;
}

static bool spent_in_chain(const fake_node *f, const uint8_t txid[32], uint32_t vout) {
  for (uint32_t h = 0; h <= f->tip; h++) {
    const fn_block *b = &f->blk[f->active[h]];
    for (size_t i = 0; i < b->n_tx; i++)
      if (spent_by(f, b->txs[i], txid, vout, NULL)) return true;
  }
  return false;
}

static int spent_in_mempool(const fake_node *f, const uint8_t txid[32], uint32_t vout) {
  for (size_t i = 0; i < f->n_mempool; i++)
    if (spent_by(f, f->mempool[i], txid, vout, NULL)) return f->mempool[i];
  return -1;
}

void fn_hook_in(fake_node *f, unsigned k, void (*fn)(fake_node *, void *), void *arg) {
  f->hook = fn;
  f->hook_arg = arg;
  f->hook_at = f->requests + k;
  f->hook_fired = false;
}

long fn_confirmed_height(const fake_node *f, int tx) { return confirmed_at(f, tx); }

bool fn_spent_anywhere(const fake_node *f, const uint8_t txid[32], uint32_t vout) {
  return spent_in_chain(f, txid, vout) || spent_in_mempool(f, txid, vout) >= 0;
}

bool fn_in_mempool(const fake_node *f, int tx) { return in_mempool_idx(f, tx, NULL); }

/* ---- requests ------------------------------------------------------------------------- */

typedef struct req {
  unsigned long long id;
  char method[32];
  const char *params;
  size_t plen;
} req;

static bool parse_req(const uint8_t *body, size_t len, req *r) {
  const char *s = (const char *)body;
  const char *idp = memmem(s, len, "\"id\":", 5);
  const char *mp = memmem(s, len, "\"method\":\"", 10);
  const char *pp = memmem(s, len, "\"params\":", 9);
  if (idp == NULL || mp == NULL || pp == NULL) return false;
  r->id = strtoull(idp + 5, NULL, 10);
  const char *me = memchr(mp + 10, '"', len - (size_t)(mp + 10 - s));
  if (me == NULL || (size_t)(me - mp - 10) >= sizeof r->method) return false;
  memcpy(r->method, mp + 10, (size_t)(me - mp - 10));
  r->method[me - mp - 10] = '\0';
  r->params = pp + 9;
  r->plen = len - (size_t)(pp + 9 - s) - 1;
  return true;
}

/* the k-th quoted string of the params: start and length */
static bool pstr(const req *r, int k, const char **out, size_t *n) {
  const char *p = r->params, *end = r->params + r->plen;
  for (int i = 0; p < end; i++) {
    const char *q = memchr(p, '"', (size_t)(end - p));
    if (q == NULL) return false;
    const char *e = memchr(q + 1, '"', (size_t)(end - q - 1));
    if (e == NULL) return false;
    if (i == k) {
      *out = q + 1;
      *n = (size_t)(e - q - 1);
      return true;
    }
    p = e + 1;
  }
  return false;
}

static bool phash(const req *r, int k, uint8_t h[32]) {
  const char *s;
  size_t n;
  return pstr(r, k, &s, &n) && n == 64 && gz_hash_from_hex(s, 64, h);
}

static void ok_open(wb *w) { wb_str(w, "{\"jsonrpc\":\"2.0\",\"result\":"); }
static void ok_close(wb *w, const req *r) {
  wb_fmt(w, ",\"id\":%llu}\n", r->id);
}

static void err(wb *w, const req *r, int code, const char *msg) {
  w->len = 0;
  wb_str(w, "{\"jsonrpc\":\"2.0\",\"error\":{\"code\":");
  char t[24];
  snprintf(t, sizeof t, "%d", code);
  wb_str(w, t);
  wb_str(w, ",\"message\":\"");
  wb_str(w, msg);
  wb_str(w, "\"}");
  ok_close(w, r);
}

static void reply_tx_json(fake_node *f, wb *w, int ti, bool verbose) {
  fn_tx *t = &f->tx[ti];
  if (!verbose) {
    wb_str(w, "\"");
    wb_hex(w, t->raw, t->len);
    wb_str(w, "\"");
    return;
  }
  wb_str(w, "{\"txid\":\"");
  wb_hash(w, t->txid);
  wb_str(w, "\",\"hash\":\"");
  wb_hash(w, t->txid);
  wb_str(w, "\",\"version\":2,\"size\":");
  wb_fmt(w, "%llu", t->len);
  wb_str(w, ",\"vin\":[{\"sequence\":4294967293,\"scriptSig\":{\"asm\":\"\",\"hex\":\"\"}}],\"hex\":\"");
  wb_hex(w, t->raw, t->len);
  wb_str(w, "\"");
  long h = confirmed_at(f, ti);
  if (h >= 0) {
    wb_str(w, ",\"blockhash\":\"");
    wb_hash(w, f->blk[f->active[h]].hash);
    wb_str(w, "\",\"confirmations\":");
    wb_fmt(w, "%llu", f->tip - (uint32_t)h + 1);
  }
  wb_str(w, "}");
}

static void handle(fake_node *f, const req *r, wb *w) {
  const char *m = r->method;
  ok_open(w);
  if (strcmp(m, "getnetworkinfo") == 0) {
    wb_fmt(w, "{\"version\":%llu,\"subversion\":\"/Satoshi:29.2.0/\",\"localservicesnames\":[\"WITNESS\"],\"relayfee\":0.00001000}", f->version);
  } else if (strcmp(m, "getblockchaininfo") == 0) {
    wb_str(w, "{\"chain\":\"");
    wb_str(w, f->chain);
    wb_fmt(w, "\",\"blocks\":%llu", f->tip);
    wb_fmt(w, ",\"headers\":%llu,\"bestblockhash\":\"", f->tip);
    wb_hash(w, f->blk[f->active[f->tip]].hash);
    wb_str(w, "\",\"difficulty\":4.656542373906925e-10,\"initialblockdownload\":");
    wb_str(w, f->ibd ? "true" : "false");
    wb_str(w, ",\"pruned\":");
    wb_str(w, f->pruned ? "true" : "false");
    if (f->pruned) wb_fmt(w, ",\"pruneheight\":%llu,\"automatic_pruning\":false", f->prune_height);
    wb_str(w, ",\"warnings\":[]}");
  } else if (strcmp(m, "getblockhash") == 0) {
    unsigned long long h = strtoull(r->params + 1, NULL, 10);
    if (h > f->tip) return err(w, r, -8, "Block height out of range");
    wb_str(w, "\"");
    if (f->lie_count > 0 && h == f->lie_height) {
      f->lie_count--;
      wb_hash(w, f->lie_hash);
    } else {
      wb_hash(w, f->blk[f->active[h]].hash);
    }
    wb_str(w, "\"");
  } else if (strcmp(m, "getblockheader") == 0) {
    uint8_t h[32];
    int bi;
    if (!phash(r, 0, h) || (bi = block_by_hash(f, h)) < 0) return err(w, r, -5, "Block not found");
    if (memmem(r->params, r->plen, "true", 4) != NULL) {
      wb_str(w, "{\"hash\":\"");
      wb_hash(w, h);
      long conf = block_active(f, bi) ? (long)(f->tip - f->blk[bi].height + 1) : -1;
      char t[32];
      snprintf(t, sizeof t, "%ld", conf);
      wb_str(w, "\",\"confirmations\":");
      wb_str(w, t);
      wb_fmt(w, ",\"height\":%llu,\"difficulty\":4.656542373906925e-10}", f->blk[bi].height);
    } else {
      wb_str(w, "\"");
      wb_hex(w, f->blk[bi].header, 80);
      wb_str(w, "\"");
    }
  } else if (strcmp(m, "getblock") == 0) {
    uint8_t h[32];
    int bi;
    if (!phash(r, 0, h) || (bi = block_by_hash(f, h)) < 0) return err(w, r, -5, "Block not found");
    if (f->pruned && f->blk[bi].height < f->prune_height)
      return err(w, r, -1, "Block not available (pruned data)");
    const fn_block *b = &f->blk[bi];
    wb_str(w, "\"");
    wb_hex(w, b->header, 80);
    uint8_t c = (uint8_t)b->n_tx;
    wb_hex(w, &c, 1);
    for (size_t i = 0; i < b->n_tx; i++) wb_hex(w, f->tx[b->txs[i]].raw, f->tx[b->txs[i]].len);
    wb_str(w, "\"");
  } else if (strcmp(m, "getindexinfo") == 0) {
    if (f->txindex && f->txindex_building) wb_str(w, "{\"txindex\":{\"synced\":false,\"best_block_height\":0}}");
    else if (f->txindex)
      wb_fmt(w, "{\"txindex\":{\"synced\":true,\"best_block_height\":%llu}}",
             f->txindex_snapshot ? (unsigned long long)f->txindex_best : (unsigned long long)f->tip);
    else wb_str(w, "{}");
  } else if (strcmp(m, "getmempoolentry") == 0) {
    uint8_t h[32];
    int ti = phash(r, 0, h) ? find_tx(f, h) : -1;
    if (ti < 0 || !in_mempool_idx(f, ti, NULL)) return err(w, r, -5, "Transaction not in mempool");
    wb_str(w, "{\"vsize\":110,\"weight\":440,\"time\":1,\"height\":1,\"fees\":{\"base\":0.00001000,\"modified\":0.00001000,\"ancestor\":0.00001000,\"descendant\":0.00001000},\"depends\":[],\"spentby\":[],\"bip125-replaceable\":true,\"unbroadcast\":false}");
  } else if (strcmp(m, "getrawtransaction") == 0) {
    uint8_t h[32], bh[32];
    int ti = phash(r, 0, h) ? find_tx(f, h) : -1;
    bool verbose = memmem(r->params, r->plen, "true", 4) != NULL;
    if (phash(r, 1, bh)) {
      int bi = block_by_hash(f, bh);
      if (bi < 0) return err(w, r, -5, "Block hash not found");
      if (f->pruned && f->blk[bi].height < f->prune_height) return err(w, r, -1, "Block not available");
      bool in = false;
      for (size_t i = 0; i < f->blk[bi].n_tx; i++) in = in || f->blk[bi].txs[i] == ti;
      if (!in) return err(w, r, -5, "No such transaction found in the provided block");
      reply_tx_json(f, w, ti, verbose);
    } else {
      bool mp = ti >= 0 && in_mempool_idx(f, ti, NULL);
      bool index = f->txindex && !f->txindex_building;
      bool chain = ti >= 0 && index && confirmed_at(f, ti) >= 0 &&
                   (!f->txindex_snapshot || confirmed_at(f, ti) <= (long)f->txindex_best);
      /* Bitcoin Core's three wordings of -5 (rpc/rawtransaction.cpp, 28 to 30) */
      if (!mp && !chain)
        return err(w, r, -5,
                   f->rawtx_words[0] != '\0' ? f->rawtx_words
                   : index ? "No such mempool or blockchain transaction. Use gettransaction for wallet transactions."
                   : f->txindex ? "No such mempool transaction. Blockchain transactions are still in the process of "
                                  "being indexed. Use gettransaction for wallet transactions."
                   : "No such mempool transaction. Use -txindex or provide a block hash to enable blockchain "
                     "transaction queries. Use gettransaction for wallet transactions.");
      reply_tx_json(f, w, ti, verbose);
    }
  } else if (strcmp(m, "gettxout") == 0) {
    uint8_t h[32];
    int ti = phash(r, 0, h) ? find_tx(f, h) : -1;
    const char *c = memchr(r->params, ',', r->plen);
    unsigned long vout = c ? strtoul(c + 1, NULL, 10) : 0;
    bool there = ti >= 0 && vout < f->tx[ti].n_out &&
                 (confirmed_at(f, ti) >= 0 || in_mempool_idx(f, ti, NULL)) &&
                 !spent_in_chain(f, h, (uint32_t)vout) && spent_in_mempool(f, h, (uint32_t)vout) < 0;
    if (!there) {
      wb_str(w, "null");
    } else {
      wb_str(w, "{\"bestblock\":\"");
      wb_hash(w, f->blk[f->active[f->tip]].hash);
      wb_str(w, "\",\"confirmations\":1,\"value\":");
      wb_amount(w, f->tx[ti].out[vout].value);
      wb_str(w, ",\"scriptPubKey\":{\"hex\":\"");
      wb_hex(w, f->tx[ti].out[vout].script, f->tx[ti].out[vout].script_len);
      wb_str(w, "\"},\"coinbase\":false}");
    }
  } else if (strcmp(m, "gettxspendingprevout") == 0) {
    uint8_t h[32];
    if (!phash(r, 1, h)) return err(w, r, -8, "bad");
    const char *c = memmem(r->params, r->plen, "\"vout\":", 7);
    unsigned long vout = c ? strtoul(c + 7, NULL, 10) : 0;
    int sp = spent_in_mempool(f, h, (uint32_t)vout);
    wb_str(w, "[{\"txid\":\"");
    wb_hash(w, h);
    wb_fmt(w, "\",\"vout\":%llu", vout);
    if (sp >= 0) {
      wb_str(w, ",\"spendingtxid\":\"");
      wb_hash(w, f->tx[sp].txid);
      wb_str(w, "\"");
    }
    wb_str(w, "}]");
  } else if (strcmp(m, "scantxoutset") == 0) {
    const char *d;
    size_t dn;
    if (!pstr(r, 1, &d, &dn) || dn < 6) return err(w, r, -8, "bad descriptor");
    uint8_t script[128];
    size_t sl;
    if (!gz_hex_decode(d + 4, dn - 5, script, sizeof script, &sl)) return err(w, r, -5, "bad raw");
    wb_fmt(w, "{\"success\":true,\"txouts\":%llu,\"height\":", f->n_tx);
    wb_fmt(w, "%llu,\"bestblock\":\"", f->tip);
    wb_hash(w, f->blk[f->active[f->tip]].hash);
    wb_str(w, "\",\"unspents\":[");
    bool first = true;
    uint64_t total = 0;
    for (uint32_t h = 0; h <= f->tip; h++) {
      const fn_block *b = &f->blk[f->active[h]];
      for (size_t i = 0; i < b->n_tx; i++) {
        const fn_tx *t = &f->tx[b->txs[i]];
        for (size_t o = 0; o < t->n_out; o++) {
          if (t->out[o].script_len != sl || memcmp(t->out[o].script, script, sl) != 0) continue;
          if (spent_in_chain(f, t->txid, (uint32_t)o)) continue;
          if (!first) wb_str(w, ",");
          first = false;
          wb_str(w, "{\"txid\":\"");
          wb_hash(w, t->txid);
          wb_fmt(w, "\",\"vout\":%llu,\"scriptPubKey\":\"", o);
          wb_hex(w, script, sl);
          wb_str(w, "\",\"desc\":\"raw(");
          wb_hex(w, script, sl);
          wb_str(w, ")#00000000\",\"amount\":");
          wb_amount(w, t->out[o].value);
          wb_str(w, t->coinbase ? ",\"coinbase\":true" : ",\"coinbase\":false");
          wb_fmt(w, ",\"height\":%llu,\"blockhash\":\"", h);
          wb_hash(w, b->hash);
          wb_fmt(w, "\",\"confirmations\":%llu}", f->tip - h + 1);
          total += t->out[o].value;
        }
      }
    }
    wb_str(w, "],\"total_amount\":");
    wb_amount(w, total);
    wb_str(w, "}");
  } else if (strcmp(m, "getrawmempool") == 0) {
    wb_str(w, "[");
    for (size_t i = 0; i < f->n_mempool; i++) {
      if (i) wb_str(w, ",");
      wb_str(w, "\"");
      wb_hash(w, f->tx[f->mempool[i]].txid);
      wb_str(w, "\"");
    }
    wb_str(w, "]");
  } else if (strcmp(m, "sendrawtransaction") == 0) {
    const char *hx;
    size_t hn;
    uint8_t raw[1024], id[32];
    size_t rl;
    const char *c = memchr(r->params + 1, ',', r->plen - 1);
    if (c != NULL) snprintf(f->last_maxfeerate, sizeof f->last_maxfeerate, "%.*s", (int)(r->plen - (size_t)(c - r->params) - 2), c + 1);
    if (!pstr(r, 0, &hx, &hn) || !gz_hex_decode(hx, hn, raw, sizeof raw, &rl) || !gz_txid_from_raw(raw, rl, id))
      return err(w, r, -22, "TX decode failed");
    int ti = find_tx(f, id);
    if (ti < 0) return err(w, r, -25, "bad-txns-inputs-missingorspent");
    if (confirmed_at(f, ti) >= 0) return err(w, r, -27, "Transaction outputs already in utxo set");
    for (size_t i = 0; i < f->tx[ti].n_in; i++) {
      int pi = find_tx(f, f->tx[ti].in_txid[i]);
      if (pi < 0 || spent_in_chain(f, f->tx[ti].in_txid[i], f->tx[ti].in_vout[i]))
        return err(w, r, -25, "bad-txns-inputs-missingorspent");
      int other = spent_in_mempool(f, f->tx[ti].in_txid[i], f->tx[ti].in_vout[i]);
      if (other >= 0 && other != ti) return err(w, r, -26, "txn-mempool-conflict");
    }
    fn_mempool_add(f, ti);
    wb_str(w, "\"");
    wb_hash(w, id);
    wb_str(w, "\"");
  } else if (strcmp(m, "submitpackage") == 0) {
    if (!f->package) return err(w, r, -32601, "Method not found");
    const char *hx;
    size_t hn;
    int idx[2];
    for (int k = 0; k < 2; k++) {
      uint8_t raw[1024], id[32];
      size_t rl;
      if (!pstr(r, k, &hx, &hn) || !gz_hex_decode(hx, hn, raw, sizeof raw, &rl) || !gz_txid_from_raw(raw, rl, id))
        return err(w, r, -22, "TX decode failed");
      idx[k] = find_tx(f, id);
      if (idx[k] < 0) return err(w, r, -25, "package topology disallowed");
    }
    wb_str(w, "{\"package_msg\":\"success\",\"tx-results\":{");
    for (int k = 0; k < 2; k++) {
      fn_mempool_add(f, idx[k]);
      if (k) wb_str(w, ",");
      wb_str(w, "\"");
      wb_hash(w, f->tx[idx[k]].txid); /* no witness: the wtxid is the txid */
      wb_str(w, "\":{\"txid\":\"");
      wb_hash(w, f->tx[idx[k]].txid);
      wb_str(w, "\",\"vsize\":110,\"fees\":{\"base\":0.00001000,\"effective-feerate\":0.00010000,\"effective-includes\":[\"");
      wb_hash(w, f->tx[idx[k]].txid);
      wb_str(w, "\"]}}");
    }
    wb_str(w, "},\"replaced-transactions\":[]}");
  } else if (strcmp(m, "estimatesmartfee") == 0) {
    unsigned long t = strtoul(r->params + 1, NULL, 10);
    if (f->fee_text[0] == '\0' || t > f->fee_blocks) {
      wb_str(w, "{\"errors\":[\"Insufficient data or no feerate found\"],\"blocks\":0}");
    } else {
      wb_str(w, "{\"feerate\":");
      wb_str(w, f->fee_text);
      wb_fmt(w, ",\"blocks\":%llu}", t < 2 ? 2 : t);
    }
  } else if (strcmp(m, "getmempoolinfo") == 0) {
    wb_str(w, "{\"loaded\":true,\"size\":0,\"bytes\":0,\"usage\":0,\"total_fee\":0.00000000,\"maxmempool\":300000000,\"mempoolminfee\":");
    wb_str(w, f->minfee_text);
    wb_str(w, ",\"minrelaytxfee\":0.00000100,\"fullrbf\":true}");
  } else {
    return err(w, r, -32601, "Method not found");
  }
  ok_close(w, r);
}

static gz_rpc_io_result fn_post(void *ctx, const gz_rpc_target *target, const char *authorization,
                                const uint8_t *body, size_t body_len, uint8_t *buf, size_t cap,
                                size_t *got, long *status, uint32_t timeout_ms) {
  fake_node *f = ctx;
  (void)target;
  f->requests++;
  if (f->hook != NULL && !f->hook_fired && f->requests == f->hook_at) {
    f->hook_fired = true;
    f->hook(f, f->hook_arg);
  }
  f->last_timeout_ms = timeout_ms;
  *got = 0;
  *status = 0;
  snprintf(f->last_auth, sizeof f->last_auth, "%s", authorization);
  req r;
  if (!parse_req(body, body_len, &r)) return GZ_RPC_IO_FAILED;
  snprintf(f->last_method, sizeof f->last_method, "%s", r.method);
  snprintf(f->last_params, sizeof f->last_params, "%.*s", (int)(r.plen < 255 ? r.plen : 255), r.params);
  f->calls_of[method_index(r.method)]++;
  if (f->on_method != NULL) f->on_method(f, r.method, f->on_method_arg);
  wb w = {0};
  long st = 200;
  for (size_t i = 0; i < f->n_scripts; i++) {
    fn_script *s = &f->scripts[i];
    if (s->remaining == 0 || (s->method[0] != '\0' && strcmp(s->method, r.method) != 0)) continue;
    if (s->remaining > 0) s->remaining--;
    switch (s->kind) {
      case FN_STALL: f->now_ms += timeout_ms; return GZ_RPC_IO_TIMEOUT;
      case FN_REFUSE: return GZ_RPC_IO_CONNECT;
      case FN_OVERSIZE: return GZ_RPC_IO_TOO_LARGE;
      case FN_TEXT:
      case FN_STATUS:
        wb_str(&w, s->text ? s->text : "");
        st = s->kind == FN_STATUS ? s->status : 200;
        goto send;
      case FN_RESULT:
      case FN_RESULT_HTTP:
        ok_open(&w);
        wb_str(&w, s->text);
        ok_close(&w, &r);
        if (s->kind == FN_RESULT_HTTP) st = s->status;
        goto send;
      case FN_ERROR:
        err(&w, &r, (int)s->status, s->text);
        goto send;
    }
  }
  if (strcmp(authorization, f->auth) != 0) {
    st = 401;
    goto send;
  }
  handle(f, &r, &w);
send:
  if (getenv("FN_DEBUG") != NULL)
    fprintf(stderr, "> %.*s\n< %ld %.*s\n", (int)(body_len > 300 ? 300 : body_len), (const char *)body, st,
            (int)(w.len > 300 ? 300 : w.len), w.p ? (const char *)w.p : "");
  if (w.len > cap) {
    free(w.p);
    return GZ_RPC_IO_TOO_LARGE;
  }
  if (w.len) memcpy(buf, w.p, w.len);
  *got = w.len;
  *status = st;
  free(w.p);
  return GZ_RPC_IO_OK;
}

static uint64_t fn_now(void *ctx) { return ((fake_node *)ctx)->now_ms; }
static void fn_sleep(void *ctx, uint32_t ms) {
  fake_node *f = ctx;
  f->now_ms += ms;
  f->sleeps++;
}

gz_rpc_transport fn_transport(fake_node *f) {
  gz_rpc_transport t = {f, fn_post, fn_now, fn_sleep};
  return t;
}

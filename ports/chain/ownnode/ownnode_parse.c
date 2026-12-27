/* The own-node backend's strict reply parsers and block reader. See
 * ownnode_parse.h for the rules. */
#include "ownnode_parse.h"

#include "../json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/evp.h>

/* ---- small helpers ---------------------------------------------------------- */

static void copy_printable(char *dst, size_t cap, const char *src, size_t len) {
  size_t n = len < cap - 1 ? len : cap - 1;
  for (size_t i = 0; i < n; i++) {
    unsigned char c = (unsigned char)src[i];
    dst[i] = (c >= 0x20 && c <= 0x7e) ? (char)c : '?';
  }
  dst[n] = '\0';
}

static bool is_digit(char c) { return c >= '0' && c <= '9'; }

/* digits only, no leading zero unless "0", at most `max` */
static bool parse_uint(const char *s, size_t len, uint64_t max, uint64_t *out) {
  if (len == 0 || len > 20) return false;
  if (len > 1 && s[0] == '0') return false;
  uint64_t v = 0;
  for (size_t i = 0; i < len; i++) {
    if (!is_digit(s[i])) return false;
    uint64_t d = (uint64_t)(s[i] - '0');
    if (v > (UINT64_MAX - d) / 10) return false;
    v = v * 10 + d;
  }
  if (v > max) return false;
  *out = v;
  return true;
}

/* -?digits, |value| below 2^53 */
static bool parse_int(const char *s, size_t len, int64_t *out) {
  bool neg = len > 0 && s[0] == '-';
  uint64_t v;
  if (!parse_uint(s + neg, len - neg, UINT64_C(1) << 53, &v)) return false;
  *out = neg ? -(int64_t)v : (int64_t)v;
  return true;
}

bool gz_on_amount(const char *s, size_t len, uint64_t *sat) {
  size_t dot = len;
  for (size_t i = 0; i < len; i++)
    if (s[i] == '.') {
      dot = i;
      break;
    }
  uint64_t whole;
  if (!parse_uint(s, dot, GZ_MAX_MONEY / 100000000u, &whole)) return false;
  uint64_t frac = 0;
  size_t fd = 0;
  if (dot < len) {
    fd = len - dot - 1;
    if (fd == 0 || fd > 8) return false;
    for (size_t i = dot + 1; i < len; i++) {
      if (!is_digit(s[i])) return false;
      frac = frac * 10 + (uint64_t)(s[i] - '0');
    }
  }
  for (size_t i = fd; i < 8; i++) frac *= 10;
  uint64_t v = whole * 100000000u + frac;
  if (v > GZ_MAX_MONEY) return false;
  *sat = v;
  return true;
}

/* ---- the envelope ------------------------------------------------------------ */

#define PRE_OK "{\"jsonrpc\":\"2.0\",\"result\":"
#define PRE_ERR "{\"jsonrpc\":\"2.0\",\"error\":"

gz_chain_result gz_on_parse_envelope(const char *s, size_t len, uint64_t id, gz_on_reply *out) {
  if (s == NULL || out == NULL) return GZ_CHAIN_MALFORMED;
  if (len > 0 && s[len - 1] == '\n') len--;
  char suffix[40];
  int sn = snprintf(suffix, sizeof suffix, ",\"id\":%llu}", (unsigned long long)id);
  if (sn <= 0 || (size_t)sn >= sizeof suffix) return GZ_CHAIN_MALFORMED;
  size_t suf = (size_t)sn;
  bool err;
  size_t pre;
  if (len >= sizeof PRE_OK - 1 && memcmp(s, PRE_OK, sizeof PRE_OK - 1) == 0) {
    err = false;
    pre = sizeof PRE_OK - 1;
  } else if (len >= sizeof PRE_ERR - 1 && memcmp(s, PRE_ERR, sizeof PRE_ERR - 1) == 0) {
    err = true;
    pre = sizeof PRE_ERR - 1;
  } else {
    return GZ_CHAIN_MALFORMED;
  }
  if (len < pre + suf + 1 || memcmp(s + len - suf, suffix, suf) != 0) return GZ_CHAIN_MALFORMED;
  const char *v = s + pre;
  size_t vlen = len - pre - suf;
  if (!err) {
    /* The value must be one JSON value: checked by the result's parser. Only
     * leading or trailing white space is refused here (Core writes none). */
    if (v[0] == ' ' || v[vlen - 1] == ' ') return GZ_CHAIN_MALFORMED;
    memset(out, 0, sizeof *out);
    out->result = v;
    out->result_len = vlen;
    return GZ_CHAIN_OK;
  }
  gz_json_tok t[8];
  size_t n;
  if (!gz_chain_json_parse(v, vlen, t, 8, &n) || t[0].type != GZ_JSON_OBJECT || t[0].size != 2)
    return GZ_CHAIN_MALFORMED;
  if (!gz_json_str_eq(v, &t[1], "code") || t[2].type != GZ_JSON_NUMBER) return GZ_CHAIN_MALFORMED;
  if (!gz_json_str_eq(v, &t[3], "message") || t[4].type != GZ_JSON_STRING) return GZ_CHAIN_MALFORMED;
  int64_t code;
  if (!parse_int(v + t[2].start, t[2].end - t[2].start, &code)) return GZ_CHAIN_MALFORMED;
  memset(out, 0, sizeof *out);
  out->is_error = true;
  out->err_code = code;
  copy_printable(out->err_msg, sizeof out->err_msg, v + t[4].start, t[4].end - t[4].start);
  return GZ_CHAIN_OK;
}

/* ---- simple values ------------------------------------------------------------ */

gz_chain_result gz_on_parse_hex(const char *s, size_t len, uint8_t *out, size_t cap, size_t *n) {
  if (len < 2 || s[0] != '"' || s[len - 1] != '"') return GZ_CHAIN_MALFORMED;
  size_t h = len - 2;
  if (h % 2 != 0) return GZ_CHAIN_MALFORMED;
  if (h / 2 > cap) {
    /* Still refuse a malformed one as malformed first. */
    for (size_t i = 1; i + 1 < len; i++) {
      char c = s[i];
      if (!(is_digit(c) || (c >= 'a' && c <= 'f'))) return GZ_CHAIN_MALFORMED;
    }
    return GZ_CHAIN_TOO_LARGE;
  }
  if (!gz_hex_decode(s + 1, h, out, cap, n)) return GZ_CHAIN_MALFORMED;
  return GZ_CHAIN_OK;
}

gz_chain_result gz_on_parse_hash(const char *s, size_t len, uint8_t out[GZ_HASH_LEN]) {
  if (len != 66 || s[0] != '"' || s[65] != '"') return GZ_CHAIN_MALFORMED;
  if (!gz_hash_from_hex(s + 1, 64, out)) return GZ_CHAIN_MALFORMED;
  return GZ_CHAIN_OK;
}

bool gz_on_is_null(const char *s, size_t len) { return len == 4 && memcmp(s, "null", 4) == 0; }

/* ---- objects ----------------------------------------------------------------- */

typedef struct obj {
  const char *s;
  const gz_json_tok *t;
  size_t n;
} obj;

/* The value token of member `key` of the object at t[o], or 0 if absent. */
static size_t member(const obj *j, size_t o, const char *key) {
  size_t i = o + 1;
  for (uint32_t k = 0; k < j->t[o].size; k++) {
    if (gz_json_str_eq(j->s, &j->t[i], key)) return i + 1;
    i = j->t[i + 1].next;
  }
  return 0;
}

static bool tok_u64(const obj *j, size_t v, uint64_t max, uint64_t *out) {
  if (v == 0 || j->t[v].type != GZ_JSON_NUMBER) return false;
  return parse_uint(j->s + j->t[v].start, j->t[v].end - j->t[v].start, max, out);
}

static bool tok_u32(const obj *j, size_t v, uint32_t max, uint32_t *out) {
  uint64_t x;
  if (!tok_u64(j, v, max, &x)) return false;
  *out = (uint32_t)x;
  return true;
}

static bool tok_bool(const obj *j, size_t v, bool *out) {
  if (v == 0) return false;
  if (j->t[v].type == GZ_JSON_TRUE) *out = true;
  else if (j->t[v].type == GZ_JSON_FALSE) *out = false;
  else return false;
  return true;
}

static bool tok_hash(const obj *j, size_t v, uint8_t out[GZ_HASH_LEN]) {
  if (v == 0 || j->t[v].type != GZ_JSON_STRING) return false;
  return j->t[v].end - j->t[v].start == 64 && gz_hash_from_hex(j->s + j->t[v].start, 64, out);
}

static bool tok_amount(const obj *j, size_t v, uint64_t *sat) {
  if (v == 0 || j->t[v].type != GZ_JSON_NUMBER) return false;
  return gz_on_amount(j->s + j->t[v].start, j->t[v].end - j->t[v].start, sat);
}

/* Tokenizes an object (or array if `array`) into a token array of `cap`. */
static gz_chain_result tokenize(const char *s, size_t len, gz_json_tok *t, size_t cap, bool array,
                                obj *j) {
  size_t n;
  if (!gz_chain_json_parse(s, len, t, cap, &n)) {
    /* Not telling "too many tokens" from bad syntax would let a long but
     * honest list look malformed; the callers size `cap` from their own
     * item cap, so more tokens than that is more items than allowed. */
    return GZ_CHAIN_MALFORMED;
  }
  if (t[0].type != (array ? GZ_JSON_ARRAY : GZ_JSON_OBJECT)) return GZ_CHAIN_MALFORMED;
  j->s = s;
  j->t = t;
  j->n = n;
  return GZ_CHAIN_OK;
}

#define SMALL_TOKS 512

gz_chain_result gz_on_parse_chaininfo(const char *s, size_t len, gz_on_chaininfo *out) {
  gz_json_tok t[SMALL_TOKS];
  obj j;
  if (tokenize(s, len, t, SMALL_TOKS, false, &j) != GZ_CHAIN_OK) return GZ_CHAIN_MALFORMED;
  gz_on_chaininfo c;
  memset(&c, 0, sizeof c);
  size_t v = member(&j, 0, "chain");
  if (v == 0 || t[v].type != GZ_JSON_STRING) return GZ_CHAIN_MALFORMED;
  size_t cl = t[v].end - t[v].start;
  if (cl == 0 || cl >= sizeof c.chain) return GZ_CHAIN_MALFORMED;
  for (size_t i = 0; i < cl; i++) {
    char ch = s[t[v].start + i];
    if (!((ch >= 'a' && ch <= 'z') || is_digit(ch))) return GZ_CHAIN_MALFORMED;
    c.chain[i] = ch;
  }
  if (!tok_u32(&j, member(&j, 0, "blocks"), GZ_MAX_HEIGHT, &c.blocks)) return GZ_CHAIN_MALFORMED;
  if (!tok_u32(&j, member(&j, 0, "headers"), GZ_MAX_HEIGHT, &c.headers)) return GZ_CHAIN_MALFORMED;
  if (!tok_hash(&j, member(&j, 0, "bestblockhash"), c.best)) return GZ_CHAIN_MALFORMED;
  if (!tok_bool(&j, member(&j, 0, "initialblockdownload"), &c.ibd)) return GZ_CHAIN_MALFORMED;
  if (!tok_bool(&j, member(&j, 0, "pruned"), &c.pruned)) return GZ_CHAIN_MALFORMED;
  size_t ph = member(&j, 0, "pruneheight");
  if (c.pruned) {
    if (!tok_u32(&j, ph, GZ_MAX_HEIGHT, &c.prune_height)) return GZ_CHAIN_MALFORMED;
    if (c.prune_height > c.blocks + 1u) return GZ_CHAIN_MALFORMED;
  } else if (ph != 0) {
    return GZ_CHAIN_MALFORMED; /* a prune height from a node that says it does not prune */
  }
  *out = c;
  return GZ_CHAIN_OK;
}

gz_chain_result gz_on_parse_netinfo(const char *s, size_t len, uint32_t *version) {
  gz_json_tok t[SMALL_TOKS];
  obj j;
  if (tokenize(s, len, t, SMALL_TOKS, false, &j) != GZ_CHAIN_OK) return GZ_CHAIN_MALFORMED;
  uint32_t v;
  if (!tok_u32(&j, member(&j, 0, "version"), 99999999u, &v)) return GZ_CHAIN_MALFORMED;
  *version = v;
  return GZ_CHAIN_OK;
}

gz_chain_result gz_on_parse_indexinfo(const char *s, size_t len, bool *txindex, uint32_t *best_height) {
  gz_json_tok t[64];
  obj j;
  if (tokenize(s, len, t, 64, false, &j) != GZ_CHAIN_OK) return GZ_CHAIN_MALFORMED;
  size_t v = member(&j, 0, "txindex");
  *txindex = false;
  *best_height = 0;
  if (v == 0) return GZ_CHAIN_OK;
  if (t[v].type != GZ_JSON_OBJECT) return GZ_CHAIN_MALFORMED;
  bool synced;
  uint32_t best;
  if (!tok_bool(&j, member(&j, v, "synced"), &synced)) return GZ_CHAIN_MALFORMED;
  if (!tok_u32(&j, member(&j, v, "best_block_height"), GZ_MAX_HEIGHT, &best)) return GZ_CHAIN_MALFORMED;
  *txindex = synced;
  *best_height = best;
  return GZ_CHAIN_OK;
}

gz_chain_result gz_on_parse_header_info(const char *s, size_t len, const uint8_t hash[GZ_HASH_LEN],
                                        uint32_t *height, bool *active) {
  gz_json_tok t[SMALL_TOKS];
  obj j;
  if (tokenize(s, len, t, SMALL_TOKS, false, &j) != GZ_CHAIN_OK) return GZ_CHAIN_MALFORMED;
  uint8_t h[GZ_HASH_LEN];
  if (!tok_hash(&j, member(&j, 0, "hash"), h) || memcmp(h, hash, GZ_HASH_LEN) != 0)
    return GZ_CHAIN_MALFORMED;
  uint32_t ht;
  if (!tok_u32(&j, member(&j, 0, "height"), GZ_MAX_HEIGHT, &ht)) return GZ_CHAIN_MALFORMED;
  size_t c = member(&j, 0, "confirmations");
  int64_t conf;
  if (c == 0 || t[c].type != GZ_JSON_NUMBER ||
      !parse_int(s + t[c].start, t[c].end - t[c].start, &conf) || conf < -1 || conf == 0)
    return GZ_CHAIN_MALFORMED;
  *height = ht;
  *active = conf > 0;
  return GZ_CHAIN_OK;
}

/* Tokens an unspent entry may take, with room for members Core adds. */
#define SCAN_TOKS_PER_ITEM 40u

gz_chain_result gz_on_parse_scan(const char *s, size_t len, const uint8_t *script,
                                 size_t script_len, gz_on_unspent *out, size_t cap, size_t *count,
                                 uint32_t *scan_height, uint8_t scan_best[GZ_HASH_LEN]) {
  if (cap > 1000000u) return GZ_CHAIN_INVALID_ARG;
  size_t tcap = 64 + (cap + 1) * SCAN_TOKS_PER_ITEM;
  gz_json_tok *t = malloc(tcap * sizeof *t);
  if (t == NULL) return GZ_CHAIN_NO_MEMORY;
  gz_chain_result r = GZ_CHAIN_MALFORMED;
  obj j;
  if (tokenize(s, len, t, tcap, false, &j) != GZ_CHAIN_OK) goto done;
  bool ok;
  if (!tok_bool(&j, member(&j, 0, "success"), &ok) || !ok) goto done;
  uint32_t height;
  uint8_t best[GZ_HASH_LEN];
  if (!tok_u32(&j, member(&j, 0, "height"), GZ_MAX_HEIGHT, &height)) goto done;
  if (!tok_hash(&j, member(&j, 0, "bestblock"), best)) goto done;
  size_t a = member(&j, 0, "unspents");
  if (a == 0 || t[a].type != GZ_JSON_ARRAY) goto done;
  if (t[a].size > cap) {
    r = GZ_CHAIN_TOO_LARGE;
    goto done;
  }
  size_t i = a + 1;
  for (uint32_t k = 0; k < t[a].size; k++) {
    if (t[i].type != GZ_JSON_OBJECT) goto done;
    gz_on_unspent u;
    memset(&u, 0, sizeof u);
    if (!tok_hash(&j, member(&j, i, "txid"), u.txid)) goto done;
    if (!tok_u32(&j, member(&j, i, "vout"), UINT32_MAX, &u.vout)) goto done;
    if (!tok_amount(&j, member(&j, i, "amount"), &u.value)) goto done;
    if (!tok_u32(&j, member(&j, i, "height"), GZ_MAX_HEIGHT, &u.height)) goto done;
    if (u.height > height) goto done; /* a coin above the scan's own tip */
    size_t sp = member(&j, i, "scriptPubKey");
    if (sp == 0 || t[sp].type != GZ_JSON_STRING) goto done;
    uint8_t buf[GZ_SCRIPT_MAX_LEN];
    size_t bl;
    if (!gz_hex_decode(s + t[sp].start, t[sp].end - t[sp].start, buf, sizeof buf, &bl)) goto done;
    if (bl != script_len || memcmp(buf, script, bl) != 0) goto done; /* another script's coin */
    size_t bh = member(&j, i, "blockhash");
    if (bh != 0) {
      if (!tok_hash(&j, bh, u.block_hash)) goto done;
      u.has_block = true;
    }
    for (uint32_t m = 0; m < k; m++)
      if (memcmp(out[m].txid, u.txid, GZ_HASH_LEN) == 0 && out[m].vout == u.vout) goto done;
    out[k] = u;
    i = t[i].next;
  }
  *count = t[a].size;
  *scan_height = height;
  memcpy(scan_best, best, GZ_HASH_LEN);
  r = GZ_CHAIN_OK;
done:
  free(t);
  return r;
}

gz_chain_result gz_on_parse_fee(const char *s, size_t len, bool *has, uint64_t *sat_per_kvb,
                                uint32_t *blocks) {
  gz_json_tok t[64];
  obj j;
  if (tokenize(s, len, t, 64, false, &j) != GZ_CHAIN_OK) return GZ_CHAIN_MALFORMED;
  uint32_t b;
  if (!tok_u32(&j, member(&j, 0, "blocks"), 1008, &b)) return GZ_CHAIN_MALFORMED;
  size_t f = member(&j, 0, "feerate");
  size_t e = member(&j, 0, "errors");
  if (f == 0) {
    if (e == 0 || t[e].type != GZ_JSON_ARRAY) return GZ_CHAIN_MALFORMED;
    *has = false;
    *sat_per_kvb = 0;
    *blocks = b;
    return GZ_CHAIN_OK;
  }
  uint64_t rate;
  /* BTC per kvB with 8 decimals is satoshi per kvB exactly. */
  if (!tok_amount(&j, f, &rate) || rate == 0 || rate > GZ_FEE_MAX_SAT_PER_KVB || b == 0)
    return GZ_CHAIN_MALFORMED;
  *has = true;
  *sat_per_kvb = rate;
  *blocks = b;
  return GZ_CHAIN_OK;
}

gz_chain_result gz_on_parse_mempoolinfo(const char *s, size_t len, uint64_t *sat_per_kvb) {
  gz_json_tok t[SMALL_TOKS];
  obj j;
  if (tokenize(s, len, t, SMALL_TOKS, false, &j) != GZ_CHAIN_OK) return GZ_CHAIN_MALFORMED;
  uint64_t rate;
  if (!tok_amount(&j, member(&j, 0, "mempoolminfee"), &rate) || rate > GZ_FEE_MAX_SAT_PER_KVB)
    return GZ_CHAIN_MALFORMED;
  *sat_per_kvb = rate;
  return GZ_CHAIN_OK;
}

gz_chain_result gz_on_parse_txids(const char *s, size_t len, uint8_t (*out)[GZ_HASH_LEN],
                                  size_t cap, size_t *count) {
  if (cap > 1000000u) return GZ_CHAIN_INVALID_ARG;
  /* Counting quotes first gives TOO_LARGE for a long honest list instead of
   * the tokenizer's "full", which says nothing. */
  size_t quotes = 0;
  for (size_t i = 0; i < len; i++) quotes += s[i] == '"';
  if (quotes / 2 > cap) return GZ_CHAIN_TOO_LARGE;
  size_t tcap = cap + 2;
  gz_json_tok *t = malloc(tcap * sizeof *t);
  if (t == NULL) return GZ_CHAIN_NO_MEMORY;
  gz_chain_result r = GZ_CHAIN_MALFORMED;
  obj j;
  if (tokenize(s, len, t, tcap, true, &j) != GZ_CHAIN_OK) goto done;
  if (t[0].size > cap) {
    r = GZ_CHAIN_TOO_LARGE;
    goto done;
  }
  for (uint32_t k = 0; k < t[0].size; k++) {
    uint8_t h[GZ_HASH_LEN];
    if (!tok_hash(&j, 1 + k, h)) goto done;
    for (uint32_t m = 0; m < k; m++)
      if (memcmp(out[m], h, GZ_HASH_LEN) == 0) goto done;
    memcpy(out[k], h, GZ_HASH_LEN);
  }
  *count = t[0].size;
  r = GZ_CHAIN_OK;
done:
  free(t);
  return r;
}

gz_chain_result gz_on_parse_spending(const char *s, size_t len, const uint8_t txid[GZ_HASH_LEN],
                                     uint32_t vout, bool *spent, uint8_t spender[GZ_HASH_LEN]) {
  gz_json_tok t[64];
  obj j;
  if (tokenize(s, len, t, 64, true, &j) != GZ_CHAIN_OK || t[0].size != 1 ||
      t[1].type != GZ_JSON_OBJECT)
    return GZ_CHAIN_MALFORMED;
  uint8_t h[GZ_HASH_LEN];
  uint32_t v;
  if (!tok_hash(&j, member(&j, 1, "txid"), h) || memcmp(h, txid, GZ_HASH_LEN) != 0)
    return GZ_CHAIN_MALFORMED;
  if (!tok_u32(&j, member(&j, 1, "vout"), UINT32_MAX, &v) || v != vout) return GZ_CHAIN_MALFORMED;
  size_t sp = member(&j, 1, "spendingtxid");
  if (sp == 0) {
    *spent = false;
    memset(spender, 0, GZ_HASH_LEN);
    return GZ_CHAIN_OK;
  }
  if (!tok_hash(&j, sp, h)) return GZ_CHAIN_MALFORMED;
  *spent = true;
  memcpy(spender, h, GZ_HASH_LEN);
  return GZ_CHAIN_OK;
}

gz_chain_result gz_on_parse_txout(const char *s, size_t len, bool *unspent, uint64_t *value) {
  if (gz_on_is_null(s, len)) {
    *unspent = false;
    *value = 0;
    return GZ_CHAIN_OK;
  }
  gz_json_tok t[SMALL_TOKS];
  obj j;
  if (tokenize(s, len, t, SMALL_TOKS, false, &j) != GZ_CHAIN_OK) return GZ_CHAIN_MALFORMED;
  uint64_t v;
  if (!tok_amount(&j, member(&j, 0, "value"), &v)) return GZ_CHAIN_MALFORMED;
  *unspent = true;
  *value = v;
  return GZ_CHAIN_OK;
}

gz_chain_result gz_on_parse_rawtx_verbose(const char *s, size_t len,
                                          const uint8_t txid[GZ_HASH_LEN], bool *confirmed,
                                          uint8_t block_hash[GZ_HASH_LEN]) {
  /* A decoded transaction has about 12 tokens an input and 12 an output;
   * the byte length bounds both. */
  size_t tcap = 256 + len / 8;
  gz_json_tok *t = malloc(tcap * sizeof *t);
  if (t == NULL) return GZ_CHAIN_NO_MEMORY;
  gz_chain_result r = GZ_CHAIN_MALFORMED;
  obj j;
  uint8_t *raw = NULL;
  if (tokenize(s, len, t, tcap, false, &j) != GZ_CHAIN_OK) goto done;
  uint8_t h[GZ_HASH_LEN];
  if (!tok_hash(&j, member(&j, 0, "txid"), h) || memcmp(h, txid, GZ_HASH_LEN) != 0) goto done;
  size_t hx = member(&j, 0, "hex");
  if (hx == 0 || t[hx].type != GZ_JSON_STRING) goto done;
  size_t hl = t[hx].end - t[hx].start;
  if (hl / 2 > GZ_TX_CONSENSUS_MAX_BYTES) goto done;
  raw = malloc(hl / 2 + 1);
  if (raw == NULL) {
    r = GZ_CHAIN_NO_MEMORY;
    goto done;
  }
  size_t rl;
  if (!gz_hex_decode(s + t[hx].start, hl, raw, hl / 2 + 1, &rl)) goto done;
  gz_on_block tx;
  if (!gz_on_tx_read(raw, rl, &tx)) goto done;
  bool same = memcmp(tx.hash, txid, GZ_HASH_LEN) == 0;
  gz_on_block_free(&tx);
  if (!same) goto done;
  size_t bh = member(&j, 0, "blockhash");
  if (bh != 0) {
    if (!tok_hash(&j, bh, block_hash)) goto done;
    *confirmed = true;
  } else {
    *confirmed = false;
    memset(block_hash, 0, GZ_HASH_LEN);
  }
  r = GZ_CHAIN_OK;
done:
  free(raw);
  free(t);
  return r;
}

static void side_from(const obj *j, size_t e, const uint8_t txid[GZ_HASH_LEN], gz_on_pkg_side *out,
                      bool *bad) {
  uint8_t h[GZ_HASH_LEN];
  if (j->t[e].type != GZ_JSON_OBJECT || !tok_hash(j, member(j, e, "txid"), h) ||
      memcmp(h, txid, GZ_HASH_LEN) != 0) {
    *bad = true;
    return;
  }
  out->listed = true;
  size_t er = member(j, e, "error");
  if (er == 0) {
    out->ok = true;
    return;
  }
  if (j->t[er].type != GZ_JSON_STRING) {
    *bad = true;
    return;
  }
  copy_printable(out->error, sizeof out->error, j->s + j->t[er].start, j->t[er].end - j->t[er].start);
  if (out->error[0] == '\0') copy_printable(out->error, sizeof out->error, "refused", 7);
}

gz_chain_result gz_on_parse_package(const char *s, size_t len, const uint8_t parent_txid[GZ_HASH_LEN],
                                    const uint8_t parent_wtxid[GZ_HASH_LEN],
                                    const uint8_t child_txid[GZ_HASH_LEN],
                                    const uint8_t child_wtxid[GZ_HASH_LEN], char msg[GZ_REASON_MAX],
                                    gz_on_pkg_side *parent, gz_on_pkg_side *child) {
  gz_json_tok t[SMALL_TOKS];
  obj j;
  if (tokenize(s, len, t, SMALL_TOKS, false, &j) != GZ_CHAIN_OK) return GZ_CHAIN_MALFORMED;
  size_t m = member(&j, 0, "package_msg");
  if (m == 0 || t[m].type != GZ_JSON_STRING) return GZ_CHAIN_MALFORMED;
  size_t r = member(&j, 0, "tx-results");
  if (r == 0 || t[r].type != GZ_JSON_OBJECT || t[r].size > 2) return GZ_CHAIN_MALFORMED;
  gz_on_pkg_side p, c;
  memset(&p, 0, sizeof p);
  memset(&c, 0, sizeof c);
  bool bad = false;
  size_t i = r + 1;
  for (uint32_t k = 0; k < t[r].size && !bad; k++) {
    uint8_t w[GZ_HASH_LEN];
    if (t[i].end - t[i].start != 64 || !gz_hash_from_hex(s + t[i].start, 64, w)) return GZ_CHAIN_MALFORMED;
    if (memcmp(w, parent_wtxid, GZ_HASH_LEN) == 0 && !p.listed) side_from(&j, i + 1, parent_txid, &p, &bad);
    else if (memcmp(w, child_wtxid, GZ_HASH_LEN) == 0 && !c.listed) side_from(&j, i + 1, child_txid, &c, &bad);
    else return GZ_CHAIN_MALFORMED; /* a transaction that was not sent */
    i = t[i + 1].next;
  }
  if (bad) return GZ_CHAIN_MALFORMED;
  copy_printable(msg, GZ_REASON_MAX, s + t[m].start, t[m].end - t[m].start);
  *parent = p;
  *child = c;
  return GZ_CHAIN_OK;
}

/* ---- blocks and transactions ------------------------------------------------- */

typedef struct rd {
  const uint8_t *p;
  size_t len, pos;
} rd;

static bool rd_skip(rd *r, size_t n) {
  if (r->len - r->pos < n) return false;
  r->pos += n;
  return true;
}

static bool rd_u32(rd *r, uint32_t *v) {
  if (r->len - r->pos < 4) return false;
  const uint8_t *p = r->p + r->pos;
  *v = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
  r->pos += 4;
  return true;
}

static bool rd_u64(rd *r, uint64_t *v) {
  uint32_t lo, hi;
  if (!rd_u32(r, &lo) || !rd_u32(r, &hi)) return false;
  *v = (uint64_t)hi << 32 | lo;
  return true;
}

/* A canonical CompactSize, at most `max`. */
static bool rd_varint(rd *r, uint64_t max, uint64_t *v) {
  if (r->pos >= r->len) return false;
  uint8_t b = r->p[r->pos++];
  uint64_t x;
  if (b < 0xfd) {
    x = b;
  } else if (b == 0xfd) {
    if (r->len - r->pos < 2) return false;
    x = (uint64_t)r->p[r->pos] | (uint64_t)r->p[r->pos + 1] << 8;
    r->pos += 2;
    if (x < 0xfd) return false;
  } else if (b == 0xfe) {
    uint32_t y;
    if (!rd_u32(r, &y)) return false;
    x = y;
    if (x <= 0xffff) return false;
  } else {
    if (!rd_u64(r, &x)) return false;
    if (x <= 0xffffffffu) return false;
  }
  if (x > max) return false;
  *v = x;
  return true;
}

typedef struct sink {
  gz_on_out *outs; /* NULL: count only */
  gz_on_in *ins;
  size_t n_outs, n_ins;
} sink;

/* Reads one transaction at r->pos. Writes its txid and wtxid. Emits its
 * outputs and (unless `coinbase_ok` and it is one) inputs into `k`. */
static bool read_tx(rd *r, uint32_t index, sink *k, uint8_t txid[GZ_HASH_LEN],
                    uint8_t wtxid[GZ_HASH_LEN], bool *is_coinbase) {
  size_t start = r->pos;
  uint32_t ver;
  if (!rd_u32(r, &ver)) return false;
  bool witness = false;
  if (r->len - r->pos >= 2 && r->p[r->pos] == 0x00) {
    if (r->p[r->pos + 1] != 0x01) return false;
    witness = true;
    r->pos += 2;
  }
  size_t body_start = r->pos;
  uint64_t nin;
  if (!rd_varint(r, (r->len - r->pos) / 41, &nin) || nin == 0) return false;
  bool cb = false;
  for (uint64_t i = 0; i < nin; i++) {
    size_t at = r->pos;
    if (!rd_skip(r, 36)) return false;
    uint64_t sl;
    if (!rd_varint(r, r->len - r->pos, &sl) || !rd_skip(r, (size_t)sl) || !rd_skip(r, 4)) return false;
    static const uint8_t zero[32];
    bool null_prev = memcmp(r->p + at, zero, 32) == 0 && r->p[at + 32] == 0xff &&
                     r->p[at + 33] == 0xff && r->p[at + 34] == 0xff && r->p[at + 35] == 0xff;
    if (null_prev) {
      if (nin != 1) return false; /* a null prevout outside a lone coinbase input */
      cb = true;
      continue;
    }
    if (k->ins != NULL) {
      gz_on_in *in = &k->ins[k->n_ins];
      memcpy(in->prev_txid, r->p + at, 32);
      const uint8_t *q = r->p + at + 32;
      in->prev_vout = (uint32_t)q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 24;
      in->tx = index;
      in->vin = (uint32_t)i;
    }
    k->n_ins++;
  }
  uint64_t nout;
  if (!rd_varint(r, (r->len - r->pos) / 9, &nout) || nout == 0) return false;
  for (uint64_t i = 0; i < nout; i++) {
    uint64_t value, sl;
    if (!rd_u64(r, &value) || value > GZ_MAX_MONEY) return false;
    if (!rd_varint(r, r->len - r->pos, &sl)) return false;
    size_t sat = r->pos;
    if (!rd_skip(r, (size_t)sl)) return false;
    if (k->outs != NULL) {
      gz_on_out *o = &k->outs[k->n_outs];
      gz_script_hash(r->p + sat, (size_t)sl, o->script_hash);
      o->value = value;
      o->tx = index;
      o->vout = (uint32_t)i;
    }
    k->n_outs++;
  }
  size_t body_end = r->pos;
  if (witness) {
    bool any = false;
    for (uint64_t i = 0; i < nin; i++) {
      uint64_t items;
      if (!rd_varint(r, r->len - r->pos, &items)) return false;
      if (items) any = true;
      for (uint64_t w = 0; w < items; w++) {
        uint64_t il;
        if (!rd_varint(r, r->len - r->pos, &il) || !rd_skip(r, (size_t)il)) return false;
      }
    }
    if (!any) return false; /* the marker with no witness: not canonical */
  }
  size_t lock_at = r->pos;
  if (!rd_skip(r, 4)) return false;
  /* txid: version, inputs and outputs, locktime; without the witness. */
  EVP_MD_CTX *c = EVP_MD_CTX_new();
  uint8_t h1[32];
  unsigned hl = 0;
  bool ok = c != NULL && EVP_DigestInit_ex(c, EVP_sha256(), NULL) == 1 &&
            EVP_DigestUpdate(c, r->p + start, 4) == 1 &&
            EVP_DigestUpdate(c, r->p + body_start, body_end - body_start) == 1 &&
            EVP_DigestUpdate(c, r->p + lock_at, 4) == 1 && EVP_DigestFinal_ex(c, h1, &hl) == 1 &&
            hl == 32;
  EVP_MD_CTX_free(c);
  if (!ok) return false;
  {
    unsigned h2l = 0;
    if (EVP_Digest(h1, 32, txid, &h2l, EVP_sha256(), NULL) != 1 || h2l != 32) return false;
  }
  gz_sha256d(r->p + start, r->pos - start, wtxid);
  *is_coinbase = cb;
  return true;
}

static void merkle_root(uint8_t (*ids)[GZ_HASH_LEN], uint32_t n, uint8_t root[GZ_HASH_LEN],
                        uint8_t (*work)[GZ_HASH_LEN]) {
  memcpy(work, ids, (size_t)n * GZ_HASH_LEN);
  while (n > 1) {
    uint32_t m = 0;
    for (uint32_t i = 0; i < n; i += 2) {
      uint8_t pair[64];
      memcpy(pair, work[i], 32);
      memcpy(pair + 32, work[i + 1 < n ? i + 1 : i], 32);
      gz_sha256d(pair, 64, work[m++]);
    }
    n = m;
  }
  memcpy(root, work[0], GZ_HASH_LEN);
}

void gz_on_block_free(gz_on_block *b) {
  if (b == NULL) return;
  free(b->txids);
  free(b->outs);
  free(b->ins);
  memset(b, 0, sizeof *b);
}

static int read_all(const uint8_t *raw, size_t len, bool block, gz_on_block *out) {
  if (raw == NULL || out == NULL) return GZ_ON_READ_MALFORMED;
  memset(out, 0, sizeof *out);
  rd r = {raw, len, 0};
  uint64_t ntx = 1;
  if (block) {
    if (!rd_skip(&r, GZ_HEADER_LEN)) return GZ_ON_READ_MALFORMED;
    if (!rd_varint(&r, GZ_MAX_BLOCK_TXS, &ntx) || ntx == 0) return GZ_ON_READ_MALFORMED;
    if (ntx > (len - r.pos) / 60) return GZ_ON_READ_MALFORMED; /* no transaction is shorter than 60 bytes */
  }
  size_t body = r.pos;
  /* Pass 1: check and count. Pass 2: fill. */
  sink k = {0};
  uint8_t id[32], wid[32];
  for (uint64_t i = 0; i < ntx; i++) {
    bool cb;
    if (!read_tx(&r, (uint32_t)i, &k, id, wid, &cb)) return GZ_ON_READ_MALFORMED;
    if (block && cb != (i == 0)) return GZ_ON_READ_MALFORMED;
  }
  if (r.pos != len) return GZ_ON_READ_MALFORMED;
  gz_on_block b;
  memset(&b, 0, sizeof b);
  b.n_tx = (uint32_t)ntx;
  b.txids = malloc((size_t)ntx * GZ_HASH_LEN);
  b.outs = malloc((k.n_outs ? k.n_outs : 1) * sizeof *b.outs);
  b.ins = malloc((k.n_ins ? k.n_ins : 1) * sizeof *b.ins);
  if (b.txids == NULL || b.outs == NULL || b.ins == NULL) {
    gz_on_block_free(&b);
    return GZ_ON_READ_MALFORMED;
  }
  sink k2 = {b.outs, b.ins, 0, 0};
  r.pos = body;
  for (uint64_t i = 0; i < ntx; i++) {
    bool cb;
    if (!read_tx(&r, (uint32_t)i, &k2, b.txids[i], wid, &cb)) {
      gz_on_block_free(&b);
      return GZ_ON_READ_MALFORMED;
    }
    if (!block) memcpy(b.wtxid, wid, GZ_HASH_LEN);
  }
  b.n_outs = k2.n_outs;
  b.n_ins = k2.n_ins;
  if (block) {
    memcpy(b.header, raw, GZ_HEADER_LEN);
    gz_header_hash(raw, b.hash);
    uint8_t (*work)[GZ_HASH_LEN] = malloc((size_t)ntx * GZ_HASH_LEN);
    if (work == NULL) {
      gz_on_block_free(&b);
      return GZ_ON_READ_MALFORMED;
    }
    uint8_t root[GZ_HASH_LEN];
    merkle_root(b.txids, b.n_tx, root, work);
    free(work);
    gz_block_header h;
    gz_header_parse(raw, &h);
    if (memcmp(root, h.merkle_root, GZ_HASH_LEN) != 0) {
      gz_on_block_free(&b);
      return GZ_ON_READ_BAD_ROOT;
    }
  } else {
    memcpy(b.hash, b.txids[0], GZ_HASH_LEN);
  }
  *out = b;
  return GZ_ON_READ_OK;
}

int gz_on_block_read(const uint8_t *raw, size_t len, gz_on_block *out) {
  return read_all(raw, len, true, out);
}

bool gz_on_tx_read(const uint8_t *raw, size_t len, gz_on_block *out) {
  return read_all(raw, len, false, out) == GZ_ON_READ_OK;
}

long gz_on_block_find(const gz_on_block *b, const uint8_t txid[GZ_HASH_LEN]) {
  for (uint32_t i = 0; i < b->n_tx; i++)
    if (memcmp(b->txids[i], txid, GZ_HASH_LEN) == 0) return (long)i;
  return -1;
}

bool gz_on_merkle_branch(const gz_on_block *b, uint32_t pos, gz_merkle_proof *out) {
  if (pos >= b->n_tx) return false;
  uint32_t n = b->n_tx;
  uint8_t (*row)[GZ_HASH_LEN] = malloc((size_t)n * GZ_HASH_LEN);
  if (row == NULL) return false;
  memcpy(row, b->txids, (size_t)n * GZ_HASH_LEN);
  gz_merkle_proof p;
  memset(&p, 0, sizeof p);
  p.pos = pos;
  uint32_t idx = pos;
  while (n > 1) {
    if (p.depth >= GZ_MERKLE_MAX_DEPTH) {
      free(row);
      return false;
    }
    uint32_t sib = idx ^ 1u;
    if (sib >= n) sib = idx; /* the last of an odd row is paired with itself */
    memcpy(p.nodes[p.depth++], row[sib], GZ_HASH_LEN);
    uint32_t m = 0;
    for (uint32_t i = 0; i < n; i += 2) {
      uint8_t pair[64];
      memcpy(pair, row[i], 32);
      memcpy(pair + 32, row[i + 1 < n ? i + 1 : i], 32);
      gz_sha256d(pair, 64, row[m++]);
    }
    n = m;
    idx >>= 1;
  }
  free(row);
  *out = p;
  return true;
}

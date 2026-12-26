/* Strict parsers for Electrum-protocol replies. See electrum_parse.h. */
#include "electrum_parse.h"

#include <stdlib.h>
#include <string.h>

#include <openssl/evp.h>

static bool tok_is(const gz_json_tok *t, gz_json_type type) { return t->type == (uint8_t)type; }

static size_t tok_len(const gz_json_tok *t) { return (size_t)(t->end - t->start); }

void gz_el_text(const char *s, const gz_json_tok *t, char *out, size_t cap) {
  if (cap == 0) return;
  size_t n = tok_len(t);
  if (n > cap - 1) n = cap - 1;
  for (size_t i = 0; i < n; i++) {
    char c = s[t->start + i];
    out[i] = (c >= 0x20 && c <= 0x7e) ? c : '?';
  }
  out[n] = '\0';
}

/* A JSON integer with an optional minus sign, no fraction or exponent. */
static bool tok_i64(const char *s, const gz_json_tok *t, int64_t *out) {
  if (!tok_is(t, GZ_JSON_NUMBER)) return false;
  const char *p = s + t->start;
  size_t n = tok_len(t);
  bool neg = n > 0 && p[0] == '-';
  uint64_t v;
  if (!gz_parse_u64(p + (neg ? 1 : 0), n - (neg ? 1 : 0), &v)) return false;
  if (v > (uint64_t)INT64_MAX) return false;
  if (neg && v == 0) return false; /* "-0" */
  *out = neg ? -(int64_t)v : (int64_t)v;
  return true;
}

static bool tok_u32(const char *s, const gz_json_tok *t, uint32_t max, uint32_t *out) {
  uint64_t v;
  if (!gz_json_u64(s, t, &v) || v > max) return false;
  *out = (uint32_t)v;
  return true;
}

bool gz_el_parse_msg(const char *s, size_t len, gz_json_tok *toks, size_t cap, size_t *ntok,
                     gz_el_msg *out) {
  size_t n;
  if (s == NULL || toks == NULL || out == NULL || ntok == NULL) return false;
  memset(out, 0, sizeof *out);
  if (!gz_chain_json_parse(s, len, toks, cap, &n)) return false;
  if (!tok_is(&toks[0], GZ_JSON_OBJECT)) return false;
  bool has_ver = false, has_id = false, has_result = false, has_error = false, has_method = false,
       has_params = false;
  size_t i = 1, result = 0, error = 0, method = 0, params = 0;
  uint64_t id = 0;
  for (uint32_t m = 0; m < toks[0].size; m++) {
    const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
    /* the tokenizer refuses a key that appears twice */
    if (gz_json_str_eq(s, key, "jsonrpc")) {
      if (!gz_json_str_eq(s, val, "2.0")) return false;
      has_ver = true;
    } else if (gz_json_str_eq(s, key, "id")) {
      if (!gz_json_u64(s, val, &id)) return false;
      has_id = true;
    } else if (gz_json_str_eq(s, key, "result")) {
      result = i + 1;
      has_result = true;
    } else if (gz_json_str_eq(s, key, "error")) {
      if (!tok_is(val, GZ_JSON_OBJECT)) return false;
      error = i + 1;
      has_error = true;
    } else if (gz_json_str_eq(s, key, "method")) {
      if (!tok_is(val, GZ_JSON_STRING) || tok_len(val) == 0 || tok_len(val) >= GZ_EL_METHOD_MAX)
        return false;
      method = i + 1;
      has_method = true;
    } else if (gz_json_str_eq(s, key, "params")) {
      if (!tok_is(val, GZ_JSON_ARRAY)) return false;
      params = i + 1;
      has_params = true;
    } else {
      return false;
    }
    i = val->next;
  }
  if (!has_ver) return false;
  if (has_id) {
    if (has_method || has_params || has_result == has_error) return false;
    out->id = id;
    if (has_result) {
      out->kind = GZ_EL_RESULT;
      out->value = result;
    } else {
      /* {"code":C,"message":"..."}, nothing else */
      const gz_json_tok *e = &toks[error];
      bool has_code = false, has_message = false;
      size_t j = error + 1;
      for (uint32_t m = 0; m < e->size; m++) {
        const gz_json_tok *key = &toks[j], *val = &toks[j + 1];
        if (gz_json_str_eq(s, key, "code")) {
          if (!tok_i64(s, val, &out->error_code)) return false;
          has_code = true;
        } else if (gz_json_str_eq(s, key, "message")) {
          if (!tok_is(val, GZ_JSON_STRING)) return false;
          gz_el_text(s, val, out->error_message, sizeof out->error_message);
          has_message = true;
        } else {
          return false;
        }
        j = val->next;
      }
      if (!has_code || !has_message) return false;
      out->kind = GZ_EL_ERROR;
    }
  } else {
    if (!has_method || !has_params || has_result || has_error) return false;
    out->kind = GZ_EL_NOTIFY;
    out->value = params;
    gz_el_text(s, &toks[method], out->method, sizeof out->method);
  }
  *ntok = n;
  return true;
}

bool gz_el_parse_version(const char *s, const gz_json_tok *toks, size_t at,
                         char software[GZ_EL_SOFTWARE_MAX], uint32_t *minor) {
  const gz_json_tok *a = &toks[at];
  if (!tok_is(a, GZ_JSON_ARRAY) || a->size != 2) return false;
  const gz_json_tok *sw = &toks[at + 1];
  if (!tok_is(sw, GZ_JSON_STRING) || tok_len(sw) >= GZ_EL_SOFTWARE_MAX) return false;
  const gz_json_tok *pv = &toks[sw->next];
  if (!tok_is(pv, GZ_JSON_STRING)) return false;
  /* "1.<minor>" or "1.<minor>.<patch>", decimal, no leading zeros */
  const char *p = s + pv->start;
  size_t n = tok_len(pv);
  if (n < 3 || p[0] != '1' || p[1] != '.') return false;
  size_t i = 2, start = 2;
  while (i < n && p[i] >= '0' && p[i] <= '9') i++;
  uint64_t mi;
  if (!gz_parse_u64(p + start, i - start, &mi)) return false;
  if (i < n) {
    if (p[i] != '.') return false;
    uint64_t patch;
    if (!gz_parse_u64(p + i + 1, n - i - 1, &patch)) return false;
  }
  if (mi < GZ_EL_PROTO_MIN_MINOR || mi > GZ_EL_PROTO_MAX_MINOR) return false;
  gz_el_text(s, sw, software, GZ_EL_SOFTWARE_MAX);
  *minor = (uint32_t)mi;
  return true;
}

bool gz_el_parse_header_hex(const char *s, const gz_json_tok *t, uint8_t header[GZ_HEADER_LEN]) {
  size_t n;
  if (!tok_is(t, GZ_JSON_STRING) || tok_len(t) != 2 * GZ_HEADER_LEN) return false;
  return gz_hex_decode(s + t->start, tok_len(t), header, GZ_HEADER_LEN, &n) && n == GZ_HEADER_LEN;
}

bool gz_el_parse_hash(const char *s, const gz_json_tok *t, uint8_t out[GZ_HASH_LEN]) {
  if (!tok_is(t, GZ_JSON_STRING)) return false;
  return gz_hash_from_hex(s + t->start, tok_len(t), out);
}

bool gz_el_parse_status(const char *s, const gz_json_tok *t, bool *has_status,
                        uint8_t status[GZ_HASH_LEN]) {
  size_t n;
  if (tok_is(t, GZ_JSON_NULL)) {
    *has_status = false;
    memset(status, 0, GZ_HASH_LEN);
    return true;
  }
  if (!tok_is(t, GZ_JSON_STRING) || tok_len(t) != 2 * GZ_HASH_LEN) return false;
  if (!gz_hex_decode(s + t->start, tok_len(t), status, GZ_HASH_LEN, &n)) return false;
  *has_status = true;
  return true;
}

bool gz_el_parse_tx_hex(const char *s, const gz_json_tok *t, uint8_t *buf, size_t cap, size_t *len) {
  if (!tok_is(t, GZ_JSON_STRING) || tok_len(t) == 0) return false;
  return gz_hex_decode(s + t->start, tok_len(t), buf, cap, len);
}

bool gz_el_parse_header_note(const char *s, const gz_json_tok *toks, size_t at, uint32_t *height,
                             uint8_t header[GZ_HEADER_LEN]) {
  const gz_json_tok *o = &toks[at];
  if (!tok_is(o, GZ_JSON_OBJECT) || o->size != 2) return false;
  bool has_h = false, has_hex = false;
  size_t i = at + 1;
  for (uint32_t m = 0; m < 2; m++) {
    const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
    if (gz_json_str_eq(s, key, "height")) {
      if (!tok_u32(s, val, GZ_MAX_HEIGHT, height)) return false;
      has_h = true;
    } else if (gz_json_str_eq(s, key, "hex")) {
      if (!gz_el_parse_header_hex(s, val, header)) return false;
      has_hex = true;
    } else {
      return false;
    }
    i = val->next;
  }
  return has_h && has_hex;
}

gz_el_list_result gz_el_parse_headers(const char *s, const gz_json_tok *toks, size_t at,
                                      uint8_t (*out)[GZ_HEADER_LEN], size_t cap, size_t *count) {
  const gz_json_tok *o = &toks[at];
  if (!tok_is(o, GZ_JSON_OBJECT)) return GZ_EL_LIST_MALFORMED;
  bool has_count = false, has_max = false;
  size_t i = at + 1, hex = 0, list = 0;
  uint32_t n = 0, max = 0;
  for (uint32_t m = 0; m < o->size; m++) {
    const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
    if (gz_json_str_eq(s, key, "count") && !has_count) {
      if (!tok_u32(s, val, GZ_EL_HEADERS_MAX, &n)) return GZ_EL_LIST_MALFORMED;
      has_count = true;
    } else if (gz_json_str_eq(s, key, "max") && !has_max) {
      if (!tok_u32(s, val, GZ_EL_HEADERS_MAX, &max)) return GZ_EL_LIST_MALFORMED;
      has_max = true;
    } else if (gz_json_str_eq(s, key, "hex") && hex == 0 && list == 0) {
      if (!tok_is(val, GZ_JSON_STRING)) return GZ_EL_LIST_MALFORMED;
      hex = i + 1;
    } else if (gz_json_str_eq(s, key, "headers") && hex == 0 && list == 0) {
      if (!tok_is(val, GZ_JSON_ARRAY)) return GZ_EL_LIST_MALFORMED;
      list = i + 1;
    } else {
      return GZ_EL_LIST_MALFORMED;
    }
    i = val->next;
  }
  if (!has_count || !has_max || (hex == 0 && list == 0)) return GZ_EL_LIST_MALFORMED;
  if (n > cap) return GZ_EL_LIST_TOO_MANY;
  if (hex != 0) {
    /* protocol 1.4: the headers one after another in one string */
    const gz_json_tok *t = &toks[hex];
    size_t got;
    if (tok_len(t) != (size_t)n * 2 * GZ_HEADER_LEN) return GZ_EL_LIST_MALFORMED;
    if (n > 0 && (!gz_hex_decode(s + t->start, tok_len(t), (uint8_t *)out, (size_t)n * GZ_HEADER_LEN, &got) ||
                  got != (size_t)n * GZ_HEADER_LEN))
      return GZ_EL_LIST_MALFORMED;
  } else {
    /* protocol 1.6: a list of headers */
    const gz_json_tok *a = &toks[list];
    if (a->size != n) return GZ_EL_LIST_MALFORMED;
    size_t j = list + 1;
    for (uint32_t k = 0; k < n; k++) {
      if (!gz_el_parse_header_hex(s, &toks[j], out[k])) return GZ_EL_LIST_MALFORMED;
      j = toks[j].next;
    }
  }
  *count = n;
  return GZ_EL_LIST_OK;
}

bool gz_el_parse_header_params(const char *s, const gz_json_tok *toks, size_t at, uint32_t *height,
                               uint8_t header[GZ_HEADER_LEN]) {
  if (!tok_is(&toks[at], GZ_JSON_ARRAY) || toks[at].size != 1) return false;
  return gz_el_parse_header_note(s, toks, at + 1, height, header);
}

bool gz_el_parse_script_params(const char *s, const gz_json_tok *toks, size_t at,
                               uint8_t script_hash[GZ_HASH_LEN], bool *has_status,
                               uint8_t status[GZ_HASH_LEN]) {
  if (!tok_is(&toks[at], GZ_JSON_ARRAY) || toks[at].size != 2) return false;
  const gz_json_tok *sh = &toks[at + 1];
  /* the protocol writes script hashes reversed, like txids */
  if (!gz_el_parse_hash(s, sh, script_hash)) return false;
  return gz_el_parse_status(s, &toks[sh->next], has_status, status);
}

static int utxo_cmp(const void *a, const void *b) {
  const gz_el_utxo *x = a, *y = b;
  int c = memcmp(x->txid, y->txid, GZ_HASH_LEN);
  if (c != 0) return c;
  return (x->vout > y->vout) - (x->vout < y->vout);
}

gz_el_list_result gz_el_parse_utxos(const char *s, const gz_json_tok *toks, size_t at,
                                    gz_el_utxo *out, size_t cap, size_t *count) {
  const gz_json_tok *a = &toks[at];
  if (!tok_is(a, GZ_JSON_ARRAY)) return GZ_EL_LIST_MALFORMED;
  if (a->size > cap) return GZ_EL_LIST_TOO_MANY;
  size_t i = at + 1;
  for (uint32_t k = 0; k < a->size; k++) {
    const gz_json_tok *o = &toks[i];
    enum { F_HASH = 1, F_POS = 2, F_HEIGHT = 4, F_VALUE = 8 };
    unsigned seen = 0;
    gz_el_utxo u;
    memset(&u, 0, sizeof u);
    if (!tok_is(o, GZ_JSON_OBJECT) || o->size != 4) return GZ_EL_LIST_MALFORMED;
    size_t j = i + 1;
    for (uint32_t m = 0; m < 4; m++) {
      const gz_json_tok *key = &toks[j], *val = &toks[j + 1];
      if (gz_json_str_eq(s, key, "tx_hash")) {
        if (!gz_el_parse_hash(s, val, u.txid)) return GZ_EL_LIST_MALFORMED;
        seen |= F_HASH;
      } else if (gz_json_str_eq(s, key, "tx_pos")) {
        if (!tok_u32(s, val, UINT32_MAX, &u.vout)) return GZ_EL_LIST_MALFORMED;
        seen |= F_POS;
      } else if (gz_json_str_eq(s, key, "height")) {
        if (!tok_u32(s, val, GZ_MAX_HEIGHT, &u.height)) return GZ_EL_LIST_MALFORMED;
        seen |= F_HEIGHT;
      } else if (gz_json_str_eq(s, key, "value")) {
        if (!gz_json_u64(s, val, &u.value) || u.value > GZ_MAX_MONEY) return GZ_EL_LIST_MALFORMED;
        seen |= F_VALUE;
      } else {
        return GZ_EL_LIST_MALFORMED;
      }
      j = val->next;
    }
    if (seen != (F_HASH | F_POS | F_HEIGHT | F_VALUE)) return GZ_EL_LIST_MALFORMED;
    out[k] = u;
    i = o->next;
  }
  *count = a->size;
  if (a->size > 1) {
    /* no outpoint twice: checked on a sorted copy */
    gz_el_utxo *sorted = malloc(a->size * sizeof *sorted);
    if (sorted == NULL) return GZ_EL_LIST_TOO_MANY;
    memcpy(sorted, out, a->size * sizeof *sorted);
    qsort(sorted, a->size, sizeof *sorted, utxo_cmp);
    bool twice = false;
    for (size_t k = 1; k < a->size && !twice; k++) twice = utxo_cmp(&sorted[k - 1], &sorted[k]) == 0;
    free(sorted);
    if (twice) return GZ_EL_LIST_MALFORMED;
  }
  return GZ_EL_LIST_OK;
}

static int hash_cmp(const void *a, const void *b) { return memcmp(a, b, GZ_HASH_LEN); }

gz_el_list_result gz_el_parse_history(const char *s, const gz_json_tok *toks, size_t at,
                                      gz_el_hist *out, size_t cap, size_t *count) {
  const gz_json_tok *a = &toks[at];
  if (!tok_is(a, GZ_JSON_ARRAY)) return GZ_EL_LIST_MALFORMED;
  if (a->size > cap) return GZ_EL_LIST_TOO_MANY;
  size_t i = at + 1;
  bool in_mempool = false;
  int32_t last = 0;
  for (uint32_t k = 0; k < a->size; k++) {
    const gz_json_tok *o = &toks[i];
    bool has_hash = false, has_height = false, has_fee = false;
    int64_t height = 0;
    gz_el_hist h;
    memset(&h, 0, sizeof h);
    if (!tok_is(o, GZ_JSON_OBJECT) || o->size < 2 || o->size > 3) return GZ_EL_LIST_MALFORMED;
    size_t j = i + 1;
    for (uint32_t m = 0; m < o->size; m++) {
      const gz_json_tok *key = &toks[j], *val = &toks[j + 1];
      if (gz_json_str_eq(s, key, "tx_hash")) {
        if (!gz_el_parse_hash(s, val, h.txid)) return GZ_EL_LIST_MALFORMED;
        has_hash = true;
      } else if (gz_json_str_eq(s, key, "height")) {
        if (!tok_i64(s, val, &height) || height < -1 || height > (int64_t)GZ_MAX_HEIGHT)
          return GZ_EL_LIST_MALFORMED;
        has_height = true;
      } else if (gz_json_str_eq(s, key, "fee")) {
        uint64_t fee;
        if (!gz_json_u64(s, val, &fee) || fee > GZ_MAX_MONEY) return GZ_EL_LIST_MALFORMED;
        has_fee = true;
      } else {
        return GZ_EL_LIST_MALFORMED;
      }
      j = val->next;
    }
    if (!has_hash || !has_height) return GZ_EL_LIST_MALFORMED;
    if (has_fee && height > 0) return GZ_EL_LIST_MALFORMED; /* a fee only for a mempool entry */
    h.height = (int32_t)height;
    if (height > 0) {
      if (in_mempool || h.height < last) return GZ_EL_LIST_MALFORMED; /* out of order */
      last = h.height;
    } else {
      in_mempool = true;
    }
    out[k] = h;
    i = o->next;
  }
  *count = a->size;
  if (a->size > 1) {
    uint8_t(*ids)[GZ_HASH_LEN] = malloc(a->size * sizeof *ids);
    if (ids == NULL) return GZ_EL_LIST_TOO_MANY;
    for (size_t k = 0; k < a->size; k++) memcpy(ids[k], out[k].txid, GZ_HASH_LEN);
    qsort(ids, a->size, sizeof *ids, hash_cmp);
    bool twice = false;
    for (size_t k = 1; k < a->size && !twice; k++) twice = memcmp(ids[k - 1], ids[k], GZ_HASH_LEN) == 0;
    free(ids);
    if (twice) return GZ_EL_LIST_MALFORMED;
  }
  return GZ_EL_LIST_OK;
}

void gz_el_history_status(const gz_el_hist *h, size_t n, uint8_t out[GZ_HASH_LEN]) {
  EVP_MD_CTX *md = EVP_MD_CTX_new();
  unsigned int len = 0;
  bool ok = md != NULL && EVP_DigestInit_ex(md, EVP_sha256(), NULL) == 1;
  for (size_t i = 0; ok && i < n; i++) {
    char item[2 * GZ_HASH_LEN + 16];
    char hex[2 * GZ_HASH_LEN + 1];
    gz_hash_to_hex(h[i].txid, hex);
    int w = snprintf(item, sizeof item, "%s:%ld:", hex, (long)h[i].height);
    ok = w > 0 && (size_t)w < sizeof item && EVP_DigestUpdate(md, item, (size_t)w) == 1;
  }
  ok = ok && EVP_DigestFinal_ex(md, out, &len) == 1 && len == GZ_HASH_LEN;
  if (!ok) memset(out, 0xff, GZ_HASH_LEN); /* matches no server's status */
  EVP_MD_CTX_free(md);
}

static bool parse_branch(const char *s, const gz_json_tok *toks, size_t at, gz_merkle_proof *out) {
  const gz_json_tok *a = &toks[at];
  if (!tok_is(a, GZ_JSON_ARRAY) || a->size > GZ_MERKLE_MAX_DEPTH) return false;
  size_t i = at + 1;
  for (uint32_t k = 0; k < a->size; k++) {
    if (!gz_el_parse_hash(s, &toks[i], out->nodes[k])) return false;
    i = toks[i].next;
  }
  out->depth = a->size;
  return true;
}

bool gz_el_parse_merkle(const char *s, const gz_json_tok *toks, size_t at, gz_merkle_proof *out) {
  const gz_json_tok *o = &toks[at];
  gz_merkle_proof p;
  memset(&p, 0, sizeof p);
  if (!tok_is(o, GZ_JSON_OBJECT) || o->size != 3) return false;
  bool has_h = false, has_m = false, has_pos = false;
  size_t i = at + 1;
  for (uint32_t m = 0; m < 3; m++) {
    const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
    if (gz_json_str_eq(s, key, "block_height")) {
      if (!tok_u32(s, val, GZ_MAX_HEIGHT, &p.block_height)) return false;
      has_h = true;
    } else if (gz_json_str_eq(s, key, "merkle")) {
      if (!parse_branch(s, toks, i + 1, &p)) return false;
      has_m = true;
    } else if (gz_json_str_eq(s, key, "pos")) {
      if (!tok_u32(s, val, GZ_MAX_BLOCK_TXS - 1, &p.pos)) return false;
      has_pos = true;
    } else {
      return false;
    }
    i = val->next;
  }
  if (!has_h || !has_m || !has_pos) return false;
  /* the position must fit the branch: below 2^depth */
  if (p.depth < 32 && p.pos >= (UINT32_C(1) << p.depth)) return false;
  *out = p;
  return true;
}

bool gz_el_parse_id_from_pos(const char *s, const gz_json_tok *toks, size_t at,
                             uint8_t txid[GZ_HASH_LEN], gz_merkle_proof *out) {
  const gz_json_tok *o = &toks[at];
  if (!tok_is(o, GZ_JSON_OBJECT) || o->size != 2) return false;
  bool has_id = false, has_m = false;
  size_t i = at + 1;
  for (uint32_t m = 0; m < 2; m++) {
    const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
    if (gz_json_str_eq(s, key, "tx_hash")) {
      if (!gz_el_parse_hash(s, val, txid)) return false;
      has_id = true;
    } else if (gz_json_str_eq(s, key, "merkle")) {
      if (!parse_branch(s, toks, i + 1, out)) return false;
      has_m = true;
    } else {
      return false;
    }
    i = val->next;
  }
  return has_id && has_m;
}

/* 10^e for e <= 19 */
static uint64_t pow10_u64(unsigned e) {
  uint64_t v = 1;
  while (e-- > 0) v *= 10;
  return v;
}

bool gz_el_parse_fee(const char *s, const gz_json_tok *t, bool *has_rate, uint64_t *sat_per_kvb) {
  if (!tok_is(t, GZ_JSON_NUMBER)) return false;
  const char *p = s + t->start;
  size_t n = tok_len(t), i = 0;
  *has_rate = false;
  *sat_per_kvb = 0;
  if (n == 0) return false;
  if (p[0] == '-') {
    /* "no estimate": the protocol says -1; any negative number reads so */
    return true;
  }
  /* digits[.digits][e[+-]digits] -> mantissa m and exponent x: value m * 10^x */
  uint64_t m = 0;
  int64_t x = 0;
  unsigned sig = 0; /* significant digits kept in m */
  bool dropped = false; /* a nonzero digit did not fit in m */
  for (; i < n && p[i] >= '0' && p[i] <= '9'; i++) {
    if (sig < 18) {
      m = m * 10 + (uint64_t)(p[i] - '0');
      if (m != 0) sig++;
    } else {
      x++; /* digit beyond the precision kept: scale instead */
      if (p[i] != '0') dropped = true;
    }
  }
  if (i < n && p[i] == '.') {
    for (i++; i < n && p[i] >= '0' && p[i] <= '9'; i++) {
      if (sig < 18) {
        m = m * 10 + (uint64_t)(p[i] - '0');
        if (m != 0) sig++;
        x--;
      } else if (p[i] != '0') {
        dropped = true;
      }
    }
  }
  if (i < n && (p[i] == 'e' || p[i] == 'E')) {
    i++;
    bool neg = false;
    if (i < n && (p[i] == '+' || p[i] == '-')) neg = p[i++] == '-';
    int64_t e = 0;
    size_t start = i;
    for (; i < n && p[i] >= '0' && p[i] <= '9'; i++) {
      if (e < 100000) e = e * 10 + (p[i] - '0');
    }
    if (i == start) return false;
    x += neg ? -e : e;
  }
  if (i != n) return false;
  x += 8; /* bitcoin per kB -> satoshi per kB, which is satoshi per 1000 vB */
  if (m == 0) return !dropped; /* zero: no estimate */
  uint64_t v;
  if (x >= 0) {
    if (x > 19) return false;
    uint64_t f = pow10_u64((unsigned)x);
    if (m > UINT64_MAX / f) return false;
    v = m * f;
    if (dropped) v++;
  } else if (x < -19) {
    v = 1; /* a positive amount below one satoshi per kvB, rounded up */
  } else {
    uint64_t f = pow10_u64((unsigned)-x);
    v = m / f + ((m % f) != 0 || dropped ? 1 : 0);
  }
  if (v > GZ_FEE_MAX_SAT_PER_KVB) return false;
  *has_rate = true;
  *sat_per_kvb = v;
  return true;
}

bool gz_el_parse_package(const char *s, const gz_json_tok *toks, size_t at,
                         const uint8_t parent[GZ_HASH_LEN], const uint8_t child[GZ_HASH_LEN],
                         gz_el_package *out) {
  const gz_json_tok *o = &toks[at];
  gz_el_package pk;
  memset(&pk, 0, sizeof pk);
  if (!tok_is(o, GZ_JSON_OBJECT) || o->size < 1 || o->size > 2) return false;
  bool has_success = false;
  size_t i = at + 1;
  for (uint32_t m = 0; m < o->size; m++) {
    const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
    if (gz_json_str_eq(s, key, "success")) {
      if (tok_is(val, GZ_JSON_TRUE)) {
        pk.success = true;
      } else if (!tok_is(val, GZ_JSON_FALSE)) {
        return false;
      }
      has_success = true;
    } else if (gz_json_str_eq(s, key, "errors")) {
      if (!tok_is(val, GZ_JSON_ARRAY) || val->size > 2) return false;
      size_t j = i + 2;
      for (uint32_t k = 0; k < val->size; k++) {
        const gz_json_tok *e = &toks[j];
        uint8_t id[GZ_HASH_LEN];
        char words[GZ_REASON_MAX] = "";
        bool has_id = false, has_words = false;
        if (!tok_is(e, GZ_JSON_OBJECT) || e->size != 2) return false;
        size_t q = j + 1;
        for (uint32_t f = 0; f < 2; f++) {
          const gz_json_tok *ek = &toks[q], *ev = &toks[q + 1];
          if (gz_json_str_eq(s, ek, "txid")) {
            if (!gz_el_parse_hash(s, ev, id)) return false;
            has_id = true;
          } else if (gz_json_str_eq(s, ek, "error")) {
            if (!tok_is(ev, GZ_JSON_STRING)) return false;
            gz_el_text(s, ev, words, sizeof words);
            has_words = true;
          } else {
            return false;
          }
          q = ev->next;
        }
        if (!has_id || !has_words) return false;
        if (memcmp(id, parent, GZ_HASH_LEN) == 0 && !pk.parent_failed) {
          pk.parent_failed = true;
          memcpy(pk.parent_error, words, sizeof words);
        } else if (memcmp(id, child, GZ_HASH_LEN) == 0 && !pk.child_failed) {
          pk.child_failed = true;
          memcpy(pk.child_error, words, sizeof words);
        } else {
          return false; /* a transaction not sent, or one listed twice */
        }
        j = e->next;
      }
    } else {
      return false;
    }
    i = val->next;
  }
  if (!has_success) return false;
  if (pk.success && (pk.parent_failed || pk.child_failed)) return false;
  *out = pk;
  return true;
}

/* ---- transactions ---------------------------------------------------------- */

static bool rd_varint(const uint8_t *raw, size_t len, size_t *p, uint64_t *v) {
  if (*p >= len) return false;
  uint8_t b = raw[(*p)++];
  size_t extra = b < 0xfd ? 0 : b == 0xfd ? 2 : b == 0xfe ? 4 : 8;
  if (extra == 0) {
    *v = b;
    return true;
  }
  if (len - *p < extra) return false;
  uint64_t x = 0;
  for (size_t i = 0; i < extra; i++) x |= (uint64_t)raw[*p + i] << (8 * i);
  *p += extra;
  *v = x;
  return true;
}

static bool skip(size_t len, size_t *p, uint64_t n) {
  if (n > len - *p) return false;
  *p += (size_t)n;
  return true;
}

/* Walks to the outputs; *p is then at the first output, *count their number. */
static bool to_outputs(const uint8_t *raw, size_t len, size_t *p, uint64_t *count) {
  uint8_t txid[GZ_HASH_LEN];
  uint64_t nin;
  if (!gz_txid_from_raw(raw, len, txid)) return false; /* the whole shape is checked there */
  *p = 4;
  if (len >= 6 && raw[4] == 0 && raw[5] == 1) *p = 6; /* segwit marker and flag */
  if (!rd_varint(raw, len, p, &nin)) return false;
  for (uint64_t i = 0; i < nin; i++) {
    uint64_t sl;
    if (!skip(len, p, 36) || !rd_varint(raw, len, p, &sl) || !skip(len, p, sl) || !skip(len, p, 4))
      return false;
  }
  return rd_varint(raw, len, p, count);
}

bool gz_el_tx_output_count(const uint8_t *raw, size_t len, uint32_t *count) {
  size_t p;
  uint64_t n;
  if (raw == NULL || !to_outputs(raw, len, &p, &n) || n > UINT32_MAX) return false;
  *count = (uint32_t)n;
  return true;
}

bool gz_el_tx_output(const uint8_t *raw, size_t len, uint32_t vout, const uint8_t **script,
                     size_t *script_len, uint64_t *value) {
  size_t p;
  uint64_t n;
  if (raw == NULL || !to_outputs(raw, len, &p, &n) || vout >= n) return false;
  for (uint64_t i = 0;; i++) {
    uint64_t v = 0, sl;
    if (len - p < 8) return false;
    for (int k = 0; k < 8; k++) v |= (uint64_t)raw[p + (size_t)k] << (8 * k);
    p += 8;
    if (!rd_varint(raw, len, &p, &sl) || sl > len - p) return false;
    if (i == vout) {
      *script = raw + p;
      *script_len = (size_t)sl;
      *value = v;
      return true;
    }
    p += (size_t)sl;
  }
}

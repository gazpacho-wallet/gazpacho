/*
 * The Esplora HTTP backend. One instance talks to one chain server.
 *
 * Endpoints used (all verified against mempool.space and blockstream.info on
 * signet, 2026-11-11; examples in docs/notes/chain-port.md):
 *   GET  /blocks/tip/height             text, decimal
 *   GET  /block-height/{height}         text, 64 hex (block hash)
 *   GET  /block/{hash}/header           text, 160 hex
 *   GET  /tx/{txid}/status              JSON
 *   GET  /tx/{txid}/hex                 text, hex
 *   GET  /tx/{txid}/merkle-proof        JSON
 *   GET  /tx/{txid}/outspend/{vout}     JSON
 *   GET  /scripthash/{sha256(script)}/utxo   JSON; the hash is NOT reversed
 *   GET  /scripthash/{sha256(script)}        JSON: chain_stats, mempool_stats (tx_count)
 *   GET  /fee-estimates                 JSON
 *   POST /tx                            body: hex; answer: text txid
 *
 * Everything a server sends is hostile input: each body has its own size cap,
 * each field is checked, and nothing is allocated in proportion to what the
 * server sends (the response buffer is fixed at creation; the token array for
 * the output list is sized from the caller's capacity).
 */
#include "gazpacho/chain_esplora.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esplora_parse.h"
#include "json.h"

/* ======================================================================== */
/* Parsers                                                                   */
/* ======================================================================== */

bool gz_es_parse_height(const char *s, size_t len, uint32_t *out) {
  uint64_t v;
  if (s == NULL || len > 10 || !gz_parse_u64(s, len, &v) || v > GZ_MAX_HEIGHT) return false;
  *out = (uint32_t)v;
  return true;
}

bool gz_es_parse_header(const char *s, size_t len, uint8_t out[GZ_HEADER_LEN]) {
  uint8_t tmp[GZ_HEADER_LEN];
  if (s == NULL || len != 2 * GZ_HEADER_LEN) return false;
  if (!gz_hex_decode(s, len, tmp, sizeof tmp, NULL)) return false;
  memcpy(out, tmp, GZ_HEADER_LEN);
  return true;
}

static bool tok_hash(const char *s, const gz_json_tok *t, uint8_t out[GZ_HASH_LEN]) {
  if (t->type != GZ_JSON_STRING) return false;
  return gz_hash_from_hex(s + t->start, t->end - t->start, out);
}

static bool tok_u32(const char *s, const gz_json_tok *t, uint32_t max, uint32_t *out) {
  uint64_t v;
  if (!gz_json_u64(s, t, &v) || v > max) return false;
  *out = (uint32_t)v;
  return true;
}

static bool tok_bool(const gz_json_tok *t, bool *out) {
  if (t->type == GZ_JSON_TRUE) {
    *out = true;
    return true;
  }
  if (t->type == GZ_JSON_FALSE) {
    *out = false;
    return true;
  }
  return false;
}

/* Parses the status object at toks[idx]. */
static bool status_object(const char *s, const gz_json_tok *toks, size_t idx, gz_es_status *out) {
  enum { F_CONFIRMED = 1, F_HEIGHT = 2, F_HASH = 4, F_TIME = 8 };
  unsigned seen = 0;
  gz_es_status st;
  uint32_t block_time;
  memset(&st, 0, sizeof st);
  if (toks[idx].type != GZ_JSON_OBJECT) return false;
  size_t i = idx + 1;
  for (uint32_t m = 0; m < toks[idx].size; m++) {
    const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
    if (gz_json_str_eq(s, key, "confirmed")) {
      if (!tok_bool(val, &st.confirmed)) return false;
      seen |= F_CONFIRMED;
    } else if (gz_json_str_eq(s, key, "block_height")) {
      if (!tok_u32(s, val, GZ_MAX_HEIGHT, &st.height)) return false;
      seen |= F_HEIGHT;
    } else if (gz_json_str_eq(s, key, "block_hash")) {
      if (!tok_hash(s, val, st.block_hash)) return false;
      seen |= F_HASH;
    } else if (gz_json_str_eq(s, key, "block_time")) {
      if (!tok_u32(s, val, UINT32_MAX, &block_time)) return false;
      seen |= F_TIME;
    } else {
      return false; /* a field this interface does not define */
    }
    i = val->next;
  }
  if (st.confirmed) {
    if (seen != (F_CONFIRMED | F_HEIGHT | F_HASH | F_TIME)) return false;
  } else {
    if (seen != F_CONFIRMED) return false;
  }
  *out = st;
  return true;
}

bool gz_es_parse_status(const char *s, size_t len, gz_es_status *out) {
  gz_json_tok toks[16];
  size_t n;
  if (s == NULL || out == NULL) return false;
  if (!gz_chain_json_parse(s, len, toks, sizeof toks / sizeof toks[0], &n)) return false;
  return status_object(s, toks, 0, out);
}

bool gz_es_parse_outspend(const char *s, size_t len, gz_outspend *out) {
  enum { F_SPENT = 1, F_TXID = 2, F_VIN = 4, F_STATUS = 8 };
  gz_json_tok toks[32];
  size_t n;
  unsigned seen = 0;
  gz_outspend o;
  gz_es_status st;
  memset(&o, 0, sizeof o);
  memset(&st, 0, sizeof st);
  if (s == NULL || out == NULL) return false;
  if (!gz_chain_json_parse(s, len, toks, sizeof toks / sizeof toks[0], &n)) return false;
  if (toks[0].type != GZ_JSON_OBJECT) return false;
  size_t i = 1;
  for (uint32_t m = 0; m < toks[0].size; m++) {
    const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
    if (gz_json_str_eq(s, key, "spent")) {
      if (!tok_bool(val, &o.spent)) return false;
      seen |= F_SPENT;
    } else if (gz_json_str_eq(s, key, "txid")) {
      if (!tok_hash(s, val, o.spender_txid)) return false;
      seen |= F_TXID;
    } else if (gz_json_str_eq(s, key, "vin")) {
      if (!tok_u32(s, val, UINT32_MAX, &o.spender_vin)) return false;
      seen |= F_VIN;
    } else if (gz_json_str_eq(s, key, "status")) {
      if (!status_object(s, toks, i + 1, &st)) return false;
      seen |= F_STATUS;
    } else {
      return false;
    }
    i = val->next;
  }
  if (o.spent) {
    if (seen != (F_SPENT | F_TXID | F_VIN | F_STATUS)) return false;
    o.confirmed = st.confirmed;
    o.height = st.height;
    memcpy(o.block_hash, st.block_hash, GZ_HASH_LEN);
  } else {
    if (seen != F_SPENT) return false;
  }
  *out = o;
  return true;
}

static int output_cmp(const void *a, const void *b) {
  const gz_chain_output *x = a, *y = b;
  int c = memcmp(x->txid, y->txid, GZ_HASH_LEN);
  if (c != 0) return c;
  if (x->vout != y->vout) return x->vout < y->vout ? -1 : 1;
  return 0;
}

gz_es_parse_result gz_es_parse_utxos(const char *s, size_t len, gz_chain_output *out, size_t cap,
                                     size_t *count) {
  enum { F_TXID = 1, F_VOUT = 2, F_STATUS = 4, F_VALUE = 8 };
  /* A confirmed entry is 17 tokens. Room for three times the caller's
   * capacity lets "more than you asked for" be told apart from garbage for
   * any body that fits the size cap esplora.c applies. */
  if (s == NULL || out == NULL || count == NULL || cap == 0) return GZ_ES_PARSE_MALFORMED;
  if (cap > GZ_ES_MAX_UTXOS) cap = GZ_ES_MAX_UTXOS;
  size_t tok_cap = cap * 3 * 17 + 8;
  gz_json_tok *toks = malloc(tok_cap * sizeof *toks);
  if (toks == NULL) return GZ_ES_PARSE_NO_MEMORY;
  gz_es_parse_result res = GZ_ES_PARSE_MALFORMED;
  size_t n;
  if (!gz_chain_json_parse(s, len, toks, tok_cap, &n)) goto done;
  if (toks[0].type != GZ_JSON_ARRAY) goto done;
  if (toks[0].size > cap) {
    res = GZ_ES_PARSE_TOO_MANY;
    goto done;
  }
  size_t e = 1;
  for (uint32_t k = 0; k < toks[0].size; k++) {
    gz_chain_output o;
    gz_es_status st;
    unsigned seen = 0;
    memset(&o, 0, sizeof o);
    memset(&st, 0, sizeof st);
    if (toks[e].type != GZ_JSON_OBJECT) goto done;
    size_t i = e + 1;
    for (uint32_t m = 0; m < toks[e].size; m++) {
      const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
      if (gz_json_str_eq(s, key, "txid")) {
        if (!tok_hash(s, val, o.txid)) goto done;
        seen |= F_TXID;
      } else if (gz_json_str_eq(s, key, "vout")) {
        if (!tok_u32(s, val, UINT32_MAX, &o.vout)) goto done;
        seen |= F_VOUT;
      } else if (gz_json_str_eq(s, key, "status")) {
        if (!status_object(s, toks, i + 1, &st)) goto done;
        seen |= F_STATUS;
      } else if (gz_json_str_eq(s, key, "value")) {
        if (!gz_json_u64(s, val, &o.value) || o.value > GZ_MAX_MONEY) goto done;
        seen |= F_VALUE;
      } else {
        goto done;
      }
      i = val->next;
    }
    if (seen != (F_TXID | F_VOUT | F_STATUS | F_VALUE)) goto done;
    o.confirmed = st.confirmed;
    o.height = st.height;
    memcpy(o.block_hash, st.block_hash, GZ_HASH_LEN);
    out[k] = o;
    e = toks[e].next;
  }
  size_t total = toks[0].size;
  qsort(out, total, sizeof *out, output_cmp);
  for (size_t k = 1; k < total; k++) {
    if (output_cmp(&out[k - 1], &out[k]) == 0) goto done; /* same outpoint twice */
  }
  *count = total;
  res = GZ_ES_PARSE_OK;
done:
  free(toks);
  return res;
}

/* One of chain_stats and mempool_stats at toks[idx]: exactly the five
 * counts, consistent. `in_blocks`: no more spent than funded. */
static bool stats_object(const char *s, const gz_json_tok *toks, size_t idx, bool in_blocks, uint64_t *tx_count) {
  enum { F_FC = 1, F_FS = 2, F_SC = 4, F_SS = 8, F_TX = 16 };
  static const char *const keys[5] = {"funded_txo_count", "funded_txo_sum", "spent_txo_count", "spent_txo_sum",
                                      "tx_count"};
  uint64_t v[5] = {0, 0, 0, 0, 0};
  unsigned seen = 0;
  const gz_json_tok *o = &toks[idx];
  if (o->type != GZ_JSON_OBJECT) return false;
  size_t i = idx + 1;
  for (uint32_t m = 0; m < o->size; m++) {
    const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
    size_t k = 0;
    while (k < 5 && !gz_json_str_eq(s, key, keys[k])) k++;
    if (k == 5 || (seen & (1u << k)) || !gz_json_u64(s, val, &v[k])) return false;
    seen |= 1u << k;
    i = val->next;
  }
  if (seen != (F_FC | F_FS | F_SC | F_SS | F_TX)) return false;
  /* a transaction counts only through an output it funded or spent */
  if (v[4] > v[0] + v[2] || (v[4] == 0 && (v[0] != 0 || v[2] != 0))) return false;
  if (in_blocks && (v[2] > v[0] || v[3] > v[1])) return false;
  *tx_count = v[4];
  return true;
}

bool gz_es_parse_script_stats(const char *s, size_t len, const uint8_t script_hash[GZ_HASH_LEN],
                              gz_script_history *out) {
  enum { F_SH = 1, F_CHAIN = 2, F_MEM = 4 };
  static const char digits[] = "0123456789abcdef";
  gz_json_tok toks[48];
  char want[2 * GZ_HASH_LEN + 1];
  size_t n;
  unsigned seen = 0;
  uint64_t chain = 0, mem = 0;
  if (s == NULL || script_hash == NULL || out == NULL) return false;
  for (size_t i = 0; i < GZ_HASH_LEN; i++) {
    want[2 * i] = digits[script_hash[i] >> 4];
    want[2 * i + 1] = digits[script_hash[i] & 15];
  }
  want[2 * GZ_HASH_LEN] = '\0';
  if (!gz_chain_json_parse(s, len, toks, sizeof toks / sizeof toks[0], &n)) return false;
  if (toks[0].type != GZ_JSON_OBJECT) return false;
  size_t i = 1;
  for (uint32_t m = 0; m < toks[0].size; m++) {
    const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
    if (gz_json_str_eq(s, key, "scripthash")) {
      if ((seen & F_SH) || val->type != GZ_JSON_STRING || !gz_json_str_eq(s, val, want)) return false;
      seen |= F_SH;
    } else if (gz_json_str_eq(s, key, "chain_stats")) {
      if ((seen & F_CHAIN) || !stats_object(s, toks, i + 1, true, &chain)) return false;
      seen |= F_CHAIN;
    } else if (gz_json_str_eq(s, key, "mempool_stats")) {
      if ((seen & F_MEM) || !stats_object(s, toks, i + 1, false, &mem)) return false;
      seen |= F_MEM;
    } else {
      return false;
    }
    i = val->next;
  }
  if (seen != (F_SH | F_CHAIN | F_MEM)) return false;
  out->confirmed_txs = chain;
  out->mempool_txs = mem;
  return true;
}

bool gz_es_parse_merkle_proof(const char *s, size_t len, gz_merkle_proof *out) {
  enum { F_HEIGHT = 1, F_MERKLE = 2, F_POS = 4 };
  gz_json_tok toks[GZ_MERKLE_MAX_DEPTH + 16];
  size_t n;
  unsigned seen = 0;
  gz_merkle_proof p;
  memset(&p, 0, sizeof p);
  if (s == NULL || out == NULL) return false;
  if (!gz_chain_json_parse(s, len, toks, sizeof toks / sizeof toks[0], &n)) return false;
  if (toks[0].type != GZ_JSON_OBJECT) return false;
  size_t i = 1;
  for (uint32_t m = 0; m < toks[0].size; m++) {
    const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
    if (gz_json_str_eq(s, key, "block_height")) {
      if (!tok_u32(s, val, GZ_MAX_HEIGHT, &p.block_height)) return false;
      seen |= F_HEIGHT;
    } else if (gz_json_str_eq(s, key, "merkle")) {
      if (val->type != GZ_JSON_ARRAY || val->size > GZ_MERKLE_MAX_DEPTH) return false;
      for (uint32_t k = 0; k < val->size; k++) {
        /* elements must be strings, so each is exactly one token */
        if (!tok_hash(s, &toks[i + 2 + k], p.nodes[k])) return false;
      }
      p.depth = val->size;
      seen |= F_MERKLE;
    } else if (gz_json_str_eq(s, key, "pos")) {
      if (!tok_u32(s, val, UINT32_MAX, &p.pos)) return false;
      seen |= F_POS;
    } else {
      return false;
    }
    i = val->next;
  }
  if (seen != (F_HEIGHT | F_MERKLE | F_POS)) return false;
  if (p.depth < 32 && (p.pos >> p.depth) != 0) return false;
  *out = p;
  return true;
}

static int fee_cmp(const void *a, const void *b) {
  const gz_fee_estimate *x = a, *y = b;
  return (x->target > y->target) - (x->target < y->target);
}

bool gz_es_parse_fee_estimates(const char *s, size_t len, gz_fee_estimates *out) {
  gz_json_tok toks[2 * GZ_FEE_MAX_TARGETS + 2];
  size_t n;
  gz_fee_estimates f;
  memset(&f, 0, sizeof f);
  if (s == NULL || out == NULL) return false;
  if (!gz_chain_json_parse(s, len, toks, sizeof toks / sizeof toks[0], &n)) return false;
  if (toks[0].type != GZ_JSON_OBJECT || toks[0].size > GZ_FEE_MAX_TARGETS) return false;
  size_t i = 1;
  for (uint32_t m = 0; m < toks[0].size; m++) {
    const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
    uint64_t target, rate;
    if (!gz_parse_u64(s + key->start, key->end - key->start, &target)) return false;
    if (target < 1 || target > GZ_ES_MAX_FEE_TARGET) return false;
    /* sat/vB with a fraction -> sat per 1000 vB, rounded up */
    if (!gz_json_decimal_scaled(s, val, 3, &rate) || rate > GZ_FEE_MAX_SAT_PER_KVB) return false;
    f.entries[m].target = (uint16_t)target;
    f.entries[m].sat_per_kvb = rate;
    i = val->next;
  }
  f.count = toks[0].size;
  qsort(f.entries, f.count, sizeof f.entries[0], fee_cmp);
  for (size_t k = 1; k < f.count; k++) {
    if (f.entries[k - 1].target == f.entries[k].target) return false; /* "1" and "01" cannot both occur, but be sure */
  }
  *out = f;
  return true;
}

bool gz_es_parse_min_fee(const char *s, size_t len, uint64_t *sat_per_kvb) {
  gz_json_tok toks[64];
  size_t n, i = 1;
  uint64_t rate = 0;
  bool found = false;
  if (s == NULL || sat_per_kvb == NULL) return false;
  if (!gz_chain_json_parse(s, len, toks, sizeof toks / sizeof toks[0], &n)) return false;
  if (toks[0].type != GZ_JSON_OBJECT) return false;
  for (uint32_t m = 0; m < toks[0].size; m++) {
    const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
    /* never twice: the parser refuses a repeated key (json.h) */
    if (gz_json_str_eq(s, key, "minimumFee")) {
      if (!gz_json_decimal_scaled(s, val, 3, &rate) || rate > GZ_FEE_MAX_SAT_PER_KVB) return false;
      found = true;
    }
    i = val->next;
  }
  if (!found) return false;
  *sat_per_kvb = rate;
  return true;
}

/* A JSON number written as an integer, with an optional minus sign. */
static bool tok_is_integer(const char *s, const gz_json_tok *t) {
  if (t->type != GZ_JSON_NUMBER) return false;
  size_t i = t->start;
  if (i < t->end && s[i] == '-') i++;
  if (i >= t->end) return false;
  for (; i < t->end; i++) {
    if (s[i] < '0' || s[i] > '9') return false;
  }
  return true;
}

bool gz_es_parse_block(const char *s, size_t len, gz_es_block *out) {
  enum {
    F_ID = 1, F_HEIGHT = 2, F_VERSION = 4, F_TIME = 8, F_COUNT = 16, F_SIZE = 32, F_WEIGHT = 64,
    F_ROOT = 128, F_PREV = 256, F_MEDIAN = 512, F_NONCE = 1024, F_BITS = 2048, F_DIFF = 4096,
    F_ALL = 8191
  };
  gz_json_tok toks[40];
  size_t n;
  unsigned seen = 0;
  gz_es_block b;
  uint8_t ignored_hash[GZ_HASH_LEN];
  uint32_t ignored32;
  uint64_t ignored64;
  memset(&b, 0, sizeof b);
  if (s == NULL || out == NULL) return false;
  if (!gz_chain_json_parse(s, len, toks, sizeof toks / sizeof toks[0], &n)) return false;
  if (toks[0].type != GZ_JSON_OBJECT) return false;
  size_t i = 1;
  for (uint32_t m = 0; m < toks[0].size; m++) {
    const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
    if (gz_json_str_eq(s, key, "id")) {
      if (!tok_hash(s, val, b.id)) return false;
      seen |= F_ID;
    } else if (gz_json_str_eq(s, key, "height")) {
      if (!tok_u32(s, val, GZ_MAX_HEIGHT, &b.height)) return false;
      seen |= F_HEIGHT;
    } else if (gz_json_str_eq(s, key, "version")) {
      if (!tok_is_integer(s, val)) return false;
      seen |= F_VERSION;
    } else if (gz_json_str_eq(s, key, "timestamp")) {
      if (!tok_u32(s, val, UINT32_MAX, &ignored32)) return false;
      seen |= F_TIME;
    } else if (gz_json_str_eq(s, key, "tx_count")) {
      if (!tok_u32(s, val, GZ_MAX_BLOCK_TXS, &b.tx_count) || b.tx_count == 0) return false;
      seen |= F_COUNT;
    } else if (gz_json_str_eq(s, key, "size")) {
      if (!gz_json_u64(s, val, &ignored64)) return false;
      seen |= F_SIZE;
    } else if (gz_json_str_eq(s, key, "weight")) {
      if (!gz_json_u64(s, val, &ignored64)) return false;
      seen |= F_WEIGHT;
    } else if (gz_json_str_eq(s, key, "merkle_root")) {
      if (!tok_hash(s, val, b.merkle_root)) return false;
      seen |= F_ROOT;
    } else if (gz_json_str_eq(s, key, "previousblockhash")) {
      /* null for block 0 */
      if (val->type != GZ_JSON_NULL && !tok_hash(s, val, ignored_hash)) return false;
      seen |= F_PREV;
    } else if (gz_json_str_eq(s, key, "mediantime")) {
      if (!tok_u32(s, val, UINT32_MAX, &ignored32)) return false;
      seen |= F_MEDIAN;
    } else if (gz_json_str_eq(s, key, "nonce")) {
      if (!tok_u32(s, val, UINT32_MAX, &ignored32)) return false;
      seen |= F_NONCE;
    } else if (gz_json_str_eq(s, key, "bits")) {
      if (!tok_u32(s, val, UINT32_MAX, &ignored32)) return false;
      seen |= F_BITS;
    } else if (gz_json_str_eq(s, key, "difficulty")) {
      if (val->type != GZ_JSON_NUMBER) return false;
      seen |= F_DIFF;
    } else {
      return false;
    }
    i = val->next;
  }
  if (seen != F_ALL) return false;
  *out = b;
  return true;
}

/* Copies a JSON string token's bytes (already printable ASCII) as text. */
static void tok_text(const char *s, const gz_json_tok *t, char out[GZ_REASON_MAX]) {
  size_t n = t->end - t->start;
  if (n > GZ_REASON_MAX - 1) n = GZ_REASON_MAX - 1;
  memcpy(out, s + t->start, n);
  out[n] = '\0';
}

#define ES_PACKAGE_TOKENS 256

bool gz_es_parse_package(const char *s, size_t len, const uint8_t parent[GZ_HASH_LEN],
                         const uint8_t child[GZ_HASH_LEN], gz_es_package *out) {
  gz_json_tok toks[ES_PACKAGE_TOKENS];
  size_t n = 0;
  gz_es_package p;
  bool have_msg = false;
  memset(&p, 0, sizeof p);
  if (!gz_chain_json_parse(s, len, toks, ES_PACKAGE_TOKENS, &n) || toks[0].type != GZ_JSON_OBJECT)
    return false;
  size_t i = 1;
  for (uint32_t m = 0; m < toks[0].size; m++) {
    const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
    if (gz_json_str_eq(s, key, "package_msg")) {
      if (val->type != GZ_JSON_STRING) return false;
      tok_text(s, val, p.message);
      have_msg = true;
    } else if (gz_json_str_eq(s, key, "tx-results")) {
      if (val->type != GZ_JSON_OBJECT) return false;
      size_t j = i + 2;
      for (uint32_t r = 0; r < val->size; r++) {
        const gz_json_tok *entry = &toks[j + 1];
        uint8_t txid[GZ_HASH_LEN];
        bool have_txid = false, have_error = false, have_other = false;
        char error[GZ_REASON_MAX];
        error[0] = '\0';
        if (entry->type != GZ_JSON_OBJECT) return false;
        size_t k = j + 2;
        for (uint32_t f = 0; f < entry->size; f++) {
          const gz_json_tok *fk = &toks[k], *fv = &toks[k + 1];
          /* Esplora (electrs, Blockstream's and mempool.space's alike)
           * re-writes Core's answer through its own record, in which every
           * field but "txid" is optional and an absent one is written as
           * null: {"txid":"..","other-wtxid":null,"vsize":N,"fees":{..},
           * "error":null}. null is "absent", the same as Core leaving the
           * field out; anything else must be what Core writes there
           * (D-pkgfix-1). A key twice is refused by the
           * JSON parser (json.h). */
          if (gz_json_str_eq(s, fk, "txid")) {
            if (fv->type != GZ_JSON_STRING || !tok_hash(s, fv, txid)) return false;
            have_txid = true;
          } else if (gz_json_str_eq(s, fk, "error")) {
            if (fv->type == GZ_JSON_NULL) {
              /* no error */
            } else if (fv->type == GZ_JSON_STRING) {
              tok_text(s, fv, error);
              have_error = true;
            } else {
              return false;
            }
          } else if (gz_json_str_eq(s, fk, "other-wtxid")) {
            /* the wtxid of the copy the server has: a hash, or null (none) */
            uint8_t other[GZ_HASH_LEN];
            if (fv->type == GZ_JSON_NULL) {
              /* not there under another witness */
            } else if (fv->type == GZ_JSON_STRING && tok_hash(s, fv, other)) {
              have_other = true;
            } else {
              return false;
            }
          }
          k = fv->next;
        }
        /* Every entry names one of the two transactions sent, once. An
         * entry without a txid, a transaction that was not sent, or one
         * listed twice is not an answer about this package. */
        if (!have_txid) return false;
        if (memcmp(txid, parent, GZ_HASH_LEN) == 0) {
          if (p.parent_listed) return false;
          p.parent_listed = true;
          p.parent_failed = have_error;
          p.parent_known = have_other;
          memcpy(p.parent_error, error, sizeof error);
        } else if (memcmp(txid, child, GZ_HASH_LEN) == 0) {
          if (p.child_listed) return false;
          p.child_listed = true;
          p.child_failed = have_error;
          p.child_known = have_other;
          memcpy(p.child_error, error, sizeof error);
        } else {
          return false;
        }
        j = entry->next;
      }
    }
    i = val->next;
  }
  if (!have_msg) return false;
  bool both_in = p.parent_listed && !p.parent_failed && p.child_listed && !p.child_failed;
  /* "success" means both are in; anything else means at least one is not.
   * An answer that says one thing and lists the other contradicts itself. */
  if (strcmp(p.message, "success") == 0) {
    if (!both_in) return false;
  } else if (both_in) {
    return false;
  }
  p.accepted = both_in;
  *out = p;
  return true;
}

bool gz_es_reason_is_already_known(const char *reason) {
  /* The phrases Bitcoin Core uses when it refuses a transaction it has:
   * RPC error -27, and the mempool's reject reasons. Compared in lower case. */
  static const char *const phrases[] = {
      "already in block chain",  "already in utxo set", "txn-already-in-mempool",
      "txn-already-known",       "already in mempool",  "already known",
      "already have transaction",
  };
  char lower[GZ_REASON_MAX];
  if (reason == NULL) return false;
  size_t n = strlen(reason);
  if (n >= sizeof lower) n = sizeof lower - 1;
  for (size_t i = 0; i < n; i++) {
    char c = reason[i];
    lower[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
  }
  lower[n] = '\0';
  for (size_t i = 0; i < sizeof phrases / sizeof phrases[0]; i++) {
    if (strstr(lower, phrases[i]) != NULL) return true;
  }
  return false;
}

/* ======================================================================== */
/* The backend                                                               */
/* ======================================================================== */

#define ES_PATH_MAX 192
#define ES_MAX_BACKOFF_MS 30000u
/* A server's throttle (429, "too many requests"), for a client that asks (throttle_waits): waited
 * out, ES_THROTTLE_WAIT_MS first and twice as long each time (to ES_MAX_BACKOFF_MS), up to
 * throttle_waits times per request (the program: ES_THROTTLE_RETRIES), none
 * counted as one of max_attempts; then this client keeps its requests ES_THROTTLED_INTERVAL_MS
 * apart. Public Esplora servers throttle a burst (signet run 2: mempool.space after about 27
 * requests at four a second, with a 429 that three quick tries could not outlast). */
#define ES_THROTTLE_WAIT_MS 2000u
#define ES_THROTTLE_RETRIES 6u
#define ES_THROTTLED_INTERVAL_MS 1000u
/* Per-call caps on the response body, in bytes. */
#define ES_CAP_HEIGHT 10
#define ES_CAP_HASH (2 * GZ_HASH_LEN)
#define ES_CAP_HEADER (2 * GZ_HEADER_LEN)
#define ES_CAP_STATUS 256
#define ES_CAP_OUTSPEND 512
#define ES_CAP_PROOF 4096
#define ES_CAP_FEES 8192
#define ES_CAP_BROADCAST 4096
#define ES_UTXO_BYTES_EACH 320
#define ES_CAP_BLOCK 1024
#define ES_CAP_HISTORY 1024

typedef struct esplora {
  gz_http http;
  gz_esplora_config cfg;
  gz_chain_info info;
  char base[GZ_ESPLORA_URL_MAX + 1];
  uint8_t *buf; /* the one response buffer, cfg.max_response_bytes long */
  bool has_last;
  uint64_t last_ms; /* when the previous request started */
  uint32_t paced_ms; /* after a throttle: the least time between requests (0: min_interval_ms) */
  /* The last POST ended unanswered after it may have reached the server (a
   * time-out or a 5xx): it must not be sent again anywhere. */
  bool last_maybe_acted;
  bool one_try;         /* gz_chain_ops.by_turns */
  gz_chain_turns turns; /* while one_try */
  uint64_t paced_total; /* gz_chain_ops.paced_ms */
} esplora;

/* A wait for the pace, counted as long as it was: an interrupt cuts it short. */
static void es_pace(esplora *es, uint32_t ms) {
  uint64_t from = es->http.now_ms(es->http.ctx);
  es->http.sleep_ms(es->http.ctx, ms);
  es->paced_total += es->http.now_ms(es->http.ctx) - from;
}

static bool is_blank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

static void hex_plain(const uint8_t *in, size_t len, char *out) {
  static const char digits[] = "0123456789abcdef";
  for (size_t i = 0; i < len; i++) {
    out[2 * i] = digits[in[i] >> 4];
    out[2 * i + 1] = digits[in[i] & 15];
  }
  out[2 * len] = '\0';
}

/*
 * One request with the rate limit, the retries and the size cap. Returns
 * GZ_CHAIN_OK when an HTTP response was received whose status is not 429 or
 * 5xx (the caller interprets the status), GZ_CHAIN_TOO_LARGE, or
 * GZ_CHAIN_UNREACHABLE. The body is in es->buf[0..*len).
 */
static gz_chain_result es_request_as(esplora *es, bool post, const char *content_type,
                                     const char *path, const uint8_t *body, size_t body_len,
                                     size_t cap, long *status, size_t *len) {
  char url[GZ_ESPLORA_URL_MAX + ES_PATH_MAX + 1];
  int w = snprintf(url, sizeof url, "%s%s", es->base, path);
  if (w < 0 || (size_t)w >= sizeof url) return GZ_CHAIN_INVALID_ARG;
  if (cap > es->cfg.max_response_bytes) cap = es->cfg.max_response_bytes;
  *status = 0;
  es->last_maybe_acted = false;
  *len = 0;

  uint32_t throttles = 0;
  bool throttled = false; /* the last try met the throttle, already waited out below */
  uint32_t attempts = es->one_try ? 1 : es->cfg.max_attempts;
  for (uint32_t attempt = 0; attempt < attempts; attempt++) {
    bool waited = throttled;
    throttled = false;
    if (es->one_try && es->turns.go_on != NULL && !es->turns.go_on(es->turns.ctx)) return GZ_CHAIN_UNREACHABLE;
    if (attempt > 0 && !waited) {
      uint64_t wait = (uint64_t)es->cfg.backoff_ms << (attempt - 1 > 16 ? 16 : attempt - 1);
      if (wait > ES_MAX_BACKOFF_MS) wait = ES_MAX_BACKOFF_MS;
      es->http.sleep_ms(es->http.ctx, (uint32_t)wait);
    }
    /* keep the request rate polite: slower once the server has throttled this client */
    uint32_t gap = es->paced_ms > es->cfg.min_interval_ms ? es->paced_ms : es->cfg.min_interval_ms;
    uint64_t now = es->http.now_ms(es->http.ctx);
    if (es->has_last && now >= es->last_ms && now - es->last_ms < gap) {
      es_pace(es, (uint32_t)(gap - (now - es->last_ms)));
      now = es->http.now_ms(es->http.ctx);
    }
    if (es->cfg.pacer != NULL) {
      /* the server's pace, shared with the program's other clients of it */
      gz_esplora_pacer *p = es->cfg.pacer;
      pthread_mutex_lock(&p->mu);
      for (;;) {
        now = es->http.now_ms(es->http.ctx);
        if (!p->has_last || now < p->last_ms || now - p->last_ms >= p->interval_ms) break;
        uint32_t left = (uint32_t)(p->interval_ms - (now - p->last_ms));
        pthread_mutex_unlock(&p->mu);
        es_pace(es, left);
        pthread_mutex_lock(&p->mu);
      }
      p->last_ms = now;
      p->has_last = true;
      pthread_mutex_unlock(&p->mu);
    }
    es->last_ms = now;
    es->has_last = true;

    gz_http_request req;
    gz_http_response resp;
    memset(&req, 0, sizeof req);
    memset(&resp, 0, sizeof resp);
    req.url = url;
    req.post = post;
    req.body = body;
    req.body_len = body_len;
    req.content_type = content_type;
    req.timeout_ms = es->cfg.timeout_ms;
    if (es->one_try && es->turns.most_ms != 0 && es->turns.most_ms < req.timeout_ms) req.timeout_ms = es->turns.most_ms;
    gz_http_result hr = es->http.request(es->http.ctx, &req, es->buf, cap, &resp);
    if (hr == GZ_HTTP_OK) {
      if (resp.len > cap) return GZ_CHAIN_TOO_LARGE; /* a transport that broke its promise */
      *status = resp.status;
      *len = resp.len;
      if (resp.status == 429) {
        /* refused before doing anything: safe to repeat, once the throttle has passed */
        if (es->cfg.throttle_waits == 0) continue; /* one of max_attempts (the default) */
        if (es->one_try) {
          es->paced_ms = ES_THROTTLED_INTERVAL_MS;
          break; /* the caller waits, and asks others meanwhile */
        }
        if (throttles >= es->cfg.throttle_waits) break;
        uint64_t wait = (uint64_t)ES_THROTTLE_WAIT_MS << throttles;
        if (wait > ES_MAX_BACKOFF_MS) wait = ES_MAX_BACKOFF_MS;
        throttles++;
        es->paced_ms = ES_THROTTLED_INTERVAL_MS;
        es->http.sleep_ms(es->http.ctx, (uint32_t)wait);
        throttled = true;
        attempt--; /* not one of max_attempts (unsigned: wraps and comes back to it) */
        continue;
      }
      if (resp.status >= 500 && resp.status <= 599) {
        if (post) {
          es->last_maybe_acted = true; /* see below */
          break;
        }
        continue;
      }
      return GZ_CHAIN_OK;
    }
    if (hr == GZ_HTTP_E_TOO_LARGE) return GZ_CHAIN_TOO_LARGE;
    /* A broadcast that timed out or drew a 5xx may have been acted on. Sending
     * it again could turn an accepted transaction into an "already known"
     * refusal, so it is not repeated; the caller sees "unreachable". */
    if (post && hr != GZ_HTTP_E_CONNECT) {
      es->last_maybe_acted = true;
      break;
    }
  }
  return GZ_CHAIN_UNREACHABLE;
}

static gz_chain_result es_request(esplora *es, bool post, const char *path, const uint8_t *body,
                                  size_t body_len, size_t cap, long *status, size_t *len) {
  return es_request_as(es, post, NULL, path, body, body_len, cap, status, len);
}

static gz_chain_result es_get(esplora *es, const char *path, size_t cap, long *status,
                              size_t *len) {
  return es_request(es, false, path, NULL, 0, cap, status, len);
}

/* What an HTTP status means when the body has not been looked at yet. */
static gz_chain_result status_meaning(long status) {
  if (status == 200) return GZ_CHAIN_OK;
  if (status == 404) return GZ_CHAIN_NOT_FOUND;
  if (status >= 400 && status <= 499) return GZ_CHAIN_REJECTED;
  return GZ_CHAIN_MALFORMED;
}

static const char *body_of(const esplora *es) { return (const char *)es->buf; }

static gz_chain_result es_tip_height(esplora *es, uint32_t *height) {
  long status;
  size_t len;
  gz_chain_result r = es_get(es, "/blocks/tip/height", ES_CAP_HEIGHT, &status, &len);
  if (r != GZ_CHAIN_OK) return r;
  if (status != 200) return status == 404 ? GZ_CHAIN_MALFORMED : status_meaning(status);
  if (!gz_es_parse_height(body_of(es), len, height)) return GZ_CHAIN_MALFORMED;
  return GZ_CHAIN_OK;
}

static gz_chain_result es_block_hash(void *ctx, uint32_t height, uint8_t out[GZ_HASH_LEN]) {
  esplora *es = ctx;
  char path[ES_PATH_MAX];
  long status;
  size_t len;
  snprintf(path, sizeof path, "/block-height/%lu", (unsigned long)height);
  gz_chain_result r = es_get(es, path, ES_CAP_HASH, &status, &len);
  if (r != GZ_CHAIN_OK) return r;
  if (status != 200) return status_meaning(status);
  if (!gz_hash_from_hex(body_of(es), len, out)) return GZ_CHAIN_MALFORMED;
  return GZ_CHAIN_OK;
}

static gz_chain_result es_tip(void *ctx, gz_chain_tip *out) {
  esplora *es = ctx;
  uint32_t height;
  gz_chain_result r = es_tip_height(es, &height);
  if (r != GZ_CHAIN_OK) return r;
  /* The hash is asked for by height, so the pair is consistent even if a new
   * block arrives between the two requests. */
  r = es_block_hash(es, height, out->hash);
  if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_MALFORMED; /* its own tip has no block */
  if (r != GZ_CHAIN_OK) return r;
  out->height = height;
  return GZ_CHAIN_OK;
}

static gz_chain_result es_block_header(void *ctx, uint32_t height, uint8_t out[GZ_HEADER_LEN]) {
  esplora *es = ctx;
  uint8_t hash[GZ_HASH_LEN], check[GZ_HASH_LEN], header[GZ_HEADER_LEN];
  char hex[2 * GZ_HASH_LEN + 1], path[ES_PATH_MAX];
  long status;
  size_t len;
  gz_chain_result r = es_block_hash(es, height, hash);
  if (r != GZ_CHAIN_OK) return r;
  gz_hash_to_hex(hash, hex);
  snprintf(path, sizeof path, "/block/%s/header", hex);
  r = es_get(es, path, ES_CAP_HEADER, &status, &len);
  if (r != GZ_CHAIN_OK) return r;
  if (status != 200) return status == 404 ? GZ_CHAIN_MALFORMED : status_meaning(status);
  if (!gz_es_parse_header(body_of(es), len, header)) return GZ_CHAIN_MALFORMED;
  /* the header must be the one the server named for this height */
  gz_header_hash(header, check);
  if (memcmp(check, hash, GZ_HASH_LEN) != 0) return GZ_CHAIN_MALFORMED;
  memcpy(out, header, GZ_HEADER_LEN);
  return GZ_CHAIN_OK;
}

/*
 * Fetches /tx/{txid}/hex into es->buf and decodes it in place. OK only if the
 * bytes are a transaction whose id is `txid`. `cap` limits the decoded size.
 */
static gz_chain_result es_fetch_tx(esplora *es, const uint8_t txid[GZ_HASH_LEN], size_t cap,
                                   size_t *raw_len) {
  char hex[2 * GZ_HASH_LEN + 1], path[ES_PATH_MAX];
  uint8_t check[GZ_HASH_LEN];
  long status;
  size_t len;
  size_t body_cap = cap > es->cfg.max_response_bytes / 2 ? es->cfg.max_response_bytes : cap * 2;
  gz_hash_to_hex(txid, hex);
  snprintf(path, sizeof path, "/tx/%s/hex", hex);
  gz_chain_result r = es_get(es, path, body_cap, &status, &len);
  if (r != GZ_CHAIN_OK) return r;
  if (status != 200) return status_meaning(status);
  /* decoding in place is safe: byte i is written after characters 2i, 2i+1 are read */
  if (!gz_hex_decode(body_of(es), len, es->buf, len / 2, raw_len)) return GZ_CHAIN_MALFORMED;
  if (!gz_txid_from_raw(es->buf, *raw_len, check)) return GZ_CHAIN_MALFORMED;
  if (memcmp(check, txid, GZ_HASH_LEN) != 0) return GZ_CHAIN_MALFORMED;
  return GZ_CHAIN_OK;
}

static gz_chain_result es_tx_status(void *ctx, const uint8_t txid[GZ_HASH_LEN],
                                    gz_tx_status *out) {
  esplora *es = ctx;
  char hex[2 * GZ_HASH_LEN + 1], path[ES_PATH_MAX];
  gz_es_status st;
  long status;
  size_t len;
  gz_hash_to_hex(txid, hex);
  snprintf(path, sizeof path, "/tx/%s/status", hex);
  gz_chain_result r = es_get(es, path, ES_CAP_STATUS, &status, &len);
  if (r != GZ_CHAIN_OK) return r;
  if (status == 404) {
    out->state = GZ_TX_UNKNOWN;
    return GZ_CHAIN_OK;
  }
  if (status != 200) return status_meaning(status);
  if (!gz_es_parse_status(body_of(es), len, &st)) return GZ_CHAIN_MALFORMED;

  if (st.confirmed) {
    uint32_t tip;
    r = es_tip_height(es, &tip);
    if (r != GZ_CHAIN_OK) return r;
    if (tip < st.height) return GZ_CHAIN_MALFORMED; /* confirmed above its own tip */
    out->state = GZ_TX_CONFIRMED;
    out->height = st.height;
    memcpy(out->block_hash, st.block_hash, GZ_HASH_LEN);
    out->tip_height = tip;
    out->claimed_confirmations = tip - st.height + 1; /* a claim: the tip is not checked */
    return GZ_CHAIN_OK;
  }
  /* Esplora answers {"confirmed":false} both for a mempool transaction and
   * for one it has never seen. Asking for the transaction itself tells them
   * apart, and the bytes must hash to the txid. */
  size_t raw_len;
  r = es_fetch_tx(es, txid, es->cfg.max_response_bytes / 2, &raw_len);
  if (r == GZ_CHAIN_NOT_FOUND) {
    out->state = GZ_TX_UNKNOWN;
    return GZ_CHAIN_OK;
  }
  if (r != GZ_CHAIN_OK) return r;
  out->state = GZ_TX_MEMPOOL;
  return GZ_CHAIN_OK;
}

static gz_chain_result es_raw_tx(void *ctx, const uint8_t txid[GZ_HASH_LEN], uint8_t *buf,
                                 size_t cap, size_t *len) {
  esplora *es = ctx;
  size_t raw_len;
  if (cap > GZ_TX_MAX_BYTES && cap > es->cfg.max_response_bytes / 2) {
    /* The room of a proof (a transaction, or its block's coinbase, can be
     * most of a block): fetched past the response buffer, into a buffer of
     * its own for this request only (review of PR 72, P-2). */
    /* Most transactions fit the ordinary buffer: it is tried first, and the
     * large one is made only for a transaction that needs it (review of PR
     * 72, the optional point: no 8 MB allocation on every proof). */
    gz_chain_result first = es_fetch_tx(es, txid, es->cfg.max_response_bytes / 2, &raw_len);
    if (first != GZ_CHAIN_TOO_LARGE) {
      if (first == GZ_CHAIN_OK) {
        memcpy(buf, es->buf, raw_len);
        *len = raw_len;
      }
      return first;
    }
    if (cap > GZ_TX_CONSENSUS_MAX_BYTES) cap = GZ_TX_CONSENSUS_MAX_BYTES;
    size_t room = 2 * cap + 64;
    uint8_t *keep = es->buf, *mine = malloc(room);
    size_t keep_max = es->cfg.max_response_bytes;
    if (mine == NULL) return GZ_CHAIN_NO_MEMORY;
    es->buf = mine;
    es->cfg.max_response_bytes = room;
    gz_chain_result r = es_fetch_tx(es, txid, cap, &raw_len);
    if (r == GZ_CHAIN_OK && raw_len > cap) r = GZ_CHAIN_TOO_LARGE;
    if (r == GZ_CHAIN_OK) {
      memcpy(buf, mine, raw_len);
      *len = raw_len;
    }
    es->buf = keep;
    es->cfg.max_response_bytes = keep_max;
    free(mine);
    return r;
  }
  gz_chain_result r = es_fetch_tx(es, txid, cap, &raw_len);
  if (r != GZ_CHAIN_OK) return r;
  if (raw_len > cap) return GZ_CHAIN_TOO_LARGE;
  memcpy(buf, es->buf, raw_len);
  *len = raw_len;
  return GZ_CHAIN_OK;
}

static gz_chain_result es_script_outputs(void *ctx, const uint8_t *script, size_t script_len,
                                         gz_chain_output *out, size_t cap, size_t *count,
                                         bool *unconfirmed_differs) {
  esplora *es = ctx;
  uint8_t sh[GZ_HASH_LEN];
  char hex[2 * GZ_HASH_LEN + 1], path[ES_PATH_MAX];
  long status;
  size_t len;
  *unconfirmed_differs = false; /* one server cannot differ from itself */
  if (cap > GZ_ES_MAX_UTXOS) cap = GZ_ES_MAX_UTXOS;
  gz_script_hash(script, script_len, sh);
  hex_plain(sh, GZ_HASH_LEN, hex); /* not reversed: verified against both servers */
  snprintf(path, sizeof path, "/scripthash/%s/utxo", hex);
  gz_chain_result r = es_get(es, path, cap * ES_UTXO_BYTES_EACH + 16, &status, &len);
  if (r != GZ_CHAIN_OK) return r;
  if (status != 200) return status == 404 ? GZ_CHAIN_MALFORMED : status_meaning(status);
  switch (gz_es_parse_utxos(body_of(es), len, out, cap, count)) {
    case GZ_ES_PARSE_OK: return GZ_CHAIN_OK;
    case GZ_ES_PARSE_TOO_MANY: return GZ_CHAIN_TOO_LARGE;
    case GZ_ES_PARSE_NO_MEMORY: return GZ_CHAIN_NO_MEMORY;
    case GZ_ES_PARSE_MALFORMED: break;
  }
  return GZ_CHAIN_MALFORMED;
}

static gz_chain_result es_script_history(void *ctx, const uint8_t *script, size_t script_len,
                                         gz_script_history *out) {
  esplora *es = ctx;
  uint8_t sh[GZ_HASH_LEN];
  char hex[2 * GZ_HASH_LEN + 1], path[ES_PATH_MAX];
  long status;
  size_t len;
  gz_script_hash(script, script_len, sh);
  hex_plain(sh, GZ_HASH_LEN, hex); /* not reversed, as for /utxo */
  snprintf(path, sizeof path, "/scripthash/%s", hex);
  gz_chain_result r = es_get(es, path, ES_CAP_HISTORY, &status, &len);
  if (r != GZ_CHAIN_OK) return r;
  /* a server that lists unspent outputs but has no stats route: no history
   * here, said as such, not a malformed answer asked for ever (P97-4) */
  if (status != 200) return status == 404 ? GZ_CHAIN_UNSUPPORTED : status_meaning(status);
  if (!gz_es_parse_script_stats(body_of(es), len, sh, out)) {
    memset(out, 0, sizeof *out);
    return GZ_CHAIN_MALFORMED;
  }
  return GZ_CHAIN_OK;
}

static gz_chain_result es_outspend(void *ctx, const uint8_t txid[GZ_HASH_LEN], uint32_t vout,
                                   gz_outspend *out) {
  esplora *es = ctx;
  char hex[2 * GZ_HASH_LEN + 1], path[ES_PATH_MAX];
  long status;
  size_t len;
  gz_hash_to_hex(txid, hex);
  snprintf(path, sizeof path, "/tx/%s/outspend/%lu", hex, (unsigned long)vout);
  gz_chain_result r = es_get(es, path, ES_CAP_OUTSPEND, &status, &len);
  if (r != GZ_CHAIN_OK) return r;
  if (status != 200) return status_meaning(status);
  if (!gz_es_parse_outspend(body_of(es), len, out)) return GZ_CHAIN_MALFORMED;
  return GZ_CHAIN_OK;
}

static gz_chain_result es_merkle_proof(void *ctx, const uint8_t txid[GZ_HASH_LEN],
                                       gz_merkle_proof *out) {
  esplora *es = ctx;
  char hex[2 * GZ_HASH_LEN + 1], path[ES_PATH_MAX];
  long status;
  size_t len;
  gz_hash_to_hex(txid, hex);
  snprintf(path, sizeof path, "/tx/%s/merkle-proof", hex);
  gz_chain_result r = es_get(es, path, ES_CAP_PROOF, &status, &len);
  if (r != GZ_CHAIN_OK) return r;
  if (status != 200) return status_meaning(status);
  if (!gz_es_parse_merkle_proof(body_of(es), len, out)) return GZ_CHAIN_MALFORMED;
  return GZ_CHAIN_OK;
}

static gz_chain_result es_broadcast(void *ctx, const uint8_t *raw, size_t raw_len,
                                    gz_broadcast_result *out) {
  esplora *es = ctx;
  uint8_t want[GZ_HASH_LEN], got[GZ_HASH_LEN];
  long status = 0;
  size_t len = 0;
  memset(out, 0, sizeof *out);
  /* gz_chain_broadcast has already refused anything over GZ_TX_MAX_BYTES */
  if (!gz_txid_from_raw(raw, raw_len, want)) {
    out->result = GZ_CHAIN_INVALID_ARG;
    return out->result;
  }
  char *hex = malloc(2 * raw_len + 1); /* sized by our own transaction, not by the server */
  if (hex == NULL) {
    out->result = GZ_CHAIN_NO_MEMORY;
    return out->result;
  }
  hex_plain(raw, raw_len, hex);
  gz_chain_result r =
      es_request(es, true, "/tx", (const uint8_t *)hex, 2 * raw_len, ES_CAP_BROADCAST, &status, &len);
  free(hex);
  out->server_status = status;
  if (r != GZ_CHAIN_OK) {
    out->result = r;
    return r;
  }
  if (status == 200) {
    /* The body is the txid, possibly with white space or a newline around
     * it. Accept only the txid of what we sent. */
    const char *body = body_of(es);
    while (len > 0 && is_blank(body[len - 1])) len--;
    while (len > 0 && is_blank(body[0])) {
      body++;
      len--;
    }
    if (!gz_hash_from_hex(body, len, got) || memcmp(got, want, GZ_HASH_LEN) != 0) {
      out->result = GZ_CHAIN_MALFORMED;
      return out->result;
    }
    memcpy(out->txid, want, GZ_HASH_LEN);
    out->result = GZ_CHAIN_OK;
    return out->result;
  }
  if (status >= 400 && status <= 499) {
    size_t n = len < GZ_REASON_MAX - 1 ? len : GZ_REASON_MAX - 1;
    for (size_t i = 0; i < n; i++) {
      uint8_t ch = es->buf[i];
      out->reason[i] = (ch >= 0x20 && ch <= 0x7e) ? (char)ch : '?';
    }
    out->reason[n] = '\0';
    out->result = GZ_CHAIN_REJECTED;
    /* "I already have it" is what a second broadcast of a good transaction
     * gets. Believe it only if the server then shows the transaction. */
    if (gz_es_reason_is_already_known(out->reason)) {
      gz_tx_status st;
      memset(&st, 0, sizeof st);
      if (es_tx_status(es, want, &st) == GZ_CHAIN_OK &&
          (st.state == GZ_TX_MEMPOOL || st.state == GZ_TX_CONFIRMED)) {
        memcpy(out->txid, want, GZ_HASH_LEN);
        out->already_known = true;
        out->result = GZ_CHAIN_OK;
      }
    }
    return out->result;
  }
  out->result = GZ_CHAIN_MALFORMED;
  return out->result;
}

/* The server's words, made printable and cut to fit. */
static void reason_from_body(const esplora *es, size_t len, char out[GZ_REASON_MAX]) {
  size_t n = len < GZ_REASON_MAX - 1 ? len : GZ_REASON_MAX - 1;
  for (size_t i = 0; i < n; i++) {
    uint8_t ch = es->buf[i];
    out[i] = (ch >= 0x20 && ch <= 0x7e) ? (char)ch : '?';
  }
  out[n] = '\0';
}

/* Where servers keep their package endpoint: Blockstream's Esplora documents
 * the first, mempool.space serves the second. Tried in this order; a 404 or
 * 405 means "no such endpoint here". */
static const char *const es_package_paths[] = {"/txs/package", "/v1/txs/package"};
#define ES_PACKAGE_PATHS (sizeof es_package_paths / sizeof es_package_paths[0])
#define ES_CAP_PACKAGE 16384

static void package_set(gz_package_result *out, gz_chain_result r) {
  out->result = out->parent.result = out->child.result = r;
}

static gz_chain_result es_broadcast_package(void *ctx, const uint8_t *parent, size_t parent_len,
                                            const uint8_t *child, size_t child_len,
                                            gz_package_result *out) {
  esplora *es = ctx;
  uint8_t ptx[GZ_HASH_LEN], ctx_id[GZ_HASH_LEN];
  long status = 0;
  size_t len = 0;
  memset(out, 0, sizeof *out);
  if (!gz_txid_from_raw(parent, parent_len, ptx) || !gz_txid_from_raw(child, child_len, ctx_id)) {
    package_set(out, GZ_CHAIN_INVALID_ARG);
    return out->result;
  }
  /* ["<parent hex>","<child hex>"], sized by our own transactions */
  size_t body_len = 2 * parent_len + 2 * child_len + 7;
  char *body = malloc(body_len + 1);
  if (body == NULL) {
    package_set(out, GZ_CHAIN_NO_MEMORY);
    return out->result;
  }
  size_t p = 0;
  body[p++] = '[';
  body[p++] = '"';
  hex_plain(parent, parent_len, body + p);
  p += 2 * parent_len;
  body[p++] = '"';
  body[p++] = ',';
  body[p++] = '"';
  hex_plain(child, child_len, body + p);
  p += 2 * child_len;
  body[p++] = '"';
  body[p++] = ']';
  body[p] = '\0';

  gz_chain_result r = GZ_CHAIN_UNSUPPORTED;
  /* a path that keeps answering "busy" (429) or cannot be reached does not
   * keep the other from being tried (one that timed out or drew a 5xx does:
   * the server may have acted on it); only when neither has an endpoint is
   * the answer GZ_CHAIN_UNSUPPORTED */
  bool unreachable = false;
  for (size_t i = 0; i < ES_PACKAGE_PATHS; i++) {
    r = es_request_as(es, true, "application/json", es_package_paths[i], (const uint8_t *)body,
                      body_len, ES_CAP_PACKAGE, &status, &len);
    if (r == GZ_CHAIN_OK && status != 404 && status != 405) break;
    if (r != GZ_CHAIN_OK && r != GZ_CHAIN_UNREACHABLE) break;
    /* timed out or 5xx: the server may have acted, so not sent again */
    if (r == GZ_CHAIN_UNREACHABLE && es->last_maybe_acted) break;
    if (r == GZ_CHAIN_UNREACHABLE) unreachable = true;
    r = unreachable ? GZ_CHAIN_UNREACHABLE : GZ_CHAIN_UNSUPPORTED;
  }
  free(body);
  out->server_status = status;
  out->parent.server_status = out->child.server_status = status;
  if (r != GZ_CHAIN_OK) {
    package_set(out, r);
    return r;
  }
  if (status == 200) {
    gz_es_package pk;
    if (!gz_es_parse_package(body_of(es), len, ptx, ctx_id, &pk)) {
      package_set(out, GZ_CHAIN_MALFORMED);
      return out->result;
    }
    memcpy(out->reason, pk.message, sizeof out->reason);
    /* a transaction is in when the server lists it without an error */
    bool parent_in = pk.parent_listed && !pk.parent_failed;
    bool child_in = pk.child_listed && !pk.child_failed;
    out->parent.result = parent_in ? GZ_CHAIN_OK : GZ_CHAIN_REJECTED;
    out->child.result = child_in ? GZ_CHAIN_OK : GZ_CHAIN_REJECTED;
    if (parent_in) memcpy(out->parent.txid, ptx, GZ_HASH_LEN);
    if (child_in) memcpy(out->child.txid, ctx_id, GZ_HASH_LEN);
    out->parent.already_known = parent_in && pk.parent_known;
    out->child.already_known = child_in && pk.child_known;
    memcpy(out->parent.reason, pk.parent_error, sizeof out->parent.reason);
    memcpy(out->child.reason, pk.child_error, sizeof out->child.reason);
    out->result = pk.accepted ? GZ_CHAIN_OK : GZ_CHAIN_REJECTED;
    if (pk.accepted) out->reason[0] = '\0';
    return out->result;
  }
  if (status >= 400 && status <= 499) {
    package_set(out, GZ_CHAIN_REJECTED);
    reason_from_body(es, len, out->reason);
    return out->result;
  }
  package_set(out, GZ_CHAIN_MALFORMED);
  return out->result;
}

static gz_chain_result es_fee_estimates(void *ctx, gz_fee_estimates *out) {
  esplora *es = ctx;
  long status;
  size_t len;
  gz_chain_result r = es_get(es, "/fee-estimates", ES_CAP_FEES, &status, &len);
  if (r != GZ_CHAIN_OK) return r;
  /* mempool.space answers 203 here (it computes the figures itself) */
  if (status != 200 && status != 203)
    return status == 404 ? GZ_CHAIN_MALFORMED : status_meaning(status);
  if (!gz_es_parse_fee_estimates(body_of(es), len, out)) return GZ_CHAIN_MALFORMED;
  return GZ_CHAIN_OK;
}

static gz_chain_result es_mempool_min(void *ctx, uint64_t *sat_per_kvb) {
  esplora *es = ctx;
  long status;
  size_t len;
  gz_chain_result r = es_get(es, "/v1/fees/recommended", ES_CAP_FEES, &status, &len);
  if (r != GZ_CHAIN_OK) return r;
  if (status == 404) return GZ_CHAIN_UNSUPPORTED; /* Blockstream's Esplora: no such route */
  if (status != 200 && status != 203) return status_meaning(status);
  if (!gz_es_parse_min_fee(body_of(es), len, sat_per_kvb)) return GZ_CHAIN_MALFORMED;
  return GZ_CHAIN_OK;
}

static gz_chain_result es_block_summary(void *ctx, uint32_t height, gz_block_summary *out) {
  esplora *es = ctx;
  uint8_t hash[GZ_HASH_LEN];
  char hex[2 * GZ_HASH_LEN + 1], path[ES_PATH_MAX];
  gz_es_block block;
  long status;
  size_t len;
  gz_chain_result r = es_block_hash(es, height, hash);
  if (r != GZ_CHAIN_OK) return r;
  gz_hash_to_hex(hash, hex);

  snprintf(path, sizeof path, "/block/%s", hex);
  r = es_get(es, path, ES_CAP_BLOCK, &status, &len);
  if (r != GZ_CHAIN_OK) return r;
  if (status != 200) return status == 404 ? GZ_CHAIN_MALFORMED : status_meaning(status);
  if (!gz_es_parse_block(body_of(es), len, &block)) return GZ_CHAIN_MALFORMED;
  /* it must describe the block it was asked about */
  if (memcmp(block.id, hash, GZ_HASH_LEN) != 0 || block.height != height) return GZ_CHAIN_MALFORMED;

  snprintf(path, sizeof path, "/block/%s/txid/0", hex);
  r = es_get(es, path, ES_CAP_HASH, &status, &len);
  if (r != GZ_CHAIN_OK) return r;
  if (status != 200) return status == 404 ? GZ_CHAIN_MALFORMED : status_meaning(status);
  if (!gz_hash_from_hex(body_of(es), len, out->coinbase_txid)) return GZ_CHAIN_MALFORMED;
  memcpy(out->hash, hash, GZ_HASH_LEN);
  out->tx_count = block.tx_count;
  return GZ_CHAIN_OK;
}

static bool es_describe(void *ctx, gz_chain_info *out) {
  const esplora *es = ctx;
  *out = es->info;
  return true;
}

static void es_by_turns(void *ctx, const gz_chain_turns *t) {
  esplora *es = ctx;
  es->one_try = t != NULL;
  if (t != NULL) es->turns = *t;
}
static uint64_t es_paced_ms(void *ctx) { return ((esplora *)ctx)->paced_total; }

static void es_destroy(void *ctx) {
  esplora *es = ctx;
  if (es == NULL) return;
  free(es->buf);
  free(es);
}

static const gz_chain_ops es_ops = {
    .tip = es_tip,
    .block_hash = es_block_hash,
    .block_header = es_block_header,
    .block_summary = es_block_summary,
    .tx_status = es_tx_status,
    .script_outputs = es_script_outputs,
    .script_history = es_script_history,
    .outspend = es_outspend,
    .raw_tx = es_raw_tx,
    .merkle_proof = es_merkle_proof,
    .broadcast = es_broadcast,
    .fee_estimates = es_fee_estimates,
    .mempool_min = es_mempool_min,
    .broadcast_package = es_broadcast_package,
    .by_turns = es_by_turns,
    .paced_ms = es_paced_ms,
    .describe = es_describe,
    .destroy = es_destroy,
};

int gz_esplora_pacer_init(gz_esplora_pacer *p, uint32_t interval_ms) {
  if (p == NULL) return 0;
  memset(p, 0, sizeof *p);
  p->interval_ms = interval_ms;
  return pthread_mutex_init(&p->mu, NULL) == 0;
}

void gz_esplora_pacer_destroy(gz_esplora_pacer *p) {
  if (p != NULL) pthread_mutex_destroy(&p->mu);
}

void gz_esplora_config_default(gz_esplora_config *cfg) {
  if (cfg == NULL) return;
  memset(cfg, 0, sizeof *cfg);
  cfg->timeout_ms = 15000;
  cfg->max_attempts = 3;
  cfg->backoff_ms = 500;
  cfg->min_interval_ms = 250;
  cfg->max_response_bytes = 512 * 1024;
}

/*
 * Checks a base address and fills info->host (canonical form from
 * gz_host_normalise, no port) and info->endpoint (lowercase scheme, that
 * host, default port dropped, path as given). Requests are sent to the
 * endpoint, so the wire sees one spelling too. Plain http is allowed for
 * this machine only. User information ("user@") is refused: '@' is not a
 * host character.
 */
static bool url_parse(const char *url, gz_chain_info *info) {
  size_t n = strlen(url);
  size_t scheme;
  bool https;
  if (strncmp(url, "https://", 8) == 0) {
    scheme = 8;
    https = true;
  } else if (strncmp(url, "http://", 7) == 0) {
    scheme = 7;
    https = false;
  } else {
    return false;
  }
  if (n <= scheme || n > GZ_ESPLORA_URL_MAX || url[n - 1] == '/') return false;

  /* host[:port] runs to the first slash */
  size_t auth_end = scheme;
  while (auth_end < n && url[auth_end] != '/') auth_end++;
  size_t host_end = auth_end, port_at = 0;
  bool bracketed = url[scheme] == '[';
  if (bracketed) {
    /* only the loopback address is accepted in brackets */
    if (auth_end - scheme < 5 || strncmp(url + scheme, "[::1]", 5) != 0) return false;
    host_end = scheme + 5;
    if (host_end < auth_end) {
      if (url[host_end] != ':') return false;
      port_at = host_end + 1;
    }
  } else {
    for (size_t i = scheme; i < auth_end; i++) {
      if (url[i] == ':') {
        host_end = i;
        port_at = i + 1;
        break;
      }
    }
  }
  /* the one normalisation of host names (trailing dot, case, numeric forms) */
  if (!gz_host_normalise(url + scheme, host_end - scheme, info->host)) return false;
  unsigned long port = 0;
  if (port_at != 0) {
    if (port_at == auth_end || auth_end - port_at > 5) return false;
    for (size_t i = port_at; i < auth_end; i++) {
      if (url[i] < '0' || url[i] > '9') return false;
      port = port * 10 + (unsigned long)(url[i] - '0');
    }
    if (port == 0 || port > 65535) return false;
  }
  for (size_t i = auth_end; i < n; i++) {
    char c = url[i];
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '.' || c == '-' || c == '_' || c == '~' || c == '/';
    if (!ok) return false;
  }
  if (!https && !gz_host_is_loopback(info->host)) return false;

  bool default_port = port == 0 || port == (https ? 443ul : 80ul);
  int w;
  if (default_port) {
    w = snprintf(info->endpoint, sizeof info->endpoint, "%s://%s%s", https ? "https" : "http",
                 info->host, url + auth_end);
  } else {
    w = snprintf(info->endpoint, sizeof info->endpoint, "%s://%s:%lu%s", https ? "https" : "http",
                 info->host, port, url + auth_end);
  }
  return w > 0 && (size_t)w < sizeof info->endpoint;
}

gz_chain_result gz_esplora_create(const gz_esplora_config *cfg, const gz_http *http,
                                  gz_chain *out) {
  gz_chain_info info;
  if (out != NULL) {
    out->ctx = NULL;
    out->ops = NULL;
  }
  if (cfg == NULL || http == NULL || out == NULL || cfg->base_url == NULL) return GZ_CHAIN_INVALID_ARG;
  if (http->request == NULL || http->now_ms == NULL || http->sleep_ms == NULL)
    return GZ_CHAIN_INVALID_ARG;
  memset(&info, 0, sizeof info);
  if (!url_parse(cfg->base_url, &info)) return GZ_CHAIN_INVALID_ARG;
  if (cfg->operator_id != NULL) {
    if (!gz_operator_name_valid(cfg->operator_id)) return GZ_CHAIN_INVALID_ARG;
    memcpy(info.operator_id, cfg->operator_id, strlen(cfg->operator_id) + 1);
  } else if (!gz_operator_from_host(info.host, info.operator_id)) {
    return GZ_CHAIN_INVALID_ARG;
  }
  if (cfg->timeout_ms == 0 || cfg->timeout_ms > 120000 || cfg->max_attempts == 0 ||
      cfg->max_attempts > 8 || cfg->backoff_ms > ES_MAX_BACKOFF_MS ||
      cfg->min_interval_ms > 60000 || cfg->max_response_bytes < 4096 || cfg->throttle_waits > 16 ||
      cfg->max_response_bytes > 16u * 1024 * 1024)
    return GZ_CHAIN_INVALID_ARG;
  esplora *es = calloc(1, sizeof *es);
  if (es == NULL) return GZ_CHAIN_NO_MEMORY;
  es->buf = malloc(cfg->max_response_bytes);
  if (es->buf == NULL) {
    free(es);
    return GZ_CHAIN_NO_MEMORY;
  }
  es->http = *http;
  es->cfg = *cfg;
  es->info = info;
  /* requests go to the canonical address, never to the spelling given */
  memcpy(es->base, info.endpoint, strlen(info.endpoint) + 1);
  es->cfg.base_url = es->base;
  es->cfg.operator_id = es->info.operator_id;
  out->ctx = es;
  out->ops = &es_ops;
  return GZ_CHAIN_OK;
}

/* The S12 probe. The body is `[]`, valid JSON but no package (Core takes 2
 * to 25 transactions): nothing it could broadcast ever leaves this machine. */
gz_chain_result gz_esplora_probe_package(const gz_chain *c, gz_package_probe *out) {
  if (out == NULL) return GZ_CHAIN_INVALID_ARG;
  memset(out, 0, sizeof *out);
  out->result = GZ_CHAIN_INVALID_ARG;
  if (c == NULL || c->ops != &es_ops || c->ctx == NULL) return out->result;
  esplora *es = c->ctx;
  static const char body[] = GZ_ESPLORA_PROBE_BODY;
  long status = 0;
  size_t len = 0;
  bool unreachable = false;
  /* First a path no server has. Some web frameworks read a POST body before
   * they route it, and answer 400 on any path; a 400 at the package path
   * proves something only if this path answers 404 or 405. */
  snprintf(out->path, sizeof out->path, "%s", GZ_ESPLORA_PROBE_CONTROL_PATH);
  gz_chain_result r =
      es_request_as(es, true, "application/json", GZ_ESPLORA_PROBE_CONTROL_PATH,
                    (const uint8_t *)body, sizeof body - 1, ES_CAP_PACKAGE, &status, &len);
  out->server_status = status;
  if (r != GZ_CHAIN_OK) {
    out->result = r;
    return r;
  }
  if (status != 404 && status != 405) {
    reason_from_body(es, len, out->reason);
    out->result = GZ_CHAIN_REJECTED; /* cannot tell */
    return out->result;
  }
  r = GZ_CHAIN_UNSUPPORTED;
  /* the same paths, in the same order, with the same rules as a package */
  for (size_t i = 0; i < ES_PACKAGE_PATHS; i++) {
    snprintf(out->path, sizeof out->path, "%s", es_package_paths[i]);
    r = es_request_as(es, true, "application/json", es_package_paths[i], (const uint8_t *)body,
                      sizeof body - 1, ES_CAP_PACKAGE, &status, &len);
    if (r == GZ_CHAIN_OK && status != 404 && status != 405) break;
    if (r != GZ_CHAIN_OK && r != GZ_CHAIN_UNREACHABLE) break;
    /* timed out or 5xx: the server may have acted, so not sent again */
    if (r == GZ_CHAIN_UNREACHABLE && es->last_maybe_acted) break;
    if (r == GZ_CHAIN_UNREACHABLE) unreachable = true;
    r = unreachable ? GZ_CHAIN_UNREACHABLE : GZ_CHAIN_UNSUPPORTED;
  }
  out->server_status = status;
  if (r == GZ_CHAIN_OK) {
    reason_from_body(es, len, out->reason);
    if (status == 400) {
      r = GZ_CHAIN_OK; /* refused as no package, where 404 was due: it is there */
    } else if (status >= 400 && status <= 499) {
      r = GZ_CHAIN_REJECTED; /* refused for some other reason: cannot tell */
    } else {
      r = GZ_CHAIN_MALFORMED; /* no server takes a body that is no package */
    }
  } else if (r == GZ_CHAIN_UNSUPPORTED) {
    reason_from_body(es, len, out->reason);
  }
  out->result = r;
  return r;
}

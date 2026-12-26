/*
 * Strict parsers for Electrum-protocol replies. Internal to the Electrum
 * backend; separate so the fuzz target and the tests can reach them.
 *
 * Every reply is one line holding one JSON-RPC 2.0 object. The tokenizer is
 * the port's own (../json.h): no allocation, no floating point, duplicate
 * keys refused, printable ASCII only. Each parser below takes the token of
 * the value to read and requires exactly the expected shape: the expected
 * keys and no others, the expected types, numbers range-checked, hex in
 * lowercase of the exact length.
 */
#ifndef GZ_CHAIN_ELECTRUM_PARSE_H
#define GZ_CHAIN_ELECTRUM_PARSE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "gazpacho/chain.h"
#include "../json.h"

/* Protocol versions offered and accepted: 1.4 up to 1.6. */
#define GZ_EL_PROTO_MIN_MINOR 4u
#define GZ_EL_PROTO_MAX_MINOR 6u
/* The first version with blockchain.transaction.broadcast_package. */
#define GZ_EL_PROTO_PACKAGE_MINOR 6u
#define GZ_EL_METHOD_MAX 48
#define GZ_EL_SOFTWARE_MAX 64

typedef enum gz_el_kind {
  GZ_EL_RESULT = 1, /* a reply with "result" */
  GZ_EL_ERROR = 2,  /* a reply with "error" */
  GZ_EL_NOTIFY = 3  /* a notification: "method" and "params", no "id" */
} gz_el_kind;

typedef struct gz_el_msg {
  gz_el_kind kind;
  uint64_t id;          /* replies only */
  size_t value;         /* token of "result" (GZ_EL_RESULT) or "params" (GZ_EL_NOTIFY) */
  int64_t error_code;   /* GZ_EL_ERROR only */
  char error_message[GZ_REASON_MAX]; /* printable ASCII as sent (escapes undecoded) */
  char method[GZ_EL_METHOD_MAX];     /* GZ_EL_NOTIFY only */
} gz_el_msg;

/* One line (without its newline). False unless it is exactly one of the three
 * shapes: {"jsonrpc":"2.0","id":N,"result":V}, {"jsonrpc":"2.0","id":N,
 * "error":{"code":C,"message":"..."}}, or {"jsonrpc":"2.0","method":"...",
 * "params":[...]}, in any key order. */
bool gz_el_parse_msg(const char *s, size_t len, gz_json_tok *toks, size_t cap, size_t *ntok,
                     gz_el_msg *out);

/* server.version's result: ["software", "1.x[.y]"] with x within the range
 * above. */
bool gz_el_parse_version(const char *s, const gz_json_tok *toks, size_t at,
                         char software[GZ_EL_SOFTWARE_MAX], uint32_t *minor);

/* blockchain.headers.subscribe's result, or the one element of its
 * notification's params: {"height":H,"hex":"<160 hex>"}. */
bool gz_el_parse_header_note(const char *s, const gz_json_tok *toks, size_t at, uint32_t *height,
                             uint8_t header[GZ_HEADER_LEN]);
/* The params of a headers notification: [ {"height":H,"hex":"..."} ]. */
bool gz_el_parse_header_params(const char *s, const gz_json_tok *toks, size_t at, uint32_t *height,
                               uint8_t header[GZ_HEADER_LEN]);
/* The params of a script hash notification: ["<64 hex>", "<64 hex>" | null].
 * The script hash is in display order (reversed); it is written in the
 * order the hash produced. */
bool gz_el_parse_script_params(const char *s, const gz_json_tok *toks, size_t at,
                               uint8_t script_hash[GZ_HASH_LEN], bool *has_status,
                               uint8_t status[GZ_HASH_LEN]);

/* blockchain.block.header's result: "<160 hex>". */
bool gz_el_parse_header_hex(const char *s, const gz_json_tok *t, uint8_t header[GZ_HEADER_LEN]);
/* A 64-character hash in display order (txids, block hashes). */
bool gz_el_parse_hash(const char *s, const gz_json_tok *t, uint8_t out[GZ_HASH_LEN]);
/* A script status: null (no history) or 64 hex of SHA-256, not reversed. */
bool gz_el_parse_status(const char *s, const gz_json_tok *t, bool *has_status,
                        uint8_t status[GZ_HASH_LEN]);
/* A transaction in hex, decoded into buf (at most cap bytes). Not parsed. */
bool gz_el_parse_tx_hex(const char *s, const gz_json_tok *t, uint8_t *buf, size_t cap, size_t *len);

typedef struct gz_el_utxo {
  uint8_t txid[GZ_HASH_LEN];
  uint32_t vout;
  uint32_t height; /* 0: in the mempool */
  uint64_t value;
} gz_el_utxo;

typedef enum gz_el_list_result {
  GZ_EL_LIST_OK = 0,
  GZ_EL_LIST_MALFORMED = 1,
  GZ_EL_LIST_TOO_MANY = 2
} gz_el_list_result;

/* blockchain.scripthash.listunspent's result: an array of
 * {"tx_hash","tx_pos","height","value"}. Values at most 21 million bitcoin,
 * heights below 2^31, no outpoint twice. More than `cap` entries:
 * GZ_EL_LIST_TOO_MANY. Written in the order sent. */
gz_el_list_result gz_el_parse_utxos(const char *s, const gz_json_tok *toks, size_t at,
                                    gz_el_utxo *out, size_t cap, size_t *count);

typedef struct gz_el_hist {
  uint8_t txid[GZ_HASH_LEN];
  int32_t height; /* > 0 confirmed; 0 or -1 in the mempool */
} gz_el_hist;

/* blockchain.scripthash.get_history's result: an array of
 * {"tx_hash","height"} (and "fee" for a mempool entry only). Confirmed
 * entries first, in non-decreasing height, then mempool entries; no
 * transaction twice. */
gz_el_list_result gz_el_parse_history(const char *s, const gz_json_tok *toks, size_t at,
                                      gz_el_hist *out, size_t cap, size_t *count);

/* Most headers one blockchain.block.headers reply may hold (the protocol's
 * chunk is 2016). */
#define GZ_EL_HEADERS_MAX 2016u

/* blockchain.block.headers: {"count":N,"max":M,"hex":"..."} (protocol 1.4,
 * the N headers one after another) or {"count":N,"max":M,"headers":[...]}
 * (protocol 1.6). Exactly those keys. TOO_MANY if N > cap. */
gz_el_list_result gz_el_parse_headers(const char *s, const gz_json_tok *toks, size_t at,
                                      uint8_t (*out)[GZ_HEADER_LEN], size_t cap, size_t *count);

/* The script status the protocol defines for a history: SHA-256 of the
 * concatenated "txid:height:" of every entry, in order. */
void gz_el_history_status(const gz_el_hist *h, size_t n, uint8_t out[GZ_HASH_LEN]);

/* blockchain.transaction.get_merkle's result:
 * {"block_height":H,"merkle":[...],"pos":P}. */
bool gz_el_parse_merkle(const char *s, const gz_json_tok *toks, size_t at, gz_merkle_proof *out);

/* blockchain.transaction.id_from_pos with merkle: {"tx_hash":..,"merkle":[..]}.
 * The branch is written to out->nodes and out->depth; pos and height are the
 * caller's. */
bool gz_el_parse_id_from_pos(const char *s, const gz_json_tok *toks, size_t at,
                             uint8_t txid[GZ_HASH_LEN], gz_merkle_proof *out);

/* blockchain.estimatefee's result, in bitcoin per 1000 bytes (it may come as
 * -1, a decimal or with an exponent): *has_rate false for a negative or zero
 * answer ("no estimate"), else the rate in satoshi per 1000 vB rounded up,
 * at most GZ_FEE_MAX_SAT_PER_KVB. */
bool gz_el_parse_fee(const char *s, const gz_json_tok *t, bool *has_rate, uint64_t *sat_per_kvb);

typedef struct gz_el_package {
  bool success;
  bool parent_failed, child_failed;
  char parent_error[GZ_REASON_MAX];
  char child_error[GZ_REASON_MAX];
} gz_el_package;

/* blockchain.transaction.broadcast_package's result (not verbose):
 * {"success":B} or {"success":B,"errors":[{"txid":..,"error":".."}...]}.
 * Every listed txid must be the parent's or the child's, each at most once;
 * "success" true with an error listed is a contradiction and refused. */
bool gz_el_parse_package(const char *s, const gz_json_tok *toks, size_t at,
                         const uint8_t parent[GZ_HASH_LEN], const uint8_t child[GZ_HASH_LEN],
                         gz_el_package *out);

/* Copies a string token's bytes, printable ASCII only, cut to fit. */
void gz_el_text(const char *s, const gz_json_tok *t, char *out, size_t cap);

/* The transaction's output `vout`: its script (pointing into raw) and value.
 * False if raw does not parse or has no such output. */
bool gz_el_tx_output(const uint8_t *raw, size_t len, uint32_t vout, const uint8_t **script,
                     size_t *script_len, uint64_t *value);
/* Number of outputs; false if raw does not parse. */
bool gz_el_tx_output_count(const uint8_t *raw, size_t len, uint32_t *count);

#endif /* GZ_CHAIN_ELECTRUM_PARSE_H */

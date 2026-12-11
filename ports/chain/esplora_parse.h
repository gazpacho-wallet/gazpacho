/*
 * Parsers for Esplora response bodies. Internal to ports/chain; exposed in a
 * header so the unit tests and the mutation tests can call them directly.
 * A real fuzzer (libFuzzer or AFL++) should be attached to exactly these
 * functions, plus gz_chain_json_parse and gz_txid_from_raw.
 *
 * Every parser takes the body as bytes with a length (no terminating zero is
 * assumed), accepts only the exact shape documented in
 * docs/notes/chain-port.md, and writes its output only on success.
 */
#ifndef GAZPACHO_CHAIN_ESPLORA_PARSE_H
#define GAZPACHO_CHAIN_ESPLORA_PARSE_H

#include "gazpacho/chain.h"

/* Most outputs one scripthash answer may list, whatever the caller's room. */
#define GZ_ES_MAX_UTXOS 1024
/* Largest confirmation target accepted in a fee answer. */
#define GZ_ES_MAX_FEE_TARGET 1008

typedef struct gz_es_status {
  bool confirmed;
  uint32_t height;
  uint8_t block_hash[GZ_HASH_LEN];
} gz_es_status;

typedef enum gz_es_parse_result {
  GZ_ES_PARSE_OK = 0,
  GZ_ES_PARSE_MALFORMED = 1,
  GZ_ES_PARSE_TOO_MANY = 2,
  GZ_ES_PARSE_NO_MEMORY = 3
} gz_es_parse_result;

/* "330438": digits only, no leading zero, at most GZ_MAX_HEIGHT. */
bool gz_es_parse_height(const char *s, size_t len, uint32_t *out);
/* Exactly 160 lowercase hex characters. */
bool gz_es_parse_header(const char *s, size_t len, uint8_t out[GZ_HEADER_LEN]);
/* {"confirmed":false} or {"confirmed":true,"block_height":N,"block_hash":"..","block_time":N} */
bool gz_es_parse_status(const char *s, size_t len, gz_es_status *out);
/* {"spent":false} or {"spent":true,"txid":"..","vin":N,"status":{..}} */
bool gz_es_parse_outspend(const char *s, size_t len, gz_outspend *out);
/* [{"txid":"..","vout":N,"status":{..},"value":N}, ...]; output sorted by
 * (txid, vout); a repeated outpoint is malformed; more than `cap` entries is
 * GZ_ES_PARSE_TOO_MANY. `cap` above GZ_ES_MAX_UTXOS is treated as that. */
gz_es_parse_result gz_es_parse_utxos(const char *s, size_t len, gz_chain_output *out, size_t cap,
                                     size_t *count);
/* {"block_height":N,"merkle":["..",...],"pos":N} with pos below 2^depth. */
bool gz_es_parse_merkle_proof(const char *s, size_t len, gz_merkle_proof *out);
/* {"1":87.882,"2":87.882,...}: keys are targets 1..GZ_ES_MAX_FEE_TARGET,
 * values non-negative decimals in sat/vB, none above GZ_FEE_MAX_SAT_PER_KVB
 * once converted. Output sorted by target. */
bool gz_es_parse_fee_estimates(const char *s, size_t len, gz_fee_estimates *out);
/* mempool.space's /v1/fees/recommended: an object with exactly one
 * "minimumFee", a non-negative decimal in sat/vB, at most
 * GZ_FEE_MAX_SAT_PER_KVB once converted to sat/kvB (rounded up); other
 * members are not read. */
bool gz_es_parse_min_fee(const char *s, size_t len, uint64_t *sat_per_kvb);

typedef struct gz_es_block {
  uint8_t id[GZ_HASH_LEN];
  uint32_t height;
  uint32_t tx_count;
  uint8_t merkle_root[GZ_HASH_LEN];
} gz_es_block;

/* {"id":"..","height":N,"version":N,"timestamp":N,"tx_count":N,"size":N,
 *  "weight":N,"merkle_root":"..","previousblockhash":".." or null,
 *  "mediantime":N,"nonce":N,"bits":N,"difficulty":number}: exactly these
 * thirteen fields. tx_count must be 1..GZ_MAX_BLOCK_TXS. */
bool gz_es_parse_block(const char *s, size_t len, gz_es_block *out);

/* What a package endpoint said about a parent and its child. */
typedef struct gz_es_package {
  /* The package message was "success" and both transactions are listed
   * without an error. */
  bool accepted;
  /* Each transaction: listed in the results, and listed with an error. */
  bool parent_listed, parent_failed;
  bool child_listed, child_failed;
  /* listed as already in the mempool of the server ("other-wtxid": the
   * same transaction, perhaps with another witness) */
  bool parent_known, child_known;
  /* Zero-terminated, printable ASCII, cut at GZ_REASON_MAX - 1. */
  char message[GZ_REASON_MAX];
  char parent_error[GZ_REASON_MAX];
  char child_error[GZ_REASON_MAX];
} gz_es_package;

/* The answer of POST /txs/package, which is Bitcoin Core's submitpackage
 * result: {"package_msg":"..","tx-results":{"<wtxid>":{"txid":"..",
 * "error":".."?, ...}, ...}, ...}. Unlike the other parsers this one allows
 * fields it does not know, because the result has grown with each Core
 * release. It requires an object with a string "package_msg"; if
 * "tx-results" is present, an object of objects, each with a "txid" that is
 * one of the two sent (`parent`, `child`), neither listed twice, an
 * "error", if present, that is a string or null, and an "other-wtxid", if
 * present, that is a hash or null. Esplora (Blockstream's and
 * mempool.space's electrs) writes every absent optional field as null
 * (`"other-wtxid":null,..,"error":null`): null means absent
 * (D-pkgfix-1; real answers in
 * ports/chain/tests/data/package_*.json). "success" requires both listed
 * without an error, and any other message requires at least one not in:
 * an answer that contradicts itself is refused (false). */
bool gz_es_parse_package(const char *s, size_t len, const uint8_t parent[GZ_HASH_LEN],
                         const uint8_t child[GZ_HASH_LEN], gz_es_package *out);

/* True if a server's refusal text says it already has the transaction
 * (in a block, in its mempool, or its outputs already exist). */
bool gz_es_reason_is_already_known(const char *reason);

/* The body of GET /scripthash/{hash}: exactly "scripthash" (this script's
 * hash, lowercase hex, not reversed), "chain_stats" and "mempool_stats", each
 * with exactly funded_txo_count, funded_txo_sum, spent_txo_count,
 * spent_txo_sum and tx_count, integers that agree (a transaction count needs
 * an output funded or spent; in blocks no more spent than funded). */
bool gz_es_parse_script_stats(const char *s, size_t len, const uint8_t script_hash[GZ_HASH_LEN],
                              gz_script_history *out);

#endif /* GAZPACHO_CHAIN_ESPLORA_PARSE_H */

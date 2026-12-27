/*
 * The own-node backend's strict reply parsers and its block and transaction
 * reader. Internal to ports/chain/ownnode; fuzzed by
 * tests/fuzz_ownnode_parse.c. Every function here reads hostile bytes and
 * writes nothing to its outputs unless it returns GZ_CHAIN_OK (a block or
 * transaction reader returns true).
 *
 * The JSON-RPC envelope is matched exactly as Bitcoin Core 28 and later
 * writes it for a JSON-RPC 2.0 request ({"jsonrpc":"2.0","result":X,"id":N}
 * or {"jsonrpc":"2.0","error":{"code":C,"message":"M"},"id":N}, one optional
 * newline after it), and X is then read by the port's strict tokenizer
 * (../json.c) on its own, so a reply nests one level less than it would
 * whole (submitpackage's reply reaches the tokenizer's depth limit
 * otherwise). An object must hold every member a parser needs, with exactly
 * the type it needs; members a parser does not read are allowed (each Core
 * version adds some) but must still be valid JSON with no duplicate keys
 * (D-ownnode1-6).
 */
#ifndef GZ_OWNNODE_PARSE_H
#define GZ_OWNNODE_PARSE_H

#include "gazpacho/chain.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---- the envelope ---------------------------------------------------------- */

typedef struct gz_on_reply {
  bool is_error;
  int64_t err_code;              /* when is_error */
  char err_msg[GZ_REASON_MAX];   /* when is_error: printable ASCII as written, cut */
  const char *result;            /* when !is_error: the result value's bytes */
  size_t result_len;
} gz_on_reply;

/* GZ_CHAIN_OK or GZ_CHAIN_MALFORMED. `id` is the request's id. */
gz_chain_result gz_on_parse_envelope(const char *s, size_t len, uint64_t id, gz_on_reply *out);

/* ---- results ----------------------------------------------------------------- */

/* A JSON string of lowercase hex: decoded into out[0..*n). GZ_CHAIN_TOO_LARGE
 * if longer than `cap`. */
gz_chain_result gz_on_parse_hex(const char *s, size_t len, uint8_t *out, size_t cap, size_t *n);
/* A JSON string of exactly 64 hex characters, as a hash in internal order. */
gz_chain_result gz_on_parse_hash(const char *s, size_t len, uint8_t out[GZ_HASH_LEN]);
/* True if the value is exactly `null`. */
bool gz_on_is_null(const char *s, size_t len);

/* An amount in bitcoin as Core writes it (digits, then at most 8 decimals,
 * no sign or exponent) in satoshi, at most GZ_MAX_MONEY. */
bool gz_on_amount(const char *s, size_t len, uint64_t *sat);

typedef struct gz_on_chaininfo {
  char chain[16];        /* "main", "test", "testnet4", "signet", "regtest" */
  uint32_t blocks;
  uint32_t headers;
  uint8_t best[GZ_HASH_LEN];
  bool ibd;
  bool pruned;
  uint32_t prune_height; /* 0 unless pruned */
} gz_on_chaininfo;
gz_chain_result gz_on_parse_chaininfo(const char *s, size_t len, gz_on_chaininfo *out);

/* getnetworkinfo: its "version". */
gz_chain_result gz_on_parse_netinfo(const char *s, size_t len, uint32_t *version);

/* getindexinfo: whether "txindex" is there and synced, and the height of the
 * last block it holds ("best_block_height"; 0 when the index is not there). */
gz_chain_result gz_on_parse_indexinfo(const char *s, size_t len, bool *txindex, uint32_t *best_height);

/* getblockheader HASH true: the height, and whether the block is on the
 * active chain (confirmations not -1). The hash must be `hash`. */
gz_chain_result gz_on_parse_header_info(const char *s, size_t len, const uint8_t hash[GZ_HASH_LEN],
                                        uint32_t *height, bool *active);

/* One unspent output from scantxoutset. `has_block` false when the node
 * gave no blockhash (it is then looked up by height). */
typedef struct gz_on_unspent {
  uint8_t txid[GZ_HASH_LEN];
  uint32_t vout;
  uint64_t value;
  uint32_t height;
  bool has_block;
  uint8_t block_hash[GZ_HASH_LEN];
} gz_on_unspent;
/* scantxoutset "start": success must be true, every entry's scriptPubKey
 * must be `script`, at a height not above the scan's own, no outpoint twice.
 * More than `cap` entries: GZ_CHAIN_TOO_LARGE. */
gz_chain_result gz_on_parse_scan(const char *s, size_t len, const uint8_t *script,
                                 size_t script_len, gz_on_unspent *out, size_t cap, size_t *count,
                                 uint32_t *scan_height, uint8_t scan_best[GZ_HASH_LEN]);

/* estimatesmartfee: *has false when the node has no estimate ("errors");
 * else the rate in sat/kvB (at most GZ_FEE_MAX_SAT_PER_KVB) and the target
 * it answers for (1..1008). */
gz_chain_result gz_on_parse_fee(const char *s, size_t len, bool *has, uint64_t *sat_per_kvb,
                                uint32_t *blocks);

/* getmempoolinfo: "mempoolminfee" in sat/kvB (at most GZ_FEE_MAX_SAT_PER_KVB). */
gz_chain_result gz_on_parse_mempoolinfo(const char *s, size_t len, uint64_t *sat_per_kvb);

/* getrawmempool: distinct txids. More than `cap`: GZ_CHAIN_TOO_LARGE. */
gz_chain_result gz_on_parse_txids(const char *s, size_t len, uint8_t (*out)[GZ_HASH_LEN],
                                  size_t cap, size_t *count);

/* gettxspendingprevout for one outpoint: exactly one entry naming it, with
 * or without "spendingtxid". */
gz_chain_result gz_on_parse_spending(const char *s, size_t len, const uint8_t txid[GZ_HASH_LEN],
                                     uint32_t vout, bool *spent, uint8_t spender[GZ_HASH_LEN]);

/* gettxout: null (no unspent output there) or an object with "value". */
gz_chain_result gz_on_parse_txout(const char *s, size_t len, bool *unspent, uint64_t *value);

/* getrawtransaction TXID true (with -txindex): "txid" and the bytes in
 * "hex" must both be `txid`; *confirmed and the block if "blockhash" is
 * there. */
gz_chain_result gz_on_parse_rawtx_verbose(const char *s, size_t len,
                                          const uint8_t txid[GZ_HASH_LEN], bool *confirmed,
                                          uint8_t block_hash[GZ_HASH_LEN]);

/* One side of submitpackage's answer. */
typedef struct gz_on_pkg_side {
  bool listed;              /* the node said something about this transaction */
  bool ok;                  /* listed with no error (accepted, or already there) */
  char error[GZ_REASON_MAX];
} gz_on_pkg_side;
/* submitpackage: "package_msg" (copied, printable) and the entries for the
 * two transactions, found by wtxid; an entry must name the right txid. */
gz_chain_result gz_on_parse_package(const char *s, size_t len, const uint8_t parent_txid[GZ_HASH_LEN],
                                    const uint8_t parent_wtxid[GZ_HASH_LEN],
                                    const uint8_t child_txid[GZ_HASH_LEN],
                                    const uint8_t child_wtxid[GZ_HASH_LEN], char msg[GZ_REASON_MAX],
                                    gz_on_pkg_side *parent, gz_on_pkg_side *child);

/* ---- blocks and transactions -------------------------------------------------- */

typedef struct gz_on_out {
  uint8_t script_hash[GZ_HASH_LEN]; /* gz_script_hash of the scriptPubKey */
  uint64_t value;
  uint32_t tx;   /* index of the transaction in the block (0 for a lone transaction) */
  uint32_t vout;
} gz_on_out;

typedef struct gz_on_in {
  uint8_t prev_txid[GZ_HASH_LEN];
  uint32_t prev_vout;
  uint32_t tx;
  uint32_t vin;
} gz_on_in;

/* A transaction or a block, read whole. Arrays are allocated by the reader
 * and freed by gz_on_block_free. For a lone transaction n_tx is 1. */
typedef struct gz_on_block {
  uint8_t header[GZ_HEADER_LEN]; /* zero for a lone transaction */
  uint8_t hash[GZ_HASH_LEN];     /* the header's hash; for a lone transaction its txid */
  uint32_t n_tx;
  uint8_t (*txids)[GZ_HASH_LEN];
  uint8_t wtxid[GZ_HASH_LEN];    /* a lone transaction only */
  gz_on_out *outs;
  size_t n_outs;
  gz_on_in *ins; /* the coinbase's input is left out */
  size_t n_ins;
} gz_on_block;

/* Reads a serialized block: the header, a canonical count of 1 to
 * GZ_MAX_BLOCK_TXS transactions, each of which parses, no bytes left over,
 * the first and only the first a coinbase (GZ_ON_READ_MALFORMED otherwise),
 * and the Merkle root of the txids equal to the header's
 * (GZ_ON_READ_BAD_ROOT otherwise). Nothing is allocated unless
 * GZ_ON_READ_OK. */
#define GZ_ON_READ_OK 0
#define GZ_ON_READ_MALFORMED 1
#define GZ_ON_READ_BAD_ROOT 2
int gz_on_block_read(const uint8_t *raw, size_t len, gz_on_block *out);
/* Reads one serialized transaction the same way (gz_txid_from_raw's rules,
 * but a 64-byte transaction is read too; the caller decides). */
bool gz_on_tx_read(const uint8_t *raw, size_t len, gz_on_block *out);
void gz_on_block_free(gz_on_block *b);
/* The index of `txid` in the block, or -1. */
long gz_on_block_find(const gz_on_block *b, const uint8_t txid[GZ_HASH_LEN]);
/* The Merkle branch of the transaction at `pos`, as gz_merkle_proof holds it
 * (block_height is left to the caller). False if pos is out of range. */
bool gz_on_merkle_branch(const gz_on_block *b, uint32_t pos, gz_merkle_proof *out);

#endif /* GZ_OWNNODE_PARSE_H */

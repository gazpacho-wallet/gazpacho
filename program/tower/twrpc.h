/* The tower's full-node port (docs/design-2026-12/TOWER-BUILD.md TB-P1,
 * WTB-1): Bitcoin Core's JSON-RPC over plain HTTP to a node the operator
 * runs, authenticated by the node's cookie file, never by a password on the
 * command line or in the environment. Blocks are read raw and parsed here,
 * so every txid and every input of every block is seen; the mempool is
 * polled.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#ifndef GZ_TWRPC_H
#define GZ_TWRPC_H

#include <stddef.h>
#include <stdint.h>

typedef struct gz_twrpc {
    char host[256];
    unsigned port;
    char cookie_path[4096];
    unsigned timeout_s;
    char last_error[512];
} gz_twrpc;

/* A call: params is the JSON text of the params array, e.g. "[1]". On 0,
 * *result is a malloc'd copy of the "result" value's JSON text. On -1,
 * last_error says why (transport, HTTP, or the node's error message). */
int gz_twrpc_call(gz_twrpc *r, const char *method, const char *params, char **result);

/* getblockchaininfo: the chain name ("main", "test", "testnet4", "signet",
 * "regtest"), the height and best block hash (internal order). */
int gz_twrpc_chain(gz_twrpc *r, char chain[32], uint32_t *height, uint8_t best[32]);
/* 1 signet, 2 testnet, 3 regtest; 0 for main or unknown (refused). */
int gz_twrpc_network_id(const char *chain);
int gz_twrpc_block_hash(gz_twrpc *r, uint32_t height, uint8_t hash[32]);
/* The raw block (malloc'd). */
int gz_twrpc_block(gz_twrpc *r, const uint8_t hash[32], uint8_t **raw, size_t *len);
/* getrawmempool: txids (internal order), malloc'd array. */
int gz_twrpc_mempool(gz_twrpc *r, uint8_t (**txids)[32], size_t *n);
/* getrawtransaction of a mempool transaction (or with -txindex). */
int gz_twrpc_rawtx(gz_twrpc *r, const uint8_t txid[32], uint8_t **raw, size_t *len);
/* getrawtransaction of a transaction in the given block (no -txindex needed). */
int gz_twrpc_rawtx_in(gz_twrpc *r, const uint8_t txid[32], const uint8_t block[32], uint8_t **raw, size_t *len);
/* getblock verbosity 1: the block's txids in order (internal order), malloc'd. */
int gz_twrpc_block_txids(gz_twrpc *r, const uint8_t hash[32], uint8_t (**txids)[32], size_t *n);
/* sendrawtransaction. 0 accepted (or already known); -1 refused, with
 * the node's reason in last_error. */
int gz_twrpc_send(gz_twrpc *r, const uint8_t *raw, size_t len);
/* getnetworkinfo's incrementalfee, in sat per 1,000 vB. */
int gz_twrpc_incremental_fee(gz_twrpc *r, uint64_t *sat_per_kvb);

void gz_tw_hex(const uint8_t *b, size_t n, char *out);          /* lower case, NUL ended */
void gz_tw_hex_rev(const uint8_t b[32], char out[65]);          /* display order of a txid */
int gz_tw_unhex(const char *h, size_t hlen, uint8_t *out);      /* hlen even; 0 or -1 */
int gz_tw_unhex_rev(const char *h, size_t hlen, uint8_t out[32]);

#endif

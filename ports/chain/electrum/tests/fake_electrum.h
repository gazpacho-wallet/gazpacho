/*
 * A made-up regtest chain and scripted fake Electrum servers that tell it,
 * behind a gz_stream, in the test process: no network. Each server can be
 * told to lie, stall, send garbage, hide transactions, follow another branch
 * or close the connection.
 */
#ifndef GZ_FAKE_ELECTRUM_H
#define GZ_FAKE_ELECTRUM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "gazpacho/chain.h"
#include "gazpacho/chain_electrum.h"

#define FW_MAX_TXS 64
#define FW_MAX_BLOCKS 64
#define FW_MAX_HEIGHT 40
#define FW_BLOCK_TXS 8
#define FW_TX_MAX 600
#define FW_MAX_IO 4

typedef struct fw_out {
  const uint8_t *script;
  size_t script_len;
  uint64_t value;
} fw_out;

typedef struct fw_tx {
  uint8_t raw[FW_TX_MAX];
  size_t len;
  uint8_t id[GZ_HASH_LEN];
  int nin, nout;
  uint8_t prev[FW_MAX_IO][GZ_HASH_LEN];
  uint32_t prev_vout[FW_MAX_IO];
  uint8_t script[FW_MAX_IO][40];
  size_t script_len[FW_MAX_IO];
  uint64_t value[FW_MAX_IO];
} fw_tx;

typedef struct fw_block {
  uint8_t header[GZ_HEADER_LEN];
  uint8_t id[GZ_HASH_LEN];
  uint32_t height;
  int tx[FW_BLOCK_TXS]; /* tx[0] is the coinbase */
  int ntx;
} fw_block;

typedef struct fw_world {
  fw_tx tx[FW_MAX_TXS];
  int ntx;
  fw_block blk[FW_MAX_BLOCKS];
  int nblk;
  int chain[2][FW_MAX_HEIGHT + 1]; /* block index by height, per branch */
  uint32_t top[2];
} fw_world;

/* Block 0 is the regtest genesis block on both branches. */
void fw_init(fw_world *w);
/* A transaction spending (prev[i], vout[i]) and paying outs. Returns its index. */
int fw_tx_new(fw_world *w, int nin, const uint8_t (*prev)[GZ_HASH_LEN], const uint32_t *vout,
              int nout, const fw_out *outs);
/* Mines a block on `branch` holding a fresh coinbase then txs. Returns its height. */
uint32_t fw_mine(fw_world *w, int branch, const int *txs, int ntx);
/* Branch 1 becomes branch 0 up to `height`. */
void fw_fork(fw_world *w, uint32_t height);
const fw_block *fw_block_at(const fw_world *w, int branch, uint32_t height);
/* Merkle branch of position pos in a list of txids (internal order). */
void fw_merkle(const uint8_t (*ids)[GZ_HASH_LEN], int n, int pos, uint8_t (*branch)[GZ_HASH_LEN],
               int *depth, uint8_t root[GZ_HASH_LEN]);
/* A header like `h` whose hash does not meet its own target. */
void fw_weaken(uint8_t header[GZ_HEADER_LEN]);

/* What a server does wrong. */
enum {
  FE_NONE = 0,
  FE_GARBAGE,   /* replies with `garbage` (a line, newline added) */
  FE_HUGE,      /* replies with a string result `huge` bytes long */
  FE_STALL,     /* never replies */
  FE_DRIP,      /* replies one byte at a time, each 0.7 s late, even past a read's limit */
  FE_WRONG_ID,  /* replies under the next id */
  FE_CLOSE,     /* closes the connection instead of replying */
  FE_FLOOD,     /* sends 2000 tip notifications before the reply */
  FE_ERROR      /* replies with an error object */
};

#define FE_LOG_MAX 65536
#define FE_IO_MAX (2u << 20)
#define FE_MAX_SUBS 8192

/* A coin a lying server adds to one script's history and unspent list,
 * consistently (the status covers it), with the bytes it serves for its txid
 * and, optionally, a branch cut from a real transaction's. */
typedef struct fe_lie {
  bool on;
  uint8_t sh[GZ_HASH_LEN];
  uint8_t txid[GZ_HASH_LEN];
  uint32_t vout;
  uint64_t value;
  int32_t height;          /* 0: the mempool */
  uint8_t raw[FW_TX_MAX];  /* what blockchain.transaction.get serves for txid */
  size_t raw_len;          /* 0: withheld */
  int cut_from;            /* >= 0: get_merkle for txid serves this transaction's */
  int cut;                 /*   branch with its first `cut` nodes dropped */
} fe_lie;

typedef struct fe_server {
  fw_world *w;
  const char *host;
  int branch;
  uint32_t tip;
  bool mempool[FW_MAX_TXS];
  bool hide[FW_MAX_TXS];
  uint32_t minor;      /* protocol version 1.minor it answers with (4 or 6) */
  bool down;           /* refuses connections */
  /* the fault, on replies to `fault_method` (NULL: every method) once
   * `fault_skip` such requests have been answered honestly, for
   * `fault_times` requests (0: for ever) */
  int fault;
  const char *fault_method;
  unsigned fault_skip, fault_times, fault_seen;
  const char *garbage;
  size_t huge;
  /* lies that are not transport faults */
  bool bad_merkle;           /* flips a byte of every Merkle branch */
  bool bad_tx_merkle;        /* the same, for get_merkle's branches only (the coinbase's stay good) */
  uint32_t weak_height;      /* not 0: the header there fails its proof of work */
  bool weak_tip;             /* the tip it announces fails its proof of work */
  uint32_t graft_height;     /* not 0: the header there is `graft` (another chain's) */
  uint8_t graft[GZ_HEADER_LEN];
  bool status_lie;           /* script statuses that match no history */
  bool short_count;          /* id_from_pos says the last transaction of a block is not there */
  bool hide_from_history;    /* hidden txs vanish from histories only (get still answers) */
  const char *reject;        /* not NULL: broadcasts are refused with these words */
  uint32_t claim_tip;        /* not 0: the tip it announces (headers above it are still served) */
  bool status_null;          /* says every script has no history, whatever it lists */
  bool utxo_reverse;         /* lists unspent outputs in reverse chain order */
  bool hist_shift;           /* histories (and their statuses) put confirmed entries a block higher */
  int64_t utxo_value_delta;  /* added to every unspent output's value */
  int utxo_vout_delta;       /* added to every unspent output's index */
  bool withhold[FW_MAX_TXS]; /* transaction.get refuses it; histories still list it */
  fe_lie lie;
  bool genesis_lie;          /* its block 0 is not the regtest genesis block */
  bool tip_lie;              /* headers.subscribe announces `graft` at its tip height; the rest is honest */
  bool headers_list;         /* blockchain.block.headers answers in protocol 1.6's list form */
  bool headers_short;        /* blockchain.block.headers gives one header fewer than it has */
  /* TLS: the SHA-256 of its public key, and whether its certificate is
   * valid for its name under the CA store */
  uint8_t key[GZ_HASH_LEN];
  bool ca_invalid;
  unsigned cert_refusals;
  /* connection */
  bool connected;
  uint8_t *in, *out;
  size_t in_len, out_len, out_off;
  uint8_t subs[FE_MAX_SUBS][GZ_HASH_LEN];
  int nsubs;
  bool tip_sub;
  bool close_now; /* the next read sees the end of the stream */
  /* counters and the log of every method asked, one per line */
  unsigned requests, connections, broadcasts, packages;
  char log[FE_LOG_MAX];
  size_t log_len;
} fe_server;

#define FE_MAX_SERVERS 4

typedef struct fe_net {
  fe_server *srv[FE_MAX_SERVERS];
  int n;
  uint64_t now;
  bool cut; /* a wait ends at once, as when it is interrupted */
} fe_net;

void fe_server_init(fe_server *s, fw_world *w, const char *host, int branch, uint32_t tip);
void fe_server_free(fe_server *s);
void fe_net_init(fe_net *n);
void fe_net_add(fe_net *n, fe_server *s);
gz_stream fe_stream(fe_net *n);

/* Pushes notifications to a connected server's client: the tip, and every
 * subscribed script's status. */
void fe_notify_tip(fe_server *s);
void fe_notify_scripts(fe_server *s);
/* The status of one script, as a notification, if this connection subscribed it. */
void fe_notify_script(fe_server *s, const uint8_t sh[GZ_HASH_LEN]);
/* Times `method` was asked (counting every connection). */
unsigned fe_count(const fe_server *s, const char *method);
void fe_log_clear(fe_server *s);
/* The script hash the protocol uses for a script (SHA-256, internal order). */
void fe_script_hash(const uint8_t *script, size_t len, uint8_t out[GZ_HASH_LEN]);

#endif /* GZ_FAKE_ELECTRUM_H */

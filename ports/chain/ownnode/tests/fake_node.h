/*
 * A scripted fake Bitcoin Core behind gz_rpc_transport, for the own-node
 * backend's tests. It tells a made-up regtest chain (the real regtest block
 * 0, then blocks ground to the regtest target holding transactions the test
 * builds), keeps a mempool, follows reorganisations, prunes, checks the
 * Authorization header, and can be scripted per method to stall, refuse the
 * connection, answer too much, answer an HTTP status, or answer any text.
 * Everything is in the test process; nothing touches the network.
 */
#ifndef GZ_FAKE_NODE_H
#define GZ_FAKE_NODE_H

#include "gazpacho/chain_ownnode.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* ---- a tiny harness ----------------------------------------------------------- */

typedef struct tstate {
  int tests, checks, failed;
} tstate;

#define CHECK(c)                                                                 \
  do {                                                                           \
    T->checks++;                                                                 \
    if (!(c)) {                                                                  \
      T->failed++;                                                               \
      fprintf(stderr, "  %s:%d: check failed: %s\n", __FILE__, __LINE__, #c);    \
    }                                                                            \
  } while (0)

#define CHECK_R(expr, want)                                                              \
  do {                                                                                   \
    gz_chain_result g_ = (expr);                                                         \
    T->checks++;                                                                         \
    if (g_ != (want)) {                                                                  \
      T->failed++;                                                                       \
      fprintf(stderr, "  %s:%d: %s returned %s, wanted %s\n", __FILE__, __LINE__, #expr, \
              gz_chain_result_name(g_), gz_chain_result_name(want));                     \
    }                                                                                    \
  } while (0)

#define RUN(fn)                                                         \
  do {                                                                  \
    int b_ = T->failed;                                                 \
    T->tests++;                                                         \
    fn(T);                                                              \
    printf("%s %s\n", T->failed == b_ ? "ok  " : "FAIL", #fn);          \
  } while (0)

/* ---- the made-up chain ----------------------------------------------------------- */

#define FN_MAX_TX 512
#define FN_MAX_BLOCKS 256
#define FN_MAX_IO 8
#define FN_MAX_SCRIPTS 64

typedef struct fn_out {
  uint8_t script[64];
  size_t script_len;
  uint64_t value;
} fn_out;

typedef struct fn_tx {
  uint8_t raw[1024];
  size_t len;
  uint8_t txid[32];
  size_t n_in, n_out;
  uint8_t in_txid[FN_MAX_IO][32];
  uint32_t in_vout[FN_MAX_IO];
  fn_out out[FN_MAX_IO];
  bool coinbase;
} fn_tx;

typedef struct fn_block {
  uint8_t hash[32];
  uint8_t header[80];
  uint32_t height;
  int txs[64]; /* indices into fake_node.tx */
  size_t n_tx;
} fn_block;

typedef enum fn_kind {
  FN_TEXT = 1,       /* answer `text` as the HTTP body, status 200 */
  FN_STALL = 2,      /* advance the clock by the time limit; GZ_RPC_IO_TIMEOUT */
  FN_REFUSE = 3,     /* GZ_RPC_IO_CONNECT */
  FN_OVERSIZE = 4,   /* GZ_RPC_IO_TOO_LARGE */
  FN_STATUS = 5,     /* answer HTTP `status` with `text` */
  FN_RESULT = 6,     /* {"jsonrpc":"2.0","result":<text>,"id":<the request's>} */
  FN_ERROR = 7,      /* an error reply with code `status` and message `text` */
  FN_RESULT_HTTP = 8 /* as FN_RESULT, with HTTP status `status` */
} fn_kind;

typedef struct fn_script {
  char method[32]; /* "" matches every method */
  fn_kind kind;
  char *text;
  long status;
  int remaining; /* -1: for ever */
} fn_script;

typedef struct fake_node {
  char chain[16];
  uint32_t version;
  bool ibd;
  bool pruned;
  uint32_t prune_height;
  bool txindex;
  bool txindex_building; /* with txindex: the index is there but not synced yet */
  /* with txindex: a node loaded from a UTXO snapshot, its background validation still running. The index says
   * "synced" with best_block_height txindex_best, and knows no transaction confirmed above that height. */
  bool txindex_snapshot;
  uint32_t txindex_best;
  char rawtx_words[128]; /* not "": the words of getrawtransaction's -5 (a wording this backend does not know) */
  bool package; /* offers submitpackage */
  char auth[256]; /* the Authorization the node takes */
  /* fee table for estimatesmartfee: rate (BTC/kvB text) for targets up to
   * fee_blocks; "" for no estimate */
  char fee_text[32];
  uint32_t fee_blocks;
  char minfee_text[32];

  fn_tx tx[FN_MAX_TX];
  size_t n_tx;
  fn_block blk[FN_MAX_BLOCKS];
  size_t n_blk;
  int active[FN_MAX_BLOCKS]; /* block index at each height */
  uint32_t tip;
  int mempool[FN_MAX_TX];
  size_t n_mempool;

  fn_script scripts[32];
  size_t n_scripts;

  uint64_t now_ms;
  unsigned requests;
  unsigned calls_of[32];
  char last_method[32];
  char last_auth[256];
  char last_params[256];
  char last_maxfeerate[32];
  unsigned sleeps;
  uint32_t last_timeout_ms;

  /* An action run once, just before the request numbered hook_at (counted
   * in `requests`, scripted requests included) is answered: a change of the
   * chain landing between two requests of one port call. */
  void (*hook)(struct fake_node *f, void *arg);
  void *hook_arg;
  unsigned hook_at;
  bool hook_fired;
  /* Called before every request is answered, with its method. */
  void (*on_method)(struct fake_node *f, const char *method, void *arg);
  void *on_method_arg;

  /* The next lie_count answers of getblockhash for lie_height name
   * lie_hash instead (a node seen mid-switch between two branches). */
  uint32_t lie_height;
  uint8_t lie_hash[32];
  int lie_count;
} fake_node;

/* A node on regtest with block 0 only, version 29.2, the auth "Basic dTpw"
 * (u:p), no txindex, package relay on, no fee estimates. */
fake_node *fn_new(void);
void fn_free(fake_node *f);
gz_rpc_transport fn_transport(fake_node *f);

/* The scriptPubKey used by the tests: OP_0 PUSH20 <20 bytes of `tag`>. */
size_t fn_script_p2wpkh(uint8_t tag, uint8_t out[22]);

/* Registers a transaction spending the given outpoints and paying the given
 * outputs (not yet anywhere). Returns its index. */
int fn_make_tx(fake_node *f, const uint8_t (*in_txid)[32], const uint32_t *in_vout, size_t n_in,
               const fn_out *outs, size_t n_out);
/* Into the mempool. */
void fn_mempool_add(fake_node *f, int tx);
/* Mines a block on the active tip: a coinbase paying 50 BTC to
 * fn_script_p2wpkh(cb_tag), then every mempool transaction if `take_mempool`,
 * then `extra` (registered txs, taken out of the mempool if there). Returns
 * the new height. */
uint32_t fn_mine(fake_node *f, uint8_t cb_tag, bool take_mempool, const int *extra, size_t n_extra);
/* Disconnects blocks above `height`; their transactions (but coinbases) go
 * back to the mempool. The blocks stay known (getblockheader still answers). */
void fn_rewind(fake_node *f, uint32_t height);
/* Removes a transaction from the mempool. */
void fn_mempool_drop(fake_node *f, int tx);

/* Scripts the node: the next `count` requests of `method` (-1: all) get
 * `kind`. */
void fn_on(fake_node *f, const char *method, fn_kind kind, const char *text, long status, int count);
void fn_clear_scripts(fake_node *f);
/* Arms the hook: `fn` runs once before the `k`-th request from now (k >= 1). */
void fn_hook_in(fake_node *f, unsigned k, void (*fn)(fake_node *, void *), void *arg);

/* The truth the tests hold answers to. The active height holding `tx` or -1;
 * whether (txid, vout) is spent on the active chain or in the mempool. */
long fn_confirmed_height(const fake_node *f, int tx);
bool fn_spent_anywhere(const fake_node *f, const uint8_t txid[32], uint32_t vout);
bool fn_in_mempool(const fake_node *f, int tx);
unsigned fn_calls(const fake_node *f, const char *method);

#endif /* GZ_FAKE_NODE_H */

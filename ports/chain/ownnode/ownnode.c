/*
 * The own-node backend (chain_ownnode.h): the chain port over a Bitcoin Core
 * node's JSON-RPC interface. What each call asks and what is checked before
 * it answers is in README.md, "The RPC calls used".
 */
#define _POSIX_C_SOURCE 200809L /* open flags O_NOFOLLOW, O_CLOEXEC */
#include "gazpacho/chain_ownnode.h"

#include "ownnode_parse.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <openssl/crypto.h>
#include <openssl/evp.h>

#define ON_PATH_MAX 4096
#define ON_UNIX_MAX 107
#define ON_CRED_MAX 512
#define ON_MEMO 64
#define ON_RPC_ATTEMPTS_MAX 10
/* Tries of one call while the chain keeps changing under it. */
#define ON_SETTLE_TRIES 4
/* Internal only, never returned by a port call: a try saw two chains (the
 * node changed branch between two of its requests); settle() tries again. */
#define ON_MOVED ((gz_chain_result)99)

/* Core's RPC error codes used here (src/rpc/protocol.h). */
#define RPC_MISC_ERROR (-1)
#define RPC_INVALID_ADDRESS_OR_KEY (-5)
#define RPC_INVALID_PARAMETER (-8)
#define RPC_VERIFY_ALREADY_IN_CHAIN (-27)
#define RPC_IN_WARMUP (-28)
#define RPC_METHOD_NOT_FOUND (-32601)

typedef struct cache_entry {
  bool used;
  uint32_t height;
  uint64_t lru;
  gz_on_block b; /* b.hash is the key */
} cache_entry;

/* What a search for a transaction or a spend found, so that a poll reads
 * only the blocks that came since. Keyed by (kind, txid, vout).
 * Found: believed again only while `block` is still the active chain's block
 * at `height` (and the call settles, see settle()). Not found: the blocks
 * lo..hi of the chain whose block at hi is `hi_hash` were read, each by the
 * parent hash in the header of the one above it; used only when a later
 * search, walking down the same way from its own tip, reaches height hi with
 * that same hash (a block's hash names all of its ancestors). */
typedef struct memo {
  bool used;
  int kind; /* MEMO_TX or MEMO_SPEND */
  uint8_t txid[GZ_HASH_LEN];
  uint32_t vout;
  uint64_t lru;
  bool found;
  /* found: where */
  uint32_t height;
  uint8_t block[GZ_HASH_LEN];
  uint32_t pos;                  /* the transaction's index in the block */
  uint8_t spender[GZ_HASH_LEN]; /* MEMO_SPEND */
  uint32_t vin;
  /* not found: the blocks lo..hi under hi_hash were read */
  uint32_t lo, hi;
  uint8_t hi_hash[GZ_HASH_LEN];
  bool miss; /* there are such blocks */
  /* a later search that was cut short: the blocks cut.lo..cut.hi under cut.hi_hash were read, and the next is
   * cut.lo - 1, whose hash is cut.next (what the block at cut.lo names as its parent); lo 0: none. Never an answer
   * by itself. */
  struct walk {
    uint32_t lo, hi;
    uint8_t hi_hash[GZ_HASH_LEN], next[GZ_HASH_LEN];
  } cut;
} memo;
enum { MEMO_TX = 1, MEMO_SPEND = 2 };

typedef struct mp_entry {
  uint8_t txid[GZ_HASH_LEN];
  gz_on_block tx;
} mp_entry;

typedef struct on_backend {
  gz_ownnode_config cfg;
  char host[GZ_HOST_MAX];
  char unix_path[ON_UNIX_MAX + 1];
  char cookie_path[ON_PATH_MAX];
  bool (*read_cookie)(void *ctx, char *out, size_t cap, size_t *len);
  void *read_cookie_ctx;
  char user[ON_CRED_MAX];
  char password[ON_CRED_MAX];
  char operator_id[GZ_OPERATOR_MAX];
  gz_rpc_transport rpc;
  gz_rpc_target target;
  char auth[2 * ON_CRED_MAX + 16]; /* "Basic " and the base64 credential */
  bool have_auth;
  uint8_t *buf; /* GZ_OWNNODE_MAX_REPLY_BYTES */
  uint64_t next_id;
  uint64_t lru;
  bool connected;
  bool wrong_network; /* sticky: nothing more is asked */
  gz_on_chaininfo info;
  bool have_last;
  uint32_t last_height;
  uint8_t last_hash[GZ_HASH_LEN];
  gz_ownnode_state st;
  cache_entry *cache;
  memo memos[ON_MEMO];
  mp_entry *mp;
  size_t mp_n;
  bool tip_moved; /* this call saw the tip change (settle()) */
  bool one_try; /* gz_chain_ops.by_turns */
  gz_chain_turns turns; /* while one_try */
} on_backend;

static const gz_chain_ops ownnode_ops;

/* ---- small helpers ------------------------------------------------------------ */

static void set_why(on_backend *b, gz_ownnode_why why, const char *reason) {
  b->st.why = why;
  if (reason != NULL) snprintf(b->st.reason, sizeof b->st.reason, "%s", reason);
}

static uint16_t default_port(gz_network n) {
  switch (n) {
    case GZ_NET_SIGNET: return 38332;
    case GZ_NET_TESTNET3: return 18332;
    case GZ_NET_TESTNET4: return 48332;
    case GZ_NET_REGTEST: return 18443;
    default: return 0;
  }
}

static const char *chain_name(gz_network n) {
  switch (n) {
    case GZ_NET_SIGNET: return "signet";
    case GZ_NET_TESTNET3: return "test";
    case GZ_NET_TESTNET4: return "testnet4";
    case GZ_NET_REGTEST: return "regtest";
    default: return "";
  }
}

static bool printable(const char *s, size_t max) {
  size_t n = strnlen(s, max);
  if (n == 0 || n >= max) return false;
  for (size_t i = 0; i < n; i++)
    if ((unsigned char)s[i] < 0x21 || (unsigned char)s[i] > 0x7e) return false;
  return true;
}

static void hexify(const uint8_t *p, size_t n, char *out) {
  static const char hx[] = "0123456789abcdef";
  for (size_t i = 0; i < n; i++) {
    out[2 * i] = hx[p[i] >> 4];
    out[2 * i + 1] = hx[p[i] & 15];
  }
  out[2 * n] = '\0';
}

/* ---- the credential ------------------------------------------------------------- */

static bool make_auth(on_backend *b, const char *userpass, size_t len) {
  if (len == 0 || len > ON_CRED_MAX) return false;
  memcpy(b->auth, "Basic ", 6);
  int n = EVP_EncodeBlock((unsigned char *)b->auth + 6, (const unsigned char *)userpass, (int)len);
  if (n <= 0) return false;
  b->auth[6 + n] = '\0';
  b->have_auth = true;
  return true;
}

/* Reads the cookie file again, or builds the user and password form. */
static bool load_auth(on_backend *b) {
  OPENSSL_cleanse(b->auth, sizeof b->auth);
  b->have_auth = false;
  char tmp[ON_CRED_MAX + 2];
  size_t n = 0;
  bool ok = false;
  if (b->cookie_path[0] != '\0' && b->read_cookie != NULL) {
    /* the caller's checked read, every time (fix round 2, review c M2) */
    ok = b->read_cookie(b->read_cookie_ctx, tmp, sizeof tmp, &n) && n > 0 && n < sizeof tmp &&
         strlen(tmp) == n && printable(tmp, sizeof tmp) && memchr(tmp, ':', n) != NULL;
  } else if (b->cookie_path[0] != '\0') {
    /* never through a link, never inherited by a child; every rule on the descriptor read from */
    int fd = open(b->cookie_path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) return false;
    struct stat sb;
    if (fstat(fd, &sb) == 0 && S_ISREG(sb.st_mode) && sb.st_uid == geteuid() && (sb.st_mode & 077) == 0 &&
        sb.st_size > 0 && sb.st_size <= ON_CRED_MAX) {
      ssize_t got = read(fd, tmp, sizeof tmp - 1);
      n = got > 0 ? (size_t)got : 0;
      while (n > 0 && (tmp[n - 1] == '\n' || tmp[n - 1] == '\r')) n--;
      tmp[n] = '\0';
      ok = n > 0 && strlen(tmp) == n && printable(tmp, sizeof tmp) && strchr(tmp, ':') != NULL;
    }
    close(fd);
  } else {
    int w = snprintf(tmp, sizeof tmp, "%s:%s", b->user, b->password);
    ok = w > 0 && (size_t)w < sizeof tmp;
    n = ok ? (size_t)w : 0;
  }
  if (ok) ok = make_auth(b, tmp, n);
  OPENSSL_cleanse(tmp, sizeof tmp);
  return ok;
}

/* ---- one request ----------------------------------------------------------------- */

typedef enum call_kind {
  CALL_READ = 0,  /* changes nothing: retried after a time-out too */
  CALL_WRITE = 1  /* a broadcast: never sent twice */
} call_kind;

/*
 * Sends one request and reads its envelope. `params` is JSON text. The reply
 * lands in `buf` (cap bytes; NULL: the backend's own buffer and
 * GZ_OWNNODE_MAX_REPLY_BYTES). GZ_CHAIN_OK with *rep either a result or the
 * node's error; other codes when nothing usable came back.
 */
static gz_chain_result rpc(on_backend *b, const char *method, const char *params, size_t cap,
                           uint32_t timeout_ms, call_kind kind, uint8_t *buf, gz_on_reply *rep) {
  if (buf == NULL) {
    buf = b->buf;
    if (cap == 0 || cap > GZ_OWNNODE_MAX_REPLY_BYTES) cap = GZ_OWNNODE_MAX_REPLY_BYTES;
  }
  size_t plen = strlen(params);
  size_t blen = plen + strlen(method) + 96;
  char *body = malloc(blen);
  if (body == NULL) return GZ_CHAIN_NO_MEMORY;
  uint64_t id = ++b->next_id;
  int w = snprintf(body, blen, "{\"jsonrpc\":\"2.0\",\"id\":%llu,\"method\":\"%s\",\"params\":%s}",
                   (unsigned long long)id, method, params);
  if (w <= 0 || (size_t)w >= blen) {
    free(body);
    return GZ_CHAIN_INVALID_ARG;
  }
  gz_chain_result r = GZ_CHAIN_UNREACHABLE;
  bool reread = false;
  uint32_t backoff = b->cfg.backoff_ms;
  uint32_t attempts = b->one_try ? 1 : b->cfg.max_attempts;
  if (b->one_try && b->turns.most_ms != 0 && b->turns.most_ms < timeout_ms) timeout_ms = b->turns.most_ms;
  for (uint32_t attempt = 0; attempt < attempts;) {
    if (b->one_try && b->turns.go_on != NULL && !b->turns.go_on(b->turns.ctx)) break;
    if (!b->have_auth && !load_auth(b)) {
      set_why(b, GZ_OWNNODE_WHY_CREDENTIAL, "the node's credential could not be read");
      r = GZ_CHAIN_UNREACHABLE;
      break;
    }
    size_t got = 0;
    long status = 0;
    b->st.requests++;
    gz_rpc_io_result io = b->rpc.post(b->rpc.ctx, &b->target, b->auth, (const uint8_t *)body,
                                      (size_t)w, buf, cap, &got, &status, timeout_ms);
    if (io == GZ_RPC_IO_TOO_LARGE) {
      r = GZ_CHAIN_TOO_LARGE;
      break;
    }
    if (io != GZ_RPC_IO_OK) {
      r = GZ_CHAIN_UNREACHABLE;
      b->connected = false;
      attempt++;
      /* After a time-out or a broken answer the node may have acted. */
      if (io != GZ_RPC_IO_CONNECT && kind == CALL_WRITE) break;
      if (attempt < attempts) {
        b->rpc.sleep_ms(b->rpc.ctx, backoff);
        backoff = backoff > 15000 ? 30000 : backoff * 2;
      }
      continue;
    }
    if (status == 401) {
      /* The node writes a new cookie each time it starts: read it once more. */
      if (b->cookie_path[0] != '\0' && !reread) {
        reread = true;
        b->have_auth = false;
        b->connected = false; /* a node that started again: nothing read from the old one holds */
        continue;
      }
      set_why(b, GZ_OWNNODE_WHY_AUTH, "the node refused the credential");
      r = GZ_CHAIN_REJECTED;
      break;
    }
    if (status == 403) {
      set_why(b, GZ_OWNNODE_WHY_NOT_ALLOWED, "the node does not allow this method");
      r = GZ_CHAIN_UNSUPPORTED;
      break;
    }
    if (status == 503) { /* starting up */
      set_why(b, GZ_OWNNODE_WHY_SYNCING, "the node is starting");
      r = GZ_CHAIN_UNREACHABLE;
      b->connected = false; /* it started again */
      break;
    }
    if (status != 200) {
      r = GZ_CHAIN_MALFORMED;
      break;
    }
    r = gz_on_parse_envelope((const char *)buf, got, id, rep);
    if (r == GZ_CHAIN_OK && rep->is_error && rep->err_code == RPC_IN_WARMUP) {
      set_why(b, GZ_OWNNODE_WHY_SYNCING, "the node is starting");
      r = GZ_CHAIN_UNREACHABLE;
      b->connected = false; /* it started again */
    }
    break;
  }
  OPENSSL_cleanse(body, (size_t)w);
  free(body);
  return r;
}

/* The node's error words, kept for gz_ownnode_get_state. */
static void keep_reason(on_backend *b, const gz_on_reply *rep) {
  snprintf(b->st.reason, sizeof b->st.reason, "%s", rep->err_msg);
}

/* ---- connecting ------------------------------------------------------------------- */

static gz_chain_result check_chain(on_backend *b, const gz_on_chaininfo *ci) {
  if (strcmp(ci->chain, "main") == 0) {
    b->wrong_network = true;
    set_why(b, GZ_OWNNODE_WHY_MAINNET, "the node is on the main network");
    return GZ_CHAIN_WRONG_NETWORK;
  }
  if (strcmp(ci->chain, chain_name(b->cfg.network)) != 0) {
    b->wrong_network = true;
    set_why(b, GZ_OWNNODE_WHY_CHAIN, "the node is on another chain");
    return GZ_CHAIN_WRONG_NETWORK;
  }
  return GZ_CHAIN_OK;
}

static gz_chain_result get_chaininfo(on_backend *b, gz_on_chaininfo *ci) {
  gz_on_reply rep;
  gz_chain_result r = rpc(b, "getblockchaininfo", "[]", 0, b->cfg.timeout_ms, CALL_READ, NULL, &rep);
  if (r != GZ_CHAIN_OK) return r;
  if (rep.is_error) return GZ_CHAIN_MALFORMED;
  return gz_on_parse_chaininfo(rep.result, rep.result_len, ci);
}

static gz_chain_result get_block_hash(on_backend *b, uint32_t height, uint8_t out[GZ_HASH_LEN]) {
  char p[32];
  snprintf(p, sizeof p, "[%u]", (unsigned)height);
  gz_on_reply rep;
  gz_chain_result r = rpc(b, "getblockhash", p, 256, b->cfg.timeout_ms, CALL_READ, NULL, &rep);
  if (r != GZ_CHAIN_OK) return r;
  if (rep.is_error) return rep.err_code == RPC_INVALID_PARAMETER ? GZ_CHAIN_NOT_FOUND : GZ_CHAIN_MALFORMED;
  return gz_on_parse_hash(rep.result, rep.result_len, out);
}

static gz_chain_result connect_node(on_backend *b) {
  if (b->wrong_network) return GZ_CHAIN_WRONG_NETWORK;
  if (b->connected) return GZ_CHAIN_OK;
  gz_on_reply rep;
  gz_chain_result r = rpc(b, "getnetworkinfo", "[]", 0, b->cfg.timeout_ms, CALL_READ, NULL, &rep);
  if (r != GZ_CHAIN_OK) return r;
  if (rep.is_error) return GZ_CHAIN_MALFORMED;
  uint32_t version;
  r = gz_on_parse_netinfo(rep.result, rep.result_len, &version);
  if (r != GZ_CHAIN_OK) return r;
  b->st.node_version = version;
  if (version < GZ_OWNNODE_MIN_VERSION) {
    set_why(b, GZ_OWNNODE_WHY_OLD_NODE, "the node is older than 28.0");
    return GZ_CHAIN_UNSUPPORTED;
  }
  gz_on_chaininfo ci;
  r = get_chaininfo(b, &ci);
  if (r != GZ_CHAIN_OK) return r;
  r = check_chain(b, &ci);
  if (r != GZ_CHAIN_OK) return r;
  uint8_t g[GZ_HASH_LEN], want[GZ_HASH_LEN];
  r = get_block_hash(b, 0, g);
  if (r == GZ_CHAIN_NOT_FOUND) r = GZ_CHAIN_MALFORMED;
  if (r != GZ_CHAIN_OK) return r;
  if (!gz_network_genesis(b->cfg.network, want) || memcmp(g, want, GZ_HASH_LEN) != 0) {
    b->wrong_network = true;
    set_why(b, GZ_OWNNODE_WHY_CHAIN, "the node's block 0 is not this network's");
    return GZ_CHAIN_WRONG_NETWORK;
  }
  b->connected = true;
  b->st.connected = true;
  return GZ_CHAIN_OK;
}

/*
 * -txindex: asked at the start of EVERY call, never kept from an earlier one.
 * The node may have been started again without its index between two calls
 * with no request of ours failing (a restart shorter than a poll gap), and
 * its index may be dropped or rebuilt. getindexinfo answers {} when the index
 * is not running and "synced" false while it is being built: both are "no
 * index" for this call. A node that does not allow getindexinfo is taken to
 * have none. (locate() also checks each "nowhere" the index gives.)
 *
 * "synced" alone is not enough. The one answer taken from the index on its
 * word is "this transaction is nowhere" ("unknown", "not found", "no such
 * output": a find is proved by the block read whole), and that holds only
 * when the index has every block up to the tip this call answers from. A
 * node loaded from a UTXO snapshot (loadtxoutset) builds its index along the
 * background chain: it says "synced" true with "best_block_height" below the
 * tip, and answers getrawtransaction in the "index answered" words for a
 * transaction confirmed above that height (Bitcoin Core 28 to 30,
 * index/base.cpp, validation.cpp). So the index counts for this call only
 * with best_block_height at or above `tip`, the height getblockchaininfo
 * gave just before; else the blocks are searched, as without an index. An
 * index one block behind for a moment costs one searched call.
 */
static gz_chain_result read_txindex(on_backend *b, uint32_t tip) {
  gz_on_reply rep;
  b->st.txindex = false;
  gz_chain_result r = rpc(b, "getindexinfo", "[\"txindex\"]", 4096, b->cfg.timeout_ms, CALL_READ, NULL, &rep);
  if (r == GZ_CHAIN_UNSUPPORTED) return GZ_CHAIN_OK;
  if (r != GZ_CHAIN_OK) return r;
  if (rep.is_error) return GZ_CHAIN_OK;
  bool txi = false;
  uint32_t best = 0;
  r = gz_on_parse_indexinfo(rep.result, rep.result_len, &txi, &best);
  if (r != GZ_CHAIN_OK) return r;
  b->st.txindex = txi && best >= tip;
  return GZ_CHAIN_OK;
}

/*
 * Whether a getrawtransaction error -5 says the node READ its transaction
 * index and found nothing. Bitcoin Core (28 to 30, rpc/rawtransaction.cpp)
 * answers -5 in three cases told apart only by the words: "No such mempool or
 * blockchain transaction" (index present and caught up with the chain: it
 * waits for the index before answering), "No such mempool transaction. Use
 * -txindex ..." (no index) and "No such mempool transaction. Blockchain
 * transactions are still in the process of being indexed". Only the first is
 * "nowhere". Any other wording, a later version's included, is taken as "the
 * index did not answer": the blocks are searched instead, which is right
 * without an index and answers "needs another source" where it cannot reach.
 */
static bool index_said_nowhere(const gz_on_reply *rep) {
  static const char said[] = "No such mempool or blockchain transaction";
  return strncmp(rep->err_msg, said, sizeof said - 1) == 0;
}

/* Connects if needed and reads the chain state every call answers from:
 * the tip, the prune height, whether the node is still syncing. */
static gz_chain_result ready(on_backend *b) {
  b->st.why = GZ_OWNNODE_WHY_NONE;
  b->st.reason[0] = '\0';
  gz_chain_result r = connect_node(b);
  if (r != GZ_CHAIN_OK) {
    b->st.connected = false;
    return r;
  }
  gz_on_chaininfo ci;
  r = get_chaininfo(b, &ci);
  if (r == GZ_CHAIN_OK) r = check_chain(b, &ci);
  if (r == GZ_CHAIN_OK) r = read_txindex(b, ci.blocks);
  if (r != GZ_CHAIN_OK) {
    b->connected = b->st.connected = false;
    return r;
  }
  b->info = ci;
  b->st.pruned = ci.pruned;
  b->st.prune_height = ci.prune_height;
  b->st.tip_height = ci.blocks;
  if (ci.ibd) {
    set_why(b, GZ_OWNNODE_WHY_SYNCING, "the node is still in its initial block download");
    return GZ_CHAIN_UNREACHABLE;
  }
  return GZ_CHAIN_OK;
}

/* ---- headers and blocks ------------------------------------------------------------ */

static gz_chain_result get_header(on_backend *b, const uint8_t hash[GZ_HASH_LEN],
                                  uint8_t out[GZ_HEADER_LEN]) {
  char hex[65], p[96];
  gz_hash_to_hex(hash, hex);
  snprintf(p, sizeof p, "[\"%s\",false]", hex);
  gz_on_reply rep;
  gz_chain_result r = rpc(b, "getblockheader", p, 512, b->cfg.timeout_ms, CALL_READ, NULL, &rep);
  if (r != GZ_CHAIN_OK) return r;
  if (rep.is_error) return rep.err_code == RPC_INVALID_ADDRESS_OR_KEY ? GZ_CHAIN_NOT_FOUND : GZ_CHAIN_MALFORMED;
  uint8_t h[GZ_HEADER_LEN + 1];
  size_t n;
  r = gz_on_parse_hex(rep.result, rep.result_len, h, sizeof h, &n);
  if (r == GZ_CHAIN_TOO_LARGE) r = GZ_CHAIN_MALFORMED;
  if (r != GZ_CHAIN_OK) return r;
  if (n != GZ_HEADER_LEN) return GZ_CHAIN_MALFORMED;
  uint8_t got[GZ_HASH_LEN];
  gz_header_hash(h, got);
  if (memcmp(got, hash, GZ_HASH_LEN) != 0) return GZ_CHAIN_BAD_PROOF;
  if (gz_header_check_pow(h, b->cfg.network) != GZ_POW_OK) return GZ_CHAIN_BAD_PROOF;
  memcpy(out, h, GZ_HEADER_LEN);
  return GZ_CHAIN_OK;
}

static bool pruned_below(const on_backend *b, uint32_t height) {
  return b->info.pruned && height < b->info.prune_height;
}

static gz_chain_result needs_other(on_backend *b, gz_ownnode_why why) {
  static const char *const words[] = {
      [GZ_OWNNODE_WHY_PRUNED] = "the block needed is below the node's prune height",
      [GZ_OWNNODE_WHY_SCAN_LIMIT] = "the history needed is longer than the search limit",
      [GZ_OWNNODE_WHY_NO_INDEX] = "the node keeps no index for this"};
  set_why(b, why, words[why]);
  return GZ_CHAIN_NEEDS_OTHER_SOURCE;
}

/* The block `hash` at `height`, read whole and held to its checked header:
 * from the cache or from the node. */
static gz_chain_result load_block(on_backend *b, uint32_t height, const uint8_t hash[GZ_HASH_LEN],
                                  const gz_on_block **out) {
  uint32_t n = b->cfg.block_cache;
  for (uint32_t i = 0; i < n; i++) {
    cache_entry *e = &b->cache[i];
    if (e->used && e->height == height && memcmp(e->b.hash, hash, GZ_HASH_LEN) == 0) {
      e->lru = ++b->lru;
      *out = &e->b;
      return GZ_CHAIN_OK;
    }
  }
  if (pruned_below(b, height)) return needs_other(b, GZ_OWNNODE_WHY_PRUNED);
  uint8_t header[GZ_HEADER_LEN];
  gz_chain_result r = get_header(b, hash, header);
  if (r == GZ_CHAIN_NOT_FOUND) r = GZ_CHAIN_MALFORMED; /* its hash came from the node */
  if (r != GZ_CHAIN_OK) return r;
  char hex[65], p[96];
  gz_hash_to_hex(hash, hex);
  snprintf(p, sizeof p, "[\"%s\",0]", hex);
  uint8_t *buf = malloc(GZ_OWNNODE_BLOCK_REPLY_BYTES);
  if (buf == NULL) return GZ_CHAIN_NO_MEMORY;
  gz_on_reply rep;
  r = rpc(b, "getblock", p, GZ_OWNNODE_BLOCK_REPLY_BYTES, b->cfg.timeout_ms, CALL_READ, buf, &rep);
  uint8_t *raw = NULL;
  gz_on_block blk;
  memset(&blk, 0, sizeof blk);
  if (r != GZ_CHAIN_OK) goto done;
  if (rep.is_error) {
    keep_reason(b, &rep);
    /* "Block not available (pruned data)", or pruned since the last look. */
    if (rep.err_code == RPC_MISC_ERROR && (b->info.pruned || strstr(rep.err_msg, "pruned") != NULL)) {
      r = needs_other(b, GZ_OWNNODE_WHY_PRUNED);
      snprintf(b->st.reason, sizeof b->st.reason, "%s", rep.err_msg);
    } else {
      r = GZ_CHAIN_MALFORMED;
    }
    goto done;
  }
  size_t cap = rep.result_len / 2 + 1, len;
  raw = malloc(cap);
  if (raw == NULL) {
    r = GZ_CHAIN_NO_MEMORY;
    goto done;
  }
  r = gz_on_parse_hex(rep.result, rep.result_len, raw, cap, &len);
  if (r != GZ_CHAIN_OK) goto done;
  if (len < GZ_HEADER_LEN || memcmp(raw, header, GZ_HEADER_LEN) != 0) {
    r = GZ_CHAIN_BAD_PROOF; /* not the block of the checked header */
    goto done;
  }
  int rr = gz_on_block_read(raw, len, &blk);
  if (rr != GZ_ON_READ_OK) {
    r = rr == GZ_ON_READ_BAD_ROOT ? GZ_CHAIN_BAD_PROOF : GZ_CHAIN_MALFORMED;
    goto done;
  }
  b->st.blocks_read++;
  /* Into the cache, in place of the least recently used. */
  cache_entry *slot = &b->cache[0];
  for (uint32_t i = 0; i < n; i++) {
    if (!b->cache[i].used) {
      slot = &b->cache[i];
      break;
    }
    if (b->cache[i].lru < slot->lru) slot = &b->cache[i];
  }
  if (slot->used) gz_on_block_free(&slot->b);
  slot->used = true;
  slot->height = height;
  slot->lru = ++b->lru;
  slot->b = blk;
  memset(&blk, 0, sizeof blk);
  *out = &slot->b;
  r = GZ_CHAIN_OK;
done:
  gz_on_block_free(&blk);
  free(raw);
  free(buf);
  return r;
}

/* The block at `height` on the node's active chain. */
static gz_chain_result block_at(on_backend *b, uint32_t height, const gz_on_block **out) {
  uint8_t hash[GZ_HASH_LEN];
  gz_chain_result r = get_block_hash(b, height, hash);
  if (r == GZ_CHAIN_NOT_FOUND) r = GZ_CHAIN_MALFORMED; /* below the tip it named */
  if (r != GZ_CHAIN_OK) return r;
  return load_block(b, height, hash, out);
}

/* Whether `hash` is still the block at `height` on the active chain. */
static gz_chain_result still_active(on_backend *b, uint32_t height, const uint8_t hash[GZ_HASH_LEN],
                                    bool *yes) {
  if (height > b->info.blocks) {
    *yes = false;
    return GZ_CHAIN_OK;
  }
  uint8_t h[GZ_HASH_LEN];
  gz_chain_result r = get_block_hash(b, height, h);
  if (r == GZ_CHAIN_NOT_FOUND) {
    *yes = false;
    return GZ_CHAIN_OK;
  }
  if (r != GZ_CHAIN_OK) return r;
  *yes = memcmp(h, hash, GZ_HASH_LEN) == 0;
  return GZ_CHAIN_OK;
}

/* ---- the memo of searches ------------------------------------------------------------ */

static memo *memo_find(on_backend *b, int kind, const uint8_t txid[GZ_HASH_LEN], uint32_t vout) {
  for (int i = 0; i < ON_MEMO; i++) {
    memo *m = &b->memos[i];
    if (m->used && m->kind == kind && m->vout == vout && memcmp(m->txid, txid, GZ_HASH_LEN) == 0) {
      m->lru = ++b->lru;
      return m;
    }
  }
  return NULL;
}

static memo *memo_new(on_backend *b, int kind, const uint8_t txid[GZ_HASH_LEN], uint32_t vout) {
  memo *slot = &b->memos[0];
  for (int i = 0; i < ON_MEMO; i++) {
    if (!b->memos[i].used) {
      slot = &b->memos[i];
      break;
    }
    if (b->memos[i].lru < slot->lru) slot = &b->memos[i];
  }
  memset(slot, 0, sizeof *slot);
  slot->used = true;
  slot->kind = kind;
  memcpy(slot->txid, txid, GZ_HASH_LEN);
  slot->vout = vout;
  slot->lru = ++b->lru;
  return slot;
}

/* ---- finding a confirmed transaction -------------------------------------------------- */

typedef struct found {
  bool found;
  uint32_t height;
  uint8_t block[GZ_HASH_LEN];
  uint32_t pos;
  uint8_t spender[GZ_HASH_LEN];
  uint32_t vin;
} found;

/* The blocks a search may read, lo..hi, from `from` to the tip. *complete
 * false (and *why set) when blocks the answer may need are outside it. */
static void search_range(on_backend *b, uint32_t from, uint32_t *lo, uint32_t *hi, bool *complete,
                         gz_ownnode_why *why) {
  *hi = b->info.blocks;
  *lo = from;
  *complete = true;
  *why = GZ_OWNNODE_WHY_NONE;
  if (pruned_below(b, *lo)) {
    *lo = b->info.prune_height;
    *complete = false;
    *why = GZ_OWNNODE_WHY_PRUNED;
  }
  if (*lo <= *hi && *hi - *lo + 1u > b->cfg.max_scan_blocks) {
    *lo = *hi - b->cfg.max_scan_blocks + 1u;
    if (*complete) *why = GZ_OWNNODE_WHY_SCAN_LIMIT;
    *complete = false;
  }
}

/*
 * Reads the chain the call started from (tip b->info.best at b->info.blocks)
 * from that tip down to `lo`, looking for `txid` (MEMO_TX) or for an input
 * spending (txid, vout) (MEMO_SPEND). Each block below the tip is the one its
 * child's checked header names as parent, so every block read is on that one
 * chain whatever the node does meanwhile; nothing is asked by height. Stops
 * without reading further on reaching height `stop_h` with hash `stop_hash`
 * (non-NULL): the top of a range already read on this same chain. `cut`
 * (NULL: none) is a search that was cut short: on reaching its top this one
 * goes on below what it had read. If the node stops answering, or the call's
 * time is up, *reached is the lowest block read in one run from the tip
 * (0: none) and `next` the hash of the one below it.
 */
static gz_chain_result scan_chain(on_backend *b, int kind, const uint8_t txid[GZ_HASH_LEN],
                                  uint32_t vout, uint32_t lo, const uint8_t *stop_hash,
                                  uint32_t stop_h, const struct walk *cut, found *f, uint32_t *reached,
                                  uint8_t next[GZ_HASH_LEN]) {
  f->found = false;
  *reached = 0;
  uint32_t hi = b->info.blocks;
  if (lo > hi) return GZ_CHAIN_OK;
  uint8_t cur[GZ_HASH_LEN];
  memcpy(cur, b->info.best, GZ_HASH_LEN);
  for (uint32_t h = hi;; h--) {
    if (stop_hash != NULL && h == stop_h && memcmp(cur, stop_hash, GZ_HASH_LEN) == 0) break;
    if (cut != NULL && h == cut->hi && memcmp(cur, cut->hi_hash, GZ_HASH_LEN) == 0) {
      if (cut->lo <= lo) break; /* it had read all that is asked now */
      h = cut->lo - 1u;
      memcpy(cur, cut->next, GZ_HASH_LEN);
      *reached = cut->lo;
      cut = NULL;
    }
    const gz_on_block *blk;
    gz_chain_result r = load_block(b, h, cur, &blk);
    if (r != GZ_CHAIN_OK) {
      memcpy(next, cur, GZ_HASH_LEN);
      return r;
    }
    *reached = h;
    if (kind == MEMO_TX) {
      long pos = gz_on_block_find(blk, txid);
      if (pos >= 0) {
        f->found = true;
        f->height = h;
        memcpy(f->block, blk->hash, GZ_HASH_LEN);
        f->pos = (uint32_t)pos;
        return GZ_CHAIN_OK;
      }
    } else {
      for (size_t i = 0; i < blk->n_ins; i++) {
        const gz_on_in *in = &blk->ins[i];
        if (in->prev_vout == vout && memcmp(in->prev_txid, txid, GZ_HASH_LEN) == 0) {
          f->found = true;
          f->height = h;
          memcpy(f->block, blk->hash, GZ_HASH_LEN);
          f->pos = in->tx;
          memcpy(f->spender, blk->txids[in->tx], GZ_HASH_LEN);
          f->vin = in->vin;
          return GZ_CHAIN_OK;
        }
      }
    }
    if (h == lo) break;
    memcpy(cur, blk->header + 4, GZ_HASH_LEN); /* the parent */
  }
  return GZ_CHAIN_OK;
}

/*
 * Finds where `txid` confirmed (MEMO_TX), or where (txid, vout) was spent in
 * a block (MEMO_SPEND, searching from `from`). GZ_CHAIN_OK with f->found
 * true, or false when the search covered everything the answer could need;
 * GZ_CHAIN_NEEDS_OTHER_SOURCE when it could not.
 */
static gz_chain_result locate(on_backend *b, int kind, const uint8_t txid[GZ_HASH_LEN],
                              uint32_t vout, uint32_t from, found *f) {
  memset(f, 0, sizeof *f);
  memo *m = memo_find(b, kind, txid, vout);
  gz_chain_result r;
  if (m != NULL && m->found) {
    bool yes;
    r = still_active(b, m->height, m->block, &yes);
    if (r != GZ_CHAIN_OK) return r;
    if (yes) {
      f->found = true;
      f->height = m->height;
      memcpy(f->block, m->block, GZ_HASH_LEN);
      f->pos = m->pos;
      memcpy(f->spender, m->spender, GZ_HASH_LEN);
      f->vin = m->vin;
      return GZ_CHAIN_OK;
    }
    m->used = false; /* reorganised away: search again */
    m = NULL;
  }
  bool by_index = kind == MEMO_TX && b->st.txindex;
  char hex[65], p[96];
  gz_on_reply rep;
  if (by_index) {
    gz_hash_to_hex(txid, hex);
    snprintf(p, sizeof p, "[\"%s\",true]", hex);
    r = rpc(b, "getrawtransaction", p, 0, b->cfg.timeout_ms, CALL_READ, NULL, &rep);
    if (r != GZ_CHAIN_OK) return r;
    if (rep.is_error) {
      if (rep.err_code != RPC_INVALID_ADDRESS_OR_KEY) return GZ_CHAIN_MALFORMED;
      if (index_said_nowhere(&rep)) return GZ_CHAIN_OK; /* nowhere: the index was read for THIS answer */
      /* -5 without the index's word (the node came back without -txindex, or
       * is building it): not "nowhere". The blocks are searched instead. */
      b->st.txindex = false;
      by_index = false;
    }
  }
  if (by_index) {
    bool conf;
    uint8_t bh[GZ_HASH_LEN];
    r = gz_on_parse_rawtx_verbose(rep.result, rep.result_len, txid, &conf, bh);
    if (r != GZ_CHAIN_OK || !conf) return r;
    snprintf(p, sizeof p, "[\"%s\",true]", (gz_hash_to_hex(bh, hex), hex));
    r = rpc(b, "getblockheader", p, 4096, b->cfg.timeout_ms, CALL_READ, NULL, &rep);
    if (r != GZ_CHAIN_OK) return r;
    if (rep.is_error) return GZ_CHAIN_MALFORMED;
    uint32_t height;
    bool active;
    r = gz_on_parse_header_info(rep.result, rep.result_len, bh, &height, &active);
    if (r != GZ_CHAIN_OK) return r;
    if (!active) return GZ_CHAIN_MALFORMED; /* the index names a block off the chain */
    const gz_on_block *blk;
    r = load_block(b, height, bh, &blk);
    if (r != GZ_CHAIN_OK) return r;
    long pos = gz_on_block_find(blk, txid);
    if (pos < 0) return GZ_CHAIN_BAD_PROOF; /* the block does not hold it */
    f->found = true;
    f->height = height;
    memcpy(f->block, bh, GZ_HASH_LEN);
    f->pos = (uint32_t)pos;
  } else {
    uint32_t lo, hi;
    bool complete;
    gz_ownnode_why why;
    search_range(b, from, &lo, &hi, &complete, &why);
    /* A miss remembered from lo or lower: the walk stops where it meets it. */
    bool reuse = m != NULL && !m->found && m->miss && m->lo <= lo;
    uint32_t reached;
    uint8_t next[GZ_HASH_LEN];
    r = scan_chain(b, kind, txid, vout, lo, reuse ? m->hi_hash : NULL, reuse ? m->hi : 0,
                   m != NULL && m->cut.lo != 0 ? &m->cut : NULL, f, &reached, next);
    if (r == GZ_CHAIN_UNREACHABLE && b->one_try && reached != 0) {
      /* a long search asked in turns: the next call goes on below the last block read */
      if (m == NULL) m = memo_new(b, kind, txid, vout);
      m->cut.lo = reached;
      m->cut.hi = b->info.blocks;
      memcpy(m->cut.hi_hash, b->info.best, GZ_HASH_LEN);
      memcpy(m->cut.next, next, GZ_HASH_LEN);
    }
    if (r != GZ_CHAIN_OK) return r;
    if (!f->found) {
      if (lo <= hi) {
        /* lo..hi of the chain under the tip just walked from, read now or
         * before under the same hashes */
        if (m == NULL) m = memo_new(b, kind, txid, vout);
        m->found = false;
        m->miss = true;
        m->cut.lo = 0;
        m->lo = lo;
        m->hi = hi;
        memcpy(m->hi_hash, b->info.best, GZ_HASH_LEN);
      } else if (m != NULL) {
        m->used = false;
      }
      if (!complete) return needs_other(b, why);
      return GZ_CHAIN_OK;
    }
  }
  if (m == NULL) m = memo_new(b, kind, txid, vout);
  m->found = true;
  m->miss = false;
  m->cut.lo = 0;
  m->height = f->height;
  memcpy(m->block, f->block, GZ_HASH_LEN);
  m->pos = f->pos;
  memcpy(m->spender, f->spender, GZ_HASH_LEN);
  m->vin = f->vin;
  return GZ_CHAIN_OK;
}

/* Whether the node has `txid` in its mempool. */
static gz_chain_result in_mempool(on_backend *b, const uint8_t txid[GZ_HASH_LEN], bool *yes) {
  char hex[65], p[96];
  gz_hash_to_hex(txid, hex);
  snprintf(p, sizeof p, "[\"%s\"]", hex);
  gz_on_reply rep;
  gz_chain_result r = rpc(b, "getmempoolentry", p, 16384, b->cfg.timeout_ms, CALL_READ, NULL, &rep);
  if (r != GZ_CHAIN_OK) return r;
  if (rep.is_error) {
    if (rep.err_code != RPC_INVALID_ADDRESS_OR_KEY) return GZ_CHAIN_MALFORMED;
    *yes = false;
    return GZ_CHAIN_OK;
  }
  if (rep.result_len < 2 || rep.result[0] != '{') return GZ_CHAIN_MALFORMED;
  *yes = true;
  return GZ_CHAIN_OK;
}

/* ---- a call that holds still -----------------------------------------------------------
 *
 * A call is many requests, and the node's chain may change between any two.
 * Each call that reads more than one request's worth of chain state answers
 * from the tip ready() read (b->info), and before answering reads the tip
 * again: if it moved, everything is asked again from the new tip (searches
 * reuse what is still on it), up to ON_SETTLE_TRIES times, then "cannot know
 * yet" (GZ_CHAIN_UNREACHABLE, why MOVING). So an answer always describes one
 * chain, the one whose tip was seen both before and after it.
 */

/* Whether the node's tip is still the one this try started from. */
static gz_chain_result tip_unchanged(on_backend *b, bool *same) {
  gz_on_chaininfo ci;
  gz_chain_result r = get_chaininfo(b, &ci);
  if (r != GZ_CHAIN_OK) return r;
  *same = ci.blocks == b->info.blocks && memcmp(ci.best, b->info.best, GZ_HASH_LEN) == 0;
  return GZ_CHAIN_OK;
}

/* After one try that returned `r`: *done with the result to give, or not
 * done (the chain moved, or the try saw it move: try again). Failures of
 * the connection, the credential or the arguments are given as they are. */
static gz_chain_result settle(on_backend *b, gz_chain_result r, bool *done) {
  *done = true;
  if (r == ON_MOVED) {
    *done = false;
    return r;
  }
  if (r != GZ_CHAIN_OK && r != GZ_CHAIN_NOT_FOUND && r != GZ_CHAIN_NEEDS_OTHER_SOURCE &&
      r != GZ_CHAIN_MALFORMED && r != GZ_CHAIN_BAD_PROOF)
    return r;
  bool same;
  gz_chain_result t = tip_unchanged(b, &same);
  if (t != GZ_CHAIN_OK) return t;
  if (!same) {
    *done = false;
    b->tip_moved = true;
  }
  return r;
}

/* Every try spent: "cannot know yet" while the tip kept moving; a node that
 * contradicted itself on every try under one unchanged tip is malformed. */
static gz_chain_result moving(on_backend *b) {
  if (!b->tip_moved) return GZ_CHAIN_MALFORMED;
  set_why(b, GZ_OWNNODE_WHY_MOVING, "the chain changed during the call: ask again");
  return GZ_CHAIN_UNREACHABLE;
}

/* ---- the port's calls ------------------------------------------------------------------ */

static gz_chain_result op_tip(void *ctx, gz_chain_tip *out) {
  on_backend *b = ctx;
  gz_chain_result r = ready(b);
  if (r != GZ_CHAIN_OK) return r;
  uint8_t header[GZ_HEADER_LEN];
  r = get_header(b, b->info.best, header);
  if (r == GZ_CHAIN_NOT_FOUND) r = GZ_CHAIN_MALFORMED;
  if (r != GZ_CHAIN_OK) return r;
  /* Following a reorganisation: the tip seen last is no longer on the chain. */
  if (b->have_last && !(b->last_height == b->info.blocks &&
                        memcmp(b->last_hash, b->info.best, GZ_HASH_LEN) == 0)) {
    bool yes;
    r = still_active(b, b->last_height, b->last_hash, &yes);
    if (r != GZ_CHAIN_OK) return r;
    if (!yes) b->st.reorgs++;
  }
  b->have_last = true;
  b->last_height = b->info.blocks;
  memcpy(b->last_hash, b->info.best, GZ_HASH_LEN);
  out->height = b->info.blocks;
  memcpy(out->hash, b->info.best, GZ_HASH_LEN);
  return GZ_CHAIN_OK;
}

static gz_chain_result op_block_hash(void *ctx, uint32_t height, uint8_t out[GZ_HASH_LEN]) {
  on_backend *b = ctx;
  gz_chain_result r = ready(b);
  if (r != GZ_CHAIN_OK) return r;
  return get_block_hash(b, height, out);
}

static gz_chain_result op_block_header(void *ctx, uint32_t height, uint8_t out[GZ_HEADER_LEN]) {
  on_backend *b = ctx;
  gz_chain_result r = ready(b);
  if (r != GZ_CHAIN_OK) return r;
  uint8_t hash[GZ_HASH_LEN];
  r = get_block_hash(b, height, hash);
  if (r != GZ_CHAIN_OK) return r;
  /* Headers stay on a pruned node: answered at every height. */
  r = get_header(b, hash, out);
  return r == GZ_CHAIN_NOT_FOUND ? GZ_CHAIN_MALFORMED : r;
}

static gz_chain_result op_block_summary(void *ctx, uint32_t height, gz_block_summary *out) {
  on_backend *b = ctx;
  gz_chain_result r = ready(b);
  if (r != GZ_CHAIN_OK) return r;
  uint8_t hash[GZ_HASH_LEN];
  r = get_block_hash(b, height, hash);
  if (r != GZ_CHAIN_OK) return r;
  const gz_on_block *blk;
  r = load_block(b, height, hash, &blk);
  if (r != GZ_CHAIN_OK) return r;
  memcpy(out->hash, blk->hash, GZ_HASH_LEN);
  out->tx_count = blk->n_tx;
  memcpy(out->coinbase_txid, blk->txids[0], GZ_HASH_LEN);
  return GZ_CHAIN_OK;
}

static gz_chain_result tx_status_try(on_backend *b, const uint8_t txid[GZ_HASH_LEN],
                                     gz_tx_status *out) {
  bool mp;
  gz_chain_result r = in_mempool(b, txid, &mp);
  if (r != GZ_CHAIN_OK) return r;
  if (mp) {
    out->state = GZ_TX_MEMPOOL;
    return GZ_CHAIN_OK;
  }
  found f;
  r = locate(b, MEMO_TX, txid, 0, b->cfg.history_floor, &f);
  if (r != GZ_CHAIN_OK) return r;
  if (!f.found) {
    out->state = GZ_TX_UNKNOWN;
    return GZ_CHAIN_OK;
  }
  out->state = GZ_TX_CONFIRMED;
  out->height = f.height;
  memcpy(out->block_hash, f.block, GZ_HASH_LEN);
  out->tip_height = b->info.blocks;
  out->claimed_confirmations = b->info.blocks - f.height + 1u;
  return GZ_CHAIN_OK;
}

static gz_chain_result op_tx_status(void *ctx, const uint8_t txid[GZ_HASH_LEN], gz_tx_status *out) {
  on_backend *b = ctx;
  b->tip_moved = false;
  for (int t = 0; t < ON_SETTLE_TRIES; t++) {
    memset(out, 0, sizeof *out);
    gz_chain_result r = ready(b);
    if (r != GZ_CHAIN_OK) return r;
    bool done;
    r = settle(b, tx_status_try(b, txid, out), &done);
    if (done) return r;
  }
  memset(out, 0, sizeof *out);
  return moving(b);
}

/* Decodes a transaction reply into the caller's buffer and holds it to the
 * txid. */
static gz_chain_result take_raw(const gz_on_reply *rep, const uint8_t txid[GZ_HASH_LEN],
                                uint8_t *buf, size_t cap, size_t *len) {
  size_t n;
  gz_chain_result r = gz_on_parse_hex(rep->result, rep->result_len, buf, cap, &n);
  if (r != GZ_CHAIN_OK) return r;
  uint8_t got[GZ_HASH_LEN];
  if (!gz_txid_from_raw(buf, n, got) || memcmp(got, txid, GZ_HASH_LEN) != 0) {
    memset(buf, 0, n);
    return GZ_CHAIN_MALFORMED;
  }
  *len = n;
  return GZ_CHAIN_OK;
}

static gz_chain_result raw_tx_try(on_backend *b, const uint8_t txid[GZ_HASH_LEN], uint8_t *buf,
                                  size_t cap, size_t *len) {
  gz_chain_result r;
  size_t rcap = cap > GZ_TX_CONSENSUS_MAX_BYTES ? GZ_TX_CONSENSUS_MAX_BYTES : cap;
  size_t reply_cap = 2 * rcap + 128;
  uint8_t *rb = malloc(reply_cap);
  if (rb == NULL) return GZ_CHAIN_NO_MEMORY;
  char hex[65], bhex[65], p[192];
  gz_hash_to_hex(txid, hex);
  snprintf(p, sizeof p, "[\"%s\",false]", hex);
  gz_on_reply rep;
  r = rpc(b, "getrawtransaction", p, reply_cap, b->cfg.timeout_ms, CALL_READ, rb, &rep);
  if (r == GZ_CHAIN_OK && !rep.is_error) {
    r = take_raw(&rep, txid, buf, rcap, len);
    goto done;
  }
  if (r != GZ_CHAIN_OK) goto done;
  if (rep.err_code != RPC_INVALID_ADDRESS_OR_KEY) {
    r = GZ_CHAIN_MALFORMED;
    goto done;
  }
  /* Neither in the mempool nor in an index: find its block. */
  found f;
  r = locate(b, MEMO_TX, txid, 0, b->cfg.history_floor, &f);
  if (r != GZ_CHAIN_OK) goto done;
  if (!f.found) {
    r = GZ_CHAIN_NOT_FOUND;
    goto done;
  }
  gz_hash_to_hex(f.block, bhex);
  snprintf(p, sizeof p, "[\"%s\",false,\"%s\"]", hex, bhex);
  r = rpc(b, "getrawtransaction", p, reply_cap, b->cfg.timeout_ms, CALL_READ, rb, &rep);
  if (r != GZ_CHAIN_OK) goto done;
  if (rep.is_error) {
    keep_reason(b, &rep);
    r = pruned_below(b, f.height) ? needs_other(b, GZ_OWNNODE_WHY_PRUNED) : GZ_CHAIN_MALFORMED;
    goto done;
  }
  r = take_raw(&rep, txid, buf, rcap, len);
done:
  free(rb);
  return r;
}

static gz_chain_result op_raw_tx(void *ctx, const uint8_t txid[GZ_HASH_LEN], uint8_t *buf,
                                 size_t cap, size_t *len) {
  on_backend *b = ctx;
  b->tip_moved = false;
  for (int t = 0; t < ON_SETTLE_TRIES; t++) {
    *len = 0;
    gz_chain_result r = ready(b);
    if (r != GZ_CHAIN_OK) return r;
    bool done;
    r = settle(b, raw_tx_try(b, txid, buf, cap, len), &done);
    if (r != GZ_CHAIN_OK) *len = 0;
    if (done) return r;
  }
  *len = 0;
  return moving(b);
}

static gz_chain_result merkle_try(on_backend *b, const uint8_t txid[GZ_HASH_LEN],
                                  gz_merkle_proof *out) {
  found f;
  gz_chain_result r = locate(b, MEMO_TX, txid, 0, b->cfg.history_floor, &f);
  if (r != GZ_CHAIN_OK) return r;
  if (!f.found) return GZ_CHAIN_NOT_FOUND;
  const gz_on_block *blk;
  r = load_block(b, f.height, f.block, &blk);
  if (r != GZ_CHAIN_OK) return r;
  if (f.pos >= blk->n_tx || memcmp(blk->txids[f.pos], txid, GZ_HASH_LEN) != 0)
    return GZ_CHAIN_MALFORMED;
  gz_merkle_proof p;
  if (!gz_on_merkle_branch(blk, f.pos, &p)) return GZ_CHAIN_MALFORMED;
  p.block_height = f.height;
  *out = p;
  return GZ_CHAIN_OK;
}

static gz_chain_result op_merkle_proof(void *ctx, const uint8_t txid[GZ_HASH_LEN],
                                       gz_merkle_proof *out) {
  on_backend *b = ctx;
  b->tip_moved = false;
  for (int t = 0; t < ON_SETTLE_TRIES; t++) {
    memset(out, 0, sizeof *out);
    gz_chain_result r = ready(b);
    if (r != GZ_CHAIN_OK) return r;
    bool done;
    r = settle(b, merkle_try(b, txid, out), &done);
    if (r != GZ_CHAIN_OK) memset(out, 0, sizeof *out);
    if (done) return r;
  }
  memset(out, 0, sizeof *out);
  return moving(b);
}

/* gettxout with the mempool: is (txid, vout) an unspent output right now? */
static gz_chain_result txout_unspent(on_backend *b, const uint8_t txid[GZ_HASH_LEN], uint32_t vout,
                                     bool *unspent) {
  char hex[65], p[128];
  gz_hash_to_hex(txid, hex);
  snprintf(p, sizeof p, "[\"%s\",%u,true]", hex, (unsigned)vout);
  gz_on_reply rep;
  gz_chain_result r = rpc(b, "gettxout", p, 16384, b->cfg.timeout_ms, CALL_READ, NULL, &rep);
  if (r != GZ_CHAIN_OK) return r;
  if (rep.is_error) return GZ_CHAIN_MALFORMED;
  uint64_t value;
  return gz_on_parse_txout(rep.result, rep.result_len, unspent, &value);
}

/* Brings the mempool transactions the node lists into b->mp, reading only
 * those not already held. */
static gz_chain_result mempool_refresh(on_backend *b) {
  uint32_t cap = b->cfg.max_mempool_txs;
  uint8_t (*ids)[GZ_HASH_LEN] = malloc(((size_t)cap + 1) * GZ_HASH_LEN);
  mp_entry *next = calloc((size_t)cap + 1, sizeof *next);
  if (ids == NULL || next == NULL) {
    free(ids);
    free(next);
    return GZ_CHAIN_NO_MEMORY;
  }
  gz_on_reply rep;
  size_t n = 0, kept = 0;
  gz_chain_result r = rpc(b, "getrawmempool", "[]", (size_t)cap * 67 + 64, b->cfg.timeout_ms,
                          CALL_READ, NULL, &rep);
  if (r == GZ_CHAIN_OK && rep.is_error) r = GZ_CHAIN_MALFORMED;
  if (r == GZ_CHAIN_OK) r = gz_on_parse_txids(rep.result, rep.result_len, ids, cap, &n);
  if (r != GZ_CHAIN_OK) goto fail;
  for (size_t i = 0; i < n; i++) {
    mp_entry *old = NULL;
    for (size_t k = 0; k < b->mp_n; k++)
      if (b->mp[k].tx.n_tx != 0 && memcmp(b->mp[k].txid, ids[i], GZ_HASH_LEN) == 0) {
        old = &b->mp[k];
        break;
      }
    if (old != NULL) {
      next[kept++] = *old;
      memset(old, 0, sizeof *old);
      continue;
    }
    char hex[65], p[96];
    gz_hash_to_hex(ids[i], hex);
    snprintf(p, sizeof p, "[\"%s\",false]", hex);
    r = rpc(b, "getrawtransaction", p, 2u * GZ_TX_MAX_BYTES + 128, b->cfg.timeout_ms, CALL_READ,
            NULL, &rep);
    if (r != GZ_CHAIN_OK) goto fail;
    if (rep.is_error) {
      if (rep.err_code == RPC_INVALID_ADDRESS_OR_KEY) continue; /* left the mempool since */
      r = GZ_CHAIN_MALFORMED;
      goto fail;
    }
    uint8_t *raw = malloc(GZ_TX_MAX_BYTES);
    if (raw == NULL) {
      r = GZ_CHAIN_NO_MEMORY;
      goto fail;
    }
    size_t rl;
    r = gz_on_parse_hex(rep.result, rep.result_len, raw, GZ_TX_MAX_BYTES, &rl);
    gz_on_block tx;
    if (r == GZ_CHAIN_OK && !gz_on_tx_read(raw, rl, &tx)) r = GZ_CHAIN_MALFORMED;
    free(raw);
    if (r != GZ_CHAIN_OK) goto fail;
    if (memcmp(tx.hash, ids[i], GZ_HASH_LEN) != 0) {
      gz_on_block_free(&tx);
      r = GZ_CHAIN_MALFORMED;
      goto fail;
    }
    memcpy(next[kept].txid, ids[i], GZ_HASH_LEN);
    next[kept++].tx = tx;
  }
  for (size_t k = 0; k < b->mp_n; k++) gz_on_block_free(&b->mp[k].tx);
  free(b->mp);
  b->mp = next;
  b->mp_n = kept;
  free(ids);
  return GZ_CHAIN_OK;
fail:
  for (size_t k = 0; k < kept; k++) gz_on_block_free(&next[k].tx);
  free(next);
  free(ids);
  /* What was moved out of b->mp is gone; the rest stays. */
  return r;
}

static int output_cmp(const void *x, const void *y) {
  const gz_chain_output *a = x, *c = y;
  int d = memcmp(a->txid, c->txid, GZ_HASH_LEN);
  if (d != 0) return d;
  return a->vout < c->vout ? -1 : a->vout > c->vout;
}

static gz_chain_result outputs_try(on_backend *b, const uint8_t *script, size_t script_len,
                                   gz_chain_output *out, size_t cap, size_t *count) {
  gz_chain_result r;
  size_t lim = cap < GZ_OWNNODE_MAX_ITEMS ? cap : GZ_OWNNODE_MAX_ITEMS;
  char *params = malloc(2 * script_len + 32);
  gz_on_unspent *u = malloc((lim + 1) * sizeof *u);
  gz_chain_output *list = malloc((lim + 1) * sizeof *list);
  if (params == NULL || u == NULL || list == NULL) {
    r = GZ_CHAIN_NO_MEMORY;
    goto done;
  }
  memcpy(params, "[\"start\",[\"raw(", 15);
  hexify(script, script_len, params + 15);
  strcat(params, ")\"]]");
  gz_on_reply rep;
  r = rpc(b, "scantxoutset", params, GZ_OWNNODE_MAX_REPLY_BYTES, b->cfg.scan_timeout_ms,
          CALL_READ, NULL, &rep);
  if (r != GZ_CHAIN_OK) goto done;
  if (rep.is_error) {
    keep_reason(b, &rep);
    if (rep.err_code == RPC_METHOD_NOT_FOUND) {
      r = GZ_CHAIN_UNSUPPORTED;
    } else if (rep.err_code == RPC_INVALID_PARAMETER && strstr(rep.err_msg, "in progress") != NULL) {
      b->st.why = GZ_OWNNODE_WHY_BUSY;
      r = GZ_CHAIN_UNREACHABLE;
    } else {
      r = GZ_CHAIN_REJECTED;
    }
    goto done;
  }
  size_t nu;
  uint32_t scan_height;
  uint8_t scan_best[GZ_HASH_LEN];
  r = gz_on_parse_scan(rep.result, rep.result_len, script, script_len, u, lim, &nu, &scan_height,
                       scan_best);
  if (r != GZ_CHAIN_OK) goto done;
  /* The scan read the UTXO set at another tip than this try's: ask again. */
  if (scan_height != b->info.blocks || memcmp(scan_best, b->info.best, GZ_HASH_LEN) != 0) {
    r = ON_MOVED;
    goto done;
  }
  size_t n = 0;
  for (size_t i = 0; i < nu; i++) {
    /* The coin's block, on the chain the node follows now. */
    uint8_t bh[GZ_HASH_LEN];
    r = get_block_hash(b, u[i].height, bh);
    if (r == GZ_CHAIN_NOT_FOUND) r = GZ_CHAIN_MALFORMED;
    if (r != GZ_CHAIN_OK) goto done;
    if (u[i].has_block && memcmp(bh, u[i].block_hash, GZ_HASH_LEN) != 0) {
      r = ON_MOVED; /* a reorganisation during the scan: ask again */
      goto done;
    }
    bool unspent;
    r = txout_unspent(b, u[i].txid, u[i].vout, &unspent);
    if (r != GZ_CHAIN_OK) goto done;
    if (!unspent) continue; /* spent in the mempool */
    gz_chain_output *o = &list[n++];
    memset(o, 0, sizeof *o);
    memcpy(o->txid, u[i].txid, GZ_HASH_LEN);
    o->vout = u[i].vout;
    o->value = u[i].value;
    o->confirmed = true;
    o->height = u[i].height;
    memcpy(o->block_hash, bh, GZ_HASH_LEN);
  }
  if (b->cfg.max_mempool_txs > 0) {
    r = mempool_refresh(b);
    if (r != GZ_CHAIN_OK) goto done;
    uint8_t sh[GZ_HASH_LEN];
    gz_script_hash(script, script_len, sh);
    for (size_t k = 0; k < b->mp_n; k++) {
      const gz_on_block *tx = &b->mp[k].tx;
      for (size_t i = 0; i < tx->n_outs; i++) {
        if (memcmp(tx->outs[i].script_hash, sh, GZ_HASH_LEN) != 0) continue;
        bool unspent;
        r = txout_unspent(b, tx->txids[0], tx->outs[i].vout, &unspent);
        if (r != GZ_CHAIN_OK) goto done;
        if (!unspent) continue;
        bool dup = false;
        for (size_t m = 0; m < n; m++)
          if (list[m].vout == tx->outs[i].vout && memcmp(list[m].txid, tx->txids[0], GZ_HASH_LEN) == 0)
            dup = true;
        if (dup) continue; /* confirmed since the scan */
        if (n >= lim) {
          r = GZ_CHAIN_TOO_LARGE;
          goto done;
        }
        gz_chain_output *o = &list[n++];
        memset(o, 0, sizeof *o);
        memcpy(o->txid, tx->txids[0], GZ_HASH_LEN);
        o->vout = tx->outs[i].vout;
        o->value = tx->outs[i].value;
      }
    }
  }
  if (n > cap) {
    r = GZ_CHAIN_TOO_LARGE;
    goto done;
  }
  qsort(list, n, sizeof *list, output_cmp);
  memcpy(out, list, n * sizeof *list);
  *count = n;
  r = GZ_CHAIN_OK;
done:
  free(params);
  free(u);
  free(list);
  return r;
}

static gz_chain_result op_script_outputs(void *ctx, const uint8_t *script, size_t script_len,
                                         gz_chain_output *out, size_t cap, size_t *count,
                                         bool *unconfirmed_differs) {
  on_backend *b = ctx;
  (void)unconfirmed_differs; /* one node: always false */
  if (script_len == 0 || script_len > GZ_SCRIPT_MAX_LEN) return GZ_CHAIN_INVALID_ARG;
  b->tip_moved = false;
  for (int t = 0; t < ON_SETTLE_TRIES; t++) {
    *count = 0;
    gz_chain_result r = ready(b);
    if (r != GZ_CHAIN_OK) return r;
    bool done;
    r = settle(b, outputs_try(b, script, script_len, out, cap, count), &done);
    if (r != GZ_CHAIN_OK) *count = 0;
    if (done) return r;
  }
  *count = 0;
  return moving(b);
}

static gz_chain_result history_try(on_backend *b, const uint8_t *script, size_t script_len,
                                   gz_script_history *out) {
  gz_chain_result r;
  uint32_t lo, hi;
  bool complete;
  gz_ownnode_why why;
  search_range(b, b->cfg.history_floor, &lo, &hi, &complete, &why);
  /* A history with a part missing would be a wrong "never used". */
  if (!complete) return needs_other(b, why);
  uint8_t sh[GZ_HASH_LEN];
  gz_script_hash(script, script_len, sh);
  size_t ncoins = 0, capc = 64;
  gz_on_in *coins = malloc(capc * sizeof *coins); /* outpoints paying the script */
  if (coins == NULL) return GZ_CHAIN_NO_MEMORY;
  uint64_t conf = 0, mem = 0;
  uint8_t parent[GZ_HASH_LEN];
  for (uint32_t h = lo; h <= hi && lo <= hi; h++) {
    const gz_on_block *blk;
    r = block_at(b, h, &blk);
    if (r != GZ_CHAIN_OK) goto done;
    /* Upward by height, so each block must be the child of the one before
     * and the last the tip this try started from: one chain, or ask again. */
    if (h > lo && memcmp(blk->header + 4, parent, GZ_HASH_LEN) != 0) {
      r = ON_MOVED;
      goto done;
    }
    if (h == hi && memcmp(blk->hash, b->info.best, GZ_HASH_LEN) != 0) {
      r = ON_MOVED;
      goto done;
    }
    memcpy(parent, blk->hash, GZ_HASH_LEN);
    /* In block order, so a coin made and spent in one block is seen. */
    size_t ii = 0, oi = 0;
    for (uint32_t t = 0; t < blk->n_tx; t++) {
      bool hit = false;
      for (; ii < blk->n_ins && blk->ins[ii].tx == t; ii++)
        for (size_t c = 0; c < ncoins && !hit; c++)
          hit = coins[c].prev_vout == blk->ins[ii].prev_vout &&
                memcmp(coins[c].prev_txid, blk->ins[ii].prev_txid, GZ_HASH_LEN) == 0;
      for (; oi < blk->n_outs && blk->outs[oi].tx == t; oi++) {
        if (memcmp(blk->outs[oi].script_hash, sh, GZ_HASH_LEN) != 0) continue;
        hit = true;
        if (ncoins == capc) {
          capc *= 2;
          gz_on_in *nc = realloc(coins, capc * sizeof *coins);
          if (nc == NULL) {
            r = GZ_CHAIN_NO_MEMORY;
            goto done;
          }
          coins = nc;
        }
        memcpy(coins[ncoins].prev_txid, blk->txids[t], GZ_HASH_LEN);
        coins[ncoins].prev_vout = blk->outs[oi].vout;
        ncoins++;
      }
      if (hit) conf++;
    }
    if (h == UINT32_MAX) break;
  }
  if (b->cfg.max_mempool_txs > 0) {
    r = mempool_refresh(b);
    if (r != GZ_CHAIN_OK) goto done;
    for (size_t k = 0; k < b->mp_n; k++) {
      const gz_on_block *tx = &b->mp[k].tx;
      bool hit = false;
      for (size_t i = 0; i < tx->n_outs && !hit; i++)
        hit = memcmp(tx->outs[i].script_hash, sh, GZ_HASH_LEN) == 0;
      for (size_t i = 0; i < tx->n_ins && !hit; i++)
        for (size_t c = 0; c < ncoins && !hit; c++)
          hit = coins[c].prev_vout == tx->ins[i].prev_vout &&
                memcmp(coins[c].prev_txid, tx->ins[i].prev_txid, GZ_HASH_LEN) == 0;
      if (hit) mem++;
    }
  }
  out->confirmed_txs = conf;
  out->mempool_txs = mem;
  r = GZ_CHAIN_OK;
done:
  free(coins);
  return r;
}

static gz_chain_result op_script_history(void *ctx, const uint8_t *script, size_t script_len,
                                         gz_script_history *out) {
  on_backend *b = ctx;
  if (script_len == 0 || script_len > GZ_SCRIPT_MAX_LEN) return GZ_CHAIN_INVALID_ARG;
  b->tip_moved = false;
  for (int t = 0; t < ON_SETTLE_TRIES; t++) {
    memset(out, 0, sizeof *out);
    gz_chain_result r = ready(b);
    if (r != GZ_CHAIN_OK) return r;
    bool done;
    r = settle(b, history_try(b, script, script_len, out), &done);
    if (r != GZ_CHAIN_OK) memset(out, 0, sizeof *out);
    if (done) return r;
  }
  memset(out, 0, sizeof *out);
  return moving(b);
}

static gz_chain_result outspend_try(on_backend *b, const uint8_t txid[GZ_HASH_LEN], uint32_t vout,
                                    gz_outspend *out) {
  bool unspent;
  gz_chain_result r = txout_unspent(b, txid, vout, &unspent);
  if (r != GZ_CHAIN_OK) return r;
  if (unspent) return GZ_CHAIN_OK; /* out is cleared: not spent */
  /* Spent in the mempool? */
  char hex[65], p[160];
  gz_hash_to_hex(txid, hex);
  snprintf(p, sizeof p, "[[{\"txid\":\"%s\",\"vout\":%u}]]", hex, (unsigned)vout);
  gz_on_reply rep;
  r = rpc(b, "gettxspendingprevout", p, 4096, b->cfg.timeout_ms, CALL_READ, NULL, &rep);
  if (r != GZ_CHAIN_OK) return r;
  if (rep.is_error) return GZ_CHAIN_MALFORMED;
  bool spent;
  uint8_t spender[GZ_HASH_LEN];
  r = gz_on_parse_spending(rep.result, rep.result_len, txid, vout, &spent, spender);
  if (r != GZ_CHAIN_OK) return r;
  if (spent) {
    uint8_t *raw = malloc(GZ_TX_MAX_BYTES);
    if (raw == NULL) return GZ_CHAIN_NO_MEMORY;
    size_t rl;
    r = raw_tx_try(b, spender, raw, GZ_TX_MAX_BYTES, &rl);
    gz_on_block tx;
    if (r == GZ_CHAIN_OK && !gz_on_tx_read(raw, rl, &tx)) r = GZ_CHAIN_MALFORMED;
    free(raw);
    if (r != GZ_CHAIN_OK) return r == GZ_CHAIN_NOT_FOUND ? GZ_CHAIN_MALFORMED : r;
    bool hit = false;
    for (size_t i = 0; i < tx.n_ins && !hit; i++)
      if (tx.ins[i].prev_vout == vout && memcmp(tx.ins[i].prev_txid, txid, GZ_HASH_LEN) == 0) {
        hit = true;
        out->spender_vin = tx.ins[i].vin;
      }
    gz_on_block_free(&tx);
    if (!hit) return GZ_CHAIN_MALFORMED; /* the named spender does not spend it */
    out->spent = true;
    memcpy(out->spender_txid, spender, GZ_HASH_LEN);
    out->confirmed = false;
    return GZ_CHAIN_OK;
  }
  /* Spent in a block: from the block that made it. */
  found made;
  r = locate(b, MEMO_TX, txid, 0, b->cfg.history_floor, &made);
  if (r != GZ_CHAIN_OK) return r;
  if (!made.found) {
    bool mp;
    r = in_mempool(b, txid, &mp);
    if (r != GZ_CHAIN_OK) return r;
    if (mp) return GZ_CHAIN_MALFORMED; /* in the mempool, its output neither unspent nor spent */
    /* The output is not in the UTXO set. "No such output" (answered "not
     * spent", as chain.h says servers answer) is known only when the
     * transaction is nowhere: from -txindex, or a search from block 0. Else
     * it may have been made below history_floor and spent since. */
    if (!b->st.txindex && b->cfg.history_floor > 0) {
      set_why(b, GZ_OWNNODE_WHY_NO_INDEX,
              "the output's transaction may be older than history_floor (no -txindex)");
      return GZ_CHAIN_NEEDS_OTHER_SOURCE;
    }
    return GZ_CHAIN_OK;
  }
  const gz_on_block *blk;
  r = load_block(b, made.height, made.block, &blk);
  if (r != GZ_CHAIN_OK) return r;
  bool exists = false;
  for (size_t i = 0; i < blk->n_outs && !exists; i++)
    exists = blk->outs[i].tx == made.pos && blk->outs[i].vout == vout;
  if (!exists) return GZ_CHAIN_OK; /* no such output */
  found sp;
  r = locate(b, MEMO_SPEND, txid, vout, made.height, &sp);
  if (r != GZ_CHAIN_OK) return r;
  if (!sp.found) return GZ_CHAIN_MALFORMED; /* neither unspent nor spent anywhere */
  out->spent = true;
  memcpy(out->spender_txid, sp.spender, GZ_HASH_LEN);
  out->spender_vin = sp.vin;
  out->confirmed = true;
  out->height = sp.height;
  memcpy(out->block_hash, sp.block, GZ_HASH_LEN);
  return GZ_CHAIN_OK;
}

static gz_chain_result op_outspend(void *ctx, const uint8_t txid[GZ_HASH_LEN], uint32_t vout,
                                   gz_outspend *out) {
  on_backend *b = ctx;
  b->tip_moved = false;
  for (int t = 0; t < ON_SETTLE_TRIES; t++) {
    memset(out, 0, sizeof *out);
    gz_chain_result r = ready(b);
    if (r != GZ_CHAIN_OK) return r;
    bool done;
    r = settle(b, outspend_try(b, txid, vout, out), &done);
    if (r != GZ_CHAIN_OK) memset(out, 0, sizeof *out);
    if (done) return r;
  }
  memset(out, 0, sizeof *out);
  return moving(b);
}

static void fee_param(uint64_t sat_per_kvb, char *out, size_t cap) {
  snprintf(out, cap, "%llu.%08llu", (unsigned long long)(sat_per_kvb / 100000000u),
           (unsigned long long)(sat_per_kvb % 100000000u));
}

static gz_chain_result op_broadcast(void *ctx, const uint8_t *raw, size_t len,
                                    gz_broadcast_result *out) {
  on_backend *b = ctx;
  uint8_t txid[GZ_HASH_LEN];
  if (len > GZ_TX_MAX_BYTES || !gz_txid_from_raw(raw, len, txid)) return out->result = GZ_CHAIN_INVALID_ARG;
  gz_chain_result r = ready(b);
  if (r != GZ_CHAIN_OK) return out->result = r;
  char fee[40];
  fee_param(b->cfg.max_fee_rate_sat_per_kvb, fee, sizeof fee);
  char *params = malloc(2 * len + 64);
  if (params == NULL) return out->result = GZ_CHAIN_NO_MEMORY;
  params[0] = '[';
  params[1] = '"';
  hexify(raw, len, params + 2);
  size_t at = 2 + 2 * len;
  snprintf(params + at, 62, "\",%s]", fee);
  gz_on_reply rep;
  r = rpc(b, "sendrawtransaction", params, 4096, b->cfg.timeout_ms, CALL_WRITE, NULL, &rep);
  free(params);
  out->server_status = r == GZ_CHAIN_OK ? 200 : 0;
  if (r != GZ_CHAIN_OK) return out->result = r;
  if (!rep.is_error) {
    uint8_t got[GZ_HASH_LEN];
    r = gz_on_parse_hash(rep.result, rep.result_len, got);
    if (r == GZ_CHAIN_OK && memcmp(got, txid, GZ_HASH_LEN) != 0) r = GZ_CHAIN_MALFORMED;
    if (r == GZ_CHAIN_OK) memcpy(out->txid, txid, GZ_HASH_LEN);
    return out->result = r;
  }
  snprintf(out->reason, sizeof out->reason, "%s", rep.err_msg);
  keep_reason(b, &rep);
  if (rep.err_code == RPC_VERIFY_ALREADY_IN_CHAIN || strstr(rep.err_msg, "already") != NULL) {
    /* "Already known" counts only once the node is seen to have it. */
    gz_tx_status s;
    memset(&s, 0, sizeof s);
    r = op_tx_status(b, txid, &s);
    if (r == GZ_CHAIN_OK && s.state != GZ_TX_UNKNOWN) {
      out->already_known = true;
      memcpy(out->txid, txid, GZ_HASH_LEN);
      return out->result = GZ_CHAIN_OK;
    }
  }
  return out->result = GZ_CHAIN_REJECTED;
}

static void side_result(gz_broadcast_result *s, const gz_on_pkg_side *p, const uint8_t txid[GZ_HASH_LEN],
                        gz_chain_result pair) {
  s->server_status = 200;
  if (!p->listed) {
    s->result = pair;
    return;
  }
  if (p->ok) {
    s->result = GZ_CHAIN_OK;
    memcpy(s->txid, txid, GZ_HASH_LEN);
    return;
  }
  s->result = GZ_CHAIN_REJECTED;
  snprintf(s->reason, sizeof s->reason, "%s", p->error);
}

static gz_chain_result op_broadcast_package(void *ctx, const uint8_t *parent, size_t parent_len,
                                            const uint8_t *child, size_t child_len,
                                            gz_package_result *out) {
  on_backend *b = ctx;
  gz_on_block pt, ct;
  if (parent_len > GZ_TX_MAX_BYTES || child_len > GZ_TX_MAX_BYTES) return out->result = GZ_CHAIN_INVALID_ARG;
  uint8_t pid[GZ_HASH_LEN], cid[GZ_HASH_LEN];
  if (!gz_txid_from_raw(parent, parent_len, pid) || !gz_txid_from_raw(child, child_len, cid))
    return out->result = GZ_CHAIN_INVALID_ARG;
  if (!gz_on_tx_read(parent, parent_len, &pt)) return out->result = GZ_CHAIN_INVALID_ARG;
  if (!gz_on_tx_read(child, child_len, &ct)) {
    gz_on_block_free(&pt);
    return out->result = GZ_CHAIN_INVALID_ARG;
  }
  uint8_t pw[GZ_HASH_LEN], cw[GZ_HASH_LEN];
  memcpy(pw, pt.wtxid, GZ_HASH_LEN);
  memcpy(cw, ct.wtxid, GZ_HASH_LEN);
  gz_on_block_free(&pt);
  gz_on_block_free(&ct);
  gz_chain_result r = ready(b);
  if (r != GZ_CHAIN_OK) return out->result = out->parent.result = out->child.result = r;
  char fee[40];
  fee_param(b->cfg.max_fee_rate_sat_per_kvb, fee, sizeof fee);
  char *params = malloc(2 * (parent_len + child_len) + 96);
  if (params == NULL) return out->result = GZ_CHAIN_NO_MEMORY;
  size_t at = 0;
  memcpy(params, "[[\"", 3);
  at = 3;
  hexify(parent, parent_len, params + at);
  at += 2 * parent_len;
  memcpy(params + at, "\",\"", 3);
  at += 3;
  hexify(child, child_len, params + at);
  at += 2 * child_len;
  snprintf(params + at, 90, "\"],%s]", fee);
  gz_on_reply rep;
  r = rpc(b, "submitpackage", params, 65536, b->cfg.timeout_ms, CALL_WRITE, NULL, &rep);
  free(params);
  if (r == GZ_CHAIN_UNSUPPORTED || (r == GZ_CHAIN_OK && rep.is_error && rep.err_code == RPC_METHOD_NOT_FOUND)) {
    snprintf(out->reason, sizeof out->reason, "%s", GZ_OWNNODE_NO_PACKAGE);
    snprintf(b->st.reason, sizeof b->st.reason, "%s", GZ_OWNNODE_NO_PACKAGE);
    out->server_status = r == GZ_CHAIN_OK ? 200 : 403;
    return out->result = out->parent.result = out->child.result = GZ_CHAIN_UNSUPPORTED;
  }
  if (r != GZ_CHAIN_OK) return out->result = out->parent.result = out->child.result = r;
  out->server_status = 200;
  if (rep.is_error) {
    snprintf(out->reason, sizeof out->reason, "%s", rep.err_msg);
    keep_reason(b, &rep);
    return out->result = out->parent.result = out->child.result = GZ_CHAIN_REJECTED;
  }
  char msg[GZ_REASON_MAX];
  gz_on_pkg_side ps, cs;
  r = gz_on_parse_package(rep.result, rep.result_len, pid, pw, cid, cw, msg, &ps, &cs);
  if (r != GZ_CHAIN_OK) return out->result = out->parent.result = out->child.result = r;
  bool ok = strcmp(msg, "success") == 0 && ps.listed && ps.ok && cs.listed && cs.ok;
  gz_chain_result pair = ok ? GZ_CHAIN_OK : GZ_CHAIN_REJECTED;
  side_result(&out->parent, &ps, pid, pair);
  side_result(&out->child, &cs, cid, pair);
  if (!ok) snprintf(out->reason, sizeof out->reason, "%s", msg);
  return out->result = pair;
}

static int fee_cmp(const void *x, const void *y) {
  const gz_fee_estimate *a = x, *c = y;
  return a->target < c->target ? -1 : a->target > c->target;
}

static gz_chain_result op_fee_estimates(void *ctx, gz_fee_estimates *out) {
  on_backend *b = ctx;
  gz_chain_result r = ready(b);
  if (r != GZ_CHAIN_OK) return r;
  static const uint32_t targets[] = GZ_OWNNODE_FEE_TARGETS;
  gz_fee_estimates f;
  memset(&f, 0, sizeof f);
  for (size_t i = 0; i < sizeof targets / sizeof targets[0]; i++) {
    char p[32];
    snprintf(p, sizeof p, "[%u]", (unsigned)targets[i]);
    gz_on_reply rep;
    r = rpc(b, "estimatesmartfee", p, 4096, b->cfg.timeout_ms, CALL_READ, NULL, &rep);
    if (r != GZ_CHAIN_OK) return r;
    if (rep.is_error) return GZ_CHAIN_MALFORMED;
    bool has;
    uint64_t rate;
    uint32_t blocks;
    r = gz_on_parse_fee(rep.result, rep.result_len, &has, &rate, &blocks);
    if (r != GZ_CHAIN_OK) return r;
    if (!has) continue;
    bool dup = false;
    for (size_t k = 0; k < f.count; k++)
      if (f.entries[k].target == blocks) {
        dup = true;
        if (rate < f.entries[k].sat_per_kvb) f.entries[k].sat_per_kvb = rate;
      }
    if (dup) continue;
    f.entries[f.count].target = (uint16_t)blocks;
    f.entries[f.count].sat_per_kvb = rate;
    f.count++;
  }
  qsort(f.entries, f.count, sizeof f.entries[0], fee_cmp);
  *out = f;
  return GZ_CHAIN_OK;
}

static gz_chain_result op_mempool_min(void *ctx, uint64_t *sat_per_kvb) {
  on_backend *b = ctx;
  gz_chain_result r = ready(b);
  if (r != GZ_CHAIN_OK) return r;
  gz_on_reply rep;
  r = rpc(b, "getmempoolinfo", "[]", 8192, b->cfg.timeout_ms, CALL_READ, NULL, &rep);
  if (r != GZ_CHAIN_OK) return r;
  if (rep.is_error) return GZ_CHAIN_MALFORMED;
  return gz_on_parse_mempoolinfo(rep.result, rep.result_len, sat_per_kvb);
}

static bool op_describe(void *ctx, gz_chain_info *out) {
  on_backend *b = ctx;
  if (b->unix_path[0] != '\0') {
    snprintf(out->endpoint, sizeof out->endpoint, "unix:%s", b->unix_path);
    snprintf(out->host, sizeof out->host, "localhost");
  } else {
    snprintf(out->endpoint, sizeof out->endpoint, "%s://%s:%u/", b->cfg.tls ? "https" : "http",
             b->host, (unsigned)b->target.port);
    snprintf(out->host, sizeof out->host, "%s", b->host);
  }
  snprintf(out->operator_id, sizeof out->operator_id, "%s", b->operator_id);
  return true;
}

static void op_by_turns(void *ctx, const gz_chain_turns *t) {
  on_backend *b = ctx;
  b->one_try = t != NULL;
  if (t != NULL) b->turns = *t;
}

static void op_destroy(void *ctx) {
  on_backend *b = ctx;
  if (b == NULL) return;
  for (uint32_t i = 0; i < b->cfg.block_cache; i++)
    if (b->cache[i].used) gz_on_block_free(&b->cache[i].b);
  free(b->cache);
  for (size_t k = 0; k < b->mp_n; k++) gz_on_block_free(&b->mp[k].tx);
  free(b->mp);
  free(b->buf);
  OPENSSL_cleanse(b, sizeof *b);
  free(b);
}

static const gz_chain_ops ownnode_ops = {
    .tip = op_tip,
    .block_hash = op_block_hash,
    .block_header = op_block_header,
    .block_summary = op_block_summary,
    .tx_status = op_tx_status,
    .script_outputs = op_script_outputs,
    .outspend = op_outspend,
    .raw_tx = op_raw_tx,
    .merkle_proof = op_merkle_proof,
    .broadcast = op_broadcast,
    .fee_estimates = op_fee_estimates,
    .broadcast_package = op_broadcast_package,
    .script_history = op_script_history,
    .mempool_min = op_mempool_min,
    .describe = op_describe,
    .by_turns = op_by_turns,
    .destroy = op_destroy,
};

/* ---- creation --------------------------------------------------------------------------- */

void gz_ownnode_config_default(gz_ownnode_config *cfg) {
  if (cfg == NULL) return;
  memset(cfg, 0, sizeof *cfg);
  cfg->timeout_ms = 30000;
  cfg->scan_timeout_ms = 300000;
  cfg->max_attempts = 3;
  cfg->backoff_ms = 500;
  cfg->max_scan_blocks = 4320;
  cfg->block_cache = 32;
  cfg->max_mempool_txs = 1000;
  cfg->max_fee_rate_sat_per_kvb = 1000000; /* 1000 sat/vB */
}

static bool copy_str(char *dst, size_t cap, const char *src) {
  size_t n = strnlen(src, cap);
  if (n == 0 || n >= cap) return false;
  memcpy(dst, src, n);
  dst[n] = '\0';
  return true;
}

gz_chain_result gz_ownnode_create(const gz_ownnode_config *cfg, const gz_rpc_transport *rpc_t,
                                  gz_chain *out) {
  if (out != NULL) memset(out, 0, sizeof *out);
  if (cfg == NULL || rpc_t == NULL || out == NULL || rpc_t->post == NULL || rpc_t->now_ms == NULL ||
      rpc_t->sleep_ms == NULL)
    return GZ_CHAIN_INVALID_ARG;
  /* The main network is refused here as at connection. */
  if (!gz_network_valid(cfg->network) || cfg->network == GZ_NET_MAINNET) return GZ_CHAIN_INVALID_ARG;
  if (cfg->timeout_ms == 0 || cfg->scan_timeout_ms == 0 || cfg->max_attempts == 0 ||
      cfg->max_attempts > ON_RPC_ATTEMPTS_MAX || cfg->max_scan_blocks == 0 ||
      cfg->max_scan_blocks > GZ_OWNNODE_MAX_SCAN || cfg->block_cache == 0 || cfg->block_cache > 1024 ||
      cfg->max_mempool_txs > GZ_OWNNODE_MAX_ITEMS || cfg->max_fee_rate_sat_per_kvb == 0 ||
      cfg->max_fee_rate_sat_per_kvb > GZ_FEE_MAX_SAT_PER_KVB || cfg->history_floor > GZ_MAX_HEIGHT)
    return GZ_CHAIN_INVALID_ARG;
  on_backend *b = calloc(1, sizeof *b);
  if (b == NULL) return GZ_CHAIN_NO_MEMORY;
  b->cfg = *cfg;
  b->rpc = *rpc_t;
  bool ok = true;
  if (cfg->unix_path != NULL) {
    ok = cfg->host == NULL && !cfg->tls && cfg->port == 0 && cfg->unix_path[0] == '/' &&
         copy_str(b->unix_path, sizeof b->unix_path, cfg->unix_path);
    snprintf(b->host, sizeof b->host, "localhost");
  } else {
    const char *h = cfg->host != NULL ? cfg->host : "127.0.0.1";
    ok = gz_host_normalise(h, strlen(h), b->host) &&
         (gz_host_is_loopback(b->host) || cfg->allow_remote);
  }
  /* Exactly one credential form. */
  bool cookie = cfg->cookie_path != NULL;
  bool pass = cfg->rpc_user != NULL || cfg->rpc_password != NULL;
  if (ok) ok = cookie != pass;
  if (ok && cookie) ok = copy_str(b->cookie_path, sizeof b->cookie_path, cfg->cookie_path);
  if (ok && cookie) {
    b->read_cookie = cfg->read_cookie;
    b->read_cookie_ctx = cfg->read_cookie_ctx;
  } else if (cfg->read_cookie != NULL) {
    ok = false; /* a cookie reader without a cookie */
  }
  if (ok && pass)
    ok = cfg->rpc_user != NULL && cfg->rpc_password != NULL && printable(cfg->rpc_user, 256) &&
         strchr(cfg->rpc_user, ':') == NULL && printable(cfg->rpc_password, 256) &&
         copy_str(b->user, sizeof b->user, cfg->rpc_user) &&
         copy_str(b->password, sizeof b->password, cfg->rpc_password);
  if (ok) {
    if (cfg->operator_id != NULL)
      ok = gz_operator_name_valid(cfg->operator_id) &&
           copy_str(b->operator_id, sizeof b->operator_id, cfg->operator_id);
    else
      ok = gz_operator_from_host(b->host, b->operator_id);
  }
  if (!ok) {
    OPENSSL_cleanse(b, sizeof *b);
    free(b);
    return GZ_CHAIN_INVALID_ARG;
  }
  /* The configuration keeps no pointer into the caller's strings. */
  b->cfg.host = b->cfg.unix_path = b->cfg.cookie_path = b->cfg.rpc_user = b->cfg.rpc_password =
      b->cfg.operator_id = NULL;
  b->target.host = b->unix_path[0] != '\0' ? NULL : b->host;
  b->target.port = cfg->port != 0 ? cfg->port : default_port(cfg->network);
  b->target.tls = cfg->tls;
  b->target.unix_path = b->unix_path[0] != '\0' ? b->unix_path : NULL;
  if (b->target.unix_path != NULL) b->target.port = 0;
  b->buf = malloc(GZ_OWNNODE_MAX_REPLY_BYTES);
  b->cache = calloc(cfg->block_cache, sizeof *b->cache);
  if (b->buf == NULL || b->cache == NULL) {
    free(b->buf);
    free(b->cache);
    OPENSSL_cleanse(b, sizeof *b);
    free(b);
    return GZ_CHAIN_NO_MEMORY;
  }
  out->ctx = b;
  out->ops = &ownnode_ops;
  return GZ_CHAIN_OK;
}

bool gz_ownnode_get_state(const gz_chain *c, gz_ownnode_state *out) {
  if (c == NULL || out == NULL || c->ops != &ownnode_ops || c->ctx == NULL) return false;
  const on_backend *b = c->ctx;
  *out = b->st;
  return true;
}

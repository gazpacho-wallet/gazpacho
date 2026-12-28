/*
 * The watch engine. See watch.h, chain_watch.h and docs/notes/chain-port.md
 * sections 16 to 21.
 *
 * Three things are kept:
 *  - a chain of block hashes, each taken from a header that met its proof of
 *    work and named the one before it, without a gap from the first header
 *    checked to the tip. Confirmations are counted along this chain and
 *    nowhere else, so a server cannot add depth by claiming a tip: a tip far
 *    ahead is followed header by header over several passes, and a block
 *    below the hashes held is linked to them header by header before its
 *    depth counts;
 *  - the watches, each with the last state told to the caller, so that an
 *    event is sent only when that state changes;
 *  - the broadcasts that have no final outcome yet.
 */
#include "watch.h"

#include <stdlib.h>
#include <string.h>

#define KIND_TX 1
#define KIND_OUTPOINT 2

#define ST_NONE 0      /* not seen; outpoint: not spent */
#define ST_MEMPOOL 1   /* seen unconfirmed; outpoint: spent by an unconfirmed transaction */
#define ST_CONFIRMED 2 /* in a block of the checked chain */

/* "Not yet": the answer names a block above the checked headers. Not a
 * failure of the servers; the watch is looked at again after a short wait. */
#define R_LATER ((gz_chain_result)1000)
/* A confirmation more than max_link below the tip: only ever deeper, so no
 * pass will answer it. Told as GZ_CHAIN_TOO_LARGE outside this file. */
#define R_TOO_DEEP ((gz_chain_result)1001)
/* Proofs kept: "this transaction is in this block" stays true, and the
 * block is checked against the headers at every use. */
#define PROVED_KEPT 16u
/* The short wait. */
#define SETTLE_MS 1000u
/* A 429 to a broadcast is one seventh of an attempt: one attempt of a backend
 * that waits the throttle out itself is seven requests (esplora.c). */
#define THROTTLES_PER_ATTEMPT 7u
/* The longest wait gz_watch_wait_ms reports. */
#define WAIT_MAX_MS 3600000u

typedef struct watch {
  bool used;
  uint8_t kind;
  uint8_t txid[GZ_HASH_LEN]; /* the watched transaction, or the outpoint's */
  uint32_t vout;
  uint32_t depth;
  /* not before: nothing naming txid is sent while held */
  bool held;
  bool release_set;
  uint64_t release_at;
  bool fresh;   /* set, set again or released: ask now */
  bool recheck; /* a reorganisation may have undone what is recorded: ask now */
  uint8_t state;
  /* the transaction whose confirmation is followed: the watched one, or the
   * outpoint's spender */
  uint8_t subject[GZ_HASH_LEN];
  uint32_t vin;
  uint32_t height;
  uint8_t block[GZ_HASH_LEN];
  /* The block of the confirmation was found on the checked chain, and that
   * chain has only grown since by linked headers, so its count is the
   * distance to the checked tip even once the block is below the hashes
   * held. Cleared by anything that may have undone it. */
  bool linked;
  uint32_t reported; /* confirmations in the last report of this confirmation; 0: none */
  bool replaced;     /* the next spend report names a different spender */
  bool undone;       /* the next spend report follows a confirmed spender that left the chain */
  bool failed;       /* told GZ_CHAINW_WATCH_FAILED: not asked again until set again */
  uint32_t deferred; /* passes in a row with its answer put off */
  bool pending_told; /* told GZ_CHAINW_WATCH_PENDING since its last answer */
  bool first;        /* GZ_CHAINW_FIRST */
  bool due;          /* fair: not answered yet since the last look at the tip */
  bool put_off;      /* fair: its answer waits for a header; not before the next look at the tip */
  uint32_t asked, tried; /* fair: the round it was last asked in; the same, with no server resting */
  uint64_t order;    /* fair: the number of its last question in a pass; 0: none yet */
  uint64_t asked_at; /* fair: when every server was last asked, or it was last looked at; 0: never */
  uint32_t tag;      /* the tag of its latest setting (gz_chainw_watch_*_tagged); 0 none */
  /* The verified one-source spenders told (GZ_CHAINW_SPEND_ONE_SOURCE) and still reported; never stored */
  uint8_t n_lone;
  uint8_t lone[GZ_OUTSPEND_SEEN_MAX][GZ_HASH_LEN];
  uint64_t lone_at[GZ_OUTSPEND_SEEN_MAX]; /* when each was last told */
} watch;

typedef struct bjob {
  bool used;
  uint64_t id;
  uint8_t *parent; /* NULL: a single transaction */
  size_t parent_len;
  uint8_t *tx;
  size_t len;
  uint8_t txid[GZ_HASH_LEN];
  uint8_t parent_txid[GZ_HASH_LEN];
  uint32_t attempts;
  uint64_t next_at;
  int last; /* outcome of the last event sent; 0: none */
  uint32_t throttles;
  bool known, again; /* fair: whether it was sent before is known; it was */
} bjob;

/* A broadcast told final that some servers have not had yet. */
typedef struct debt {
  uint8_t *parent, *tx;
  size_t parent_len, len;
  uint8_t txid[GZ_HASH_LEN];
  uint32_t servers, tries;
  bool first; /* never sent before: given before those sent again */
} debt;

struct gz_watch {
  gz_watch_config cfg;
  watch *w;
  size_t n_watches;
  bjob jobs[GZ_CHAINW_MAX_BROADCASTS];
  size_t n_jobs;
  /* the checked header chain: hash[i] is the block at height hbase + i. It
   * holds header_window hashes, more while a confirmation further down is
   * being linked to it, never more than max_link. */
  uint8_t (*hash)[GZ_HASH_LEN];
  uint32_t hn, hbase, hcap;
  uint8_t base_prev[GZ_HASH_LEN]; /* what the block at hbase names as its parent */
  uint8_t *incoming;              /* max_catchup headers, before they are accepted */
  uint32_t kept;                  /* fair: those of a run cut short, checked already, that the next goes on from */
  bool catching_up;  /* the servers are further ahead than one pass follows */
  bool descending;   /* a confirmation below the hashes held is being linked */
  uint32_t link_left; /* with link_step: headers this pass may still fetch down */
  bool link_waits;    /* with link_step: the watch just asked waits for a link */
  size_t next_watch; /* where the next pass starts, after one that ended early */
  bool network_ok;
  bool tell_tip;
  bool tip_synced_told; /* GZ_CHAINW_TIP_SYNCED told for the tip last told */
  uint64_t next_sync;  /* when the tip is next due */
  uint64_t hold_until; /* nothing is asked before this, after a failed pass */
  uint32_t failures;   /* failed passes in a row */
  gz_chain_result sources;
  /* over servers with a back-off each (gz_multi_set_fair) */
  bool nested;         /* inside a run of header questions: the turn goes on */
  bool looking;
  bool look_all;       /* the next look asks every first watch, however lately asked */
  uint64_t next_look;
  bool in_pass;        /* a pass that made progress waits for a server: go on without a new tip */
  uint32_t round;
  uint64_t asks;       /* the questions of all fair passes, counted */
  debt owed[GZ_CHAINW_MAX_OWED];
  size_t n_owed, at_owed;
  uint8_t sent[GZ_CHAINW_MAX_OWED][GZ_HASH_LEN]; /* the transactions last sent for the first time */
  size_t n_sent, sent_next;
  bool owed_last;      /* the last turn with no server resting went to a debt: the next goes to the tip or a watch */
  uint8_t *txbuf; /* GZ_TX_CONSENSUS_MAX_BYTES, made on first use */
  gz_confirmation conf;
  struct {
    bool used;
    uint8_t subject[GZ_HASH_LEN];
    uint8_t block[GZ_HASH_LEN];
    uint32_t height;
  } proved[PROVED_KEPT];
  unsigned proved_next;
};

const char *gz_chainw_kind_name(gz_chainw_kind k) {
  switch (k) {
    case GZ_CHAINW_TIP: return "tip";
    case GZ_CHAINW_TX_CONFIRMED: return "tx-confirmed";
    case GZ_CHAINW_TX_UNCONFIRMED: return "tx-unconfirmed";
    case GZ_CHAINW_OUTPOINT_SPENT: return "outpoint-spent";
    case GZ_CHAINW_BROADCAST: return "broadcast";
    case GZ_CHAINW_SOURCES: return "sources";
    case GZ_CHAINW_TX_MEMPOOL: return "tx-mempool";
    case GZ_CHAINW_TX_EVICTED: return "tx-evicted";
    case GZ_CHAINW_OUTPOINT_UNSPENT: return "outpoint-unspent";
    case GZ_CHAINW_REORG: return "reorg";
    case GZ_CHAINW_SYNCED: return "synced";
    case GZ_CHAINW_TIP_SYNCED: return "tip-synced";
    case GZ_CHAINW_WATCH_FAILED: return "watch-failed";
    case GZ_CHAINW_WATCH_PENDING: return "watch-pending";
    case GZ_CHAINW_COIN: return "coin";
    case GZ_CHAINW_SPEND_ONE_SOURCE: return "spend-one-source";
  }
  return "unknown";
}

const char *gz_chainw_outcome_name(gz_chainw_outcome o) {
  switch (o) {
    case GZ_CHAINW_ACCEPTED: return "accepted";
    case GZ_CHAINW_ALREADY_KNOWN: return "already-known";
    case GZ_CHAINW_REJECTED: return "rejected";
    case GZ_CHAINW_UNREACHABLE: return "unreachable";
    case GZ_CHAINW_NO_PACKAGE_RELAY: return "no-package-relay";
  }
  return "unknown";
}

/* ---- small helpers ------------------------------------------------------- */

static bool hash_eq(const uint8_t *a, const uint8_t *b) { return memcmp(a, b, GZ_HASH_LEN) == 0; }
static uint64_t now_ms(const gz_watch *e) { return e->cfg.now_ms(e->cfg.clock_ctx); }
static bool stopped(const gz_watch *e) {
  return e->cfg.stop != NULL && e->cfg.stop(e->cfg.stop_ctx);
}
static void emit(gz_watch *e, const gz_chainw_event *ev) { e->cfg.emit(e->cfg.emit_ctx, ev); }
static void between(gz_watch *e);
static void run_due(gz_watch *e);
static void look(gz_watch *e);
/* The header chain is read over many questions: the first watches, and what
 * the loop queued meanwhile, do not wait for its end. */
static void breathe(gz_watch *e);

/* ---- servers with a back-off each (chain_multi.h, gz_multi_set_fair) ------ */

static bool fair(const gz_watch *e) { return gz_multi_is_fair(e->cfg.chain); }
/* A question of a pass goes to the watch asked longest ago: one order for every kind of pass. */
static void asked(gz_watch *e, watch *w) {
  w->asked = e->round;
  w->order = ++e->asks;
}
/* A new question: which servers rest through it. */
static uint32_t turn(gz_watch *e) { return e->nested ? 0 : gz_multi_turn(e->cfg.chain); }
/* No server can be asked now. */
static bool all_rest(const gz_watch *e) { return gz_multi_free_at(e->cfg.chain, UINT32_MAX, false) > now_ms(e); }
/* fair: the watch still needs its answer for the tip last looked at. */
static bool wants(const watch *w) {
  return w->used && !w->held && !w->failed && !w->put_off && w->due &&
         (w->fresh || w->recheck || w->state != ST_CONFIRMED || w->linked);
}

static uint32_t top_height(const gz_watch *e) { return e->hbase + e->hn - 1; }
static const uint8_t *hash_at(const gz_watch *e, uint32_t height) {
  return e->hash[height - e->hbase];
}

bool gz_watch_config_valid(const gz_watch_config *cfg) {
  if (cfg == NULL || cfg->chain == NULL || cfg->chain->ops == NULL || cfg->now_ms == NULL ||
      cfg->emit == NULL)
    return false;
  /* signet and the testnets only: this engine never runs on mainnet */
  if (!gz_network_is_test(cfg->network)) return false;
  if (cfg->tip_poll_ms == 0 || cfg->retry_ms == 0 || cfg->retry_max_ms < cfg->retry_ms) return false;
  if (cfg->burial_depth == 0 || cfg->burial_depth > GZ_CHAINW_MAX_DEPTH) return false;
  if (cfg->max_watches == 0 || cfg->max_watches > GZ_CHAINW_WATCHES_LIMIT) return false;
  if (cfg->broadcast_attempts == 0 || cfg->broadcast_backoff_ms == 0 ||
      cfg->broadcast_backoff_max_ms < cfg->broadcast_backoff_ms)
    return false;
  if (cfg->header_window < 4 || cfg->header_window > 100000) return false;
  if (cfg->max_catchup == 0 || cfg->max_catchup > cfg->header_window) return false;
  if (cfg->max_link < cfg->header_window || cfg->max_link > 10000000) return false;
  if (cfg->link_step > cfg->max_catchup || (cfg->link_step != 0 && !cfg->report_synced)) return false;
  return true;
}

gz_watch *gz_watch_new(const gz_watch_config *cfg) {
  if (!gz_watch_config_valid(cfg)) return NULL;
  gz_watch *e = calloc(1, sizeof *e);
  if (e == NULL) return NULL;
  e->cfg = *cfg;
  e->w = calloc(cfg->max_watches, sizeof *e->w);
  e->hcap = cfg->header_window;
  e->hash = calloc(e->hcap, GZ_HASH_LEN);
  e->incoming = calloc(cfg->max_catchup, GZ_HEADER_LEN);
  if (e->w == NULL || e->hash == NULL || e->incoming == NULL) {
    gz_watch_free(e);
    return NULL;
  }
  e->sources = GZ_CHAIN_OK;
  e->tell_tip = true;
  return e;
}

static void debt_free(gz_watch *e, size_t i) {
  free(e->owed[i].parent);
  free(e->owed[i].tx);
  e->owed[i] = e->owed[--e->n_owed];
}

static void job_free(gz_watch *e, bjob *j) {
  free(j->parent);
  free(j->tx);
  memset(j, 0, sizeof *j);
  e->n_jobs--;
}

void gz_watch_free(gz_watch *e) {
  if (e == NULL) return;
  for (size_t i = 0; i < GZ_CHAINW_MAX_BROADCASTS; i++) {
    if (e->jobs[i].used) job_free(e, &e->jobs[i]);
  }
  while (e->n_owed > 0) debt_free(e, 0);
  free(e->w);
  free(e->hash);
  free(e->incoming);
  free(e->txbuf);
  free(e);
}

size_t gz_watch_count(const gz_watch *e) { return e->n_watches; }
size_t gz_watch_broadcasts(const gz_watch *e) { return e->n_jobs; }

bool gz_watch_tip(const gz_watch *e, gz_chain_tip *out) {
  if (e->hn == 0) return false;
  out->height = top_height(e);
  memcpy(out->hash, hash_at(e, out->height), GZ_HASH_LEN);
  return true;
}

/* ---- the watch set ------------------------------------------------------- */

static watch *find(gz_watch *e, uint8_t kind, const uint8_t txid[GZ_HASH_LEN], uint32_t vout) {
  for (size_t i = 0; i < e->cfg.max_watches; i++) {
    watch *w = &e->w[i];
    if (w->used && w->kind == kind && w->vout == vout && hash_eq(w->txid, txid)) return w;
  }
  return NULL;
}

static int set_watch(gz_watch *e, uint8_t kind, const uint8_t txid[GZ_HASH_LEN], uint32_t vout,
                     uint32_t depth, unsigned flags) {
  if (e == NULL || txid == NULL || depth > GZ_CHAINW_MAX_DEPTH ||
      (flags & ~(GZ_CHAINW_NOT_BEFORE | GZ_CHAINW_FIRST)) != 0)
    return GZ_CHAINW_INVALID;
  if (depth == 0) depth = e->cfg.burial_depth;
  watch *w = find(e, kind, txid, vout);
  /* once released, always released: the servers have been asked already */
  bool was_released = w != NULL && !w->held;
  bool first = (flags & GZ_CHAINW_FIRST) != 0 || (w != NULL && w->first);
  if (w == NULL) {
    if (e->n_watches == e->cfg.max_watches) return GZ_CHAINW_FULL;
    for (size_t i = 0; i < e->cfg.max_watches && w == NULL; i++) {
      if (!e->w[i].used) w = &e->w[i];
    }
    e->n_watches++;
  }
  /* set again: start from nothing, so that the state found is told again */
  memset(w, 0, sizeof *w);
  w->used = true;
  w->kind = kind;
  memcpy(w->txid, txid, GZ_HASH_LEN);
  w->vout = vout;
  w->depth = depth;
  w->held = (flags & GZ_CHAINW_NOT_BEFORE) != 0 && !was_released;
  w->fresh = true;
  w->due = true;
  w->first = first && kind == KIND_OUTPOINT;
  if (w->first) e->next_look = 0;
  return GZ_CHAINW_OK;
}

int gz_watch_tx(gz_watch *e, const uint8_t txid[GZ_HASH_LEN], uint32_t depth, unsigned flags) {
  return set_watch(e, KIND_TX, txid, 0, depth, flags);
}

int gz_watch_outpoint(gz_watch *e, const uint8_t txid[GZ_HASH_LEN], uint32_t vout, uint32_t depth,
                      unsigned flags) {
  return set_watch(e, KIND_OUTPOINT, txid, vout, depth, flags);
}

static void drop(gz_watch *e, uint8_t kind, const uint8_t txid[GZ_HASH_LEN], uint32_t vout) {
  watch *w = e != NULL && txid != NULL ? find(e, kind, txid, vout) : NULL;
  if (w == NULL) return;
  memset(w, 0, sizeof *w);
  e->n_watches--;
}

void gz_watch_tag(gz_watch *e, bool tx, const uint8_t txid[GZ_HASH_LEN], uint32_t vout, uint32_t tag) {
  watch *w = e != NULL && txid != NULL ? find(e, tx ? KIND_TX : KIND_OUTPOINT, txid, tx ? 0 : vout) : NULL;
  if (w != NULL) w->tag = tag;
}

void gz_watch_drop_tx(gz_watch *e, const uint8_t txid[GZ_HASH_LEN]) { drop(e, KIND_TX, txid, 0); }
void gz_watch_drop_outpoint(gz_watch *e, const uint8_t txid[GZ_HASH_LEN], uint32_t vout) {
  drop(e, KIND_OUTPOINT, txid, vout);
}

void gz_watch_release(gz_watch *e, const uint8_t txid[GZ_HASH_LEN], uint32_t delay_ms) {
  if (e == NULL || txid == NULL) return;
  uint64_t at = now_ms(e) + delay_ms;
  for (size_t i = 0; i < e->cfg.max_watches; i++) {
    watch *w = &e->w[i];
    if (!w->used || !w->held || !hash_eq(w->txid, txid)) continue;
    /* an earlier release stands: a later call cannot push it back */
    if (w->release_set && w->release_at <= at) continue;
    w->release_set = true;
    w->release_at = at;
  }
}

void gz_watch_clear(gz_watch *e) {
  if (e == NULL) return;
  memset(e->w, 0, e->cfg.max_watches * sizeof *e->w);
  e->n_watches = 0;
  for (size_t i = 0; i < GZ_CHAINW_MAX_BROADCASTS; i++) {
    if (e->jobs[i].used) job_free(e, &e->jobs[i]);
  }
  while (e->n_owed > 0) debt_free(e, 0);
  e->n_sent = e->sent_next = 0;
  e->kept = 0;
  e->in_pass = false;
  e->next_look = 0;
  gz_multi_forget_turn(e->cfg.chain); /* its last question was cut short here, not by a server */
  e->sources = GZ_CHAIN_OK;
  e->tell_tip = true;
  e->next_sync = 0;
  e->next_watch = 0;
  memset(e->proved, 0, sizeof e->proved);   /* a new generation proves again from nothing */
}

/* ---- transactions -------------------------------------------------------- */

static bool rd_varint(const uint8_t *raw, size_t len, size_t *off, uint64_t *out) {
  if (*off >= len) return false;
  uint8_t first = raw[(*off)++];
  unsigned width = first < 0xfd ? 0 : first == 0xfd ? 2 : first == 0xfe ? 4 : 8;
  if (width == 0) {
    *out = first;
    return true;
  }
  if (len - *off < width) return false;
  uint64_t v = 0;
  for (unsigned i = 0; i < width; i++) v |= (uint64_t)raw[*off + i] << (8 * i);
  *off += width;
  *out = v;
  return true;
}

bool gz_watch_tx_input(const uint8_t *raw, size_t len, uint32_t vin, uint8_t txid[GZ_HASH_LEN],
                       uint32_t *vout) {
  size_t off = 4;
  uint64_t n_in = 0;
  if (raw == NULL || txid == NULL || vout == NULL || len < 6) return false;
  /* the witness marker and flag: an input count of zero cannot be a transaction */
  if (raw[4] == 0x00 && raw[5] == 0x01) off = 6;
  if (!rd_varint(raw, len, &off, &n_in) || vin >= n_in) return false;
  for (uint32_t i = 0;; i++) {
    uint64_t script_len = 0;
    if (len - off < 36) return false;
    if (i == vin) {
      memcpy(txid, raw + off, GZ_HASH_LEN);
      *vout = (uint32_t)raw[off + 32] | (uint32_t)raw[off + 33] << 8 |
              (uint32_t)raw[off + 34] << 16 | (uint32_t)raw[off + 35] << 24;
      return true;
    }
    off += 36;
    if (!rd_varint(raw, len, &off, &script_len) || script_len > len - off) return false;
    off += (size_t)script_len;
    if (len - off < 4) return false;
    off += 4;
  }
}

/* ---- the header chain ---------------------------------------------------- */

static void event_init(gz_chainw_event *ev, gz_chainw_kind kind) {
  memset(ev, 0, sizeof *ev);
  ev->kind = kind;
}

static void emit_tip(gz_watch *e) {
  gz_chainw_event ev;
  event_init(&ev, GZ_CHAINW_TIP);
  ev.height = top_height(e);
  memcpy(ev.block_hash, hash_at(e, ev.height), GZ_HASH_LEN);
  e->tell_tip = false;
  e->tip_synced_told = false;
  e->next_look = 0; /* a new block: the first watches first */
  e->look_all = true;
  emit(e, &ev);
}

static void emit_reorg(gz_watch *e, uint32_t first_changed, uint32_t disconnected) {
  gz_chainw_event ev;
  event_init(&ev, GZ_CHAINW_REORG);
  ev.height = first_changed;
  ev.disconnected = disconnected;
  ev.reorg = true;
  emit(e, &ev);
}

/* Every confirmation recorded above `height` (every one: `all`) may have
 * been undone: it is asked about again and placed on the chain again. */
static void recheck_above(gz_watch *e, uint32_t height, bool all) {
  for (size_t i = 0; i < e->cfg.max_watches; i++) {
    watch *w = &e->w[i];
    if (w->used && w->state == ST_CONFIRMED && (all || w->height > height)) {
      w->recheck = true;
      w->due = true;
      w->linked = false;
    }
  }
}

/* A header the servers say exists, checked for its proof of work. */
static gz_chain_result get_header(gz_watch *e, uint32_t height, uint8_t out[GZ_HEADER_LEN]) {
  gz_chain_result r = gz_chain_block_header(e->cfg.chain, height, out);
  /* the source no longer has it: no answer, never the chain moving (D-chainwire-2) */
  if (r == GZ_CHAIN_NEEDS_OTHER_SOURCE) return r;
  /* a block that was there a moment ago: the chain moved, ask again */
  if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_LAG;
  if (r != GZ_CHAIN_OK) return r;
  if (gz_header_check_pow(out, e->cfg.network) != GZ_POW_OK) return GZ_CHAIN_BAD_PROOF;
  return GZ_CHAIN_OK;
}

/* Room for `need` hashes; never more than max_link. */
static bool ensure_cap(gz_watch *e, uint32_t need) {
  if (need <= e->hcap) return true;
  if (need > e->cfg.max_link) return false;
  uint32_t cap = e->hcap;
  while (cap < need) cap = cap > e->cfg.max_link / 2 ? e->cfg.max_link : cap * 2;
  void *grown = realloc(e->hash, (size_t)cap * GZ_HASH_LEN);
  if (grown == NULL) return false;
  e->hash = grown;
  e->hcap = cap;
  return true;
}

/* Drops hashes from the bottom until `keep` are left. A confirmation already
 * linked keeps its count when its block is dropped. */
static void trim(gz_watch *e, uint32_t keep) {
  if (keep == 0 || e->hn <= keep) return;
  uint32_t drop = e->hn - keep;
  memcpy(e->base_prev, e->hash[drop - 1], GZ_HASH_LEN);
  memmove(e->hash, e->hash + drop, (size_t)(e->hn - drop) * GZ_HASH_LEN);
  e->hn -= drop;
  e->hbase += drop;
}

static void push_hash(gz_watch *e, const uint8_t hash[GZ_HASH_LEN]) {
  if (e->hn == e->hcap && !ensure_cap(e, e->hn + 1)) trim(e, e->hn - 1);
  memcpy(e->hash[e->hn++], hash, GZ_HASH_LEN);
}

/* Starts the chain at the tip: one header, nothing below it known. Changes
 * nothing unless it succeeds. `gone` blocks from height `from` are told as
 * replaced first. Used for the first tip, and for servers whose chain shares
 * no block with the hashes held: then all of those are told as replaced,
 * since nothing shows which were not, and every confirmation is placed on
 * the new chain again before it counts. */
static gz_chain_result chain_start(gz_watch *e, const gz_chain_tip *tip, uint32_t from,
                                   uint32_t gone) {
  uint8_t hdr[GZ_HEADER_LEN], id[GZ_HASH_LEN];
  gz_chain_result r = get_header(e, tip->height, hdr);
  if (r != GZ_CHAIN_OK) return r;
  gz_header_hash(hdr, id);
  if (!hash_eq(id, tip->hash)) return GZ_CHAIN_LAG; /* a new block in between */
  bool had_chain = e->hn != 0;
  e->hn = 1;
  e->hbase = tip->height;
  memcpy(e->hash[0], id, GZ_HASH_LEN);
  memcpy(e->base_prev, hdr + 4, GZ_HASH_LEN);
  e->catching_up = false;
  e->descending = false;
  if (gone != 0) emit_reorg(e, from, gone);
  if (had_chain) recheck_above(e, 0, true);
  emit_tip(e);
  return GZ_CHAIN_OK;
}

/*
 * Brings the header chain toward the tip of the servers. Every header added
 * names the one before it and meets its proof of work; nothing is changed
 * unless every header fetched checks out. At most max_catchup headers are
 * added in one pass: a tip further ahead is reached over several passes
 * (catching_up), so the chain never has a gap that a claim could fill. A tip
 * below ours on our own chain changes nothing.
 */
static gz_chain_result sync_headers(gz_watch *e) {
  gz_chain_tip tip;
  uint8_t id[GZ_HASH_LEN];
  gz_chain_result r;
  if (!e->network_ok) {
    r = gz_chain_check_network(e->cfg.chain, e->cfg.network);
    if (r != GZ_CHAIN_OK) return r;
    e->network_ok = true;
  }
  r = gz_chain_tip_get(e->cfg.chain, &tip);
  if (r != GZ_CHAIN_OK) return r;
  if (e->hn == 0) return chain_start(e, &tip, 0, 0);

  uint32_t top = top_height(e);
  e->catching_up = false;
  if (tip.height == top && hash_eq(tip.hash, hash_at(e, top))) return GZ_CHAIN_OK;
  /* Servers far behind what has been checked already are not believed: a
   * chain does not get shorter by more than a reorganisation can explain. */
  if (tip.height < top && top - tip.height > GZ_MULTI_LAG_MAX_BLOCKS) return GZ_CHAIN_DISAGREE;
  if (tip.height < e->hbase) {
    /* below the oldest hash held: the parent of that block is our own
     * chain, one block back; anything else replaced every hash held */
    if (tip.height + 1 == e->hbase && hash_eq(tip.hash, e->base_prev)) return GZ_CHAIN_OK;
    return chain_start(e, &tip, e->hbase, e->hn);
  }

  /* the highest block we and the servers have in common */
  uint32_t common = tip.height < top ? tip.height : top;
  if (common == tip.height) {
    memcpy(id, tip.hash, GZ_HASH_LEN);
  } else {
    breathe(e);
    r = gz_chain_block_hash(e->cfg.chain, common, id);
    if (r == GZ_CHAIN_NEEDS_OTHER_SOURCE) return r; /* no answer, never "moved" (D-chainwire-2) */
    if (r != GZ_CHAIN_OK) return r == GZ_CHAIN_NOT_FOUND ? GZ_CHAIN_LAG : r;
  }
  while (!hash_eq(id, hash_at(e, common))) {
    if (stopped(e)) return GZ_CHAIN_OK;
    /* replaced further back than the hashes held: begin again */
    if (common == e->hbase) return chain_start(e, &tip, e->hbase, e->hn);
    common--;
    breathe(e);
    r = gz_chain_block_hash(e->cfg.chain, common, id);
    if (r == GZ_CHAIN_NEEDS_OTHER_SOURCE) return r;
    if (r != GZ_CHAIN_OK) return r == GZ_CHAIN_NOT_FOUND ? GZ_CHAIN_LAG : r;
  }
  if (common == tip.height) return GZ_CHAIN_OK; /* their tip is a block we already hold */

  /* fetch and check common + 1 .. common + take before believing any of it */
  uint32_t count = tip.height - common;
  uint32_t take = count < e->cfg.max_catchup ? count : e->cfg.max_catchup;
  const uint8_t *prev = hash_at(e, common);
  uint8_t prev_id[GZ_HASH_LEN];
  uint32_t have = e->kept;
  e->kept = 0;
  for (uint32_t i = 0; i < take; i++) {
    uint8_t *hdr = e->incoming + (size_t)i * GZ_HEADER_LEN;
    if (i < have && !hash_eq(hdr + 4, prev)) have = i; /* kept, but of another chain: read again */
    if (i >= have) {
      breathe(e);
      r = get_header(e, common + 1 + i, hdr);
    }
    if (stopped(e)) return GZ_CHAIN_OK;
    if (r != GZ_CHAIN_OK) {
      /* nothing is accepted before the servers' tip is reached, but a server asked once a question fails some:
       * what was read is not read again */
      if (fair(e)) e->kept = i;
      return r;
    }
    if (!hash_eq(hdr + 4, prev)) return GZ_CHAIN_BAD_PROOF; /* does not name its parent */
    gz_header_hash(hdr, prev_id);
    prev = prev_id;
  }
  if (take == count && !hash_eq(prev, tip.hash)) return GZ_CHAIN_LAG; /* the tip moved */

  /* accept */
  if (common < top) {
    emit_reorg(e, common + 1, top - common);
    recheck_above(e, common, false);
    e->hn = common - e->hbase + 1;
  }
  for (uint32_t i = 0; i < take; i++) {
    gz_header_hash(e->incoming + (size_t)i * GZ_HEADER_LEN, id);
    push_hash(e, id);
  }
  e->catching_up = take < count;
  emit_tip(e);
  return GZ_CHAIN_OK;
}

/*
 * Is block `block` at `height` on the checked chain? A block below the
 * hashes held is first linked to them: the headers in between are fetched
 * from the top down, each the parent of the one above it, at most
 * max_catchup in one pass (R_LATER until the block is reached); with
 * link_step, at most link_left more in this pass, shared by its watches, and
 * link_waits set for the watch that waits for the link. A block more than
 * max_link below the tip is not followed (GZ_CHAIN_TOO_LARGE).
 */
static gz_chain_result place(gz_watch *e, uint32_t height, const uint8_t block[GZ_HASH_LEN]) {
  uint32_t top = top_height(e);
  if (height > top) return R_LATER;
  if (top - height + 1 > e->cfg.max_link) return R_TOO_DEEP;
  if (height < e->hbase) {
    uint32_t n = e->hbase - height;
    /* the pass's budget for links, shared (link_step): spent, nothing is fetched and the link goes on next pass */
    if (e->cfg.link_step != 0 && n > e->link_left) n = e->link_left;
    if (n > e->cfg.max_catchup) n = e->cfg.max_catchup;
    e->kept = 0;
    uint8_t (*down)[GZ_HASH_LEN] = (uint8_t (*)[GZ_HASH_LEN])(void *)e->incoming;
    uint8_t expect[GZ_HASH_LEN];
    memcpy(expect, e->base_prev, GZ_HASH_LEN);
    for (uint32_t i = 0; i < n; i++) {
      uint8_t hdr[GZ_HEADER_LEN];
      gz_chain_result r = get_header(e, e->hbase - 1 - i, hdr);
      if (stopped(e)) return R_LATER;
      if (r != GZ_CHAIN_OK) return r;
      gz_header_hash(hdr, down[i]);
      if (!hash_eq(down[i], expect)) return GZ_CHAIN_BAD_PROOF; /* not the parent above */
      memcpy(expect, hdr + 4, GZ_HASH_LEN);
    }
    if (!ensure_cap(e, e->hn + n)) return GZ_CHAIN_NO_MEMORY;
    memmove(e->hash + n, e->hash, (size_t)e->hn * GZ_HASH_LEN);
    for (uint32_t i = 0; i < n; i++) memcpy(e->hash[n - 1 - i], down[i], GZ_HASH_LEN);
    memcpy(e->base_prev, expect, GZ_HASH_LEN);
    e->hbase -= n;
    e->hn += n;
    if (e->cfg.link_step != 0) e->link_left -= n;
    if (height < e->hbase) {
      e->descending = true;
      e->link_waits = e->cfg.link_step != 0;
      return R_LATER;
    }
  }
  if (!hash_eq(hash_at(e, height), block)) return GZ_CHAIN_DISAGREE;
  return GZ_CHAIN_OK;
}

/*
 * A server says `subject` is confirmed in `block` at `height`. Believed only
 * if that block is on the checked chain and gz_chain_confirm_tx proves the
 * transaction is in it (the bytes, the header, the Merkle branch, the
 * coinbase). Its depth is then counted along the checked chain.
 */
static gz_chain_result confirm(gz_watch *e, const uint8_t subject[GZ_HASH_LEN], uint32_t height,
                               const uint8_t block[GZ_HASH_LEN]) {
  gz_chain_result r = place(e, height, block);
  if (r != GZ_CHAIN_OK) return r;
  /* proved before (a funding watched itself and as a watched input's
   * spender): the block is on the checked chain again, which is all that
   * can have changed (integration B15) */
  for (unsigned i = 0; i < PROVED_KEPT; i++)
    if (e->proved[i].used && e->proved[i].height == height && hash_eq(e->proved[i].subject, subject) &&
        hash_eq(e->proved[i].block, block))
      return GZ_CHAIN_OK;
  r = gz_chain_confirm_tx(e->cfg.chain, e->cfg.network, subject, 1, &e->conf);
  if (r != GZ_CHAIN_OK) return r;
  if (e->conf.status.state != GZ_TX_CONFIRMED || e->conf.status.height != height ||
      !hash_eq(e->conf.status.block_hash, block))
    return R_LATER; /* it moved between the two questions */
  {
    unsigned i = e->proved_next++ % PROVED_KEPT;
    e->proved[i].used = true;
    memcpy(e->proved[i].subject, subject, GZ_HASH_LEN);
    memcpy(e->proved[i].block, block, GZ_HASH_LEN);
    e->proved[i].height = height;
  }
  return GZ_CHAIN_OK;
}

/* ---- telling ------------------------------------------------------------- */

static uint32_t cut(uint32_t n, uint32_t depth) { return n < depth ? n : depth; }

static void watch_event(const watch *w, gz_chainw_event *ev, gz_chainw_kind kind) {
  event_init(ev, kind);
  if (kind == GZ_CHAINW_SYNCED || kind == GZ_CHAINW_WATCH_FAILED || kind == GZ_CHAINW_WATCH_PENDING) ev->tag = w->tag;
  if (w->kind == KIND_TX) {
    memcpy(ev->txid, w->txid, GZ_HASH_LEN);
  } else {
    memcpy(ev->outpoint_txid, w->txid, GZ_HASH_LEN);
    ev->outpoint_vout = w->vout;
    memcpy(ev->txid, w->subject, GZ_HASH_LEN);
    ev->vin = w->vin;
  }
}

/* Tells the confirmation count if, cut at the watch depth, it differs from
 * the last one told. The first report of a confirmation gives the real count. */
static void tell_count(gz_watch *e, watch *w, uint32_t n) {
  if (w->reported != 0 && cut(n, w->depth) == cut(w->reported, w->depth)) {
    return;
  }
  gz_chainw_event ev;
  watch_event(w, &ev, w->kind == KIND_TX ? GZ_CHAINW_TX_CONFIRMED : GZ_CHAINW_OUTPOINT_SPENT);
  ev.confirmations = n;
  ev.height = w->height;
  memcpy(ev.block_hash, w->block, GZ_HASH_LEN);
  ev.buried = n >= w->depth;
  ev.reorg = (w->reported != 0 && n < w->reported) || w->undone;
  ev.replaced = w->replaced;
  w->replaced = false;
  w->undone = false;
  w->reported = n;
  emit(e, &ev);
}

/* Linked confirmations only: the distance to the checked tip. */
static uint32_t count_of(const gz_watch *e, const watch *w) {
  return top_height(e) - w->height + 1;
}

static void set_none(watch *w) {
  w->state = ST_NONE;
  w->reported = 0;
  w->linked = false;
  w->replaced = false;
  w->undone = false;
}

static void set_confirmed(watch *w, uint32_t height, const uint8_t block[GZ_HASH_LEN]) {
  w->state = ST_CONFIRMED;
  w->height = height;
  memcpy(w->block, block, GZ_HASH_LEN);
  w->linked = true;
  w->reported = 0;
}

/* A confirmation already recorded, asked about again and still claimed: is
 * its block still on the checked chain? */
static gz_chain_result still_placed(gz_watch *e, watch *w) {
  if (w->linked && w->height < e->hbase) return GZ_CHAIN_OK;
  gz_chain_result r = place(e, w->height, w->block);
  if (r == GZ_CHAIN_OK) w->linked = true;
  return r;
}

/* ---- one watch ----------------------------------------------------------- */

static gz_chain_result poll_tx(gz_watch *e, watch *w, bool ask) {
  gz_chainw_event ev;
  if (!ask) {
    tell_count(e, w, count_of(e, w));
    return GZ_CHAIN_OK;
  }
  gz_tx_status st;
  gz_chain_result r = gz_chain_tx_status(e->cfg.chain, w->txid, &st);
  if (r != GZ_CHAIN_OK) return r;
  if (st.state == GZ_TX_CONFIRMED) {
    bool same = w->state == ST_CONFIRMED && w->height == st.height && hash_eq(w->block, st.block_hash);
    if (same) {
      r = still_placed(e, w);
      if (r != GZ_CHAIN_OK) return r;
    } else {
      r = confirm(e, w->txid, st.height, st.block_hash);
      if (r != GZ_CHAIN_OK) return r;
      if (w->state == ST_CONFIRMED) {
        /* confirmed in another block than the one told: that one is undone */
        watch_event(w, &ev, GZ_CHAINW_TX_UNCONFIRMED);
        ev.reorg = true;
        emit(e, &ev);
      }
      set_confirmed(w, st.height, st.block_hash);
    }
    tell_count(e, w, count_of(e, w));
    return GZ_CHAIN_OK;
  }
  /* The servers do not all say the same about the mempool: some have it. */
  bool some_have_it = st.state == GZ_TX_MEMPOOL || st.unconfirmed_differs;
  if (w->state == ST_CONFIRMED) {
    watch_event(w, &ev, GZ_CHAINW_TX_UNCONFIRMED);
    ev.reorg = true;
    ev.in_mempool = some_have_it;
    set_none(w);
    w->state = some_have_it ? ST_MEMPOOL : ST_NONE;
    emit(e, &ev);
  } else if (st.unconfirmed_differs) {
    /* neither "seen" nor "gone" until the servers agree */
  } else if (st.state == GZ_TX_MEMPOOL && w->state == ST_NONE) {
    w->state = ST_MEMPOOL;
    watch_event(w, &ev, GZ_CHAINW_TX_MEMPOOL);
    emit(e, &ev);
  } else if (st.state == GZ_TX_UNKNOWN && w->state == ST_MEMPOOL) {
    w->state = ST_NONE;
    watch_event(w, &ev, GZ_CHAINW_TX_EVICTED);
    emit(e, &ev);
  }
  return GZ_CHAIN_OK;
}

/* The spender a server names must really spend the outpoint: its bytes are
 * fetched (and hash to its txid) and its input is read. */
static gz_chain_result check_spender(gz_watch *e, const watch *w, const gz_outspend *sp) {
  uint8_t prev[GZ_HASH_LEN];
  uint32_t vout = 0;
  size_t len = 0;
  if (e->txbuf == NULL) {
    e->txbuf = malloc(GZ_TX_CONSENSUS_MAX_BYTES);   /* any spender a block can hold (P-2) */
    if (e->txbuf == NULL) return GZ_CHAIN_NO_MEMORY;
  }
  gz_chain_result r = gz_chain_raw_tx(e->cfg.chain, sp->spender_txid, e->txbuf, GZ_TX_CONSENSUS_MAX_BYTES, &len);
  /* the source no longer has the spender's bytes: no answer, never "already gone" (D-chainwire-2) */
  if (r == GZ_CHAIN_NEEDS_OTHER_SOURCE) return r;
  if (r == GZ_CHAIN_NOT_FOUND) return R_LATER; /* named and already gone */
  if (r != GZ_CHAIN_OK) return r;
  if (!gz_watch_tx_input(e->txbuf, len, sp->spender_vin, prev, &vout) ||
      !hash_eq(prev, w->txid) || vout != w->vout)
    return GZ_CHAIN_BAD_PROOF;
  return GZ_CHAIN_OK;
}

/* Verified spends from one source (chain_multi.h, fix round 3, D-chainwire-17): the answer did not settle the
 * spend, but servers named spenders whose signatures were verified against the watched output. Each distinct one
 * not told yet is told once as GZ_CHAINW_SPEND_ONE_SOURCE, whatever the watch holds (a liar's spender, or one told
 * earlier, never hides another), and nothing the watch has told changes: no state, no depth, no "unspent". A spender
 * the sources agree on is never told this way (it is the watch's own report). One no longer reported is forgotten,
 * so that it is told again if it comes back.
 * Fix round 4 (rev415g/h finding 2): one still reported and still not agreed is told AGAIN every
 * GZ_CHAINW_ONE_SOURCE_AGAIN_MS, so that its answer (a penalty) is sent again as it is at every tip once the
 * sources agree: a first send that failed, or a rung whose lock had not passed, gets its turn while the other
 * source stays away. It ends when the sources agree (the watch's own report takes over) or the spender is no
 * longer reported. Bounded: one event per kept spender per interval, whatever the sources do. */
static void tell_seen(gz_watch *e, watch *w, gz_chain_result r, const gz_outspend *sp) {
  uint8_t keep[GZ_OUTSPEND_SEEN_MAX][GZ_HASH_LEN];
  uint64_t keep_at[GZ_OUTSPEND_SEEN_MAX] = {0};
  uint8_t n_keep = 0;
  uint64_t now = now_ms(e);
  for (uint8_t i = 0; i < w->n_lone; i++) {
    bool still = false;
    for (uint8_t k = 0; k < sp->n_seen && k < GZ_OUTSPEND_SEEN_MAX; k++)
      if (hash_eq(w->lone[i], sp->seen[k].txid)) still = true;
    if (still) {
      keep_at[n_keep] = w->lone_at[i];
      memcpy(keep[n_keep++], w->lone[i], GZ_HASH_LEN);
    }
  }
  memcpy(w->lone, keep, sizeof keep);
  memcpy(w->lone_at, keep_at, sizeof keep_at);
  w->n_lone = n_keep;
  if (r == GZ_CHAIN_OK && sp->spent) return; /* settled: the watch's own report */
  for (uint8_t k = 0; k < sp->n_seen && k < GZ_OUTSPEND_SEEN_MAX; k++) {
    gz_chainw_event ev;
    uint8_t at = w->n_lone;
    if (w->state != ST_NONE && hash_eq(w->subject, sp->seen[k].txid)) continue; /* the watch's own report */
    for (uint8_t i = 0; i < w->n_lone && at == w->n_lone; i++)
      if (hash_eq(w->lone[i], sp->seen[k].txid)) at = i;
    if (at < w->n_lone) {
      if (now - w->lone_at[at] < GZ_CHAINW_ONE_SOURCE_AGAIN_MS) continue; /* told, and not yet due again */
    } else {
      if (w->n_lone >= GZ_OUTSPEND_SEEN_MAX) continue;
      memcpy(w->lone[w->n_lone++], sp->seen[k].txid, GZ_HASH_LEN);
    }
    w->lone_at[at] = now;
    event_init(&ev, GZ_CHAINW_SPEND_ONE_SOURCE);
    memcpy(ev.outpoint_txid, w->txid, GZ_HASH_LEN);
    ev.outpoint_vout = w->vout;
    memcpy(ev.txid, sp->seen[k].txid, GZ_HASH_LEN);
    ev.vin = sp->seen[k].vin;
    emit(e, &ev);
  }
}

/* Asks who spends the outpoint, and tells every spender that verifies, one
 * the servers agree on too (tell_seen leaves out the watch's own report). */
static void ask_evidence(gz_watch *e, watch *w) {
  gz_outspend sp;
  memset(&sp, 0, sizeof sp);
  w->asked_at = now_ms(e);
  (void)gz_multi_outspend_evidence(e->cfg.chain, w->txid, w->vout, &sp);
  if (!stopped(e)) tell_seen(e, w, GZ_CHAIN_NO_QUORUM, &sp);
}

/* The first watches (GZ_CHAINW_FIRST), each asked at least every
 * GZ_CHAINW_LOOK_MS whatever the worker is in the middle of. It touches
 * neither the header chain nor what a watch has told. */
static bool looks(const watch *w) {
  return w->used && w->first && !w->held && !w->failed && w->state != ST_CONFIRMED;
}

static void look(gz_watch *e) {
  uint64_t now = now_ms(e), next = now + GZ_CHAINW_LOOK_MS;
  uint32_t slow = 0;
  bool all = e->look_all;
  if (!fair(e) || e->looking || now < e->next_look) return;
  if (all_rest(e)) return; /* the next question that can be asked is preceded by this look again */
  e->looking = true;
  e->look_all = false;
  for (size_t i = 0; i < e->cfg.max_watches; i++) {
    watch *w = &e->w[i];
    if (!looks(w)) continue;
    if (all || w->asked_at == 0 || now_ms(e) - w->asked_at >= GZ_CHAINW_LOOK_MS) {
      ask_evidence(e, w);
      if (stopped(e)) break;
      const gz_multi_report *rep = gz_multi_last_report(e->cfg.chain);
      if (rep != NULL) slow |= rep->slow;
    }
    if (w->asked_at + GZ_CHAINW_LOOK_MS < next) next = w->asked_at + GZ_CHAINW_LOOK_MS;
  }
  /* a server that was slow, and rested, may be the honest one: once more when it is back */
  if (slow != 0) {
    uint64_t back = gz_multi_free_at(e->cfg.chain, slow, true);
    e->look_all = true;
    if (back < next) next = back;
  }
  e->next_look = next;
  e->looking = false;
}

static void breathe(gz_watch *e) {
  if (!fair(e) || stopped(e)) return;
  e->nested = true;
  look(e);
  between(e);
  run_due(e);
  e->nested = false;
}

/* The headers could not be read (no quorum, waiting, a disagreement): no depth and no tip can be told, but a spend
 * of a watched output is still asked about, so that a verified spend from one server is never held back by
 * the waiting state (fix round 2, High B); one they agree on is told the same way, since no tip means no report of
 * the watch's own. Watches held back (not before a broadcast) are never asked. False: every server rests, and the
 * next pass goes on from here. */
static bool evidence_pass(gz_watch *e) {
  for (e->round++;;) {
    watch *w = NULL;
    for (size_t i = 0; i < e->cfg.max_watches; i++) {
      watch *x = &e->w[i];
      /* a spend the sources agreed confirmed is settled: nothing to ask one source about */
      if (!x->used || x->held || x->failed || x->kind == KIND_TX || x->state == ST_CONFIRMED || x->asked == e->round)
        continue;
      if (w == NULL || x->order < w->order) w = x;
    }
    if (w == NULL) return true;
    (void)turn(e);
    if (all_rest(e)) return false;
    asked(e, w);
    ask_evidence(e, w);
    if (stopped(e)) return true;
    look(e);
    between(e);
    run_due(e);
    if (stopped(e)) return true;
  }
}

static gz_chain_result poll_outpoint_1(gz_watch *e, watch *w, bool ask, bool *untold) {
  gz_chainw_event ev;
  if (!ask) {
    tell_count(e, w, count_of(e, w));
    return GZ_CHAIN_OK;
  }
  gz_outspend sp;
  memset(&sp, 0, sizeof sp);
  gz_chain_result r = gz_chain_outspend(e->cfg.chain, w->txid, w->vout, &sp);
  /* one the servers agree on is the watch's own report, below, once it is settled */
  if (r != GZ_CHAIN_OK || !sp.spent) tell_seen(e, w, r, &sp);
  if (r != GZ_CHAIN_OK) return r;
  if (!sp.spent) {
    /* servers that differ about an unconfirmed spend settle nothing, unless
     * what was told was a confirmed spend, which is gone either way */
    if (sp.unconfirmed_differs && w->state != ST_CONFIRMED) return GZ_CHAIN_OK;
    if (w->state != ST_NONE) {
      watch_event(w, &ev, GZ_CHAINW_OUTPOINT_UNSPENT);
      ev.reorg = w->state == ST_CONFIRMED;
      set_none(w);
      emit(e, &ev);
    }
    return GZ_CHAIN_OK;
  }
  bool same_spender = w->state != ST_NONE && hash_eq(w->subject, sp.spender_txid);
  if (!same_spender) {
    *untold = true;
    r = check_spender(e, w, &sp);
    if (r != GZ_CHAIN_OK) return r;
  } else {
    tell_seen(e, w, r, &sp); /* its own report stands: nothing one server said is kept */
  }
  bool had_spender = w->state != ST_NONE;
  bool was_confirmed = w->state == ST_CONFIRMED;
  if (!sp.confirmed) {
    if (w->state == ST_MEMPOOL && same_spender) return GZ_CHAIN_OK;
    set_none(w);
    w->state = ST_MEMPOOL;
    memcpy(w->subject, sp.spender_txid, GZ_HASH_LEN);
    w->vin = sp.spender_vin;
    watch_event(w, &ev, GZ_CHAINW_OUTPOINT_SPENT);
    ev.replaced = had_spender && !same_spender;
    ev.reorg = was_confirmed;
    emit(e, &ev);
    return GZ_CHAIN_OK;
  }
  bool same = was_confirmed && same_spender && w->height == sp.height && hash_eq(w->block, sp.block_hash);
  if (same) {
    r = still_placed(e, w);
    if (r != GZ_CHAIN_OK) return r;
  } else {
    r = confirm(e, sp.spender_txid, sp.height, sp.block_hash);
    if (r != GZ_CHAIN_OK) return r;
    memcpy(w->subject, sp.spender_txid, GZ_HASH_LEN);
    w->vin = sp.spender_vin;
    set_confirmed(w, sp.height, sp.block_hash);
    w->replaced = had_spender && !same_spender;
    w->undone = was_confirmed;
  }
  tell_count(e, w, count_of(e, w));
  return GZ_CHAIN_OK;
}

/* A spend the servers agree on that cannot be told as the watch's own report (its block is above the checked tip, its
 * bytes or its proof are held back, or its block is still being linked to the headers held) is told as one server's
 * verified spend, so that one server cannot silence it by agreeing. */
static gz_chain_result poll_outpoint(gz_watch *e, watch *w, bool ask) {
  bool untold = false;
  gz_chain_result r = poll_outpoint_1(e, w, ask, &untold);
  if (!untold || stopped(e)) return r;
  if (r != GZ_CHAIN_OK) {
    ask_evidence(e, w);
  } else {
    gz_outspend none;
    memset(&none, 0, sizeof none);
    tell_seen(e, w, r, &none); /* told: nothing one server said is kept */
  }
  return r;
}

/* ---- broadcasts ---------------------------------------------------------- */

int gz_watch_broadcast(gz_watch *e, uint64_t id, uint8_t *parent, size_t parent_len, uint8_t *tx,
                       size_t len) {
  bjob job;
  memset(&job, 0, sizeof job);
  int rc = GZ_CHAINW_OK;
  if (e == NULL || tx == NULL || len > GZ_TX_MAX_BYTES || !gz_txid_from_raw(tx, len, job.txid)) {
    rc = GZ_CHAINW_INVALID;
  } else if (parent != NULL &&
             (parent_len > GZ_TX_MAX_BYTES || !gz_txid_from_raw(parent, parent_len, job.parent_txid))) {
    rc = GZ_CHAINW_INVALID;
  } else if (e->n_jobs == GZ_CHAINW_MAX_BROADCASTS) {
    rc = GZ_CHAINW_FULL;
  }
  if (rc != GZ_CHAINW_OK) {
    free(parent);
    free(tx);
    return rc;
  }
  job.used = true;
  job.id = id;
  job.parent = parent;
  job.parent_len = parent_len;
  job.tx = tx;
  job.len = len;
  job.next_at = 0; /* at the next pass */
  for (size_t i = 0; i < GZ_CHAINW_MAX_BROADCASTS; i++) {
    if (!e->jobs[i].used) {
      e->jobs[i] = job;
      break;
    }
  }
  e->n_jobs++;
  return GZ_CHAINW_OK;
}

static gz_chainw_outcome outcome_of(gz_chain_result r, bool already_known) {
  switch (r) {
    case GZ_CHAIN_OK: return already_known ? GZ_CHAINW_ALREADY_KNOWN : GZ_CHAINW_ACCEPTED;
    case GZ_CHAIN_REJECTED:
    case GZ_CHAIN_INVALID_ARG: return GZ_CHAINW_REJECTED;
    case GZ_CHAIN_UNSUPPORTED: return GZ_CHAINW_NO_PACKAGE_RELAY;
    /* not sent, or not known to be: tried again as for a server not reached; a source that "needs another
     * source" for a broadcast was not given it (D-chainwire-2) */
    case GZ_CHAIN_NEEDS_OTHER_SOURCE:
    case GZ_CHAIN_NOT_FOUND:
    case GZ_CHAIN_UNREACHABLE:
    case GZ_CHAIN_MALFORMED:
    case GZ_CHAIN_TOO_LARGE:
    case GZ_CHAIN_BAD_PROOF:
    case GZ_CHAIN_WRONG_NETWORK:
    case GZ_CHAIN_DISAGREE:
    case GZ_CHAIN_NO_QUORUM:
    case GZ_CHAIN_LAG:
    case GZ_CHAIN_NO_MEMORY: return GZ_CHAINW_UNREACHABLE;
  }
  return GZ_CHAINW_UNREACHABLE;
}

static void copy_reason(char out[GZ_CHAINW_REASON_MAX], const char *in) {
  size_t n = strlen(in);
  if (n > GZ_CHAINW_REASON_MAX - 1) n = GZ_CHAINW_REASON_MAX - 1;
  memcpy(out, in, n);
  out[n] = '\0';
}

/* Every server asked did what it would: what is left is given to the others
 * when they are back (settle_debt), so that a server resting now, which may
 * be the honest one, still gets it. The bytes are taken from the job. */
static void owe(gz_watch *e, bjob *j, uint32_t servers) {
  size_t i = 0;
  bool first = !j->again;
  while (i < e->n_owed && !hash_eq(e->owed[i].txid, j->txid)) i++;
  if (i == GZ_CHAINW_MAX_OWED) {
    /* no room: given now, whoever rests, as without back-offs */
    gz_multi_ask_all(e->cfg.chain, true);
    (void)gz_multi_send_left(e->cfg.chain, servers, j->parent, j->parent_len, j->tx, j->len);
    gz_multi_ask_all(e->cfg.chain, false);
    return;
  }
  debt *d = &e->owed[i];
  if (i == e->n_owed) {
    e->n_owed++;
  } else { /* sent again before it was given: the newer bytes, tried anew, in the same place */
    first = first || d->first;
    free(d->parent);
    free(d->tx);
  }
  memset(d, 0, sizeof *d);
  d->first = first;
  d->parent = j->parent;
  d->parent_len = j->parent_len;
  d->tx = j->tx;
  d->len = j->len;
  memcpy(d->txid, j->txid, GZ_HASH_LEN);
  d->servers = servers;
  j->parent = j->tx = NULL;
}

/* One debt, to a server that does not rest. False: none can be paid now. */
static bool settle_debt(gz_watch *e) {
  uint32_t resting = turn(e);
  for (size_t k = 0; k < 2 * e->n_owed; k++) {
    size_t i = (e->at_owed + k) % e->n_owed;
    debt *d = &e->owed[i];
    if ((d->servers & ~resting) == 0 || (k < e->n_owed && !d->first)) continue;
    d->servers = gz_multi_send_left(e->cfg.chain, d->servers, d->parent, d->parent_len, d->tx, d->len);
    if (stopped(e)) return true;
    e->at_owed = i + 1;
    if (d->servers == 0 || ++d->tries >= e->cfg.broadcast_attempts) debt_free(e, i);
    return true;
  }
  return false;
}

/* Whether the transaction was sent before, as far as is remembered; it is from now on. */
static bool sent_before(gz_watch *e, const uint8_t txid[GZ_HASH_LEN]) {
  for (size_t i = 0; i < e->n_sent; i++)
    if (hash_eq(e->sent[i], txid)) return true;
  memcpy(e->sent[e->sent_next], txid, GZ_HASH_LEN);
  e->sent_next = (e->sent_next + 1) % GZ_CHAINW_MAX_OWED;
  if (e->n_sent < GZ_CHAINW_MAX_OWED) e->n_sent++;
  return false;
}

static void run_job(gz_watch *e, bjob *j, uint64_t now) {
  gz_chainw_event ev;
  gz_chainw_broadcast_info *b = &ev.broadcast;
  gz_chain_result r;
  event_init(&ev, GZ_CHAINW_BROADCAST);
  memcpy(ev.txid, j->txid, GZ_HASH_LEN);
  /* A new transaction, a breach answer among them, goes to a slow server at once too: it may be the honest one. The
   * same sent again (at every tip, until it is buried) leaves that server its rest. */
  if (fair(e) && !j->known) j->again = sent_before(e, j->txid);
  j->known = true;
  gz_multi_ask_slow(e->cfg.chain, !j->again);
  b->id = j->id;
  if (j->parent == NULL) {
    gz_broadcast_result br;
    r = gz_chain_broadcast(e->cfg.chain, j->tx, j->len, &br);
    b->outcome = outcome_of(r, br.already_known);
    b->server_status = br.server_status;
    copy_reason(b->reason, br.reason);
  } else {
    gz_package_result pr;
    r = gz_chain_broadcast_package(e->cfg.chain, j->parent, j->parent_len, j->tx, j->len, &pr);
    b->package = true;
    memcpy(b->parent_txid, j->parent_txid, GZ_HASH_LEN);
    b->outcome = outcome_of(r, false);
    b->parent_outcome = outcome_of(pr.parent.result, pr.parent.already_known);
    b->child_outcome = outcome_of(pr.child.result, pr.child.already_known);
    b->server_status = pr.server_status;
    const char *why = pr.reason[0] != '\0'          ? pr.reason
                      : pr.parent.reason[0] != '\0' ? pr.parent.reason
                                                    : pr.child.reason;
    if (r == GZ_CHAIN_UNSUPPORTED) why = "no chain server accepts transaction packages";
    copy_reason(b->reason, why);
    /* each transaction's own words too: the program classes a refusal from them first (revkp3a M1) */
    copy_reason(b->parent_reason, pr.parent.reason);
    copy_reason(b->child_reason, pr.child.reason);
  }
  gz_multi_ask_slow(e->cfg.chain, false);
  if (stopped(e)) return; /* cut short: it is tried again, and told then */
  b->detail = r;
  j->attempts++;
  b->attempts = j->attempts;
  b->final = b->outcome != GZ_CHAINW_UNREACHABLE || j->attempts >= e->cfg.broadcast_attempts;
  const gz_multi_report *rep = gz_multi_last_report(e->cfg.chain);
  uint32_t unreached = 0;
  if (fair(e) && rep != NULL) {
    bool throttled = false, asked = false;
    for (size_t i = 0; i < rep->server_count && i < GZ_MULTI_MAX_SERVERS; i++) {
      if (rep->answers[i].result == GZ_CHAIN_UNREACHABLE) unreached |= 1u << i;
      if (!(rep->skipped & 1u << i)) asked = true;
      if ((rep->package ? rep->answers[i].package.server_status : rep->answers[i].u.broadcast.server_status) == 429)
        throttled = true;
    }
    if (b->outcome == GZ_CHAINW_UNREACHABLE ? !asked || (throttled && ++j->throttles % THROTTLES_PER_ATTEMPT != 0)
                                            : b->outcome != GZ_CHAINW_ACCEPTED && b->outcome != GZ_CHAINW_ALREADY_KNOWN &&
                                                  rep->skipped != 0 && j->attempts < e->cfg.broadcast_attempts) {
      /* Nobody was asked, or only a throttle met; or it was refused and a resting server has not been asked:
       * nothing is told yet, and it is tried again when a server is back. The refusal counts as an attempt. */
      if (b->outcome == GZ_CHAINW_UNREACHABLE) j->attempts--;
      (void)turn(e);
      j->next_at = gz_multi_free_at(e->cfg.chain, unreached, false);
      if (j->next_at <= now_ms(e)) j->next_at = now_ms(e) + 1;
      return;
    }
  }
  if (rep != NULL && rep->call == GZ_CALL_BROADCAST) {
    b->server_count = rep->server_count;
    for (size_t i = 0; i < rep->server_count && i < GZ_MULTI_MAX_SERVERS; i++) {
      b->servers[i].result = rep->answers[i].result;
      b->servers[i].already_known = rep->answers[i].u.broadcast.already_known;
    }
  }
  bool tell = b->final || (int)b->outcome != j->last;
  if (b->final) {
    if (unreached != 0 && b->outcome != GZ_CHAINW_UNREACHABLE) owe(e, j, unreached);
    job_free(e, j);
  } else {
    unsigned shift = j->attempts - 1 > 20 ? 20 : j->attempts - 1;
    uint64_t wait = (uint64_t)e->cfg.broadcast_backoff_ms << shift;
    if (wait > e->cfg.broadcast_backoff_max_ms) wait = e->cfg.broadcast_backoff_max_ms;
    j->next_at = now + wait;
    j->last = (int)b->outcome;
  }
  if (tell) emit(e, &ev);
}

/* ---- a pass -------------------------------------------------------------- */

static uint64_t retry_wait(const gz_watch *e) {
  unsigned shift = e->failures > 20 ? 20 : e->failures;
  uint64_t wait = (uint64_t)e->cfg.retry_ms << shift;
  return wait > e->cfg.retry_max_ms ? e->cfg.retry_max_ms : wait;
}

static void tell_sources(gz_watch *e, gz_chain_result r) {
  if (r == e->sources) return;
  gz_chainw_event ev;
  event_init(&ev, GZ_CHAINW_SOURCES);
  ev.sources = r;
  e->sources = r;
  emit(e, &ev);
}

/* A failure that says the servers cannot be asked now: the rest of a pass
 * would only wait out the same time limits again. */
static bool ends_pass(gz_chain_result r) {
  return r == GZ_CHAIN_UNREACHABLE || r == GZ_CHAIN_NO_QUORUM;
}

/* The hashes below the window are kept while a confirmation is being linked
 * to them, or still has to be linked again after a reorganisation. */
static bool needs_low(const gz_watch *e) {
  if (e->descending) return true;
  for (size_t i = 0; i < e->cfg.max_watches; i++) {
    const watch *w = &e->w[i];
    if (w->used && w->state == ST_CONFIRMED && !w->linked) return true;
  }
  return false;
}

static void between(gz_watch *e) {
  if (e->cfg.between != NULL) e->cfg.between(e->cfg.between_ctx);
}

/* Broadcasts that are due, at any point of a pass: they wait for nothing. */
static void run_due(gz_watch *e) {
  for (size_t i = 0; i < GZ_CHAINW_MAX_BROADCASTS; i++) {
    if (stopped(e)) return;
    uint64_t now = now_ms(e);
    if (e->jobs[i].used && now >= e->jobs[i].next_at) {
      (void)turn(e);
      run_job(e, &e->jobs[i], now);
      look(e);
    }
  }
  /* a debt and the pass's own questions take turns at a server that rests a lot */
  if (e->n_owed > 0 && !e->nested && !e->owed_last && !stopped(e)) e->owed_last = settle_debt(e);
}

/* What a pass has come to. */
typedef struct pass {
  gz_chain_result worst;
  bool synced, asked, later, ended_early, retry_soon;
} pass;

/* One watch: asked (`ask`) or only counted along the headers, and told. */
static gz_chain_result visit(gz_watch *e, watch *w, bool ask, pass *p) {
  bool was_fresh = w->fresh;
  e->link_waits = false;
  gz_chain_result r = w->kind == KIND_TX ? poll_tx(e, w, ask) : poll_outpoint(e, w, ask);
  if (stopped(e)) return GZ_CHAIN_OK;
  if (ask) p->asked = true;
  if (r == R_TOO_DEEP && !e->cfg.report_synced) r = GZ_CHAIN_TOO_LARGE;   /* as ever */
  if (r == R_TOO_DEEP) {
    /* No pass will ever answer it (deeper than max_link, and only ever
     * deeper): told once as its answer, and left alone until set again,
     * so that one watch does not hold back TIP_SYNCED, or the sources,
     * for every other (review B of PR 56, second confirmation, G-1). */
    gz_chainw_event ev;
    watch_event(w, &ev, GZ_CHAINW_WATCH_FAILED);
    ev.outpoint_watch = w->kind != KIND_TX;
    ev.sources = GZ_CHAIN_TOO_LARGE;
    set_none(w);
    w->failed = true;
    w->due = false;
    w->deferred = 0;
    w->pending_told = false;
    w->fresh = false;
    w->recheck = false;
    emit(e, &ev);
  } else if (r == GZ_CHAIN_OK) {
    if ((was_fresh || w->pending_told) && e->cfg.report_synced) {
      /* its first answer since it was set, or since it was told
       * pending: what it found was told above */
      gz_chainw_event ev;
      watch_event(w, &ev, GZ_CHAINW_SYNCED);
      ev.outpoint_watch = w->kind != KIND_TX;
      emit(e, &ev);
    }
    w->fresh = false;
    w->recheck = false;
    w->due = false;
    w->deferred = 0;
    w->pending_told = false;
  } else if (e->cfg.report_synced && (r == R_LATER || r == GZ_CHAIN_TOO_LARGE)) {
    /* Put off: a confirmation still being linked, a spender gone between
     * two questions, or an answer too large to fetch (a size, not a
     * depth: it may come later). Asked again soon; after a few passes
     * told pending, once, so that it holds back TIP_SYNCED only for its
     * own factory (review B of PR 56, third confirmation). */
    p->retry_soon = true;
    /* waiting for a link (link_step): pending now, the link takes passes */
    if (r == R_LATER && e->link_waits && w->deferred < GZ_CHAINW_DEFER_PASSES - 1)
      w->deferred = GZ_CHAINW_DEFER_PASSES - 1;
    if (!w->pending_told && ++w->deferred >= GZ_CHAINW_DEFER_PASSES) {
      gz_chainw_event ev;
      watch_event(w, &ev, GZ_CHAINW_WATCH_PENDING);
      ev.outpoint_watch = w->kind != KIND_TX;
      ev.sources = r == GZ_CHAIN_TOO_LARGE ? GZ_CHAIN_TOO_LARGE : GZ_CHAIN_OK;
      w->pending_told = true;
      emit(e, &ev);
    }
    if (!w->pending_told) p->later = true;
    else w->due = false;
    w->put_off = true;
  } else if (r == R_LATER) {
    p->later = true;
    w->put_off = true;
  } else if (r == GZ_CHAIN_NEEDS_OTHER_SOURCE && e->cfg.report_synced) {
    /* No source asked has what this watch needs (a pruned node asked about a block below its prune
     * height, and no other source answered it): no answer, never "unknown" or "not spent". Told
     * pending at once, with the result, and asked again at every tip; it holds back TIP_SYNCED only
     * for its own factory, as a confirmation still being linked does, so one old watch does not stop
     * the deadline checks of every other (D-chainwire-2). */
    if (!w->pending_told) {
      gz_chainw_event ev;
      watch_event(w, &ev, GZ_CHAINW_WATCH_PENDING);
      ev.outpoint_watch = w->kind != KIND_TX;
      ev.sources = GZ_CHAIN_NEEDS_OTHER_SOURCE;
      w->pending_told = true;
      emit(e, &ev);
    }
    w->due = false;
  } else if (p->worst == GZ_CHAIN_OK) {
    p->worst = r;
  }
  return r;
}

/* ---- a pass over servers with a back-off each ----------------------------- */

/* The watch asked longest ago that this round has not asked yet. `settle`:
 * only one that wants its answer and was not tried yet with every server. */
static watch *next_of(gz_watch *e, bool settle) {
  watch *best = NULL;
  for (size_t i = 0; i < e->cfg.max_watches; i++) {
    watch *w = &e->w[i];
    if (settle ? !wants(w) || w->tried == e->round
               : !w->used || w->held || w->failed || w->asked == e->round || (w->state == ST_CONFIRMED && !wants(w)))
      continue;
    if (best == NULL || w->order < best->order) best = w;
  }
  return best;
}

/*
 * Two kinds of question share the time. While no server rests, a watch that
 * still wants its answer is asked, and settled if the servers agree. While
 * one rests, the others are asked about every watch in turn, for what they
 * can show alone (tell_seen): so one server never holds up what another has
 * to say. A round has asked about every watch once. Rounds go on at the same
 * tip while a server that rested leaves answers missing and answers do come;
 * a new tip is looked for when the pass is over, as ever, so that TIP_SYNCED
 * means what it did: every watch has had its answer for the tip last told.
 */
static void fair_pass(gz_watch *e, pass *p) {
  bool missed = false, settled = false;
  e->in_pass = false;
  e->round++;
  for (;;) {
    uint32_t resting = turn(e);
    bool left = false;
    if (all_rest(e)) {
      p->ended_early = true;
      e->in_pass = settled;
      return;
    }
    for (size_t i = 0; i < e->cfg.max_watches && !left; i++) left = wants(&e->w[i]);
    if (!left) {
      p->worst = GZ_CHAIN_OK;
      return;
    }
    watch *w = resting == 0 ? next_of(e, true) : NULL;
    if (w == NULL) w = next_of(e, false);
    if (w == NULL) {
      if (!missed || !settled) return;
      missed = settled = false;
      p->worst = GZ_CHAIN_OK;
      e->round++;
      continue;
    }
    if (resting == 0) e->owed_last = false;
    asked(e, w);
    if (resting == 0) w->tried = e->round;
    bool ask = w->fresh || w->recheck || w->state != ST_CONFIRMED;
    if (ask && resting == 0) w->asked_at = now_ms(e);
    bool wanted = wants(w);
    gz_chain_result r = visit(e, w, ask, p);
    if (stopped(e)) return;
    if (wanted && !wants(w)) settled = true;
    if (ends_pass(r)) missed = true;
    look(e);
    if (ask) {
      between(e);
      run_due(e);
      if (stopped(e)) return;
    }
  }
}

/* TIP_SYNCED may be told: no watch waits for its answer for this tip. */
static bool all_answered(const gz_watch *e) {
  for (size_t i = 0; i < e->cfg.max_watches; i++)
    if (wants(&e->w[i]) || (e->w[i].used && e->w[i].put_off && e->w[i].due)) return false;
  return true;
}

/* fair: no question of a pass waits for a server until the tip is next due. */
static bool idle(const gz_watch *e) {
  if (e->hn == 0 || e->in_pass || now_ms(e) >= e->next_sync) return false;
  for (size_t i = 0; i < e->cfg.max_watches; i++)
    if (wants(&e->w[i])) return false;
  return true;
}

gz_chain_result gz_watch_step(gz_watch *e) {
  uint64_t now = now_ms(e);
  pass p;
  bool cut = false, evens = fair(e);
  memset(&p, 0, sizeof p);
  p.worst = GZ_CHAIN_OK;

  /* releases that have come due */
  for (size_t i = 0; i < e->cfg.max_watches; i++) {
    watch *w = &e->w[i];
    if (w->used && w->held && w->release_set && now >= w->release_at) {
      w->held = false;
      w->fresh = true;
      w->due = true;
    }
  }

  /* broadcasts first, and again after every chain call below */
  if (idle(e)) e->owed_last = false;
  run_due(e);
  if (stopped(e)) return GZ_CHAIN_OK;
  (void)turn(e);
  look(e);
  if (stopped(e)) return GZ_CHAIN_OK;

  if (now < e->hold_until) return e->sources;

  if (e->hn == 0 || (now >= e->next_sync && !e->in_pass)) {
    /* the tip needs every server: a resting one is waited for here, where nothing else waits (at most
     * GZ_MULTI_REST_SLOW_MAX_MS) */
    (void)turn(e);
    uint64_t back = evens ? gz_multi_free_at(e->cfg.chain, UINT32_MAX, true) : 0;
    if (back > now_ms(e)) {
      e->hold_until = back;
      return e->sources;
    }
    e->owed_last = false;
    uint32_t kept = e->kept;
    gz_chain_result r = sync_headers(e);
    if (e->kept > kept) e->failures = 0; /* cut short, but it read on: the next is not put off longer */
    if (stopped(e)) return GZ_CHAIN_OK;
    p.asked = true;
    if (r == GZ_CHAIN_OK) {
      p.synced = true;
      e->next_sync = e->catching_up ? now : now + e->cfg.tip_poll_ms;
      if (!needs_low(e)) trim(e, e->cfg.header_window);
      for (size_t i = 0; i < e->cfg.max_watches; i++) {
        e->w[i].due = true;
        e->w[i].put_off = false;
      }
    } else {
      p.worst = r;
    }
    between(e);
    run_due(e);
    if (stopped(e)) return GZ_CHAIN_OK;
    if (p.worst != GZ_CHAIN_OK && p.worst != GZ_CHAIN_WRONG_NETWORK) {
      cut = !evidence_pass(e);
      if (stopped(e)) return GZ_CHAIN_OK;
    }
  }
  if (p.worst == GZ_CHAIN_OK && e->hn != 0) {
    if (e->tell_tip) emit_tip(e);
    bool was_descending = e->descending;
    size_t start = e->next_watch < e->cfg.max_watches ? e->next_watch : 0;
    e->descending = false;
    e->next_watch = 0;
    e->link_left = e->cfg.link_step;
    if (evens) {
      fair_pass(e, &p);
      if (stopped(e)) return GZ_CHAIN_OK;
      cut = p.ended_early;
    }
    for (size_t k = 0; !evens && k < e->cfg.max_watches && !p.ended_early; k++) {
      size_t i = (start + k) % e->cfg.max_watches;
      watch *w = &e->w[i];
      if (!w->used || w->held || w->failed) continue;
      /* asked: when new, when a reorganisation touched it, and at every look
       * at the tip while it is not confirmed. A confirmation that stands is
       * only counted, along the headers. */
      bool ask = w->fresh || w->recheck || (p.synced && w->state != ST_CONFIRMED);
      if (!ask && !(p.synced && w->state == ST_CONFIRMED && w->linked)) continue;
      gz_chain_result r = visit(e, w, ask, &p);
      if (stopped(e)) return GZ_CHAIN_OK;
      if (ends_pass(r)) {
        /* the servers cannot be asked: end the pass here, and start the next
         * one with the next watch, so that one watch they cannot answer does
         * not starve the others */
        e->next_watch = (i + 1) % e->cfg.max_watches;
        p.ended_early = true;
      }
      if (ask) {
        between(e);
        run_due(e);
        if (stopped(e)) return GZ_CHAIN_OK;
      }
    }
    if (p.ended_early && was_descending) e->descending = true;
    if (e->cfg.report_synced && (evens ? all_answered(e) : p.synced && !p.later) && p.worst == GZ_CHAIN_OK &&
        !p.ended_early && !e->tip_synced_told && !e->tell_tip) {
      /* every watch held has had its answer for this tip, told above, but
       * those told failed or pending */
      gz_chainw_event ev;
      event_init(&ev, GZ_CHAINW_TIP_SYNCED);
      ev.height = top_height(e);
      memcpy(ev.block_hash, hash_at(e, ev.height), GZ_HASH_LEN);
      e->tip_synced_told = true;
      emit(e, &ev);
    }
  }
  if (cut) {
    /* every server rests: the pass goes on where it was as soon as one is back */
    e->hold_until = gz_multi_free_at(e->cfg.chain, UINT32_MAX, false);
    if (e->hold_until <= now_ms(e)) e->hold_until = now_ms(e) + 1;
    if (!e->in_pass && e->next_sync > e->hold_until) e->next_sync = e->hold_until;
    if (p.worst == GZ_CHAIN_OK || e->in_pass) return e->sources;
    tell_sources(e, p.worst);
    return p.worst;
  }
  if (!p.asked) return e->sources;
  /* waits are counted from the end of the pass, which can be long */
  uint64_t end = now_ms(e);
  if (p.worst != GZ_CHAIN_OK) {
    /* lag clears by itself: ask again at the first wait, without growing it */
    uint64_t wait = p.worst == GZ_CHAIN_LAG ? e->cfg.retry_ms : retry_wait(e);
    if (p.worst != GZ_CHAIN_LAG) e->failures++;
    e->hold_until = end + wait;
    if (e->next_sync > e->hold_until || !p.synced) e->next_sync = e->hold_until;
  } else {
    e->failures = 0;
    if (p.later || p.retry_soon) {
      e->hold_until = end + SETTLE_MS;
      if (e->next_sync > e->hold_until) e->next_sync = e->hold_until;
    }
  }
  tell_sources(e, p.worst);
  return p.worst;
}

uint32_t gz_watch_wait_ms(gz_watch *e) {
  uint64_t now = now_ms(e);
  uint64_t at = e->next_sync;
  bool work = e->hn == 0 || e->tell_tip;
  for (size_t i = 0; i < e->cfg.max_watches; i++) {
    const watch *w = &e->w[i];
    if (!w->used) continue;
    if (w->held) {
      if (w->release_set && w->release_at < at) at = w->release_at;
    } else if (fair(e) ? wants(w) : w->fresh || w->recheck) {
      work = true;
    }
  }
  if (e->in_pass) work = true;
  if (work) at = 0;
  if (at < e->hold_until) at = e->hold_until;
  for (size_t i = 0; i < GZ_CHAINW_MAX_BROADCASTS; i++) {
    if (e->jobs[i].used && e->jobs[i].next_at < at) at = e->jobs[i].next_at;
  }
  if (fair(e)) {
    /* a look, or a debt, that is due; not before a server can be asked */
    uint64_t due = UINT64_MAX;
    for (size_t i = 0; i < e->cfg.max_watches; i++)
      if (looks(&e->w[i])) due = e->next_look;
    for (size_t i = 0; i < e->n_owed && (!e->owed_last || idle(e)); i++) {
      uint64_t free_at = gz_multi_free_at(e->cfg.chain, e->owed[i].servers, false);
      if (free_at < due) due = free_at;
    }
    (void)turn(e);
    if (due < gz_multi_free_at(e->cfg.chain, UINT32_MAX, false)) due = gz_multi_free_at(e->cfg.chain, UINT32_MAX, false);
    if (due < at) at = due;
  }
  if (at <= now) return 0;
  return at - now > WAIT_MAX_MS ? WAIT_MAX_MS : (uint32_t)(at - now);
}

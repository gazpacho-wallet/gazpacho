/*
 * The guards: one per chain server. See guard.h for what they are for and
 * for the locking, and docs/notes/chain-port.md, "The guards", for the
 * bounds.
 */
#define _POSIX_C_SOURCE 200809L

#include "guard.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "watch.h"

#define ROWS GZ_CHAINW_GUARDED_MAX
#define COPIES GZ_CHAINW_COPIES_MAX
/* Verified spenders remembered per output. More than this only costs a
 * second fetch: the oldest is forgotten. */
#define KNOWN 8
/* Transactions spent, noted per copy. A penalty spends one commitment. */
#define SPENDS 8

struct gz_guard_tx {
  size_t refs, len, n_spends;
  uint8_t txid[GZ_HASH_LEN];
  uint8_t spends[SPENDS][GZ_HASH_LEN];
  uint8_t raw[];
};

/* A spender of a watched output that verified, whoever found it. */
typedef struct known {
  bool used;
  uint8_t txid[GZ_HASH_LEN];
  uint32_t vin;
  uint64_t told_at;
} known;

/* An output to look at. A setting has its own serial: what a guard found
 * for an earlier one is void. */
typedef struct row {
  uint64_t serial; /* 0: free */
  uint64_t first;  /* the serial of its first setting: setting again hurries no look */
  uint8_t txid[GZ_HASH_LEN];
  uint32_t vout;
  bool held, release_set;
  uint64_t release_at;
  bool agreed; /* the servers agree on `agreed_txid` as its spender */
  uint8_t agreed_txid[GZ_HASH_LEN]; /* the last they agreed on; 0: none */
  known k[KNOWN];
} row;

typedef struct copy {
  gz_guard_tx *tx;
  uint64_t serial, due;
  uint32_t tries;
  bool again; /* asked for once more while it was being sent */
} copy;

/* What one guard knows of one row. */
typedef struct sight {
  uint64_t serial, first, next;
  bool named; /* its server names `txid` as the spender, and it was told */
  uint8_t txid[GZ_HASH_LEN];
} sight;

typedef struct guard {
  gz_guards *all;
  gz_chainw_guard_source src;
  pthread_t thread;
  bool running;
  /* under mu; written by its own guard only, but `q` and `st` */
  uint64_t gen;
  bool network_ok, wrong, looked; /* looked: the last work was a look */
  sight s[ROWS];
  copy q[COPIES]; /* oldest first */
  size_t n_q;
  gz_chainw_guard_stats st;
} guard;

struct gz_guards {
  gz_guards_config cfg;
  pthread_cond_t cv;
  bool stop;
  uint64_t gen, serial, tip_at;
  row r[ROWS];
  size_t n;
  guard g[];
};

static bool same(const uint8_t *a, const uint8_t *b) { return memcmp(a, b, GZ_HASH_LEN) == 0; }
static uint64_t now_of(const gz_guards *gs) { return gs->cfg.now_ms(gs->cfg.clock_ctx); }

/* ---- the shared rows ------------------------------------------------------ */

static row *row_of(gz_guards *gs, const uint8_t txid[GZ_HASH_LEN], uint32_t vout) {
  for (size_t i = 0; i < ROWS; i++)
    if (gs->r[i].serial != 0 && gs->r[i].vout == vout && same(gs->r[i].txid, txid)) return &gs->r[i];
  return NULL;
}

static known *known_of(row *r, const uint8_t txid[GZ_HASH_LEN]) {
  for (size_t i = 0; i < KNOWN; i++)
    if (r->k[i].used && same(r->k[i].txid, txid)) return &r->k[i];
  return NULL;
}

static known *known_add(row *r, const uint8_t txid[GZ_HASH_LEN], uint32_t vin) {
  known *k = known_of(r, txid);
  if (k != NULL) return k;
  k = &r->k[0];
  for (size_t i = 0; i < KNOWN && k->used; i++)
    if (!r->k[i].used || r->k[i].told_at < k->told_at) k = &r->k[i];
  memset(k, 0, sizeof *k);
  k->used = true;
  memcpy(k->txid, txid, GZ_HASH_LEN);
  k->vin = vin;
  return k;
}

bool gz_guards_watch(gz_guards *gs, const uint8_t txid[GZ_HASH_LEN], uint32_t vout, bool held) {
  row *r = row_of(gs, txid, vout);
  uint64_t first = r != NULL ? r->first : gs->serial + 1;
  /* once released, always released: the servers have been asked already */
  if (r != NULL && !r->held) held = false;
  for (size_t i = 0; i < ROWS && r == NULL; i++)
    if (gs->r[i].serial == 0) r = &gs->r[i];
  if (r == NULL) return false;
  /* set again: every look is void, so that the spend found is told again.
   * The spenders seen are kept: their signatures still hold, and the
   * penalties that wait keep their place (class_of). */
  if (r->serial == 0) memset(r, 0, sizeof *r);
  r->release_set = false;
  r->agreed = false;
  r->serial = ++gs->serial;
  r->first = first;
  memcpy(r->txid, txid, GZ_HASH_LEN);
  r->vout = vout;
  r->held = held;
  pthread_cond_broadcast(&gs->cv);
  return true;
}

void gz_guards_unwatch(gz_guards *gs, const uint8_t txid[GZ_HASH_LEN], uint32_t vout) {
  row *r = row_of(gs, txid, vout);
  if (r != NULL) memset(r, 0, sizeof *r);
}

void gz_guards_release(gz_guards *gs, const uint8_t txid[GZ_HASH_LEN], uint32_t delay_ms) {
  uint64_t at = now_of(gs) + delay_ms;
  for (size_t i = 0; i < ROWS; i++) {
    row *r = &gs->r[i];
    if (r->serial == 0 || !r->held || !same(r->txid, txid)) continue;
    if (r->release_set && r->release_at <= at) continue; /* an earlier release stands */
    r->release_set = true;
    r->release_at = at;
  }
  pthread_cond_broadcast(&gs->cv);
}

void gz_guards_note(gz_guards *gs, const gz_chainw_event *ev) {
  row *r = row_of(gs, ev->outpoint_txid, ev->outpoint_vout);
  if (r == NULL) return;
  if (ev->kind == GZ_CHAINW_SPEND_ONE_SOURCE) {
    known_add(r, ev->txid, ev->vin)->told_at = now_of(gs);
  } else if (ev->kind == GZ_CHAINW_OUTPOINT_SPENT || ev->kind == GZ_CHAINW_OUTPOINT_UNSPENT) {
    r->agreed = ev->kind == GZ_CHAINW_OUTPOINT_SPENT;
    if (r->agreed) memcpy(r->agreed_txid, ev->txid, GZ_HASH_LEN);
  }
}

void gz_guards_tip_read(gz_guards *gs, uint64_t at_ms) {
  if (at_ms > gs->tip_at) gs->tip_at = at_ms;
}

/* ---- the copies ----------------------------------------------------------- */

gz_guard_tx *gz_guard_tx_new(const uint8_t *raw, size_t len) {
  uint8_t txid[GZ_HASH_LEN];
  gz_guard_tx *t;
  if (raw == NULL || len > GZ_TX_MAX_BYTES || !gz_txid_from_raw(raw, len, txid)) return NULL;
  if ((t = calloc(1, sizeof *t + len)) == NULL) return NULL;
  t->refs = 1;
  t->len = len;
  memcpy(t->txid, txid, GZ_HASH_LEN);
  memcpy(t->raw, raw, len);
  for (uint32_t i = 0; i < SPENDS; i++) {
    uint32_t vout;
    if (!gz_watch_tx_input(raw, len, i, t->spends[t->n_spends], &vout)) break;
    t->n_spends++;
  }
  return t;
}

static void tx_unref(gz_guard_tx *t) {
  if (--t->refs == 0) free(t);
}

/* How much a copy matters at this guard. 2: it spends a transaction that its
 * own server names as an output's spender, so that the server can take it
 * now. 1: one that any server has shown, or that the servers agreed on (the
 * penalty may be the answer to that alone). 0: anything else. */
static int class_of(const guard *g, const gz_guard_tx *t) {
  const gz_guards *gs = g->all;
  int c = 0;
  for (size_t n = 0; n < t->n_spends; n++) {
    for (size_t i = 0; i < ROWS; i++) {
      const row *r = &gs->r[i];
      if (r->serial == 0) continue;
      if (g->s[i].serial == r->serial && g->s[i].named && same(g->s[i].txid, t->spends[n])) return 2;
      for (size_t k = 0; k < KNOWN; k++)
        if (r->k[k].used && same(r->k[k].txid, t->spends[n])) c = 1;
      if (same(r->agreed_txid, t->spends[n])) c = 1;
    }
  }
  return c;
}

static void copy_drop(guard *g, size_t i) {
  tx_unref(g->q[i].tx);
  memmove(&g->q[i], &g->q[i + 1], (g->n_q - i - 1) * sizeof g->q[0]);
  g->n_q--;
}

static copy *copy_find(guard *g, uint64_t serial) {
  for (size_t i = 0; i < g->n_q; i++)
    if (g->q[i].serial == serial) return &g->q[i];
  return NULL;
}

/* Room for one more in a full queue: the newest of the least that matters
 * leaves, or nothing does when the newcomer matters no more than it. */
static bool make_room(guard *g, const gz_guard_tx *t) {
  int low = class_of(g, t);
  size_t at = COPIES;
  for (size_t i = 0; i < g->n_q; i++) {
    int c = class_of(g, g->q[i].tx);
    if (c < low || (c == low && at != COPIES)) {
      low = c;
      at = i;
    }
  }
  if (at == COPIES) return false;
  copy_drop(g, at);
  return true;
}

void gz_guards_copy(gz_guards *gs, gz_guard_tx *tx, gz_chainw_copy_info *out) {
  memset(out, 0, sizeof *out);
  for (size_t i = 0; i < gs->n; i++) {
    guard *g = &gs->g[i];
    size_t k = 0;
    if (class_of(g, tx) > 0) out->answers = true;
    if (g->wrong) continue;
    while (k < g->n_q && !same(g->q[k].tx->txid, tx->txid)) k++;
    if (k < g->n_q) {
      /* waiting already: the newest bytes, and all its tries again. Its
       * wait stands, so that asking often is not sending often. */
      tx_unref(g->q[k].tx);
      g->q[k].tx = tx;
      g->q[k].tries = 0;
      g->q[k].again = true;
      tx->refs++;
      out->held++;
      continue;
    }
    if (g->n_q == COPIES) {
      if (!make_room(g, tx)) {
        g->st.refused++;
        out->refused++;
        continue;
      }
      g->st.evicted++;
      out->evicted++;
    }
    memset(&g->q[g->n_q], 0, sizeof g->q[0]);
    g->q[g->n_q].tx = tx;
    g->q[g->n_q].serial = ++gs->serial;
    g->n_q++;
    tx->refs++;
    out->held++;
  }
  tx_unref(tx);
  pthread_cond_broadcast(&gs->cv);
}

/* ---- one guard ------------------------------------------------------------- */

static void adopt(guard *g) {
  if (g->gen == g->all->gen) return;
  g->gen = g->all->gen;
  memset(g->s, 0, sizeof g->s);
  g->looked = false;
  /* the requests of the old generation have ended: this guard makes them all */
  if (g->src.interrupt != NULL) g->src.interrupt(g->src.interrupt_ctx, false);
}

/* What is due, or when. The next look: the output waiting longest. */
static int next_look(guard *g, uint64_t now, uint64_t *when) {
  gz_guards *gs = g->all;
  int at = -1;
  for (size_t i = 0; i < ROWS; i++) {
    row *r = &gs->r[i];
    sight *s = &g->s[i];
    uint64_t t;
    if (r->serial == 0) continue;
    if (r->held && r->release_set && now >= r->release_at) r->held = false;
    if (r->held && !r->release_set) continue;
    if (s->serial != r->serial) {
      if (s->first != r->first) s->next = 0;
      s->serial = r->serial;
      s->first = r->first;
      s->named = false;
    }
    t = r->held ? r->release_at : s->next;
    if (at < 0 || t < *when) {
      at = (int)i;
      *when = t;
    }
  }
  return at;
}

/* The next copy: of those due, what matters most, then the oldest. */
static int next_copy(const guard *g, uint64_t now, uint64_t *when) {
  int at = -1, best = -1;
  *when = UINT64_MAX;
  for (size_t i = 0; i < g->n_q; i++) {
    int c;
    if (g->q[i].due < *when) *when = g->q[i].due;
    if (g->q[i].due > now || best == 2) continue;
    c = class_of(g, g->q[i].tx);
    if (c > best) {
      best = c;
      at = (int)i;
    }
  }
  return at;
}

uint32_t gz_guard_wait_ms(gz_guards *gs, size_t i) {
  guard *g = &gs->g[i];
  uint64_t now = now_of(gs), look = 0, send = UINT64_MAX, when;
  bool any;
  if (gs->stop || g->gen != gs->gen) return 0;
  if (g->wrong) return UINT32_MAX;
  any = next_look(g, now, &look) >= 0;
  (void)next_copy(g, now, &send);
  when = any && look < send ? look : send;
  if (when <= now) return 0;
  return when - now < UINT32_MAX ? (uint32_t)(when - now) : UINT32_MAX;
}

/* mu held; true while the look at row `i` still counts. */
static bool stands(const guard *g, size_t i, uint64_t serial) {
  return !g->all->stop && g->gen == g->all->gen && g->all->r[i].serial == serial;
}

/* mu held. The server names a spender that verified: told when this server
 * first names it, whoever told it before (a server that lies may have named
 * it before it was published, and its penalties were refused then), and
 * again while the servers do not agree on it or read no tip. */
static void tell(guard *g, size_t i, uint64_t serial, const uint8_t txid[GZ_HASH_LEN], uint32_t vin) {
  gz_guards *gs = g->all;
  while (stands(g, i, serial)) {
    row *r = &gs->r[i];
    known *k = known_add(r, txid, vin);
    uint64_t now = now_of(gs);
    bool first = !g->s[i].named || !same(g->s[i].txid, txid);
    bool again = now - k->told_at >= GZ_CHAINW_ONE_SOURCE_AGAIN_MS &&
                 (!(r->agreed && same(r->agreed_txid, txid)) || now - gs->tip_at >= GZ_CHAINW_ONE_SOURCE_AGAIN_MS);
    gz_chainw_event ev;
    if (!first && !again) return;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_CHAINW_SPEND_ONE_SOURCE;
    memcpy(ev.outpoint_txid, r->txid, GZ_HASH_LEN);
    ev.outpoint_vout = r->vout;
    memcpy(ev.txid, txid, GZ_HASH_LEN);
    ev.vin = k->vin;
    if (gs->cfg.put(gs->cfg.put_ctx, &ev) != 1) continue; /* it waited: everything may have changed */
    k->told_at = now;
    g->s[i].named = true;
    memcpy(g->s[i].txid, txid, GZ_HASH_LEN);
    g->st.told++;
    return;
  }
}

/* mu not held. The spender and the spent transaction from this guard's own
 * server, and the spender's signature. */
static bool verify(const guard *g, const uint8_t spender[GZ_HASH_LEN], uint32_t vin, const uint8_t txid[GZ_HASH_LEN],
                   uint32_t vout) {
  const gz_guards_config *cfg = &g->all->cfg;
  uint8_t *raw = malloc(2u * GZ_TX_CONSENSUS_MAX_BYTES), *prev;
  size_t len = 0, prev_len = 0;
  bool ok = false;
  if (raw == NULL) return false;
  prev = raw + GZ_TX_CONSENSUS_MAX_BYTES;
  if (gz_chain_raw_tx(g->src.chain, spender, raw, GZ_TX_CONSENSUS_MAX_BYTES, &len) == GZ_CHAIN_OK &&
      len <= GZ_TX_CONSENSUS_MAX_BYTES &&
      gz_chain_raw_tx(g->src.chain, txid, prev, GZ_TX_CONSENSUS_MAX_BYTES, &prev_len) == GZ_CHAIN_OK &&
      prev_len <= GZ_TX_CONSENSUS_MAX_BYTES)
    ok = gz_multi_spender_checks(raw, len, spender, vin, txid, vout, prev, prev_len, cfg->verify, cfg->verify_ctx);
  free(raw);
  return ok;
}

/* mu held: a look whose answer no longer counts. Set again meanwhile: asked again at once. */
static void void_look(guard *g, size_t i) {
  const row *r = &g->all->r[i];
  if (g->gen == g->all->gen && r->serial != 0 && r->first == g->s[i].first) g->s[i].next = 0;
}

/* mu held, and let go over the requests. */
static void look(guard *g, size_t i, uint64_t now) {
  gz_guards *gs = g->all;
  uint64_t serial = gs->r[i].serial;
  uint32_t vout = gs->r[i].vout, vin;
  uint8_t txid[GZ_HASH_LEN];
  gz_outspend o;
  gz_chain_result res;
  bool ok;
  memcpy(txid, gs->r[i].txid, GZ_HASH_LEN);
  g->s[i].next = now + GZ_CHAINW_LOOK_MS;
  g->looked = true;
  g->st.looks++;
  pthread_mutex_unlock(gs->cfg.mu);
  memset(&o, 0, sizeof o);
  res = gz_chain_outspend(g->src.chain, txid, vout, &o);
  pthread_mutex_lock(gs->cfg.mu);
  if (!stands(g, i, serial)) {
    void_look(g, i);
    return;
  }
  if (res != GZ_CHAIN_OK) {
    g->st.failed++; /* no answer: what it named before stands */
    return;
  }
  if (!o.spent || (g->s[i].named && !same(g->s[i].txid, o.spender_txid))) g->s[i].named = false;
  if (!o.spent) return;
  vin = o.spender_vin;
  if (known_of(&gs->r[i], o.spender_txid) == NULL) {
    pthread_mutex_unlock(gs->cfg.mu);
    ok = verify(g, o.spender_txid, vin, txid, vout);
    pthread_mutex_lock(gs->cfg.mu);
    if (!stands(g, i, serial)) {
      void_look(g, i);
      return;
    }
    if (!ok) {
      g->st.unverified++;
      return;
    }
  }
  tell(g, i, serial, o.spender_txid, vin);
}

/* mu held, and let go over the request. `r` is the outcome of one try at the
 * copy `serial`. */
static void sent(guard *g, uint64_t serial, gz_chain_result r) {
  const gz_guards_config *cfg = &g->all->cfg;
  copy *c = copy_find(g, serial);
  uint64_t wait;
  if (c == NULL) return; /* purged, or it made room */
  if (r == GZ_CHAIN_OK) {
    g->st.sent++;
    copy_drop(g, (size_t)(c - g->q));
    return;
  }
  if (r == GZ_CHAIN_REJECTED || r == GZ_CHAIN_INVALID_ARG) {
    /* the server's word, unless it was asked for again meanwhile */
    if (c->again) {
      c->again = false;
      c->due = now_of(g->all);
      return;
    }
    g->st.rejected++;
    copy_drop(g, (size_t)(c - g->q));
    return;
  }
  c->again = false;
  if (++c->tries >= cfg->attempts) {
    g->st.given_up++;
    copy_drop(g, (size_t)(c - g->q));
    return;
  }
  wait = cfg->backoff_ms;
  for (uint32_t k = 1; k < c->tries && wait < cfg->backoff_max_ms; k++) wait *= 2;
  if (wait > cfg->backoff_max_ms) wait = cfg->backoff_max_ms;
  c->due = now_of(g->all) + wait;
}

void gz_guard_step(gz_guards *gs, size_t i) {
  guard *g = &gs->g[i];
  uint64_t now, when = 0, due = 0;
  int l, c;
  pthread_mutex_lock(gs->cfg.mu);
  adopt(g);
  now = now_of(gs);
  l = next_look(g, now, &when);
  if (l >= 0 && when > now) l = -1;
  c = next_copy(g, now, &due);
  if (gs->stop || g->wrong || (l < 0 && c < 0)) {
    pthread_mutex_unlock(gs->cfg.mu);
    return;
  }
  /* both due: in turns, so that neither waits for more than one of the other */
  if (l >= 0 && c >= 0) {
    if (g->looked) l = -1;
    else c = -1;
  }
  uint64_t serial = l >= 0 ? gs->r[l].serial : g->q[c].serial, gen = g->gen;
  if (!g->network_ok) {
    /* nothing is believed or sent before the server's block 0 is ours */
    gz_chain_result r;
    pthread_mutex_unlock(gs->cfg.mu);
    r = gz_chain_check_network(g->src.chain, gs->cfg.network);
    pthread_mutex_lock(gs->cfg.mu);
    g->network_ok = r == GZ_CHAIN_OK;
    if (r == GZ_CHAIN_WRONG_NETWORK) {
      g->wrong = true;
      while (g->n_q > 0) copy_drop(g, g->n_q - 1);
    }
    bool same_work = !gs->stop && gen == gs->gen && (l < 0 || gs->r[l].serial == serial);
    if (!g->network_ok && !g->wrong && same_work) {
      if (l >= 0) {
        g->looked = true;
        g->s[l].next = now + GZ_CHAINW_LOOK_MS;
        g->st.failed++;
      } else {
        g->looked = false;
        sent(g, serial, GZ_CHAIN_UNREACHABLE);
      }
    }
    if (!g->network_ok || !same_work) {
      pthread_mutex_unlock(gs->cfg.mu);
      return;
    }
  }
  if (l >= 0) {
    look(g, (size_t)l, now);
  } else {
    copy *q = copy_find(g, serial);
    if (q != NULL) {
      gz_guard_tx *t = q->tx;
      gz_broadcast_result res;
      gz_chain_result r;
      t->refs++;
      q->again = false;
      g->looked = false;
      pthread_mutex_unlock(gs->cfg.mu);
      memset(&res, 0, sizeof res);
      r = gz_chain_broadcast(g->src.chain, t->raw, t->len, &res);
      pthread_mutex_lock(gs->cfg.mu);
      tx_unref(t);
      sent(g, serial, r);
    }
  }
  pthread_mutex_unlock(gs->cfg.mu);
}

static void *guard_main(void *arg) {
  guard *g = arg;
  gz_guards *gs = g->all;
  size_t i = (size_t)(g - gs->g);
  pthread_mutex_lock(gs->cfg.mu);
  while (!gs->stop) {
    uint32_t wait = gz_guard_wait_ms(gs, i);
    if (wait == UINT32_MAX) {
      (void)pthread_cond_wait(&gs->cv, gs->cfg.mu);
    } else if (wait > 0) {
      struct timespec until;
      clock_gettime(CLOCK_MONOTONIC, &until);
      until.tv_sec += (time_t)(wait / 1000u);
      until.tv_nsec += (long)(wait % 1000u) * 1000000L;
      if (until.tv_nsec >= 1000000000L) {
        until.tv_sec += 1;
        until.tv_nsec -= 1000000000L;
      }
      (void)pthread_cond_timedwait(&gs->cv, gs->cfg.mu, &until);
    } else {
      pthread_mutex_unlock(gs->cfg.mu);
      gz_guard_step(gs, i);
      pthread_mutex_lock(gs->cfg.mu);
    }
  }
  pthread_mutex_unlock(gs->cfg.mu);
  return NULL;
}

/* ---- all of them ------------------------------------------------------------ */

gz_guards *gz_guards_new(const gz_guards_config *cfg) {
  gz_guards *gs;
  pthread_condattr_t attr;
  bool ok;
  if (cfg == NULL || cfg->sources == NULL || cfg->n == 0 || cfg->n > GZ_MULTI_MAX_SERVERS || cfg->verify == NULL ||
      cfg->now_ms == NULL || cfg->mu == NULL || cfg->put == NULL || cfg->attempts == 0 ||
      !gz_network_is_test(cfg->network))
    return NULL;
  for (size_t i = 0; i < cfg->n; i++)
    if (cfg->sources[i].chain == NULL) return NULL;
  if ((gs = calloc(1, sizeof *gs + cfg->n * sizeof gs->g[0])) == NULL) return NULL;
  gs->cfg = *cfg;
  gs->cfg.sources = NULL; /* the caller's: copied below */
  gs->n = cfg->n;
  gs->gen = 1;
  gs->tip_at = now_of(gs);
  for (size_t i = 0; i < gs->n; i++) {
    gs->g[i].all = gs;
    gs->g[i].src = cfg->sources[i];
    gs->g[i].gen = 1;
  }
  if (pthread_condattr_init(&attr) != 0) {
    free(gs);
    return NULL;
  }
  ok = pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) == 0 && pthread_cond_init(&gs->cv, &attr) == 0;
  pthread_condattr_destroy(&attr);
  if (!ok) {
    free(gs);
    return NULL;
  }
  return gs;
}

bool gz_guards_start(gz_guards *gs) {
  for (size_t i = 0; i < gs->n; i++) {
    gs->g[i].running = pthread_create(&gs->g[i].thread, NULL, guard_main, &gs->g[i]) == 0;
    if (gs->g[i].running) continue;
    pthread_mutex_lock(gs->cfg.mu);
    gz_guards_stop(gs);
    pthread_mutex_unlock(gs->cfg.mu);
    gz_guards_join(gs);
    return false;
  }
  return true;
}

static void interrupt_all(gz_guards *gs) {
  for (size_t i = 0; i < gs->n; i++)
    if (gs->g[i].src.interrupt != NULL) gs->g[i].src.interrupt(gs->g[i].src.interrupt_ctx, true);
  pthread_cond_broadcast(&gs->cv);
}

void gz_guards_stop(gz_guards *gs) {
  gs->stop = true;
  interrupt_all(gs);
}

void gz_guards_join(gz_guards *gs) {
  for (size_t i = 0; i < gs->n; i++) {
    if (gs->g[i].running) pthread_join(gs->g[i].thread, NULL);
    gs->g[i].running = false;
    if (gs->g[i].src.interrupt != NULL) gs->g[i].src.interrupt(gs->g[i].src.interrupt_ctx, false);
  }
}

static void purge(gz_guards *gs) {
  memset(gs->r, 0, sizeof gs->r);
  for (size_t i = 0; i < gs->n; i++)
    while (gs->g[i].n_q > 0) copy_drop(&gs->g[i], gs->g[i].n_q - 1);
}

void gz_guards_reset(gz_guards *gs) {
  purge(gs);
  gs->gen++;
  gs->tip_at = now_of(gs);
  interrupt_all(gs);
}

void gz_guards_free(gz_guards *gs) {
  if (gs == NULL) return;
  purge(gs);
  pthread_cond_destroy(&gs->cv);
  free(gs);
}

void gz_guard_stats_get(const gz_guards *gs, size_t i, gz_chainw_guard_stats *out) {
  *out = gs->g[i].st;
  out->waiting = gs->g[i].n_q;
  out->wrong_network = gs->g[i].wrong;
}

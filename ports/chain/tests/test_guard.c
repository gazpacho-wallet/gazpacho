/*
 * The guards (guard.h), one per chain server: that a breach is answered in
 * time whatever the other servers do.
 *
 *  1. Each rule, against servers whose answers are scripted, on a clock the
 *     test moves, one step at a time.
 *  2. The worker with its guards, their threads and the real clock: shutdown,
 *     reset, a full event queue, and starts and stops in a row (also built
 *     with ThreadSanitizer: tools/chain-tsan.sh).
 *  3. The engine and the guards over the real backends beside hostile
 *     servers, on a simulated clock (guardsim.h): the time of the answer
 *     against the bound, and what the guards cost the rest (hostile cases
 *     HH-30 and HH-31).
 */
#define _POSIX_C_SOURCE 200809L
#include "guardsim.h"
#include "test.h"

#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

/* ---- transactions -------------------------------------------------------- */

typedef struct txn {
  uint8_t raw[100], id[GZ_HASH_LEN];
  size_t len;
} txn;

/* Spends output `vout` of `from`, with one output; `n` tells two apart. */
static txn spend(const uint8_t from[GZ_HASH_LEN], uint32_t vout, uint32_t n) {
  txn t;
  size_t at = 5;
  memset(&t, 0, sizeof t);
  t.raw[0] = 2;
  t.raw[4] = 1;
  memcpy(t.raw + at, from, GZ_HASH_LEN);
  at += GZ_HASH_LEN;
  memcpy(t.raw + at, &vout, 4);
  at += 5;
  memset(t.raw + at, 0xff, 4);
  at += 4;
  t.raw[at++] = 1;
  memcpy(t.raw + at, &n, 4);
  at += 8;
  t.raw[at++] = 22;
  t.raw[at + 1] = 20;
  at += 22;
  t.len = at + 4;
  if (!gz_txid_from_raw(t.raw, t.len, t.id)) {
    fprintf(stderr, "test_guard: not a transaction\n");
    exit(2);
  }
  return t;
}

static txn funding(uint32_t n) {
  uint8_t from[GZ_HASH_LEN] = {0x31};
  return spend(from, 0, 1000 + n);
}

/* ---- scripted servers ---------------------------------------------------- */

#define SRV_TX 16
typedef struct srv {
  gz_chain_result network; /* of the question for block 0 */
  bool other_network;
  gz_chain_result look, bytes, post;
  bool spent;
  txn spender; /* of every output it is asked about */
  uint32_t vin;
  const txn *tx[SRV_TX]; /* what it has */
  size_t n_tx;
  unsigned blocks, looks, raws, posts;
  uint8_t looked[GZ_HASH_LEN], posted[600][GZ_HASH_LEN];
  uint64_t looked_at, posted_at[600];
  void (*during)(struct srv *); /* once, inside the next request */
  /* the threaded tests: a request that waits until it is let go or interrupted */
  bool hang;
  bool cut;
  unsigned hung, offs, ons;
} srv;

static pthread_mutex_t srv_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t srv_cv = PTHREAD_COND_INITIALIZER;
static uint64_t at_ms;
static uint64_t clock_of(void *ctx) {
  (void)ctx;
  return at_ms;
}

/* Under srv_mu, but for what happens `during` the request. False: interrupted. */
static bool reach(srv *s) {
  void (*f)(srv *) = s->during;
  s->during = NULL;
  if (f != NULL) {
    pthread_mutex_unlock(&srv_mu);
    f(s);
    pthread_mutex_lock(&srv_mu);
  }
  if (s->hang && !s->cut) {
    s->hung++;
    pthread_cond_broadcast(&srv_cv);
    while (s->hang && !s->cut) pthread_cond_wait(&srv_cv, &srv_mu);
  }
  return !s->cut;
}
static void srv_interrupt(void *ctx, bool on) {
  srv *s = ctx;
  pthread_mutex_lock(&srv_mu);
  s->cut = on;
  if (on) s->ons++;
  else s->offs++;
  pthread_cond_broadcast(&srv_cv);
  pthread_mutex_unlock(&srv_mu);
}

static gz_chain_result s_block_hash(void *ctx, uint32_t height, uint8_t out[GZ_HASH_LEN]) {
  static const char ours[] = "0f9188f13cb7b2c71f2a335e3a4fc328bf5beb436012afca590b1a11466e2206";
  static const char signet[] = "00000008819873e925422c1ff0f99f7cc9bbb232af63a077a480a3633bee1ef6";
  srv *s = ctx;
  gz_chain_result r;
  pthread_mutex_lock(&srv_mu);
  s->blocks++;
  r = !reach(s) || height != 0 ? GZ_CHAIN_UNREACHABLE : s->network;
  if (r == GZ_CHAIN_OK && !gz_hash_from_hex(s->other_network ? signet : ours, 64, out)) r = GZ_CHAIN_MALFORMED;
  pthread_mutex_unlock(&srv_mu);
  return r;
}
static gz_chain_result s_tip(void *ctx, gz_chain_tip *out) {
  (void)ctx;
  memset(out, 0, sizeof *out);
  return GZ_CHAIN_UNREACHABLE; /* the engine never has one here */
}
static gz_chain_result s_outspend(void *ctx, const uint8_t txid[GZ_HASH_LEN], uint32_t vout, gz_outspend *out) {
  srv *s = ctx;
  gz_chain_result r;
  (void)vout;
  pthread_mutex_lock(&srv_mu);
  s->looks++;
  memcpy(s->looked, txid, GZ_HASH_LEN);
  s->looked_at = at_ms;
  r = reach(s) ? s->look : GZ_CHAIN_UNREACHABLE;
  if (r == GZ_CHAIN_OK && s->spent) {
    out->spent = true;
    memcpy(out->spender_txid, s->spender.id, GZ_HASH_LEN);
    out->spender_vin = s->vin;
  }
  pthread_mutex_unlock(&srv_mu);
  return r;
}
static gz_chain_result s_raw_tx(void *ctx, const uint8_t txid[GZ_HASH_LEN], uint8_t *buf, size_t cap, size_t *len) {
  srv *s = ctx;
  gz_chain_result r;
  pthread_mutex_lock(&srv_mu);
  s->raws++;
  r = reach(s) ? s->bytes : GZ_CHAIN_UNREACHABLE;
  if (r == GZ_CHAIN_OK) {
    r = GZ_CHAIN_NOT_FOUND;
    for (size_t i = 0; i < s->n_tx; i++) {
      if (memcmp(s->tx[i]->id, txid, GZ_HASH_LEN) != 0 || s->tx[i]->len > cap) continue;
      memcpy(buf, s->tx[i]->raw, s->tx[i]->len);
      *len = s->tx[i]->len;
      r = GZ_CHAIN_OK;
    }
  }
  pthread_mutex_unlock(&srv_mu);
  return r;
}
static gz_chain_result s_broadcast(void *ctx, const uint8_t *raw, size_t len, gz_broadcast_result *out) {
  srv *s = ctx;
  gz_chain_result r;
  uint8_t id[GZ_HASH_LEN];
  if (!gz_txid_from_raw(raw, len, id)) return GZ_CHAIN_INVALID_ARG;
  pthread_mutex_lock(&srv_mu);
  if (s->posts < 600) {
    memcpy(s->posted[s->posts], id, GZ_HASH_LEN);
    s->posted_at[s->posts] = at_ms;
  }
  s->posts++;
  r = reach(s) ? s->post : GZ_CHAIN_UNREACHABLE;
  pthread_mutex_unlock(&srv_mu);
  memcpy(out->txid, id, GZ_HASH_LEN);
  out->result = r;
  return r;
}
static const gz_chain_ops S_OPS = {.tip = s_tip, .block_hash = s_block_hash, .outspend = s_outspend, .raw_tx = s_raw_tx,
                                   .broadcast = s_broadcast};

/* ---- one bench ------------------------------------------------------------ */

#define MAX_EV 64
static struct {
  pthread_mutex_t mu;
  srv s[2];
  gz_chain chain[2];
  gz_guards *g;
  gz_chainw_event ev[MAX_EV];
  size_t n_ev;
  unsigned full;      /* times `put` still says there is no room */
  void (*waiting)(void); /* what happens meanwhile, mu held */
  bool verifies;
  atomic_uint verified; /* by several guards */
  txn f[6]; /* funding transactions */
} B;

static int b_put(void *ctx, const gz_chainw_event *ev) {
  (void)ctx;
  if (B.full > 0) {
    B.full--;
    if (B.waiting != NULL) B.waiting();
    return 0;
  }
  if (B.n_ev < MAX_EV) B.ev[B.n_ev] = *ev;
  B.n_ev++;
  return 1;
}
static bool b_verify(void *ctx, const uint8_t *raw, size_t len, uint32_t vin, uint64_t amount, const uint8_t *script,
                     size_t script_len) {
  (void)ctx;
  (void)raw;
  (void)len;
  (void)vin;
  (void)amount;
  (void)script;
  (void)script_len;
  B.verified++;
  return B.verifies;
}

static void bench(void) {
  gz_chainw_guard_source src[2];
  gz_guards_config c;
  if (B.g == NULL) pthread_mutex_init(&B.mu, NULL);
  gz_guards_free(B.g);
  pthread_mutex_t mu = B.mu;
  memset(&B, 0, sizeof B);
  B.mu = mu;
  memset(src, 0, sizeof src);
  at_ms = 5000000;
  B.verifies = true;
  for (int i = 0; i < 6; i++) B.f[i] = funding((uint32_t)i);
  for (int i = 0; i < 2; i++) {
    B.chain[i] = (gz_chain){&B.s[i], &S_OPS};
    src[i].chain = &B.chain[i];
    src[i].interrupt = srv_interrupt;
    src[i].interrupt_ctx = &B.s[i];
    for (int k = 0; k < 6; k++) B.s[i].tx[B.s[i].n_tx++] = &B.f[k];
  }
  memset(&c, 0, sizeof c);
  c.sources = src;
  c.n = 2;
  c.network = GZ_NET_REGTEST;
  c.verify = b_verify;
  c.attempts = 6;
  c.backoff_ms = 2000;
  c.backoff_max_ms = 60000;
  c.now_ms = clock_of;
  c.mu = &B.mu;
  c.put = b_put;
  B.g = gz_guards_new(&c);
  if (B.g == NULL) exit(2);
}

/* `s` names `t` as the spender, and has it. */
static void names(srv *s, const txn *t) {
  s->spent = true;
  s->spender = *t;
  if (s->n_tx == SRV_TX) s->n_tx--;
  s->tx[s->n_tx++] = t;
}

static bool set(int f, bool held) { return gz_guards_watch(B.g, B.f[f].id, 0, held); }
static gz_chainw_copy_info give(const txn *t) {
  gz_chainw_copy_info i;
  gz_guards_copy(B.g, gz_guard_tx_new(t->raw, t->len), &i);
  return i;
}
/* Guard `g` does all that is due now. */
static void settle(size_t g) {
  for (int i = 0; i < 2000 && gz_guard_wait_ms(B.g, g) == 0; i++) gz_guard_step(B.g, g);
}
/* `ms` go by, and guard `g` does what falls due on the way. */
static void pass(size_t g, uint64_t ms) {
  uint64_t end = at_ms + ms;
  for (;;) {
    uint32_t w;
    settle(g);
    w = gz_guard_wait_ms(B.g, g);
    if (w == UINT32_MAX || at_ms + w > end) break;
    at_ms += w;
  }
  at_ms = end;
}
static gz_chainw_guard_stats stats(size_t g) {
  gz_chainw_guard_stats st;
  gz_guard_stats_get(B.g, g, &st);
  return st;
}

/* ---- 1. the rules --------------------------------------------------------- */

static void test_config(test_state *T) {
  gz_chainw_guard_source src = {&B.chain[0], NULL, NULL};
  gz_guards_config c, ok;
  bench();
  memset(&ok, 0, sizeof ok);
  ok.sources = &src;
  ok.n = 1;
  ok.network = GZ_NET_REGTEST;
  ok.verify = b_verify;
  ok.attempts = 1;
  ok.now_ms = clock_of;
  ok.mu = &B.mu;
  ok.put = b_put;
  gz_guards *g = gz_guards_new(&ok);
  CHECK(g != NULL);
  gz_guards_free(g);
  c = ok; c.network = GZ_NET_MAINNET; CHECK(gz_guards_new(&c) == NULL); /* Kills g-mainnet. */
  c = ok; c.verify = NULL; CHECK(gz_guards_new(&c) == NULL);
  c = ok; c.n = 0; CHECK(gz_guards_new(&c) == NULL);
  c = ok; c.n = GZ_MULTI_MAX_SERVERS + 1; CHECK(gz_guards_new(&c) == NULL);
  c = ok; c.attempts = 0; CHECK(gz_guards_new(&c) == NULL);
  src.chain = NULL;
  CHECK(gz_guards_new(&ok) == NULL);
}

/* Block 0 once, then each output every 120 s; a spender is fetched and verified once and told, and again every ten
 * minutes while the servers do not agree. */
static void test_look_and_tell(test_state *T) {
  bench();
  txn x = spend(B.f[0].id, 0, 1);
  CHECK(gz_guard_wait_ms(B.g, 0) == UINT32_MAX);
  gz_guard_step(B.g, 0);
  CHECK(B.s[0].blocks == 0); /* nothing to do: nobody is asked */
  CHECK(set(0, false) && gz_guard_wait_ms(B.g, 0) == 0);
  settle(0);
  CHECK(B.s[0].blocks == 1 && B.s[0].looks == 1 && B.n_ev == 0);
  CHECK(gz_guard_wait_ms(B.g, 0) == GZ_CHAINW_LOOK_MS); /* Kills g-look-late. */
  at_ms += GZ_CHAINW_LOOK_MS - 1;
  gz_guard_step(B.g, 0);
  CHECK(B.s[0].looks == 1);
  at_ms += 1;
  names(&B.s[0], &x);
  settle(0);
  CHECK(B.s[0].blocks == 1 && B.s[0].looks == 2 && B.s[0].raws == 2 && B.verified == 1);
  CHECK(B.n_ev == 1 && B.ev[0].kind == GZ_CHAINW_SPEND_ONE_SOURCE && B.ev[0].confirmations == 0);
  CHECK(memcmp(B.ev[0].txid, x.id, GZ_HASH_LEN) == 0 && memcmp(B.ev[0].outpoint_txid, B.f[0].id, GZ_HASH_LEN) == 0);
  CHECK(B.ev[0].outpoint_vout == 0 && B.ev[0].vin == 0);
  pass(0, GZ_CHAINW_ONE_SOURCE_AGAIN_MS - 1);
  CHECK(B.n_ev == 1); /* Kills g-again-always. */
  pass(0, 1);
  CHECK(B.n_ev == 2 && B.s[0].raws == 2 && B.verified == 1); /* Kills g-again-never, g-fetched-again. */
  pass(0, 3600000);
  CHECK(B.n_ev == 8 && stats(0).told == 8 && stats(0).looks == B.s[0].looks);
}

/* The servers agree: not told again, while a tip is read. The agreement gone, or no tip for ten minutes: again. */
static void test_agreed(test_state *T) {
  bench();
  txn x = spend(B.f[0].id, 0, 1), y = spend(B.f[0].id, 0, 2);
  gz_chainw_event ev;
  (void)set(0, false);
  names(&B.s[0], &x);
  settle(0);
  memset(&ev, 0, sizeof ev);
  ev.kind = GZ_CHAINW_OUTPOINT_SPENT;
  memcpy(ev.outpoint_txid, B.f[0].id, GZ_HASH_LEN);
  memcpy(ev.txid, x.id, GZ_HASH_LEN);
  gz_guards_note(B.g, &ev);
  for (int i = 0; i < 60; i++) {
    gz_guards_tip_read(B.g, at_ms);
    pass(0, 60000);
  }
  CHECK(B.n_ev == 1); /* Kills g-agreed-ignored, g-tip-ignored. */
  pass(0, GZ_CHAINW_ONE_SOURCE_AGAIN_MS + GZ_CHAINW_LOOK_MS);
  CHECK(B.n_ev == 2); /* Kills g-no-tip. */
  gz_guards_tip_read(B.g, at_ms);
  /* they agree on another one: that is not this one */
  memcpy(ev.txid, y.id, GZ_HASH_LEN);
  gz_guards_note(B.g, &ev);
  for (int i = 0; i < 12; i++) {
    gz_guards_tip_read(B.g, at_ms);
    pass(0, 60000);
  }
  CHECK(B.n_ev == 3); /* Kills g-agreed-other. */
  memcpy(ev.txid, x.id, GZ_HASH_LEN);
  gz_guards_note(B.g, &ev);
  ev.kind = GZ_CHAINW_OUTPOINT_UNSPENT;
  gz_guards_note(B.g, &ev);
  for (int i = 0; i < 12; i++) {
    gz_guards_tip_read(B.g, at_ms);
    pass(0, 60000);
  }
  CHECK(B.n_ev == 4); /* Kills g-agreed-stays. */
  /* what the engine told as one source's spaces the guards' too */
  ev.kind = GZ_CHAINW_SPEND_ONE_SOURCE;
  gz_guards_note(B.g, &ev);
  uint64_t told = at_ms;
  while (B.n_ev == 4) pass(0, 1000);
  CHECK(at_ms - told >= GZ_CHAINW_ONE_SOURCE_AGAIN_MS); /* Kills g-engine-telling. */
}

/* A server that lies names the spender before it is published, and even agrees on it with another: the penalties
 * sent then were refused by the honest server. Its own guard tells it at its first sight all the same. */
static void test_first_sight_always_told(test_state *T) {
  bench();
  txn x = spend(B.f[0].id, 0, 1);
  gz_chainw_event ev;
  (void)set(0, false);
  settle(1);
  names(&B.s[0], &x);
  settle(0);
  CHECK(B.n_ev == 1);
  memset(&ev, 0, sizeof ev);
  ev.kind = GZ_CHAINW_OUTPOINT_SPENT;
  memcpy(ev.outpoint_txid, B.f[0].id, GZ_HASH_LEN);
  memcpy(ev.txid, x.id, GZ_HASH_LEN);
  gz_guards_note(B.g, &ev);
  at_ms += GZ_CHAINW_LOOK_MS;
  gz_guards_tip_read(B.g, at_ms);
  names(&B.s[1], &x);
  settle(1);
  CHECK(B.n_ev == 2 && B.s[1].raws == 0); /* Kills g-first-shared. */
  pass(1, 2 * GZ_CHAINW_LOOK_MS);
  CHECK(B.n_ev == 2);
  /* no answer changes nothing; "unspent" does: seen again, it is news */
  B.s[1].look = GZ_CHAIN_UNREACHABLE;
  pass(1, GZ_CHAINW_LOOK_MS);
  B.s[1].look = GZ_CHAIN_OK;
  pass(1, GZ_CHAINW_LOOK_MS);
  CHECK(B.n_ev == 2 && stats(1).failed == 1); /* Kills g-failed-forgets. */
  B.s[1].spent = false;
  pass(1, GZ_CHAINW_LOOK_MS);
  B.s[1].spent = true;
  gz_guards_tip_read(B.g, at_ms);
  pass(1, GZ_CHAINW_LOOK_MS);
  CHECK(B.n_ev == 3); /* Kills g-unspent-kept. */
}

/* Nothing is told on a server's word: its bytes must hash, spend the output, and verify. */
static void test_not_verified(test_state *T) {
  txn other;
  bench();
  txn x = spend(B.f[0].id, 0, 1);
  (void)set(0, false);
  names(&B.s[0], &x);
  B.verifies = false;
  settle(0);
  CHECK(B.verified == 1 && B.n_ev == 0 && stats(0).unverified == 1); /* Kills g-unverified. */
  B.verifies = true;
  B.s[0].bytes = GZ_CHAIN_UNREACHABLE;
  pass(0, GZ_CHAINW_LOOK_MS);
  CHECK(B.verified == 1 && B.n_ev == 0);
  B.s[0].bytes = GZ_CHAIN_OK;
  other = spend(B.f[1].id, 0, 1); /* it spends another output */
  names(&B.s[0], &other);
  pass(0, GZ_CHAINW_LOOK_MS);
  CHECK(B.verified == 1 && B.n_ev == 0);
  B.s[0].spender = x;
  B.s[0].tx[0] = &other; /* the spent transaction withheld */
  pass(0, GZ_CHAINW_LOOK_MS);
  CHECK(B.verified == 1 && B.n_ev == 0);
  B.s[0].tx[0] = &B.f[0];
  pass(0, GZ_CHAINW_LOOK_MS);
  CHECK(B.n_ev == 1);
  /* named first by a lie, then truly: the lie took nothing */
}

/* Many double-spends of one output, each verified: each is told at once, and the notes never run out. */
static void test_many_spenders(test_state *T) {
  static txn x[20];
  bench();
  (void)set(0, false);
  for (uint32_t i = 0; i < 20; i++) {
    x[i] = spend(B.f[0].id, 0, i);
    names(&B.s[0], &x[i]);
    pass(0, GZ_CHAINW_LOOK_MS);
    CHECK(B.n_ev == i + 1 && memcmp(B.ev[i].txid, x[i].id, GZ_HASH_LEN) == 0);
  }
}

/* A held output is not asked about before its release; once released, always. */
static void test_held(test_state *T) {
  bench();
  CHECK(set(0, true));
  CHECK(gz_guard_wait_ms(B.g, 0) == UINT32_MAX);
  gz_guard_step(B.g, 0);
  CHECK(B.s[0].blocks == 0 && B.s[0].looks == 0); /* Kills g-held-asked. */
  gz_guards_release(B.g, B.f[1].id, 0); /* another one's */
  CHECK(gz_guard_wait_ms(B.g, 0) == UINT32_MAX); /* Kills g-release-any. */
  gz_guards_release(B.g, B.f[0].id, 5000);
  gz_guards_release(B.g, B.f[0].id, 60000); /* the earlier one stands */
  CHECK(gz_guard_wait_ms(B.g, 0) == 5000); /* Kills g-release-later. */
  at_ms += 4999;
  gz_guard_step(B.g, 0);
  CHECK(B.s[0].looks == 0);
  at_ms += 1;
  settle(0);
  CHECK(B.s[0].looks == 1);
  CHECK(set(0, true)); /* asked about already: holding it back hides nothing */
  pass(0, GZ_CHAINW_LOOK_MS);
  CHECK(B.s[0].looks >= 2); /* Kills g-held-again. */
}

/* A server on another network is asked for its block 0 and nothing else, ever, and given nothing. */
static void test_wrong_network(test_state *T) {
  bench();
  txn x = spend(B.f[0].id, 0, 1), p = spend(x.id, 0, 1);
  (void)set(0, false);
  names(&B.s[0], &x);
  B.s[0].other_network = true;
  (void)give(&p);
  settle(0);
  CHECK(B.s[0].blocks == 1 && B.s[0].looks == 0 && B.s[0].posts == 0 && B.n_ev == 0); /* Kills g-network-ignored. */
  CHECK(stats(0).wrong_network && stats(0).waiting == 0);
  CHECK(gz_guard_wait_ms(B.g, 0) == UINT32_MAX);
  gz_chainw_copy_info i = give(&p);
  CHECK(i.held == 1 && stats(1).waiting == 1);
  gz_guards_reset(B.g);
  (void)set(0, false);
  B.s[0].other_network = false;
  settle(0);
  CHECK(B.s[0].blocks == 1 && B.s[0].looks == 0); /* Kills g-network-forgotten. */
  /* one that cannot be read yet is asked again before anything else, a copy with its own waits */
  bench();
  B.s[0].network = GZ_CHAIN_UNREACHABLE;
  (void)give(&p);
  settle(0);
  CHECK(B.s[0].blocks == 1 && B.s[0].posts == 0 && gz_guard_wait_ms(B.g, 0) == 2000);
  B.s[0].network = GZ_CHAIN_OK;
  at_ms += 2000;
  settle(0);
  CHECK(B.s[0].blocks == 2 && B.s[0].posts == 1);
  bench();
  B.s[0].network = GZ_CHAIN_UNREACHABLE;
  (void)set(0, false);
  settle(0);
  CHECK(B.s[0].blocks == 1 && B.s[0].looks == 0 && gz_guard_wait_ms(B.g, 0) == GZ_CHAINW_LOOK_MS);
}

/* A copy: once when taken or refused; up to six times, further and further apart, while there is no answer; one that
 * waits is not queued twice, and asking again gives it all its tries. */
static void test_copy(test_state *T) {
  static const uint32_t waits[] = {2000, 4000, 8000, 16000, 32000};
  bench();
  txn p = spend(B.f[0].id, 0, 1), q = spend(B.f[0].id, 0, 2);
  CHECK(give(&p).held == 2 && give(&p).held == 2 && stats(0).waiting == 1); /* Kills g-copy-twice. */
  settle(0);
  CHECK(B.s[0].posts == 1 && stats(0).waiting == 0 && stats(0).sent == 1 && stats(1).waiting == 1);
  CHECK(memcmp(B.s[0].posted[0], p.id, GZ_HASH_LEN) == 0);
  (void)give(&p); /* gone from here: asked for once more, sent once more */
  settle(0);
  CHECK(B.s[0].posts == 2);
  B.s[0].post = GZ_CHAIN_REJECTED;
  (void)give(&q);
  pass(0, 3600000);
  CHECK(B.s[0].posts == 3 && stats(0).rejected == 1); /* Kills g-refusal-argued. */
  B.s[0].post = GZ_CHAIN_UNREACHABLE;
  (void)give(&q);
  uint64_t from = at_ms;
  pass(0, 3600000);
  CHECK(B.s[0].posts == 9 && stats(0).given_up == 1 && stats(0).waiting == 0); /* Kills g-tries. */
  for (int i = 0; i < 5; i++) {
    CHECK(B.s[0].posted_at[4 + i] - from == waits[i]); /* Kills g-backoff. */
    from = B.s[0].posted_at[4 + i];
  }
  (void)give(&q);
  pass(0, 20000); /* at 0, 2, 6 and 14 s */
  CHECK(B.s[0].posts == 13);
  (void)give(&q);
  CHECK(gz_guard_wait_ms(B.g, 0) == 10000); /* Kills g-asked-hurries. */
  pass(0, 3600000);
  CHECK(B.s[0].posts == 19); /* Kills g-tries-not-again. */
}

static txn again_tx;
static void ask_again(srv *s) {
  (void)s;
  pthread_mutex_lock(&B.mu);
  (void)give(&again_tx);
  pthread_mutex_unlock(&B.mu);
}
/* Asked for while it is on its way: a refusal may be older than the request (the spender had not come in yet). */
static void test_copy_asked_in_flight(test_state *T) {
  bench();
  again_tx = spend(B.f[0].id, 0, 1);
  (void)set(0, false);
  settle(0); /* its block 0 is read */
  (void)give(&again_tx);
  B.s[0].post = GZ_CHAIN_REJECTED;
  B.s[0].during = ask_again;
  settle(0);
  CHECK(B.s[0].posts == 2 && stats(0).waiting == 0); /* Kills g-flight-refused. */
  (void)give(&again_tx);
  B.s[0].post = GZ_CHAIN_OK;
  B.s[0].during = ask_again;
  settle(0);
  CHECK(B.s[0].posts == 3 && stats(0).waiting == 0); /* it is there: Kills g-flight-taken. */
}

/* A due look and a due copy alternate. */
static void test_alternate(test_state *T) {
  bench();
  for (int i = 0; i < 4; i++) CHECK(set(i, false));
  CHECK(!set(4, false)); /* Kills g-fifth. */
  for (uint32_t i = 0; i < 20; i++) {
    txn p = spend(B.f[0].id, 1, i);
    (void)give(&p);
  }
  for (unsigned i = 1; i <= 8; i++) {
    gz_guard_step(B.g, 0);
    CHECK(B.s[0].looks + B.s[0].posts == i && B.s[0].looks >= i / 2 && B.s[0].posts >= i / 2); /* Kills g-looks-first, g-copies-first. */
  }
  /* each of the four in its turn */
  settle(0);
  CHECK(B.s[0].looks == 4 && B.s[0].posts == 20);
  at_ms += GZ_CHAINW_LOOK_MS;
  for (int i = 0; i < 4; i++) {
    gz_guard_step(B.g, 0);
    CHECK(memcmp(B.s[0].looked, B.f[i].id, GZ_HASH_LEN) == 0);
  }
}

/* 256 wait; the 257th. A penalty takes the place of what is none, and the server gets the penalties first. */
static void test_full_queue(test_state *T) {
  static txn pen[300];
  gz_chainw_copy_info in;
  bench();
  txn x = spend(B.f[0].id, 0, 1), y = spend(B.f[1].id, 0, 1), z = spend(B.f[2].id, 1, 7);
  CHECK(set(0, false) && set(1, false));
  names(&B.s[0], &x);
  settle(0); /* told for both outputs asked about: x spends the first alone */
  CHECK(B.n_ev == 1);
  for (uint32_t i = 0; i < GZ_CHAINW_COPIES_MAX; i++) {
    txn o = spend(B.f[5].id, 1, i);
    in = give(&o);
    CHECK(in.held == 2 && in.evicted == 0 && in.refused == 0);
  }
  in = give(&z);
  CHECK(in.held == 0 && in.refused == 2 && stats(0).refused == 1 && stats(0).waiting == GZ_CHAINW_COPIES_MAX); /* Kills g-full-grows. */
  /* 44 answers to x, for four outputs' worth: every one finds its place, at both guards */
  for (uint32_t i = 0; i < 176; i++) {
    pen[i] = spend(x.id, i, i);
    in = give(&pen[i]);
    CHECK(in.held == 2 && in.evicted == 2); /* Kills g-penalty-refused. */
  }
  settle(0);
  CHECK(B.s[0].posts == GZ_CHAINW_COPIES_MAX);
  for (uint32_t i = 0; i < 176; i++) CHECK(memcmp(B.s[0].posted[i], pen[i].id, GZ_HASH_LEN) == 0); /* Kills g-order-plain. */
  /* the others that stayed are the oldest */
  for (uint32_t i = 0; i < 80; i++) {
    txn o = spend(B.f[5].id, 1, i);
    CHECK(memcmp(B.s[0].posted[176 + i], o.id, GZ_HASH_LEN) == 0); /* Kills g-evict-oldest. */
  }
  /* decoys that another server showed fill the queue of this one; the spender it names itself wins still */
  names(&B.s[1], &y);
  settle(1);
  for (uint32_t i = 0; i < 300; i++) {
    pen[i] = spend(y.id, i, i);
    in = give(&pen[i]);
  }
  CHECK(stats(0).waiting == GZ_CHAINW_COPIES_MAX && in.refused >= 1);
  B.s[0].posts = 0;
  txn w = spend(x.id, 500, 500);
  in = give(&w);
  CHECK(in.held >= 1 && stats(0).waiting == GZ_CHAINW_COPIES_MAX);
  gz_guard_step(B.g, 0);
  CHECK(B.s[0].posts == 1 && memcmp(B.s[0].posted[0], w.id, GZ_HASH_LEN) == 0); /* Kills g-own-class. */
}

/* The answer to a spender that the servers agreed on, before any guard saw it, and its place once the output is set
 * again: still a penalty. */
static void test_penalty_keeps_rank(test_state *T) {
  bench();
  txn x = spend(B.f[0].id, 0, 1), y = spend(B.f[1].id, 0, 1), px = spend(x.id, 0, 1), py = spend(y.id, 0, 1);
  gz_chainw_copy_info in;
  gz_chainw_event ev;
  CHECK(set(0, false) && set(1, false));
  in = give(&px);
  CHECK(in.held == 2 && !in.answers); /* nobody has shown it yet */
  bench();
  CHECK(set(0, false) && set(1, false));
  memset(&ev, 0, sizeof ev);
  ev.kind = GZ_CHAINW_OUTPOINT_SPENT;
  memcpy(ev.outpoint_txid, B.f[0].id, GZ_HASH_LEN);
  memcpy(ev.txid, x.id, GZ_HASH_LEN);
  gz_guards_note(B.g, &ev);
  for (uint32_t i = 0; i < GZ_CHAINW_COPIES_MAX; i++) {
    txn o = spend(B.f[5].id, 1, i);
    in = give(&o);
    CHECK(!in.answers);
  }
  in = give(&px);
  CHECK(in.answers && in.held == 2 && in.evicted == 2); /* Kills g-agreed-rank. */
  /* the other output's spender, shown to one guard; then both outputs are set again */
  names(&B.s[1], &y);
  settle(1);
  int verified = (int)B.verified;
  in = give(&py);
  CHECK(in.answers && in.held == 2);
  CHECK(set(0, false) && set(1, false));
  txn px2 = spend(x.id, 1, 1), py2 = spend(y.id, 1, 1);
  in = give(&py2);
  CHECK(in.answers && in.held == 2); /* Kills g-set-again-forgets. */
  in = give(&px2);
  CHECK(in.answers && in.held == 2);
  /* no longer agreed: told again if a server still names it, and still a penalty */
  ev.kind = GZ_CHAINW_OUTPOINT_UNSPENT;
  memset(ev.txid, 0, GZ_HASH_LEN);
  gz_guards_note(B.g, &ev);
  txn px3 = spend(x.id, 2, 1);
  in = give(&px3);
  CHECK(in.answers && in.held == 2); /* Kills g-unspent-rank. */
  settle(0);
  for (int i = 0; i < 5; i++) {
    const uint8_t *id = B.s[0].posted[i];
    CHECK(memcmp(id, px.id, 32) == 0 || memcmp(id, py.id, 32) == 0 || memcmp(id, px2.id, 32) == 0 ||
          memcmp(id, py2.id, 32) == 0 || memcmp(id, px3.id, 32) == 0);
  }
  /* set again: told again, its signature not asked for twice */
  int told = (int)B.n_ev;
  at_ms += GZ_CHAINW_LOOK_MS;
  settle(1);
  CHECK((int)B.n_ev > told && verified > 0 && (int)B.verified == verified);
}

static void do_reset(srv *s) {
  pthread_mutex_lock(&B.mu);
  gz_guards_reset(B.g);
  pthread_mutex_unlock(&B.mu);
  s->cut = false; /* the answer comes all the same: it is the generation that voids it */
}
static void do_unwatch(srv *s) {
  (void)s;
  pthread_mutex_lock(&B.mu);
  gz_guards_unwatch(B.g, B.f[0].id, 0);
  pthread_mutex_unlock(&B.mu);
}
static void do_set_again(srv *s) {
  (void)s;
  pthread_mutex_lock(&B.mu);
  (void)set(0, false);
  pthread_mutex_unlock(&B.mu);
}

/* A reset, a drop or a new setting while a request is on its way: what comes back is of the old one, and void. */
static void test_stale(test_state *T) {
  txn x, p;
  for (int at = 0; at < 3; at++) { /* in the question, or in one of the two fetches */
    bench();
    x = spend(B.f[0].id, 0, 1);
    names(&B.s[0], &x);
    (void)set(0, false);
    B.s[0].during = NULL;
    if (at == 0) {
      gz_guard_step(B.g, 0); /* block 0 and the look, told */
      CHECK(B.n_ev == 1);
      gz_guards_reset(B.g);
      CHECK(B.s[0].ons == 1 && B.s[0].offs == 0);
      (void)set(0, false);
      gz_guard_step(B.g, 0);
      CHECK(B.s[0].offs == 1 && B.n_ev == 2); /* the guard lets its own client go on: Kills g-stays-cut. */
      at_ms += GZ_CHAINW_ONE_SOURCE_AGAIN_MS;
      B.s[0].during = do_reset;
      gz_guard_step(B.g, 0);
      CHECK(B.n_ev == 2 && gz_guard_wait_ms(B.g, 0) == 0); /* Kills g-stale-told. */
      gz_guard_step(B.g, 0);
      CHECK(gz_guard_wait_ms(B.g, 0) == UINT32_MAX); /* and it watches nothing */
    } else {
      B.s[0].spent = false;
      settle(0);
      B.s[0].spent = true;
      at_ms += GZ_CHAINW_LOOK_MS;
      B.s[0].during = at == 1 ? do_unwatch : do_reset;
      settle(0);
      CHECK(B.n_ev == 0); /* Kills g-dropped-told. */
    }
  }
  bench();
  x = spend(B.f[0].id, 0, 1);
  names(&B.s[0], &x);
  (void)set(0, false);
  B.s[0].blocks = 0;
  B.s[0].during = do_reset; /* in the question for block 0 */
  gz_guard_step(B.g, 0);
  CHECK(B.s[0].blocks == 1 && B.s[0].looks == 0);
  /* a copy on its way when everything is purged */
  bench();
  p = spend(B.f[0].id, 0, 9);
  (void)give(&p);
  B.s[0].during = do_reset; /* in the question for block 0 */
  settle(0);
  CHECK(B.s[0].posts == 0);
  CHECK(stats(0).waiting == 0 && stats(1).waiting == 0);
  (void)give(&p);
  gz_guard_step(B.g, 0);
  B.s[0].during = do_reset;
  (void)give(&p);
  gz_guard_step(B.g, 0);
  CHECK(stats(0).waiting == 0);
  /* set again meanwhile: the answer is void, so it is asked at once, and what it says is told again */
  bench();
  names(&B.s[0], &x);
  (void)set(0, false);
  settle(0);
  CHECK(B.n_ev == 1);
  at_ms += GZ_CHAINW_LOOK_MS;
  B.s[0].looks = 0;
  B.s[0].during = do_set_again;
  gz_guard_step(B.g, 0);
  CHECK(B.s[0].looks == 1 && B.n_ev == 1 && gz_guard_wait_ms(B.g, 0) == 0); /* Kills g-void-waits. */
  settle(0);
  CHECK(B.s[0].looks == 2 && B.n_ev == 2);
  (void)set(0, false); /* set again in between: told again at the next look, which is not hurried */
  CHECK(gz_guard_wait_ms(B.g, 0) == GZ_CHAINW_LOOK_MS); /* Kills g-set-again-hurries. */
  pass(0, GZ_CHAINW_LOOK_MS);
  CHECK(B.n_ev == 3);
  /* the same in the first minutes of the machine's clock, when nothing is ten minutes old */
  bench();
  at_ms = 1000;
  names(&B.s[0], &x);
  (void)set(0, false);
  settle(0);
  CHECK(B.n_ev == 1);
  (void)set(0, false);
  pass(0, GZ_CHAINW_LOOK_MS);
  CHECK(B.n_ev == 2); /* Kills g-set-again-silent. */
}

static void unwatch_0(void) { gz_guards_unwatch(B.g, B.f[0].id, 0); }

/* No room for the event: the guard waits, and looks at its watch again before it tells. */
static void test_no_room(test_state *T) {
  bench();
  txn x = spend(B.f[0].id, 0, 1);
  (void)set(0, false);
  names(&B.s[0], &x);
  B.full = 3;
  settle(0);
  CHECK(B.full == 0 && B.n_ev == 1);
  bench();
  (void)set(0, false);
  names(&B.s[0], &x);
  B.full = 1;
  B.waiting = unwatch_0;
  settle(0);
  CHECK(B.n_ev == 0); /* Kills g-room-stale. */
  gz_guards_free(B.g);
  B.g = NULL;
}

/* ---- 2. the worker and its guards, on the real clock ------------------------ */

static struct {
  srv s[3]; /* the worker's own, and the two guards' */
  gz_chain chain[3];
  txn f[2], x[2];
} R;

static uint64_t real_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}
static void nap(uint32_t ms) {
  struct timespec t = {(time_t)(ms / 1000), (long)(ms % 1000) * 1000000};
  nanosleep(&t, NULL);
}

static gz_chainw *worker(size_t results) {
  gz_chainw_guard_source src[2];
  gz_chainw_config c;
  gz_chainw *w;
  memset(&R, 0, sizeof R);
  memset(src, 0, sizeof src);
  B.verifies = true;
  for (int i = 0; i < 2; i++) {
    R.f[i] = funding((uint32_t)i);
    R.x[i] = spend(R.f[i].id, 0, 1);
  }
  for (int i = 0; i < 3; i++) {
    R.chain[i] = (gz_chain){&R.s[i], &S_OPS};
    for (int k = 0; k < 2; k++) {
      R.s[i].tx[R.s[i].n_tx++] = &R.f[k];
      R.s[i].tx[R.s[i].n_tx++] = &R.x[k];
    }
  }
  for (int i = 0; i < 2; i++) {
    src[i].chain = &R.chain[i + 1];
    src[i].interrupt = srv_interrupt;
    src[i].interrupt_ctx = &R.s[i + 1];
  }
  R.s[0].look = GZ_CHAIN_UNREACHABLE; /* the engine finds nothing: what is told is the guards' */
  gz_chainw_config_default(&c, &R.chain[0], GZ_NET_REGTEST);
  c.max_results = results;
  c.interrupt = srv_interrupt;
  c.interrupt_ctx = &R.s[0];
  c.guards = src;
  c.n_guards = 2;
  c.verify_spend = b_verify;
  w = gz_chainw_new(&c);
  if (w == NULL) {
    fprintf(stderr, "test_guard: no worker\n");
    exit(2);
  }
  return w;
}

static void script(srv *s, bool hang, const txn *spender) {
  pthread_mutex_lock(&srv_mu);
  s->hang = hang;
  s->spent = spender != NULL;
  if (spender != NULL) s->spender = *spender;
  pthread_cond_broadcast(&srv_cv);
  pthread_mutex_unlock(&srv_mu);
}
static void until_hung(srv *s, unsigned n) {
  pthread_mutex_lock(&srv_mu);
  while (s->hung < n) pthread_cond_wait(&srv_cv, &srv_mu);
  pthread_mutex_unlock(&srv_mu);
}
/* The next one-source spend, within 10 s. */
static bool next_told(gz_chainw *w, gz_chainw_event *ev) {
  for (int i = 0; i < 10000; i++) {
    while (gz_chainw_take(w, ev) == 1)
      if (ev->kind == GZ_CHAINW_SPEND_ONE_SOURCE) return true;
    nap(1);
  }
  return false;
}
static unsigned posts_of(srv *s) {
  pthread_mutex_lock(&srv_mu);
  unsigned n = s->posts;
  pthread_mutex_unlock(&srv_mu);
  return n;
}

/* A channel's output, as the program sets it: the guards' look and the watch. */
static int channel(gz_chainw *w, const uint8_t txid[GZ_HASH_LEN], bool held) {
  int rc = gz_chainw_guard(w, txid, 0, held);
  return rc != GZ_CHAINW_OK ? rc : gz_chainw_watch_outpoint(w, txid, 0, 0, held ? GZ_CHAINW_NOT_BEFORE : 0);
}
static int channel_over(gz_chainw *w, const uint8_t txid[GZ_HASH_LEN]) {
  int rc = gz_chainw_unguard(w, txid, 0);
  return rc != GZ_CHAINW_OK ? rc : gz_chainw_unwatch_outpoint(w, txid, 0);
}

static void test_worker_config(test_state *T) {
  gz_chainw_guard_source src = {&R.chain[0], NULL, NULL};
  gz_chainw_config c;
  gz_chainw_guard_stats st;
  gz_chainw_copy_info info;
  gz_chainw_stats all;
  gz_chainw *w = worker(8);
  gz_chainw_stats_get(w, &all);
  CHECK(all.guards == 2);
  CHECK(gz_chainw_guard_stats_get(w, 1, &st) && !gz_chainw_guard_stats_get(w, 2, &st));
  CHECK(gz_chainw_copy(w, (const uint8_t *)"no", 2, &info) == GZ_CHAINW_INVALID);
  CHECK(gz_chainw_guard(w, NULL, 0, false) == GZ_CHAINW_INVALID && gz_chainw_unguard(w, NULL, 0) == GZ_CHAINW_INVALID);
  CHECK(gz_chainw_watch_outpoint(w, R.f[0].id, 0, 0, 2) == GZ_CHAINW_INVALID);
  gz_chainw_free(w);
  gz_chainw_config_default(&c, &R.chain[0], GZ_NET_REGTEST);
  c.interrupt = srv_interrupt;
  c.interrupt_ctx = &R.s[0];
  c.n_guards = 1;
  c.verify_spend = b_verify;
  CHECK(gz_chainw_new(&c) == NULL);
  c.guards = &src;
  c.verify_spend = NULL;
  CHECK(gz_chainw_new(&c) == NULL);
  /* none: as it always was, and a copy goes nowhere */
  c.guards = NULL;
  c.n_guards = 0;
  w = gz_chainw_new(&c);
  CHECK(w != NULL);
  if (w == NULL) return;
  CHECK(channel(w, R.f[0].id, false) == GZ_CHAINW_OK);
  CHECK(gz_chainw_copy(w, R.x[0].raw, R.x[0].len, &info) == GZ_CHAINW_OK && info.held == 0);
  CHECK(!gz_chainw_guard_stats_get(w, 0, &st));
  gz_chainw_free(w);
}

/* One server hangs for good. The other's guard tells the breach, and carries the answer. An output that is not a
 * channel's is not looked at. */
static void test_other_hangs(test_state *T) {
  gz_chainw *w = worker(8);
  gz_chainw_copy_info info;
  gz_chainw_event ev;
  script(&R.s[0], true, NULL); /* the engine is stuck behind it too */
  script(&R.s[1], true, NULL);
  script(&R.s[2], false, &R.x[0]);
  CHECK(gz_chainw_watch_outpoint(w, R.f[1].id, 0, 0, 0) == GZ_CHAINW_OK);
  nap(50);
  CHECK(R.s[2].looks == 0); /* Kills g-every-output. */
  CHECK(channel(w, R.f[0].id, false) == GZ_CHAINW_OK);
  until_hung(&R.s[1], 1);
  CHECK(next_told(w, &ev) && memcmp(ev.txid, R.x[0].id, GZ_HASH_LEN) == 0 && ev.generation == 1);
  txn p = spend(R.x[0].id, 0, 1);
  CHECK(gz_chainw_copy(w, p.raw, p.len, &info) == GZ_CHAINW_OK && info.held == 2);
  for (int i = 0; i < 5000 && posts_of(&R.s[2]) == 0; i++) nap(1);
  CHECK(posts_of(&R.s[2]) == 1 && posts_of(&R.s[1]) == 0);
  CHECK(channel_over(w, R.f[0].id) == GZ_CHAINW_OK);
  CHECK(channel(w, R.f[0].id, true) == GZ_CHAINW_OK);
  nap(50);
  while (gz_chainw_take(w, &ev) == 1) {
  }
  CHECK(gz_chainw_release(w, R.f[0].id, 0) == GZ_CHAINW_OK);
  CHECK(next_told(w, &ev)); /* Kills k-guard-release. */
  uint64_t from = real_ms();
  gz_chainw_free(w); /* with two requests that hang */
  CHECK(real_ms() - from < 1000); /* Kills k-guard-stop-interrupt. */
  CHECK(!R.s[1].cut && !R.s[2].cut); /* the clients can be used again */
}

/* A reset while every request hangs: it does not wait, what hung is void, and the new generation has its guards. */
static void test_reset_hangs(test_state *T) {
  gz_chainw *w = worker(8);
  gz_chainw_event ev;
  for (int i = 0; i < 3; i++) script(&R.s[i], true, &R.x[0]);
  CHECK(channel(w, R.f[0].id, false) == GZ_CHAINW_OK);
  for (int round = 0; round < 20; round++) {
    until_hung(&R.s[1], (unsigned)round + 1);
    uint64_t from = real_ms();
    uint64_t g = gz_chainw_reset(w);
    if (round % 3 == 0) g = gz_chainw_reset(w); /* twice in a row */
    CHECK(real_ms() - from < 200);
    CHECK(g > 1 && gz_chainw_take(w, &ev) == 0);
    CHECK(channel(w, R.f[0].id, false) == GZ_CHAINW_OK);
  }
  uint64_t g = gz_chainw_reset(w);
  for (int i = 0; i < 3; i++) script(&R.s[i], false, &R.x[1]);
  CHECK(channel(w, R.f[1].id, false) == GZ_CHAINW_OK);
  for (int i = 0; i < 2; i++) /* one from each guard: Kills k-guard-reset. */
    CHECK(next_told(w, &ev) && ev.generation == g && memcmp(ev.outpoint_txid, R.f[1].id, GZ_HASH_LEN) == 0);
  gz_chainw_free(w);
}

static bool until_waits(gz_chainw *w, size_t queued, uint64_t waits) {
  gz_chainw_stats st;
  for (int i = 0; i < 5000; i++) {
    gz_chainw_stats_get(w, &st);
    if (st.queued_events == queued && st.waits >= waits) return true;
    nap(1);
  }
  return false;
}

/* Both guards wait for room, then the worker behind them; the guards' output is dropped, so they need none after all.
 * Two events are taken, no more come: the worker must have been woken too. */
static void test_room_for_all(test_state *T) {
  gz_chainw *w = worker(2);
  gz_chainw_stats st;
  gz_chainw_event ev;
  bool third = false;
  for (int i = 1; i < 3; i++) script(&R.s[i], false, &R.x[0]);
  for (int quiet = 0; quiet < 100; quiet++, nap(1)) /* the first pass is over */
    while (gz_chainw_take(w, &ev) == 1) quiet = 0;
  CHECK(gz_chainw_coin(w, 1, R.f[0].id, 0) == GZ_CHAINW_OK && gz_chainw_coin(w, 2, R.f[0].id, 0) == GZ_CHAINW_OK);
  CHECK(until_waits(w, 2, 0));
  gz_chainw_stats_get(w, &st);
  CHECK(channel(w, R.f[0].id, false) == GZ_CHAINW_OK);
  CHECK(until_waits(w, 2, st.waits + 2));
  CHECK(gz_chainw_coin(w, 3, R.f[0].id, 0) == GZ_CHAINW_OK);
  CHECK(until_waits(w, 2, st.waits + 3));
  CHECK(channel_over(w, R.f[0].id) == GZ_CHAINW_OK);
  for (int i = 0; i < 3000 && !third; i++, nap(1))
    while (gz_chainw_take(w, &ev) == 1) third = third || (ev.kind == GZ_CHAINW_COIN && ev.coin.id == 3);
  CHECK(third); /* Kills g-room-lost. */
  gz_chainw_free(w);
}

/* The event queue is full: the guards wait for room, nothing is lost, one whose output is dropped meanwhile tells
 * nothing and leaves the room to the others, and a stop ends the wait. */
static void test_events_full(test_state *T) {
  gz_chainw *w = worker(2);
  gz_chainw_stats st;
  gz_chainw_event ev;
  unsigned told = 0;
  for (int i = 1; i < 3; i++) script(&R.s[i], false, &R.x[0]);
  /* both guards name x[0] for f[0]; two events fill the queue (the engine's news is one of them, or comes after) */
  CHECK(channel(w, R.f[0].id, false) == GZ_CHAINW_OK);
  for (int i = 0; i < 5000; i++) {
    gz_chainw_stats_get(w, &st);
    if (st.queued_events == 2 && st.waits > 0) break;
    nap(1);
  }
  CHECK(st.queued_events == 2 && st.waits > 0);
  while (next_told(w, &ev)) {
    if (++told == 2) break;
  }
  CHECK(told == 2);
  gz_chainw_free(w);
  for (int drop = 0; drop < 2; drop++) {
    w = worker(2);
    for (int i = 1; i < 3; i++) script(&R.s[i], false, &R.x[0]);
    CHECK(channel(w, R.f[0].id, false) == GZ_CHAINW_OK);
    for (int i = 0; i < 5000; i++) {
      gz_chainw_stats_get(w, &st);
      if (st.queued_events == 2 && st.waits > 0) break;
      nap(1);
    }
    CHECK(st.queued_events == 2 && st.waits > 0);
    if (drop != 0) {
      CHECK(channel_over(w, R.f[0].id) == GZ_CHAINW_OK);
      CHECK(gz_chainw_coin(w, 7, R.f[0].id, 0) == GZ_CHAINW_OK);
      bool coin = false;
      for (int i = 0; i < 10000 && !coin; i++) {
        while (gz_chainw_take(w, &ev) == 1) coin = coin || ev.kind == GZ_CHAINW_COIN;
        if (!coin) nap(1);
      }
      CHECK(coin); /* whoever is woken for the room and needs none does not keep it */
    }
    uint64_t from = real_ms();
    gz_chainw_free(w);
    CHECK(real_ms() - from < 1000);
  }
}

/* Starts, stops, resets, drops and copies against servers that hang, answer and are cut off: nothing to assert but
 * that it ends, that no event is of an older generation, and what the sanitizers see. */
static void test_stress(test_state *T) {
  const char *n = getenv("GZ_GUARD_ROUNDS");
  unsigned rounds = n != NULL ? (unsigned)atoi(n) : 60;
  uint32_t seed = 7;
  for (unsigned r = 0; r < rounds; r++) {
    gz_chainw *w = worker(2 + r % 3);
    uint64_t gen = 1;
    gz_chainw_event ev;
    for (int i = 0; i < 40; i++) {
      gz_chainw_copy_info info;
      txn p = spend(R.x[0].id, (uint32_t)i % 7, 1);
      seed = seed * 1103515245u + 12345u;
      int what = (int)(seed >> 16) % 9, f = (int)(seed >> 24) % 2;
      int rc = GZ_CHAINW_OK;
      if (what <= 1) rc = channel(w, R.f[f].id, what == 1);
      else if (what == 2) rc = channel_over(w, R.f[f].id);
      else if (what == 3) rc = gz_chainw_release(w, R.f[f].id, (seed >> 8) % 3);
      else if (what == 4) script(&R.s[(seed >> 8) % 3], (seed >> 12) % 2 != 0, (seed >> 13) % 2 != 0 ? &R.x[f] : NULL);
      else if (what == 5 && (seed >> 9) % 3 == 0) gen = gz_chainw_reset(w);
      else if (what == 6) nap((seed >> 9) % 3);
      else rc = gz_chainw_copy(w, p.raw, p.len, &info);
      CHECK(rc == GZ_CHAINW_OK);
      while ((seed >> 5) % 4 != 0 && gz_chainw_take(w, &ev) == 1) CHECK(ev.generation == gen);
    }
    uint64_t from = real_ms();
    gz_chainw_free(w);
    CHECK(real_ms() - from < 2000);
  }
}

/* ---- 3. the engine and the guards beside hostile servers --------------------- */

static bool every; /* setting of a scene */

/* What a run with the guards must do, whatever the others are. */
static void judge(test_state *T, const char *name, const gs_opts *o, const gs_result *r) {
  uint32_t n = o->answers != 0 ? o->answers : 1;
  uint32_t outputs = o->watches < 4 ? (uint32_t)o->watches : 4;
  int before = T->failed;
  CHECK(r->answered && r->all);
  CHECK(r->answered_ms <= gs_bound_first(o->good_ms, outputs));
  CHECK(r->all_ms <= gs_bound_all(o->good_ms, outputs, n));
  CHECK(r->false_told == 0);
  CHECK(r->least_apart_ms >= 2000); /* the pace of a public server, all the program's clients together */
  if (T->failed != before)
    fprintf(stderr, "    %s: %s, scope %d, lie %d, seed %llu: first %.1f of %.1f s, all %.1f of %.1f s\n", name,
            gs_mode_name(o->bad[0].mode), o->bad[0].scope, o->bad[0].lie, (unsigned long long)o->seed, (double)r->answered_ms / 1000,
            (double)gs_bound_first(o->good_ms, outputs) / 1000, (double)r->all_ms / 1000,
            (double)gs_bound_all(o->good_ms, outputs, n) / 1000);
}

#define S15 .mode = GS_SLOW, .ms = 14900
#define EL .kind = GS_ELECTRUM

static const struct {
  const char *name;
  gs_opts o;
} SCENES[] = {
    {"both honest", {.n_bad = 1}},
    {"one slow, true", {.bad = {{S15}}}},
    {"one slow Electrum, true", {.bad = {{S15, EL}}}},
    {"true, 1.5 s an answer", {.bad = {{.mode = GS_SLOW, .ms = 1500}, {.mode = GS_SLOW, .ms = 1500}}, .n_bad = 2}},
    {"true, 2.9 s an answer", {.bad = {{.mode = GS_SLOW, .ms = 2900}, {.mode = GS_SLOW, .ms = 2900}}, .n_bad = 2}},
    {"two slow of three, true", {.bad = {{S15}, {S15}}, .n_bad = 2}},
    {"slow liar", {.bad = {{S15, .lie = GS_UNSPENT}}}},
    {"slow liar, two honest", {.bad = {{S15, .lie = GS_UNSPENT}, {0}}, .n_bad = 2}},
    {"decoys", {.bad = {{S15, EL, .lie = GS_DECOYS}}}},
    {"decoys, then the spender", {.bad = {{S15, EL, .lie = GS_DECOYS_SPENT}}}},
    {"decoys at three", {.bad = {{S15, EL, .lie = GS_DECOYS}, {S15, EL, .lie = GS_DECOYS}, {S15, EL, .lie = GS_DECOYS}}, .n_bad = 3}},
    {"bytes withheld", {.bad = {{.mode = GS_503, .scope = GS_BYTES}}}},
    {"tip only", {.bad = {{.mode = GS_503, .scope = GS_NOT_TIP}}}},
    {"no tip", {.bad = {{.mode = GS_503, .scope = GS_TIP}}}},
    {"503 on outputs", {.bad = {{.mode = GS_503, .scope = GS_OUTPUTS}}}},
    {"hangs", {.bad = {{.mode = GS_HANG}}}},
    {"hangs on outputs", {.bad = {{.mode = GS_HANG, .scope = GS_OUTPUTS}}}},
    {"hangs and answers in turn", {.bad = {{.mode = GS_FLIP}}}},
    {"one request in 16 fails", {.bad = {{.mode = GS_GLITCH}}}},
    {"headers silent", {.bad = {{S15, EL, .lie = GS_HEADERS_SILENT}}}},
    {"headers wrong", {.bad = {{S15, EL, .lie = GS_HEADERS_WRONG}}}},
    {"named before it is out", {.bad = {{.lie = GS_EARLY}}}},
    {"named before it is out by two that agree", {.bad = {{.lie = GS_EARLY}, {.lie = GS_EARLY}}, .n_bad = 2}},
    {"three hostile of four",
     {.bad = {{S15, EL, .lie = GS_HEADERS_WRONG}, {S15, EL, .lie = GS_DECOYS}, {.mode = GS_HANG}}, .n_bad = 3}},
};

/* HH-30, HH-31: each scene with a quick honest server and one that takes 14.9 s, with one answer and with 44, and with
 * 64 other broadcasts a tip. */
static void test_scenes(test_state *T) {
  gs_result r;
  uint64_t worst[2] = {0, 0}, last[2] = {0, 0};
  for (size_t i = 0; i < sizeof SCENES / sizeof SCENES[0]; i++) {
    for (int v = 0; v < 6; v++) {
      gs_opts o = SCENES[i].o;
      int slow = v % 2;
      if (!every && v != (int)(i % 6)) continue;
      o.guards = true;
      o.good_ms = slow != 0 ? 14900 : 0;
      o.answers = v / 2 == 1 ? 44 : 1;
      o.others = v / 2 == 2 ? 64 : 0;
      o.watches = v == 0 ? 72 : 10;
      o.late = v / 2 == 2;
      o.bad_first = (i + (size_t)v) % 2 != 0;
      o.warm_ms = GS_HOUR / 2;
      o.run_ms = 6ull * GS_HOUR;
      gs_run(&o, &r);
      judge(T, SCENES[i].name, &o, &r);
      if (r.answered_ms > worst[slow]) worst[slow] = r.answered_ms;
      if (r.all_ms > last[slow]) last[slow] = r.all_ms;
    }
  }
  for (int s = 0; s < 2; s++)
    printf("scenes, the honest server %s: answered within %.0f s (bound %.0f), 44 answers within %.1f min (bound %.1f)\n",
           s != 0 ? "at 14.9 s a request" : "quick", (double)worst[s] / 1000,
           (double)gs_bound_first(s != 0 ? 14900 : 0, 4) / 1000, (double)last[s] / GS_MIN,
           (double)gs_bound_all(s != 0 ? 14900 : 0, 4, 44) / GS_MIN);
}

/* The breach was agreed on, and then no tip is read any more: it is told again every ten minutes or so, so that an
 * answer that fell out of the mempools is sent again. */
static void test_told_again(test_state *T) {
  gs_opts o = {.watches = 10, .guards = true, .tip_ends = true, .whole = true, .warm_ms = GS_HOUR / 2, .run_ms = 6ull * GS_HOUR};
  gs_result r;
  gs_run(&o, &r);
  judge(T, "the tip ends", &o, &r);
  CHECK(r.told_again >= 20);
  CHECK(r.again_gap_ms <= GZ_CHAINW_ONE_SOURCE_AGAIN_MS + GZ_CHAINW_LOOK_MS + 60000);
}

/* ---- seeds ------------------------------------------------------------------ */

static uint64_t next_of(uint64_t *x) {
  *x += 0x9e3779b97f4a7c15u;
  uint64_t z = (*x ^ (*x >> 30)) * 0xbf58476d1ce4e5b9u;
  z = (z ^ (z >> 27)) * 0x94d049bb133111ebu;
  return z ^ (z >> 31);
}
static gs_opts seeded(uint64_t seed) {
  static const size_t sizes[] = {4, 6, 10, 24, 72};
  uint64_t x = seed;
  gs_opts o = {.seed = seed};
  o.n_bad = 1 + next_of(&x) % 3;
  for (size_t i = 0; i < o.n_bad; i++) o.bad[i].kind = next_of(&x) % 3 == 0 ? GS_ELECTRUM : GS_ESPLORA;
  o.watches = sizes[next_of(&x) % 5];
  o.good_ms = next_of(&x) % 2 != 0 ? 14800 : 900; /* its answers take up to this and 0.1 s */
  o.bad_first = next_of(&x) % 2 != 0;
  o.late = next_of(&x) % 2 != 0;
  o.answers = next_of(&x) % 4 == 0 ? 44 : 1;
  o.others = next_of(&x) % 4 == 0 ? 20 : 0;
  o.warm_ms = GS_HOUR / 4 + next_of(&x) % (GS_HOUR / 2);
  return o;
}

/* Every seed, at least one truthful server: within the bound. */
static void test_seeds(test_state *T, uint64_t from, uint64_t n) {
  uint64_t worst = 0;
  gs_result r;
  for (uint64_t i = 0; i < n; i++) {
    gs_opts o = seeded(from + i);
    o.guards = true;
    o.run_ms = o.warm_ms + 3ull * GS_HOUR;
    gs_run(&o, &r);
    gs_opts b = o;
    b.good_ms += 100; /* the longest its answers may take */
    judge(T, "a seed", &b, &r);
    if (r.answered_ms > worst) worst = r.answered_ms;
  }
  printf("%llu seeds from %llu: answered within %.0f s\n", (unsigned long long)n, (unsigned long long)from, (double)worst / 1000);
}

static int by_value(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return x < y ? -1 : x > y;
}

/* The same seeds with main's worker alone, and what the guards cost the rest. Printed, for the note; not a test. */
static void compare(uint64_t from, uint64_t n, uint64_t hours) {
  static const char *const what[] = {"other outputs, longest unasked", "tip, longest untold", "TIP_SYNCED, longest untold",
                                     "requests at the truthful server"};
  double *v[4], *ans[2];
  uint64_t over = 0, never = 0;
  for (int i = 0; i < 4; i++) v[i] = calloc(n, sizeof(double));
  for (int i = 0; i < 2; i++) ans[i] = calloc(n, sizeof(double));
  for (uint64_t i = 0; i < n; i++) {
    gs_result r[2];
    for (int g = 0; g < 2; g++) {
      gs_opts o = seeded(from + i);
      o.guards = g != 0;
      o.whole = true;
      if (o.watches < 10) o.watches = 10;
      o.run_ms = hours * GS_HOUR;
      gs_run(&o, &r[g]);
      ans[g][i] = (double)r[g].answered_ms / GS_MIN;
    }
    if (!r[0].answered) never++;
    if (r[0].answered_ms > 60 * GS_MIN) over++;
    v[0][i] = (double)r[1].gap_ms / (double)r[0].gap_ms;
    v[1][i] = (double)r[1].tip_gap_ms / (double)r[0].tip_gap_ms;
    v[2][i] = (double)r[1].synced_gap_ms / (double)r[0].synced_gap_ms;
    v[3][i] = (double)r[1].good_requests / (double)r[0].good_requests;
  }
  for (int g = 0; g < 2; g++) {
    qsort(ans[g], n, sizeof(double), by_value);
    printf("%s: breach answered, minutes: median %.1f, 95%% %.1f, worst %.1f\n", g != 0 ? "guards" : "main", ans[g][n / 2],
           ans[g][n * 95 / 100], ans[g][n - 1]);
  }
  printf("main: over an hour in %llu of %llu, not at all in %llu h in %llu\n", (unsigned long long)over, (unsigned long long)n,
         (unsigned long long)hours, (unsigned long long)never);
  for (int i = 0; i < 4; i++) {
    qsort(v[i], n, sizeof(double), by_value);
    printf("guards over main, %s: 10%% %.2f, median %.2f, 90%% %.2f, most %.2f\n", what[i], v[i][n / 10], v[i][n / 2],
           v[i][n * 9 / 10], v[i][n - 1]);
    free(v[i]);
  }
  free(ans[0]);
  free(ans[1]);
}

/* chain_test_guard                        the rules, the threads, each scene in one of its six settings, 100 seeds
 * chain_test_guard short                  the same without the seeds, for mutants
 * chain_test_guard all                    the same with each scene in all six and 200 seeds: many minutes
 * chain_test_guard threads                the rules and the threads only, for ThreadSanitizer and valgrind: in the scenes one
 *                                         thread runs at a time
 * chain_test_guard seeds FROM N           those seeds against the bound
 * chain_test_guard compare FROM N HOURS   those seeds, main beside the guards: figures, no test */
/* A test that hangs is a failure, and said at once, not after its runner's limit. */
static void too_long(int sig) {
  static const char said[] = "FAIL a test of the guards hangs\n";
  ssize_t n = write(2, said, sizeof said - 1);
  (void)sig;
  (void)n;
  _exit(1);
}
/* Each takes a second or less here; the stress and the scenes, which take long, have no such limit. */
#define WATCH_S 120
#define WATCHED(t)          \
  do {                      \
    (void)alarm(WATCH_S);   \
    RUN(t);                 \
    (void)alarm(0);         \
  } while (0)

int main(int argc, char **argv) {
  test_state state = {0, 0, 0}, *T = &state;
  gz_network_allow_regtest(true);
  if (argc == 5 && strcmp(argv[1], "compare") == 0) {
    compare(strtoull(argv[2], NULL, 10), strtoull(argv[3], NULL, 10), strtoull(argv[4], NULL, 10));
    return 0;
  }
  if (argc == 4 && strcmp(argv[1], "seeds") == 0) {
    test_seeds(T, strtoull(argv[2], NULL, 10), strtoull(argv[3], NULL, 10));
    return T->failed != 0;
  }
  bool threads = argc == 2 && strcmp(argv[1], "threads") == 0;
  bool shorter = threads || (argc == 2 && strcmp(argv[1], "short") == 0);
  every = argc == 2 && strcmp(argv[1], "all") == 0;
  if (argc != 1 && !shorter && !every) return 2;
  (void)signal(SIGALRM, too_long);
  WATCHED(test_config);
  WATCHED(test_look_and_tell);
  WATCHED(test_agreed);
  WATCHED(test_first_sight_always_told);
  WATCHED(test_not_verified);
  WATCHED(test_many_spenders);
  WATCHED(test_held);
  WATCHED(test_wrong_network);
  WATCHED(test_copy);
  WATCHED(test_copy_asked_in_flight);
  WATCHED(test_alternate);
  WATCHED(test_full_queue);
  WATCHED(test_penalty_keeps_rank);
  WATCHED(test_stale);
  WATCHED(test_no_room);
  WATCHED(test_worker_config);
  WATCHED(test_other_hangs);
  WATCHED(test_reset_hangs);
  WATCHED(test_room_for_all);
  WATCHED(test_events_full);
  RUN(test_stress);
  if (shorter && T->failed != 0) return 1; /* a mutant is caught: the long part is not needed */
  if (!threads) {
    RUN(test_scenes);
    RUN(test_told_again);
  }
  if (!shorter) test_seeds(T, 1, every ? 200 : 100);
  TEST_MAIN_END("chain_guard");
}

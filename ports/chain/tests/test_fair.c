/*
 * One slow, refusing or hostile server beside an honest one (chain_multi.h,
 * "Fairness"; chain_watch.h, GZ_CHAINW_FIRST). Every bound is exact and on a
 * simulated clock: nothing here waits.
 *
 *  1. The rests themselves, against two servers whose answers and times are
 *     scripted: how long each rests, that nobody waits for it, and that the
 *     quorum is the one it was.
 *  2. Broadcasts through the watch engine, over the same two servers.
 *  3. The whole engine over the real backends (fairsim.h): how long a breach
 *     can go unseen and its answer unsent (hostile cases HH-30 and HH-31).
 */
#define _POSIX_C_SOURCE 200809L
#include "fairsim.h"
#include "test.h"

#include <time.h>

/* ---- two scripted servers ------------------------------------------------ */

typedef struct srv {
  gz_chain_result result; /* of every question but the network check */
  uint32_t ms;            /* how long each takes */
  uint32_t paced;         /* of that, its own pace */
  long status;            /* of a broadcast that is not reached */
  unsigned asked, posts;
  unsigned of[8]; /* questions about the output of transaction 1.., by its first byte */
  uint8_t last[GZ_HASH_LEN];
  uint64_t paced_total;
  bool spent; /* what it says of every output */
  unsigned tips; /* questions about the tip */
} srv;

static uint64_t clock_at;
static uint64_t now_of(void *ctx) {
  (void)ctx;
  return clock_at;
}

static gz_chain_result take(srv *s) {
  s->asked++;
  s->paced_total += s->paced;
  clock_at += s->ms;
  return s->result;
}

static gz_chain_result s_block_hash(void *ctx, uint32_t height, uint8_t out[GZ_HASH_LEN]) {
  static const char genesis[] = "0f9188f13cb7b2c71f2a335e3a4fc328bf5beb436012afca590b1a11466e2206";
  if (height != 0) return take(ctx);
  return gz_hash_from_hex(genesis, 2 * GZ_HASH_LEN, out) ? GZ_CHAIN_OK : GZ_CHAIN_MALFORMED;
}
static gz_chain_result s_tip(void *ctx, gz_chain_tip *out) {
  memset(out, 0, sizeof *out);
  ((srv *)ctx)->tips++;
  return GZ_CHAIN_MALFORMED; /* no tip ever stands here */
}
static gz_chain_result s_outspend(void *ctx, const uint8_t txid[GZ_HASH_LEN], uint32_t vout, gz_outspend *out) {
  srv *s = ctx;
  (void)vout;
  s->of[txid[0] % 8]++;
  if (s->spent) {
    out->spent = true;
    memset(out->spender_txid, 5, GZ_HASH_LEN);
  }
  return take(s);
}
static gz_chain_result s_broadcast(void *ctx, const uint8_t *raw, size_t len, gz_broadcast_result *out) {
  srv *s = ctx;
  s->posts++;
  if (!gz_txid_from_raw(raw, len, s->last)) return GZ_CHAIN_MALFORMED;
  gz_chain_result r = take(s);
  out->result = r;
  out->server_status = s->status;
  if (r == GZ_CHAIN_OK) memcpy(out->txid, s->last, GZ_HASH_LEN);
  return r;
}
static gz_chain_result s_status(void *ctx, const uint8_t txid[GZ_HASH_LEN], gz_tx_status *out) {
  (void)txid;
  (void)out;
  return take(ctx);
}
static uint64_t s_paced(void *ctx) { return ((srv *)ctx)->paced_total; }

static const gz_chain_ops S_OPS = {
    .tip = s_tip, .block_hash = s_block_hash, .tx_status = s_status, .outspend = s_outspend, .broadcast = s_broadcast, .paced_ms = s_paced};

typedef struct pair {
  srv a, b;
  gz_chain multi;
} pair;

static bool accept_any(void *ctx, uint32_t answered, uint32_t absent) {
  (void)ctx;
  (void)answered;
  (void)absent;
  return true;
}

static void pair_open(pair *p, bool accept) {
  gz_chain two[2] = {{&p->a, &S_OPS}, {&p->b, &S_OPS}};
  gz_multi_config c;
  memset(p, 0, sizeof *p);
  p->a.result = p->b.result = GZ_CHAIN_OK;
  clock_at = 1000000;
  gz_multi_config_default(&c, GZ_NET_REGTEST);
  c.now_ms = now_of;
  if (accept) c.accepted = accept_any;
  if (gz_multi_create(&c, two, 2, &p->multi) != GZ_CHAIN_OK) {
    fprintf(stderr, "test_fair: cannot make the pair\n");
    exit(2);
  }
  gz_multi_set_fair(&p->multi, true);
}

static gz_chain_result ask(pair *p) {
  static const uint8_t id[GZ_HASH_LEN] = {9};
  gz_outspend sp;
  return gz_chain_outspend(&p->multi, id, 0, &sp);
}

/* ---- 1. the rests -------------------------------------------------------- */

static void test_failed_rests(test_state *T) {
  static const uint32_t want[] = {2000, 4000, 8000, 16000, 30000, 30000, 30000};
  pair p;
  pair_open(&p, false);
  CHECK(gz_multi_is_fair(&p.multi));
  p.b.result = GZ_CHAIN_UNREACHABLE;
  for (size_t i = 0; i < sizeof want / sizeof want[0]; i++) {
    unsigned a = p.a.asked, b = p.b.asked;
    CHECK(gz_multi_turn(&p.multi) == 0);
    CHECK_RESULT(ask(&p), GZ_CHAIN_NO_QUORUM);
    CHECK(p.a.asked == a + 1 && p.b.asked == b + 1);
    /* once it has failed it is not asked again in the turn */
    (void)ask(&p);
    CHECK(p.a.asked == a + 2 && p.b.asked == b + 1);
    CHECK(gz_multi_turn(&p.multi) == 2u);
    CHECK(gz_multi_free_at(&p.multi, 2u, false) == clock_at + want[i]);
    CHECK(gz_multi_free_at(&p.multi, 3u, true) == clock_at + want[i]);
    CHECK(gz_multi_free_at(&p.multi, 3u, false) <= clock_at);
    clock_at += want[i] - 1;
    CHECK(gz_multi_turn(&p.multi) == 2u);
    CHECK_RESULT(ask(&p), GZ_CHAIN_NO_QUORUM);
    CHECK(p.b.asked == b + 1);
    CHECK(gz_multi_last_report(&p.multi)->skipped == 2u && gz_multi_last_report(&p.multi)->slow == 0);
    clock_at += 1;
  }
  /* one answer, and it starts from the shortest rest again */
  p.b.result = GZ_CHAIN_OK;
  CHECK(gz_multi_turn(&p.multi) == 0);
  CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  CHECK(gz_multi_turn(&p.multi) == 0);
  p.b.result = GZ_CHAIN_UNREACHABLE;
  (void)ask(&p);
  CHECK(gz_multi_turn(&p.multi) == 2u);
  CHECK(gz_multi_free_at(&p.multi, 2u, false) == clock_at + 2000);
  gz_chain_destroy(&p.multi);
}

static void test_slow_rests(test_state *T) {
  /* its own time in one question, and the rest after it */
  static const uint32_t t[][2] = {{3000, 0}, {3002, 1501}, {14000, 7000}, {600000, 300000}, {700000, 300000}};
  for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
    pair p;
    pair_open(&p, false);
    (void)ask(&p); /* its network is known */
    p.b.ms = t[i][0];
    (void)gz_multi_turn(&p.multi);
    CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
    uint64_t end = clock_at;
    CHECK(gz_multi_turn(&p.multi) == (t[i][1] != 0 ? 2u : 0u));
    CHECK(gz_multi_free_at(&p.multi, 2u, false) == end + t[i][1]);
    gz_chain_destroy(&p.multi);
  }
  /* the wait for its own pace is not its slowness, and a turn of many quick answers is not slow */
  pair p;
  pair_open(&p, false);
  p.b.ms = 5000;
  p.b.paced = 4000;
  (void)gz_multi_turn(&p.multi);
  for (int i = 0; i < 20; i++) (void)ask(&p);
  CHECK(gz_multi_turn(&p.multi) == 0);
  /* one that hangs until its time limit rests at least half that long, to 30 s */
  p.b.result = GZ_CHAIN_UNREACHABLE;
  p.b.ms = 20000;
  p.b.paced = 0;
  (void)ask(&p);
  (void)gz_multi_turn(&p.multi);
  CHECK(gz_multi_free_at(&p.multi, 2u, false) == clock_at + 10000);
  clock_at += 10000;
  p.b.ms = 90000;
  (void)gz_multi_turn(&p.multi);
  (void)ask(&p);
  (void)gz_multi_turn(&p.multi);
  CHECK(gz_multi_free_at(&p.multi, 2u, false) == clock_at + 30000);
  gz_chain_destroy(&p.multi);
}

/* A resting server never makes one server's word enough where it was not. */
static void test_quorum_kept(test_state *T) {
  pair p;
  /* nobody accepted one source: the answer with it resting is the one with it failing, and with fairness off */
  pair_open(&p, false);
  p.b.result = GZ_CHAIN_UNREACHABLE;
  gz_multi_set_fair(&p.multi, false);
  CHECK_RESULT(ask(&p), GZ_CHAIN_NO_QUORUM);
  gz_multi_set_fair(&p.multi, true);
  (void)gz_multi_turn(&p.multi);
  (void)ask(&p);
  (void)gz_multi_turn(&p.multi);
  CHECK_RESULT(ask(&p), GZ_CHAIN_NO_QUORUM);
  gz_chain_destroy(&p.multi);
  /* one source accepted while the other is away: it stands while that one failed, and never because it is slow */
  pair_open(&p, true);
  p.b.result = GZ_CHAIN_UNREACHABLE;
  (void)gz_multi_turn(&p.multi);
  CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  (void)gz_multi_turn(&p.multi);
  CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  CHECK(gz_multi_last_report(&p.multi)->quorum_lowered);
  gz_chain_destroy(&p.multi);
  pair_open(&p, true);
  p.b.ms = 14000;
  (void)gz_multi_turn(&p.multi);
  CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  CHECK(gz_multi_turn(&p.multi) == 2u);
  CHECK_RESULT(ask(&p), GZ_CHAIN_NO_QUORUM);
  CHECK(!gz_multi_last_report(&p.multi)->quorum_lowered);
  CHECK(gz_multi_last_report(&p.multi)->slow == 2u);
  gz_chain_destroy(&p.multi);
}

/* Three servers: the word of two is enough while the third cannot be reached, as ever; never while it is only slow,
 * since it might contradict them. */
static void test_three_servers(test_state *T) {
  srv s[3];
  gz_chain three[3], multi;
  gz_multi_config c;
  static const uint8_t id[GZ_HASH_LEN] = {9};
  gz_outspend sp;
  memset(s, 0, sizeof s);
  for (int i = 0; i < 3; i++) three[i] = (gz_chain){&s[i], &S_OPS};
  clock_at = 1000000;
  gz_multi_config_default(&c, GZ_NET_REGTEST);
  c.now_ms = now_of;
  CHECK(gz_multi_create(&c, three, 3, &multi) == GZ_CHAIN_OK);
  gz_multi_set_fair(&multi, true);
  s[2].result = GZ_CHAIN_UNREACHABLE;
  (void)gz_multi_turn(&multi);
  CHECK_RESULT(gz_chain_outspend(&multi, id, 0, &sp), GZ_CHAIN_OK);
  CHECK(gz_multi_turn(&multi) == 4u);
  CHECK_RESULT(gz_chain_outspend(&multi, id, 0, &sp), GZ_CHAIN_OK);
  clock_at += 2000;
  s[2].result = GZ_CHAIN_OK;
  s[2].ms = 14000;
  CHECK(gz_multi_turn(&multi) == 0);
  CHECK_RESULT(gz_chain_outspend(&multi, id, 0, &sp), GZ_CHAIN_OK);
  CHECK(gz_multi_turn(&multi) == 4u);
  CHECK_RESULT(gz_chain_outspend(&multi, id, 0, &sp), GZ_CHAIN_NO_QUORUM);
  clock_at += 7000;
  CHECK(gz_multi_turn(&multi) == 0);
  CHECK_RESULT(gz_chain_outspend(&multi, id, 0, &sp), GZ_CHAIN_OK);
  gz_chain_destroy(&multi);
}

static void test_turns(test_state *T) {
  pair p;
  pair_open(&p, false);
  p.b.ms = 14000;
  (void)gz_multi_turn(&p.multi);
  (void)ask(&p);
  CHECK(gz_multi_turn(&p.multi) == 2u);
  /* its rest ends in the middle of a turn begun without it: the turn stays without it */
  clock_at += 7000;
  CHECK_RESULT(ask(&p), GZ_CHAIN_NO_QUORUM);
  CHECK(p.b.asked == 1);
  CHECK(gz_multi_turn(&p.multi) == 0);
  CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  CHECK(p.b.asked == 2);
  /* asked all the same: slow, for a new transaction; any, for a lookup */
  CHECK(gz_multi_turn(&p.multi) == 2u);
  gz_multi_ask_slow(&p.multi, true);
  CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  gz_multi_ask_slow(&p.multi, false);
  (void)ask(&p);
  CHECK(p.b.asked == 3);
  p.b.result = GZ_CHAIN_UNREACHABLE;
  clock_at += 60000;
  (void)gz_multi_turn(&p.multi);
  (void)ask(&p);
  CHECK(gz_multi_turn(&p.multi) == 2u);
  gz_multi_ask_slow(&p.multi, true);
  (void)ask(&p);
  CHECK(p.b.asked == 4);
  gz_multi_ask_slow(&p.multi, false);
  gz_multi_ask_all(&p.multi, true);
  (void)ask(&p);
  CHECK(p.b.asked == 5);
  gz_multi_ask_all(&p.multi, false);
  (void)ask(&p);
  CHECK(p.b.asked == 5);
  /* off: every question asks every server, and nobody rests */
  gz_multi_set_fair(&p.multi, false);
  CHECK(!gz_multi_is_fair(&p.multi));
  for (int i = 0; i < 3; i++) {
    (void)ask(&p);
    CHECK(gz_multi_turn(&p.multi) == 0);
  }
  CHECK(p.b.asked == 8);
  gz_chain_destroy(&p.multi);
}

/* A question cut short by the caller (a new generation of the worker) is no server's failure: nobody rests for it, and
 * a rest already set stands. */
static void test_interrupted(test_state *T) {
  pair p;
  pair_open(&p, false);
  p.a.result = p.b.result = GZ_CHAIN_UNREACHABLE;
  (void)gz_multi_turn(&p.multi);
  (void)ask(&p);
  gz_multi_forget_turn(&p.multi);
  CHECK(gz_multi_turn(&p.multi) == 0);
  p.a.result = GZ_CHAIN_OK;
  (void)ask(&p);
  CHECK(gz_multi_turn(&p.multi) == 2u);
  gz_multi_forget_turn(&p.multi);
  CHECK(gz_multi_turn(&p.multi) == 2u);
  CHECK(gz_multi_free_at(&p.multi, 2u, false) == clock_at + 2000);
  gz_chain_destroy(&p.multi);
}

/* ---- 2. broadcasts ------------------------------------------------------- */

static gz_chainw_broadcast_info told[64];
static size_t n_told;
static size_t n_lone;

static void on_event(void *ctx, const gz_chainw_event *ev) {
  (void)ctx;
  if (ev->kind == GZ_CHAINW_BROADCAST && n_told < 64) told[n_told++] = ev->broadcast;
  if (ev->kind == GZ_CHAINW_SPEND_ONE_SOURCE) n_lone++;
}

static gz_watch *engine(pair *p) {
  gz_watch_config c;
  memset(&c, 0, sizeof c);
  c.chain = &p->multi;
  c.network = GZ_NET_REGTEST;
  c.tip_poll_ms = 60000;
  c.retry_ms = 5000;
  c.retry_max_ms = 300000;
  c.burial_depth = 3;
  c.max_watches = 8;
  c.broadcast_attempts = 6;
  c.broadcast_backoff_ms = 2000;
  c.broadcast_backoff_max_ms = 60000;
  c.header_window = 2 * GZ_CHAINW_MAX_DEPTH;
  c.max_catchup = GZ_CHAINW_MAX_DEPTH;
  c.max_link = 52560;
  c.report_synced = true;
  c.now_ms = now_of;
  c.emit = on_event;
  gz_watch *e = gz_watch_new(&c);
  if (e == NULL) {
    fprintf(stderr, "test_fair: cannot make the engine\n");
    exit(2);
  }
  n_told = n_lone = 0;
  return e;
}

static void send(test_state *T, gz_watch *e, uint32_t n) {
  /* one input, one output of n */
  uint8_t raw[61] = {2, 0, 0, 0, 1};
  raw[5] = 1;
  memset(raw + 42, 0xff, 4);
  raw[46] = 1;
  memcpy(raw + 47, &n, 4);
  raw[55] = 1;
  raw[56] = 0x51;
  uint8_t *copy = malloc(sizeof raw);
  if (copy == NULL) exit(2);
  memcpy(copy, raw, sizeof raw);
  CHECK(gz_watch_broadcast(e, n, NULL, 0, copy, sizeof raw) == GZ_CHAINW_OK);
}

/* Steps the engine as its worker does, for `ms`. */
static void run_for(gz_watch *e, uint64_t ms) {
  uint64_t end = clock_at + ms;
  for (int i = 0; i < 100000 && clock_at < end; i++) {
    uint32_t wait = gz_watch_wait_ms(e);
    if (wait > end - clock_at) wait = (uint32_t)(end - clock_at);
    clock_at += wait;
    if (clock_at < end) {
      uint64_t before = clock_at;
      (void)gz_watch_step(e);
      if (clock_at == before && wait == 0) clock_at++; /* a scripted answer can take no time */
    }
  }
}

static void test_broadcast_owed(test_state *T) {
  pair p;
  pair_open(&p, false);
  gz_watch *e = engine(&p);
  /* one server cannot be reached: the other has it at once, that is final, and the first has it when it is back */
  p.b.result = GZ_CHAIN_UNREACHABLE;
  send(T, e, 1);
  run_for(e, 1);
  CHECK(n_told == 1 && told[0].final && told[0].outcome == GZ_CHAINW_ACCEPTED && told[0].attempts == 1);
  CHECK(p.a.posts == 1 && p.b.posts == 1);
  p.b.result = GZ_CHAIN_OK;
  run_for(e, 1900);
  CHECK(p.b.posts == 1); /* it rests 2 s */
  run_for(e, 200);
  CHECK(p.b.posts == 2);
  run_for(e, 600000);
  CHECK(p.a.posts == 1 && p.b.posts == 2 && n_told == 1); /* to nobody twice */
  /* one that never comes back is given it six times more, and forgotten */
  p.b.result = GZ_CHAIN_UNREACHABLE;
  send(T, e, 2);
  run_for(e, 3600000);
  CHECK(p.a.posts == 2 && p.b.posts == 2 + 1 + 6 && n_told == 2);
  gz_watch_free(e);
  gz_chain_destroy(&p.multi);
}

static void test_broadcast_refused(test_state *T) {
  pair p;
  pair_open(&p, false);
  gz_watch *e = engine(&p);
  /* b rests after a failure; a refuses: that is not final before b was asked */
  p.b.result = GZ_CHAIN_UNREACHABLE;
  send(T, e, 1);
  run_for(e, 1);
  CHECK(n_told == 1);
  p.a.result = GZ_CHAIN_REJECTED;
  p.b.result = GZ_CHAIN_OK;
  send(T, e, 2);
  run_for(e, 1000);
  CHECK(n_told == 1 && p.a.posts == 2 && p.b.posts == 1);
  run_for(e, 3000);
  CHECK(n_told == 2 && told[1].id == 2 && told[1].final && told[1].outcome == GZ_CHAINW_ACCEPTED);
  /* both refuse: final at once */
  p.b.result = GZ_CHAIN_REJECTED;
  run_for(e, 60000);
  send(T, e, 3);
  run_for(e, 1);
  CHECK(n_told == 3 && told[2].final && told[2].outcome == GZ_CHAINW_REJECTED && told[2].attempts == 1);
  /* neither can be reached: six attempts, each of them really made */
  p.a.result = p.b.result = GZ_CHAIN_UNREACHABLE;
  unsigned before = p.a.posts;
  send(T, e, 4);
  run_for(e, 3600000);
  CHECK(told[n_told - 1].id == 4 && told[n_told - 1].final && told[n_told - 1].outcome == GZ_CHAINW_UNREACHABLE);
  CHECK(told[n_told - 1].attempts == 6 && p.a.posts == before + 6);
  /* a throttle is a seventh of an attempt */
  before = p.a.posts;
  p.a.status = p.b.status = 429;
  send(T, e, 5);
  run_for(e, 7200000);
  CHECK(told[n_told - 1].id == 5 && told[n_told - 1].final && told[n_told - 1].attempts == 6);
  CHECK(p.a.posts == before + 42);
  gz_watch_free(e);
  gz_chain_destroy(&p.multi);
}

/* The slow server may be the honest one. */
static void test_broadcast_slow(test_state *T) {
  pair p;
  pair_open(&p, false);
  gz_watch *e = engine(&p);
  p.b.ms = 14000;
  send(T, e, 1);
  send(T, e, 2);
  (void)gz_watch_step(e);
  CHECK(p.a.posts == 2 && p.b.posts == 2); /* both new: it is asked although it rests */
  run_for(e, 1);
  send(T, e, 1);
  run_for(e, 1);
  CHECK(p.a.posts == 3 && p.b.posts == 2); /* sent again: it keeps its rest */
  run_for(e, 7000);
  CHECK(p.b.posts == 3);
  gz_watch_free(e);
  gz_chain_destroy(&p.multi);
}

/* What is owed has a bound, and past it nothing is dropped; and what was never sent goes before what is sent again. */
static void test_broadcast_many(test_state *T) {
  pair p;
  uint8_t first[GZ_HASH_LEN];
  pair_open(&p, false);
  gz_watch *e = engine(&p);
  p.b.result = GZ_CHAIN_UNREACHABLE;
  for (uint32_t n = 1; n <= GZ_CHAINW_MAX_OWED; n++) {
    send(T, e, n);
    clock_at += 1; /* no time for the server to be back */
    (void)gz_watch_step(e);
  }
  CHECK(p.a.posts == GZ_CHAINW_MAX_OWED);
  unsigned b = p.b.posts;
  CHECK(b == 1);
  send(T, e, GZ_CHAINW_MAX_OWED + 1);
  (void)gz_watch_step(e);
  CHECK(p.b.posts == b + 1); /* no room: given at once */
  gz_watch_free(e);

  e = engine(&p);
  clock_at += 60000;
  (void)gz_multi_turn(&p.multi);
  p.b.result = GZ_CHAIN_UNREACHABLE;
  for (int again = 0; again < 2; again++) {
    for (uint32_t n = 1; n <= 8; n++) {
      send(T, e, n);
      (void)gz_watch_step(e);
    }
    if (again == 0) {
      p.b.result = GZ_CHAIN_OK;
      run_for(e, 600000);
      p.b.result = GZ_CHAIN_UNREACHABLE;
    }
  }
  send(T, e, 99);
  (void)gz_watch_step(e);
  memcpy(first, p.a.last, GZ_HASH_LEN);
  p.b.result = GZ_CHAIN_OK;
  b = p.b.posts;
  for (int i = 0; i < 100000 && p.b.posts == b; i++) {
    clock_at += 100;
    (void)gz_watch_step(e);
  }
  CHECK(memcmp(p.b.last, first, GZ_HASH_LEN) == 0);
  gz_watch_free(e);
  gz_chain_destroy(&p.multi);
}

/* No tip can be read, one server is away and the other so slow that it rests after every answer: each pass is cut
 * after one question, and goes on where the last one was. */
static void test_cut_passes_go_round(test_state *T) {
  pair p;
  pair_open(&p, false);
  gz_watch *e = engine(&p);
  p.b.result = GZ_CHAIN_UNREACHABLE;
  p.a.ms = 14000;
  for (uint8_t i = 1; i < 8; i++) {
    uint8_t id[GZ_HASH_LEN] = {0};
    id[0] = i;
    CHECK(gz_watch_outpoint(e, id, 0, 3, 0) == GZ_CHAINW_OK);
  }
  run_for(e, 7 * 21000 + 21000);
  for (size_t i = 1; i < 8; i++) CHECK(p.a.of[i] >= 1 && p.a.of[i] <= 2);
  gz_watch_free(e);
  gz_chain_destroy(&p.multi);
}

/* The worker: the flag is taken, and a lookup, made once, asks a server that rests too. (The worker's own thread; it
 * is waited for no longer than it takes to answer.) */
/* The same through the engine: cleared for a new generation, it asks every server at once. */
static void test_new_generation(test_state *T) {
  pair p;
  pair_open(&p, false);
  gz_watch *e = engine(&p);
  p.a.result = p.b.result = GZ_CHAIN_UNREACHABLE;
  (void)gz_multi_turn(&p.multi);
  (void)ask(&p);
  gz_watch_clear(e);
  CHECK(gz_multi_turn(&p.multi) == 0);
  gz_watch_free(e);
  gz_chain_destroy(&p.multi);
}

/* The tip needs every server: it is read when a slow one is back, and not asked for in vain before. */
static void test_tip_waits_for_slow(test_state *T) {
  pair p;
  pair_open(&p, false);
  gz_watch *e = engine(&p);
  p.b.ms = 14000;
  (void)gz_multi_turn(&p.multi);
  (void)ask(&p); /* it rests 7 s */
  run_for(e, 6999);
  CHECK(p.a.tips == 0 && p.b.tips == 0);
  run_for(e, 2);
  CHECK(p.a.tips == 1 && p.b.tips == 1);
  gz_watch_free(e);
  gz_chain_destroy(&p.multi);
}

static void test_worker(test_state *T) {
  static const uint8_t id[GZ_HASH_LEN] = {3};
  static gz_chainw_event ev;
  gz_chainw_config c;
  pair p;
  pair_open(&p, false);
  p.b.result = GZ_CHAIN_UNREACHABLE;
  (void)gz_multi_turn(&p.multi);
  (void)ask(&p);
  CHECK(gz_multi_turn(&p.multi) == 2u);
  p.b.result = GZ_CHAIN_OK;
  gz_chainw_config_default(&c, &p.multi, GZ_NET_REGTEST);
  c.now_ms = now_of; /* it stands: the rest never ends */
  gz_chainw *w = gz_chainw_new(&c);
  CHECK(w != NULL);
  if (w == NULL) return;
  CHECK(gz_chainw_coin(w, 7, id, 0) == GZ_CHAINW_OK);
  bool got = false;
  for (int i = 0; i < 20000 && !got; i++) {
    if (gz_chainw_take(w, &ev) == 1) got = ev.kind == GZ_CHAINW_COIN;
    else (void)nanosleep(&(struct timespec){0, 1000000}, NULL);
  }
  CHECK(got && ev.coin.id == 7 && ev.coin.result == GZ_CHAIN_OK);
  CHECK(gz_chainw_watch_outpoint(w, id, 0, 3, GZ_CHAINW_FIRST) == GZ_CHAINW_OK);
  CHECK(gz_chainw_watch_outpoint(w, id, 0, 3, 4) == GZ_CHAINW_INVALID);
  gz_chainw_free(w);
  gz_chain_destroy(&p.multi);
}

/* ---- 3. the whole engine ------------------------------------------------- */

typedef struct bound {
  size_t watches;
  uint64_t any_ms, first_ms, sent_ms; /* any watch unasked; a channel output unasked; a breach unanswered */
} bound;

static bool run_one(test_state *T, const fs_opts *o, const bound *b, fs_result *r) {
  static const char *const scope[] = {"all", "all but the tip", "the tip", "a transaction's bytes"};
  int before = T->failed;
  fs_run(o, r);
  CHECK(r->seen && r->answered);
  CHECK(r->answered_ms <= b->sent_ms);
  CHECK(r->gap_ms <= b->any_ms);
  CHECK(r->first_gap_ms <= b->first_ms);
  CHECK(r->synced_early == 0); /* TIP_SYNCED means what it did: both servers were asked about every watch */
  CHECK(r->least_apart_ms == 2000); /* the pace of a public server, never less */
  if (T->failed != before)
    fprintf(stderr, "    %zu watches, %s on %s, kind %d, bad first %d, late %d, resends %u: seen %llu sent %llu any %llu first %llu s\n",
            o->watches, fs_mode_name(o->mode), scope[o->scope], o->kind, o->bad_first, o->late, o->resends,
            (unsigned long long)(r->seen_ms / 1000), (unsigned long long)(r->answered_ms / 1000), (unsigned long long)(r->gap_ms / 1000), (unsigned long long)(r->first_gap_ms / 1000));
  return T->failed == before;
}

/* HH-30: a server that is slow, throttles, refuses, hangs, answers garbage, or hangs and answers in turn, to all
 * questions or to some, never holds up the breach answer for longer than this. */
static void test_hh30_one_bad_server(test_state *T) {
  static const bound small = {72, 24 * FS_MIN, 7 * FS_MIN, 8 * FS_MIN};
  static const bound large = {1024, 195 * FS_MIN, 7 * FS_MIN, 8 * FS_MIN};
  fs_result r;
  for (int mode = FS_OK; mode <= FS_SLOWEST; mode++) {
    for (int scope = FS_ALL; scope <= FS_TIP; scope++) {
      if (mode == FS_OK && scope != FS_ALL) continue;
      for (int v = 0; v < 8; v++) {
        fs_opts o = {.watches = 72, .mode = mode, .scope = scope, .bad_first = v & 1, .late = (v & 2) != 0,
                     .resends = v & 4 ? 64 : 0, .run_ms = 48ull * FS_HOUR};
        (void)run_one(T, &o, &small, &r);
        /* the slow one still completes what two servers must agree on, and is given the answer too */
        if (mode == FS_OK || mode == FS_SLOW || mode == FS_SLOWEST) CHECK(r.synced > 0 && r.bad_posts > 0);
      }
      fs_opts o = {.watches = 1024, .mode = mode, .scope = scope, .bad_first = true, .resends = 64,
                   .run_ms = 48ull * FS_HOUR};
      (void)run_one(T, &o, &large, &r);
      if (mode == FS_OK || mode == FS_SLOW) CHECK(r.synced > 0 && r.bad_posts > 0);
    }
    /* between the two sizes */
    for (size_t w = 200; w < 1024; w += 184) {
      static const uint64_t each = 12000; /* ms a watch */
      bound b = {w, (w + 128) * each, 7 * FS_MIN, 8 * FS_MIN};
      fs_opts o = {.watches = w, .mode = mode, .scope = (int)(w / 184 % 3), .bad_first = true, .run_ms = 48ull * FS_HOUR};
      (void)run_one(T, &o, &b, &r);
    }
  }
  for (int kind = FS_ELECTRUM; kind <= FS_OWN_NODE; kind++) {
    for (int v = 0; v < 4; v++) {
      fs_opts o = {.watches = v & 2 ? 1024 : 72, .mode = v & 1 ? FS_HANG : FS_REFUSE, .kind = kind,
                   .run_ms = 48ull * FS_HOUR};
      (void)run_one(T, &o, v & 2 ? &large : &small, &r);
    }
  }
}

/* A hundred blocks at once, and a server that fails one request in 16: headers already read are not read again, so the
 * tip is reached. Nothing is told of the blocks between. */
static void test_catches_up(test_state *T) {
  static const bound b = {72, 24 * FS_MIN, 7 * FS_MIN, 8 * FS_MIN};
  fs_result r;
  for (int first = 0; first < 2; first++) {
    fs_opts o = {.watches = 72, .mode = FS_GLITCH, .bad_first = first != 0, .burst = 100, .run_ms = 48ull * FS_HOUR};
    (void)run_one(T, &o, &b, &r);
    CHECK(r.caught_up > 0);
  }
}

/* HH-31: a server that agrees the output is spent, and then holds back what the report needs (the tip, or the
 * transaction's bytes): the agreement silences nobody. With and without a back-off for each server. */
static void test_hh31_agrees_and_holds_back(test_state *T) {
  static const bound fair = {72, 24 * FS_MIN, 7 * FS_MIN, 8 * FS_MIN};
  static const bound plain = {72, 125 * FS_MIN, 125 * FS_MIN, 125 * FS_MIN};
  fs_result r;
  for (int scope = FS_TIP; scope <= FS_BYTES; scope++) {
    for (int mode = FS_429; mode <= FS_SLOWEST; mode++) {
      for (int v = 0; v < 8; v++) {
        fs_opts o = {.watches = 72, .mode = mode, .scope = scope, .bad_first = v & 1, .late = (v & 2) != 0,
                     .plain = (v & 4) != 0, .run_ms = 48ull * FS_HOUR};
        (void)run_one(T, &o, o.plain ? &plain : &fair, &r);
      }
    }
  }
}

int main(void) {
  test_state state = {0, 0, 0}, *T = &state;
  gz_network_allow_regtest(true);
  RUN(test_failed_rests);
  RUN(test_slow_rests);
  RUN(test_quorum_kept);
  RUN(test_three_servers);
  RUN(test_turns);
  RUN(test_interrupted);
  RUN(test_broadcast_owed);
  RUN(test_broadcast_refused);
  RUN(test_broadcast_slow);
  RUN(test_broadcast_many);
  RUN(test_cut_passes_go_round);
  RUN(test_new_generation);
  RUN(test_tip_waits_for_slow);
  RUN(test_worker);
  RUN(test_catches_up);
  RUN(test_hh30_one_bad_server);
  RUN(test_hh31_agrees_and_holds_back);
  TEST_MAIN_END("chain_fair");
}

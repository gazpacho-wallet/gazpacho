/*
 * Slow, refusing and hostile servers beside an honest one (chain_multi.h,
 * "Fairness"; chain_watch.h, GZ_CHAINW_FIRST). Every bound is on a simulated
 * clock: nothing here waits.
 *
 *  1. The rules themselves, against servers whose answers and times are
 *     scripted: rests, stops, the time of a whole question, the share, and
 *     that the quorum is the one it was.
 *  2. Broadcasts through the watch engine, over the same servers.
 *  3. The whole engine over the real backends (fairsim.h): how long a breach
 *     can go unseen and its answer unsent, any output unasked, and the tip
 *     untold (hostile cases HH-30 and HH-31).
 */
#define _POSIX_C_SOURCE 200809L
#include "fairsim.h"
#include "test.h"

#include <stdlib.h>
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
  unsigned requests; /* of one question; 0: one */
  unsigned made;     /* all of them */
  gz_chain_turns turns;
  bool open;       /* in the middle of a question */
  unsigned inside; /* questions put to it then */
  void (*during)(void); /* before its second request */
  uint64_t post_at, one_at, one_gap; /* the last broadcast; the last question about output 1 and the longest between two */
} srv;

static uint64_t clock_at;
static uint64_t now_of(void *ctx) {
  (void)ctx;
  return clock_at;
}

static gz_chain_result take_all(srv *s);
static gz_chain_result take(srv *s) {
  bool open = s->open;
  s->inside += open;
  s->open = true;
  gz_chain_result r = take_all(s);
  s->open = open;
  return r;
}
static gz_chain_result take_all(srv *s) {
  s->asked++;
  for (unsigned i = 0; i < (s->requests != 0 ? s->requests : 1); i++) {
    if (i == 1 && s->during != NULL) s->during();
    if (s->turns.go_on != NULL && !s->turns.go_on(s->turns.ctx)) return GZ_CHAIN_UNREACHABLE;
    s->made++;
    s->paced_total += s->paced;
    clock_at += s->paced;
    if (s->turns.most_ms != 0 && s->ms - s->paced > s->turns.most_ms) {
      clock_at += s->turns.most_ms;
      return GZ_CHAIN_UNREACHABLE;
    }
    clock_at += s->ms - s->paced;
  }
  return s->result;
}
static void s_by_turns(void *ctx, const gz_chain_turns *t) {
  ((srv *)ctx)->turns = t != NULL ? *t : (gz_chain_turns){NULL, NULL, 0};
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
  if (txid[0] == 1) {
    if (s->one_at != 0 && clock_at - s->one_at > s->one_gap) s->one_gap = clock_at - s->one_at;
    s->one_at = clock_at;
  }
  if (s->spent) {
    out->spent = true;
    memset(out->spender_txid, 5, GZ_HASH_LEN);
  }
  return take(s);
}
static gz_chain_result s_broadcast(void *ctx, const uint8_t *raw, size_t len, gz_broadcast_result *out) {
  srv *s = ctx;
  s->posts++;
  s->post_at = clock_at;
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
    .tip = s_tip, .block_hash = s_block_hash, .tx_status = s_status, .outspend = s_outspend, .broadcast = s_broadcast,
    .paced_ms = s_paced, .by_turns = s_by_turns};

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

/* ---- 1. the rules -------------------------------------------------------- */

static void test_failed_rests(test_state *T) {
  static const uint32_t want[] = {2000, 4000, 8000, 16000, 30000, 30000, 30000};
  pair p;
  pair_open(&p, false);
  CHECK(gz_multi_is_fair(&p.multi));
  p.b.result = GZ_CHAIN_UNREACHABLE;
  for (size_t i = 0; i < sizeof want / sizeof want[0]; i++) {
    unsigned a = p.a.asked, b = p.b.asked;
    CHECK_RESULT(ask(&p), GZ_CHAIN_NO_QUORUM);
    CHECK(p.a.asked == a + 1 && p.b.asked == b + 1);
    (void)ask(&p);
    CHECK(p.a.asked == a + 2 && p.b.asked == b + 1);
    CHECK(gz_multi_last_report(&p.multi)->skipped == 2u);
    CHECK(gz_multi_quick(&p.multi) == 1u);
    CHECK(gz_multi_free_at(&p.multi, 2u, false) == clock_at + want[i]);
    CHECK(gz_multi_free_at(&p.multi, 3u, true) == clock_at + want[i]);
    CHECK(gz_multi_free_at(&p.multi, 3u, false) <= clock_at);
    clock_at += want[i] - 1;
    CHECK_RESULT(ask(&p), GZ_CHAIN_NO_QUORUM);
    CHECK(p.b.asked == b + 1);
    clock_at += 1;
  }
  /* one answer, and it starts from the shortest rest again */
  p.b.result = GZ_CHAIN_OK;
  CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  p.b.result = GZ_CHAIN_UNREACHABLE;
  (void)ask(&p);
  CHECK(gz_multi_free_at(&p.multi, 2u, false) == clock_at + 2000);
  /* one that hangs until its time limit rests at least half that long, to 30 s */
  clock_at += 2000;
  p.b.result = GZ_CHAIN_OK;
  (void)ask(&p);
  p.b.result = GZ_CHAIN_UNREACHABLE;
  p.b.ms = 20000;
  (void)ask(&p);
  CHECK(gz_multi_free_at(&p.multi, 2u, false) == clock_at + 10000);
  clock_at += 10000;
  p.b.ms = 90000;
  (void)ask(&p);
  CHECK(gz_multi_free_at(&p.multi, 2u, false) == clock_at + 30000);
  gz_chain_destroy(&p.multi);
}

/* A slow server never rests: it is asked in every question. It is only not a quick one, and its time is waste. */
static void test_slow_is_asked(test_state *T) {
  pair p;
  pair_open(&p, false);
  (void)ask(&p); /* its network is known */
  CHECK(gz_multi_quick(&p.multi) == 3u && gz_multi_waste_ms(&p.multi) == 0);
  p.b.ms = 3000;
  CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  CHECK(gz_multi_quick(&p.multi) == 3u && gz_multi_waste_ms(&p.multi) == 0);
  p.b.ms = 3001;
  CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  CHECK(gz_multi_quick(&p.multi) == 1u && gz_multi_waste_ms(&p.multi) == 3001);
  unsigned b = p.b.asked;
  for (int i = 0; i < 5; i++) CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  CHECK(p.b.asked == b + 5 && gz_multi_waste_ms(&p.multi) == 6 * 3001);
  CHECK(gz_multi_free_at(&p.multi, 3u, true) <= clock_at);
  /* one question in time, and it is quick again */
  p.b.ms = 100;
  CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  CHECK(gz_multi_quick(&p.multi) == 3u);
  /* the wait for its own pace is not its slowness */
  gz_multi_forgive_waste(&p.multi);
  p.b.ms = 5000;
  p.b.paced = 4000;
  for (int i = 0; i < 20; i++) (void)ask(&p);
  CHECK(gz_multi_quick(&p.multi) == 3u && gz_multi_waste_ms(&p.multi) == 0);
  /* many quick requests in one question are waste too, but the server stays quick */
  p.b.ms = p.b.paced = 0;
  p.b.requests = 10;
  p.b.ms = 1000;
  CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  CHECK(gz_multi_quick(&p.multi) == 3u && gz_multi_waste_ms(&p.multi) == 10000);
  /* what is owed for it has an end */
  p.b.requests = 1;
  p.b.ms = 100000;
  for (int i = 0; i < 20; i++) (void)ask(&p);
  CHECK(gz_multi_waste_ms(&p.multi) == 2u * GZ_MULTI_QUESTION_MS);
  gz_chain_destroy(&p.multi);
}

/* One question to one server ends after GZ_MULTI_QUESTION_MS, whatever it still wants to ask, and then the server was
 * not reached. With fairness off there is no such end. */
static void test_question_ends(test_state *T) {
  pair p;
  pair_open(&p, false);
  (void)ask(&p);
  p.b.requests = 100;
  p.b.ms = 14900;
  unsigned made = p.b.made;
  uint64_t from = clock_at;
  CHECK_RESULT(ask(&p), GZ_CHAIN_NO_QUORUM);
  CHECK(p.b.made - made == 21); /* the 21st begins at 298 s */
  CHECK(clock_at - from == 21 * 14900);
  CHECK(gz_multi_last_report(&p.multi)->answers[1].result == GZ_CHAIN_UNREACHABLE);
  CHECK(gz_multi_free_at(&p.multi, 2u, false) == clock_at + 30000);
  /* its pace does not count */
  clock_at += 30000;
  p.b.ms = 2100;
  p.b.paced = 2000;
  CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  gz_multi_set_fair(&p.multi, false);
  p.b.ms = 14900;
  p.b.paced = 0;
  CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  gz_chain_destroy(&p.multi);
}

/* A resting server never makes one server's word enough where it was not, and a slow one is never taken for absent. */
static void test_quorum_kept(test_state *T) {
  pair p;
  /* nobody accepted one source: the answer with it resting is the one with it failing, and with fairness off */
  pair_open(&p, false);
  p.b.result = GZ_CHAIN_UNREACHABLE;
  gz_multi_set_fair(&p.multi, false);
  CHECK_RESULT(ask(&p), GZ_CHAIN_NO_QUORUM);
  gz_multi_set_fair(&p.multi, true);
  (void)ask(&p);
  CHECK_RESULT(ask(&p), GZ_CHAIN_NO_QUORUM);
  gz_chain_destroy(&p.multi);
  /* one source accepted while the other is away: it stands while that one failed */
  pair_open(&p, true);
  p.b.result = GZ_CHAIN_UNREACHABLE;
  CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  CHECK(gz_multi_last_report(&p.multi)->quorum_lowered);
  gz_chain_destroy(&p.multi);
  /* and never because it is slow: it is asked */
  pair_open(&p, true);
  p.b.ms = 14000;
  for (int i = 0; i < 3; i++) {
    unsigned b = p.b.asked;
    CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
    CHECK(p.b.asked == b + 1 && !gz_multi_last_report(&p.multi)->quorum_lowered);
  }
  gz_chain_destroy(&p.multi);
}

/* ---- stops --------------------------------------------------------------- */

static struct {
  pair *p;
  unsigned stops, aside_b;
  uint32_t quick; /* at the last stop */
  bool soon, look, cut, all;
  gz_chain_result nested;
  gz_outspend got;
} at_stop;

static void on_stop(void *ctx) {
  static const uint8_t id[GZ_HASH_LEN] = {9};
  pair *p = ctx;
  at_stop.stops++;
  at_stop.quick = gz_multi_quick(&p->multi);
  at_stop.soon = gz_multi_soon(&p->multi);
  gz_multi_stop(&p->multi); /* none inside another */
  if (at_stop.all) at_stop.nested = gz_chain_outspend(&p->multi, id, 0, &at_stop.got);
  if (!at_stop.look) return;
  unsigned b = p->b.asked;
  gz_multi_outspend_aside(&p->multi, id, 0, &at_stop.got);
  at_stop.aside_b += p->b.asked - b;
}
static bool is_cut(void *ctx) {
  (void)ctx;
  return at_stop.cut;
}

static void test_stops(test_state *T) {
  pair p;
  static const uint8_t id[GZ_HASH_LEN] = {9};
  gz_outspend sp;
  pair_open(&p, false);
  memset(&at_stop, 0, sizeof at_stop);
  (void)ask(&p);
  gz_multi_set_stop(&p.multi, on_stop, is_cut, &p);
  /* before every request of every server */
  p.a.requests = 2;
  p.b.requests = 3;
  CHECK_RESULT(ask(&p), GZ_CHAIN_OK);
  CHECK(at_stop.stops == 5);
  gz_multi_stop(&p.multi);
  CHECK(at_stop.stops == 6 && at_stop.quick == 3u && !at_stop.soon);
  /* the one in the middle of a question is not asked aside; the answer of that question is not lost for it */
  p.b.ms = 4000;
  p.b.requests = 2;
  p.a.requests = 1;
  at_stop.look = true;
  unsigned a = p.a.asked;
  CHECK_RESULT(gz_chain_outspend(&p.multi, id, 0, &sp), GZ_CHAIN_OK);
  CHECK(gz_multi_last_report(&p.multi)->answers[0].result == GZ_CHAIN_OK);
  CHECK(gz_multi_last_report(&p.multi)->answers[1].result == GZ_CHAIN_OK);
  CHECK(at_stop.quick == 1u && !at_stop.soon); /* before the second request of b, which was slow by then */
  CHECK(p.a.asked == a + 1 + 2);
  /* a question to all, as a new broadcast is when nobody is quick: never to the one in the middle of a question */
  at_stop.look = false;
  at_stop.all = true;
  a = p.a.asked;
  unsigned b = p.b.asked;
  CHECK_RESULT(gz_chain_outspend(&p.multi, id, 0, &sp), GZ_CHAIN_OK);
  CHECK(p.a.asked == a + 1 + 2 && p.b.asked == b + 1 + 1); /* b in the stop of a, a in the two of b */
  CHECK(p.a.inside == 0 && p.b.inside == 0);
  at_stop.all = false;
  at_stop.look = true;
  /* aside: only the quick servers, and nothing is settled */
  p.a.spent = p.b.spent = true;
  at_stop.aside_b = 0;
  memset(&at_stop.got, 0xff, sizeof at_stop.got);
  gz_multi_stop(&p.multi);
  CHECK(at_stop.aside_b == 0 && !at_stop.got.spent && at_stop.got.n_seen == 0);
  gz_outspend none;
  memset(&none, 0xff, sizeof none);
  a = p.a.asked;
  gz_multi_outspend_aside(&p.multi, id, 0, &none); /* outside a stop: nobody is asked */
  CHECK(!none.spent && none.n_seen == 0 && p.a.asked == a);
  /* in the first 3 s of a question the server may be a quick one */
  p.b.ms = 1000;
  at_stop.look = false;
  p.b.requests = 4;
  (void)ask(&p); /* 0, 1, 2 and 3 s */
  CHECK(at_stop.soon);
  p.b.requests = 5;
  (void)ask(&p);
  CHECK(!at_stop.soon);
  /* one that is slow aside is left after 10 s: no failure, no rest, and not quick before a question ended in time */
  p.b.requests = 1;
  p.b.ms = 100;
  (void)ask(&p);
  CHECK(gz_multi_quick(&p.multi) == 3u);
  gz_multi_forgive_waste(&p.multi);
  p.b.ms = 14000;
  at_stop.look = true;
  uint64_t from = clock_at;
  gz_multi_stop(&p.multi);
  CHECK(clock_at - from == GZ_MULTI_ASIDE_MS && gz_multi_quick(&p.multi) == 1u);
  CHECK(gz_multi_free_at(&p.multi, 2u, false) <= clock_at);
  CHECK(gz_multi_waste_ms(&p.multi) == GZ_MULTI_ASIDE_MS);
  p.b.ms = 100;
  gz_multi_stop(&p.multi);
  CHECK(gz_multi_quick(&p.multi) == 1u);
  at_stop.look = false;
  (void)ask(&p);
  CHECK(gz_multi_quick(&p.multi) == 3u);
  /* the time given to the quick servers aside pays for twice as much waste */
  p.b.ms = 14000;
  (void)ask(&p);
  uint64_t waste = gz_multi_waste_ms(&p.multi);
  p.a.ms = 700;
  at_stop.look = true;
  gz_multi_stop(&p.multi);
  CHECK(waste > 1400 && gz_multi_waste_ms(&p.multi) == waste - 1400);
  /* a quick one that rests was missed; a slow one was not */
  at_stop.look = false;
  p.b.ms = 100;
  (void)ask(&p);
  CHECK(!gz_multi_missed(&p.multi));
  p.b.result = GZ_CHAIN_UNREACHABLE;
  (void)ask(&p);
  (void)ask(&p);
  CHECK(gz_multi_missed(&p.multi));
  CHECK(gz_multi_quick_at(&p.multi) <= clock_at);
  gz_multi_set_stop(&p.multi, NULL, NULL, NULL);
  gz_chain_destroy(&p.multi);
}

/* A question cut short by the caller (a new generation of the worker) is no server's failure: nobody rests for it. */
static void test_interrupted(test_state *T) {
  pair p;
  pair_open(&p, false);
  memset(&at_stop, 0, sizeof at_stop);
  gz_multi_set_stop(&p.multi, on_stop, is_cut, &p);
  p.b.result = GZ_CHAIN_UNREACHABLE;
  (void)ask(&p);
  uint64_t until = gz_multi_free_at(&p.multi, 2u, false);
  CHECK(until == clock_at + 2000);
  at_stop.cut = true;
  p.a.result = GZ_CHAIN_UNREACHABLE;
  (void)ask(&p);
  CHECK(gz_multi_free_at(&p.multi, 1u, false) <= clock_at);
  CHECK(gz_multi_free_at(&p.multi, 2u, false) == until); /* one already set stands */
  at_stop.cut = false;
  (void)ask(&p);
  CHECK(gz_multi_free_at(&p.multi, 1u, false) == clock_at + 2000);
  gz_multi_set_stop(&p.multi, NULL, NULL, NULL);
  gz_chain_destroy(&p.multi);
}

/* Asked all the same: any server, for a lookup and a debt; only quick ones, for a broadcast in a stop. */
static void test_ask_whom(test_state *T) {
  pair p;
  pair_open(&p, false);
  p.b.result = GZ_CHAIN_UNREACHABLE;
  (void)ask(&p);
  CHECK(p.b.asked == 1);
  gz_multi_ask_all(&p.multi, true);
  (void)ask(&p);
  CHECK(p.b.asked == 2);
  gz_multi_ask_all(&p.multi, false);
  (void)ask(&p);
  CHECK(p.b.asked == 2);
  clock_at += 60000;
  p.b.result = GZ_CHAIN_OK;
  p.b.ms = 14000;
  (void)ask(&p);
  CHECK(p.b.asked == 3);
  gz_multi_ask_quick(&p.multi, true);
  (void)ask(&p);
  CHECK(p.b.asked == 3);
  gz_multi_ask_quick(&p.multi, false);
  (void)ask(&p);
  CHECK(p.b.asked == 4);
  /* off: every question asks every server, and nobody rests */
  gz_multi_set_fair(&p.multi, false);
  CHECK(!gz_multi_is_fair(&p.multi) && p.a.turns.go_on == NULL);
  p.b.result = GZ_CHAIN_UNREACHABLE;
  for (int i = 0; i < 3; i++) (void)ask(&p);
  CHECK(p.b.asked == 7);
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

static gz_watch *engine_of(pair *p, size_t watches) {
  gz_watch_config c;
  memset(&c, 0, sizeof c);
  c.chain = &p->multi;
  c.network = GZ_NET_REGTEST;
  c.tip_poll_ms = 60000;
  c.retry_ms = 5000;
  c.retry_max_ms = 300000;
  c.burial_depth = 3;
  c.max_watches = watches;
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

static gz_watch *engine(pair *p) { return engine_of(p, 8); }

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
  /* b is away for long and a refuses, at any moment of b's rests: nothing is told before b was asked again */
  p.a.status = p.b.status = 0;
  p.a.result = GZ_CHAIN_OK;
  for (uint8_t i = 1; i < 4; i++) {
    uint8_t id[GZ_HASH_LEN] = {0};
    id[0] = i;
    CHECK(gz_watch_outpoint(e, id, 0, 3, 0) == GZ_CHAINW_OK);
  }
  run_for(e, 600000);
  p.a.result = GZ_CHAIN_REJECTED;
  for (uint32_t n = 6; n < 26; n++) {
    unsigned b = p.b.posts;
    size_t t = n_told;
    run_for(e, 7000);
    send(T, e, n);
    for (int i = 0; i < 1000 && n_told == t; i++) run_for(e, 100);
    CHECK(n_told == t + 1 && told[t].outcome == GZ_CHAINW_REJECTED && p.b.posts > b);
  }
  gz_watch_free(e);
  gz_chain_destroy(&p.multi);
}

/* Many new transactions and a slow server: the quick one has them all first, and a channel's output is not kept waiting;
 * the slow one, which may be the honest one, is given one between two questions. */
static void test_broadcast_slow(test_state *T) {
  static const uint8_t id[GZ_HASH_LEN] = {1};
  pair p;
  pair_open(&p, false);
  gz_watch *e = engine(&p);
  p.b.ms = 14000;
  (void)ask(&p);
  CHECK(gz_watch_outpoint(e, id, 0, 3, GZ_CHAINW_FIRST) == GZ_CHAINW_OK);
  for (uint32_t n = 1; n <= GZ_CHAINW_MAX_BROADCASTS; n++) send(T, e, n);
  uint64_t from = clock_at;
  while (p.b.posts == 0) (void)gz_watch_step(e);
  CHECK(p.a.posts == GZ_CHAINW_MAX_BROADCASTS && n_told == GZ_CHAINW_MAX_BROADCASTS && p.a.of[1] >= 1);
  CHECK(p.b.posts == 1 && clock_at - from <= 2 * 14000);
  run_for(e, 40u * GZ_CHAINW_MAX_BROADCASTS * 1000);
  CHECK(p.b.posts == GZ_CHAINW_MAX_BROADCASTS && p.a.posts == GZ_CHAINW_MAX_BROADCASTS);
  /* nobody is quick: a new one goes to all at once */
  p.a.ms = 14000;
  (void)ask(&p);
  CHECK(gz_multi_quick(&p.multi) == 0);
  send(T, e, 99);
  while (n_told == GZ_CHAINW_MAX_BROADCASTS) (void)gz_watch_step(e);
  CHECK(p.a.posts == GZ_CHAINW_MAX_BROADCASTS + 1u && p.b.posts == GZ_CHAINW_MAX_BROADCASTS + 1u);
  /* refused by the quick one: nothing is told before the slow one was asked */
  p.a.ms = 0;
  (void)ask(&p);
  CHECK(gz_multi_quick(&p.multi) == 1u);
  size_t before = n_told;
  p.a.result = GZ_CHAIN_REJECTED;
  send(T, e, 100);
  while (n_told == before) (void)gz_watch_step(e);
  CHECK(told[before].outcome == GZ_CHAINW_ACCEPTED && p.b.posts == GZ_CHAINW_MAX_BROADCASTS + 2u);
  gz_watch_free(e);
  gz_chain_destroy(&p.multi);
}

static gz_watch *mid_engine;
static uint64_t mid_at;
static void send_mid(void) {
  test_state none = {0, 0, 0};
  if (mid_at != 0) return;
  mid_at = clock_at;
  send(&none, mid_engine, 77);
}

/* While one server is in the middle of a long question: a new transaction goes at once to the one that is not, though
 * nobody is quick; and a channel's output is asked of the quick one five minutes after it was asked, not after the
 * question. */
static void test_long_question(test_state *T) {
  static const uint8_t id[GZ_HASH_LEN] = {1};
  pair p;
  pair_open(&p, false);
  gz_watch *e = engine_of(&p, 600);
  CHECK(gz_watch_outpoint(e, id, 0, 3, GZ_CHAINW_FIRST) == GZ_CHAINW_OK);
  for (uint32_t i = 1; i < 600; i++) { /* so many that a round of the share takes 20 minutes */
    uint8_t other[GZ_HASH_LEN] = {2};
    memcpy(other + 1, &i, 4);
    CHECK(gz_watch_outpoint(e, other, 0, 3, 0) == GZ_CHAINW_OK);
  }
  p.a.ms = 2100;
  p.a.paced = 2000;
  p.b.ms = 14000;
  p.b.requests = 15;
  run_for(e, 3600000);
  CHECK(p.a.one_gap >= GZ_CHAINW_LOOK_MS && p.a.one_gap <= GZ_CHAINW_LOOK_MS + 2 * 14000);
  p.a.ms = 14000;
  p.a.paced = 0;
  run_for(e, 1200000);
  CHECK(gz_multi_quick(&p.multi) == 0);
  mid_engine = e;
  mid_at = 0;
  p.b.during = send_mid;
  unsigned a = p.a.posts;
  run_for(e, 1200000);
  CHECK(mid_at != 0 && p.a.posts == a + 1 && p.a.post_at - mid_at <= 14000 && p.b.posts == 1);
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
  for (int i = 0; i < 6; i++) { /* it fails on, and rests for 30 s */
    clock_at = gz_multi_free_at(&p.multi, 2u, false);
    (void)ask(&p);
  }
  CHECK(gz_multi_free_at(&p.multi, 2u, false) == clock_at + GZ_MULTI_REST_FAILED_MAX_MS);
  send(T, e, GZ_CHAINW_MAX_OWED + 1);
  for (int i = 0; i < 20 && memcmp(p.b.last, p.a.last, GZ_HASH_LEN) != 0; i++) {
    clock_at += 1000;
    (void)gz_watch_step(e);
  }
  CHECK(p.b.posts > b && memcmp(p.b.last, p.a.last, GZ_HASH_LEN) == 0); /* no room to owe it: given before any debt */
  gz_watch_free(e);

  e = engine(&p);
  clock_at += 60000;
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

/* No tip can be read, one server is away and the other slow: every output is asked about in turn, and the tip between. */
static void test_evidence_goes_round(test_state *T) {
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
  run_for(e, 3600000);
  unsigned least = p.a.of[1], most = p.a.of[1];
  for (size_t i = 2; i < 8; i++) {
    if (p.a.of[i] < least) least = p.a.of[i];
    if (p.a.of[i] > most) most = p.a.of[i];
  }
  CHECK(least >= 10 && most <= least + 1 && p.a.tips >= 9);
  CHECK(gz_multi_quick(&p.multi) != 1u); /* block 0, told from memory, did not make it a quick one */
  gz_watch_free(e);
  gz_chain_destroy(&p.multi);
}

/* A slow server: the tip is asked of both at once. One that rests is waited for, once, and no longer than a rest. */
static void test_tip_waits_for_rest(test_state *T) {
  pair p;
  pair_open(&p, false);
  gz_watch *e = engine(&p);
  p.b.ms = 14000;
  (void)ask(&p);
  (void)gz_watch_step(e);
  CHECK(p.a.tips == 1 && p.b.tips == 1);
  gz_watch_free(e);
  e = engine(&p);
  p.b.ms = 0;
  p.b.result = GZ_CHAIN_UNREACHABLE;
  (void)ask(&p);
  run_for(e, 1999);
  CHECK(p.a.tips == 1 && p.b.tips == 1);
  run_for(e, 2);
  CHECK(p.a.tips == 2 && p.b.tips == 2);
  gz_watch_free(e);
  gz_chain_destroy(&p.multi);
}

/* The worker: the flag is taken, and a lookup, made once, asks a server that rests too. (The worker's own thread; it
 * is waited for no longer than it takes to answer.) */
static void test_worker(test_state *T) {
  static const uint8_t id[GZ_HASH_LEN] = {3};
  static gz_chainw_event ev;
  gz_chainw_config c;
  pair p;
  pair_open(&p, false);
  p.b.result = GZ_CHAIN_UNREACHABLE;
  (void)ask(&p);
  CHECK(gz_multi_free_at(&p.multi, 2u, false) > clock_at);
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
  uint64_t sent_ms, first_ms, any_ms; /* a breach unanswered; a channel output unasked; any output unasked */
  uint64_t tip_ms;                    /* between two tips told; 0: two servers need not agree on one */
} bound;

/* The worst of every case with a quick honest server and fairness on, for docs/notes/chain-port.md 18.1. */
static struct {
  size_t watches;
  uint64_t sent, first, any;
} worst[4] = {{1, 0, 0, 0}, {72, 0, 0, 0}, {512, 0, 0, 0}, {1024, 0, 0, 0}};
static unsigned n_cases;

static void keep_worst(const fs_opts *o, const fs_result *r) {
  n_cases++;
  for (size_t i = 0; i < 4 && !o->plain && o->good_ms == 0; i++) {
    if (worst[i].watches != o->watches) continue;
    if (r->answered_ms > worst[i].sent) worst[i].sent = r->answered_ms;
    if (r->first_gap_ms > worst[i].first) worst[i].first = r->first_gap_ms;
    if (r->gap_ms > worst[i].any) worst[i].any = r->gap_ms;
  }
}

/* "chain_test_fair PART OF [short]": every OF-th case, from the PART-th; the tests of single rules are in part 1. Nothing
 * said: all of them. Short (or GZ_FAIR_SHORT set): fewer cases, for the mutation runs and valgrind. */
static unsigned part = 1, parts = 1, n_seen_cases;
static bool shorter;

/* Runs a case if it is in this part, and says whether it was. */
static bool run_one(test_state *T, const char *name, const fs_opts *o, const bound *b, fs_result *r) {
  if (n_seen_cases++ % parts != part - 1) return false;
  int before = T->failed;
  fs_run(o, r);
  keep_worst(o, r);
  CHECK(r->seen && r->answered);
  CHECK(r->answered_ms <= b->sent_ms);
  CHECK(r->gap_ms <= b->any_ms);
  CHECK(r->first_gap_ms <= b->first_ms);
  if (b->tip_ms != 0) CHECK(r->tips > 0 && r->tip_gap_ms <= b->tip_ms);
  CHECK(r->synced_early == 0); /* TIP_SYNCED means what it did: two servers were asked about every watch */
  CHECK(r->least_apart_ms == 2000); /* the pace of a public server, never less */
  if (T->failed != before)
    fprintf(stderr, "    %s: %zu watches, %s, scope %d, bad first %d, late %d: sent %.1f first %.1f any %.1f tip %.1f min, %llu tips\n",
            name, o->watches, fs_mode_name(o->bad[0].mode), o->bad[0].scope, o->bad_first, o->late, (double)r->answered_ms / FS_MIN,
            (double)r->first_gap_ms / FS_MIN, (double)r->gap_ms / FS_MIN, (double)r->tip_gap_ms / FS_MIN, (unsigned long long)r->tips);
  return true;
}

#define S15 .mode = FS_SLOW, .ms = 14900
#define EL .kind = FS_ELECTRUM

/* One case at every size. The bounds are so many ms and so many for each output watched. */
typedef struct scene {
  const char *name;
  fs_opts o;
  uint32_t sent, first;     /* minutes */
  uint32_t any_each, tip_each; /* ms for each output; 0 tips: none can be told */
  bool heavy;               /* long header chains: one size, one order */
} scene;

static const scene SCENES[] = {
    {"both honest", {.n_bad = 1}, 8, 8, 2200, 2200, false},
    {"one slow, true", {.bad = {{S15}}}, 8, 8, 6000, 34000, false},
    {"one slow, true, in a block", {.bad = {{S15}}, .late = true}, 8, 8, 6000, 34000, false},
    {"one slow Electrum, true", {.bad = {{S15, EL}}}, 8, 8, 6000, 80000, false},
    {"one slow Electrum, true, in a block", {.bad = {{S15, EL}}, .late = true}, 8, 8, 6000, 90000, false},
    {"one slow Electrum, true, a long chain", {.bad = {{S15, EL}}, .height = 46000}, 8, 8, 6000, 80000, true},
    {"one slow of three, true", {.bad = {{0}, {S15}}, .n_bad = 2}, 8, 8, 7000, 34000, false},
    {"two slow of three, true", {.bad = {{S15}, {S15}}, .n_bad = 2}, 8, 8, 7000, 80000, false},
    {"both slow, true", {.bad = {{S15}}, .good_ms = 14900}, 25, 25, 45000, 45000, false},
    {"three slow, true", {.bad = {{S15}, {S15}}, .n_bad = 2, .good_ms = 14900}, 40, 40, 75000, 75000, false},
    {"slow liar with the right tip", {.bad = {{S15, .lie = FS_UNSPENT}}}, 8, 8, 6000, 34000, false},
    {"slow liar with the right tip, in a block", {.bad = {{S15, .lie = FS_UNSPENT}}, .late = true}, 8, 8, 6000, 36000, false},
    {"slow liar, two honest", {.bad = {{S15, .lie = FS_UNSPENT}, {0}}, .n_bad = 2}, 8, 8, 7000, 34000, false},
    {"decoys", {.bad = {{S15, EL, .lie = FS_DECOYS}}}, 8, 8, 6000, 150000, false},
    {"decoys, in a block", {.bad = {{S15, EL, .lie = FS_DECOYS}}, .late = true}, 8, 8, 6000, 150000, false},
    {"decoys, then the spender", {.bad = {{S15, EL, .lie = FS_DECOYS_SPENT}}}, 8, 8, 6000, 230000, false},
    {"decoys, two honest", {.bad = {{S15, EL, .lie = FS_DECOYS}, {0}}, .n_bad = 2}, 8, 8, 7000, 80000, false},
    {"one output a round", {.bad = {{.lie = FS_ONE_A_ROUND}}}, 8, 8, 6000, 34000, false},
    {"headers silent", {.bad = {{S15, EL, .lie = FS_HEADERS_SILENT}}}, 8, 8, 6000, 0, true},
    {"headers wrong", {.bad = {{S15, EL, .lie = FS_HEADERS_WRONG}}}, 8, 8, 6000, 0, true},
    {"headers wrong, two honest", {.bad = {{S15, EL, .lie = FS_HEADERS_WRONG}, {0}}, .n_bad = 2}, 8, 8, 7000, 150000, true},
    {"three hostile of four",
     {.bad = {{S15, EL, .lie = FS_HEADERS_WRONG}, {S15, EL, .lie = FS_DECOYS}, {S15, EL, .lie = FS_DECOYS_SPENT}}, .n_bad = 3},
     8, 8, 6000, 0, true},
};

/* HH-30: slow and hostile servers beside an honest one, at every size: how long a breach goes unanswered, an output
 * unasked, and a tip untold. */
static void test_hh30_scenes(test_state *T) {
  static const size_t sizes[] = {72, 1, 512, 1024};
  bool some = shorter; /* one size, and one long header chain */
  fs_result r;
  for (size_t i = 0; i < sizeof SCENES / sizeof SCENES[0]; i++) {
    const scene *s = &SCENES[i];
    if (some && s->heavy && s->o.height == 0) continue;
    for (size_t z = 0; z < (s->heavy || some ? 1u : 4u); z++) {
      for (int order = 0; order < 2; order++) {
        fs_opts o = s->o;
        if (z != 0 && order != (int)(i + z) % 2) continue;
        if ((s->heavy || some) && order != (int)i % 2) continue;
        if (z == 2 && i % 2 != 0) continue;
        o.watches = sizes[z];
        o.bad_first = order != 0;
        o.whole = true;
        o.run_ms = (s->heavy ? 6u : z == 0 ? 24u : z == 1 ? 6u : 36u) * (uint64_t)FS_HOUR;
        bound b = {(uint64_t)s->sent * FS_MIN, (uint64_t)s->first * FS_MIN, 8ull * FS_MIN + s->any_each * (uint64_t)o.watches,
                   s->tip_each == 0 ? 0 : 14ull * FS_MIN + s->tip_each * (uint64_t)o.watches};
        if (s->first > 8 && b.any_ms < b.first_ms) b.any_ms = b.first_ms;
        (void)run_one(T, s->name, &o, &b, &r);
      }
    }
  }
}

/* HH-30, the simpler faults: a server that is slow, throttles, refuses, hangs, answers garbage, or hangs and answers in
 * turn, to all questions or to some, in both orders, with a spend in a block and with 64 broadcasts a tip. */
static void test_hh30_one_bad_server(test_state *T) {
  bool some = shorter;
  fs_result r;
  for (int mode = FS_OK; mode <= FS_SLOWEST; mode++) {
    for (int scope = FS_ALL; scope <= FS_TIP; scope++) {
      if (mode == FS_OK && scope != FS_ALL) continue;
      for (int v = some ? mode % 2 : 0; v < (scope == FS_ALL && !some ? 9 : 8); v += some ? 3 : 1) {
        fs_opts o = {.watches = v == 8 ? 1024 : 72, .bad = {{.mode = mode, .scope = scope}}, .bad_first = v & 1,
                     .late = (v & 2) != 0, .resends = v >= 4 ? 64 : 0, .run_ms = 48ull * FS_HOUR};
        bound b = {8 * FS_MIN, 8 * FS_MIN, 8ull * FS_MIN + 7000 * (uint64_t)o.watches, 0};
        bool tips = mode == FS_OK || mode == FS_SLOW || mode == FS_SLOWEST || scope == FS_NOT_TIP;
        if (tips) b.tip_ms = 48ull * FS_HOUR;
        /* the slow one still completes what two servers must agree on, and is given the answer too */
        if (run_one(T, "one bad server", &o, &b, &r) && (mode == FS_OK || mode == FS_SLOW || mode == FS_SLOWEST))
          CHECK(r.synced > 0 && r.bad_posts > 0);
      }
    }
  }
  for (int kind = FS_ELECTRUM; kind <= FS_OWN_NODE; kind++) {
    for (int v = 0; v < 4; v++) {
      fs_opts o = {.watches = v & 2 ? 1024 : 72, .bad = {{.mode = v & 1 ? FS_HANG : FS_REFUSE, .kind = kind}},
                   .run_ms = 48ull * FS_HOUR};
      bound b = {8 * FS_MIN, 8 * FS_MIN, 8ull * FS_MIN + 7000 * (uint64_t)o.watches, 0};
      (void)run_one(T, "a server that is away", &o, &b, &r);
    }
  }
}

/* A hundred blocks at once, and a server that fails one request in 16: headers already read are not read again, so the
 * tip is reached. Nothing is told of the blocks between. */
static void test_catches_up(test_state *T) {
  static const bound b = {8 * FS_MIN, 8 * FS_MIN, 17 * FS_MIN, 60 * FS_MIN};
  fs_result r;
  for (int first = 0; first < 2; first++) {
    fs_opts o = {.watches = 72, .bad = {{.mode = FS_GLITCH}}, .bad_first = first != 0, .burst = 100, .run_ms = 48ull * FS_HOUR};
    if (run_one(T, "catching up", &o, &b, &r)) CHECK(r.caught_up > 0);
  }
}

/* HH-31: a server that agrees the output is spent, and then holds back what the report needs (the tip, or the
 * transaction's bytes): the agreement silences nobody. With fairness on and off. */
static void test_hh31_agrees_and_holds_back(test_state *T) {
  bool some = shorter;
  fs_result r;
  for (int scope = FS_TIP; scope <= FS_BYTES; scope++) {
    for (int mode = FS_429; mode <= FS_SLOWEST; mode++) {
      for (int v = some ? mode % 2 : 0; v < 8; v += some ? 3 : 1) {
        fs_opts o = {.watches = 72, .bad = {{.mode = mode, .scope = scope}}, .bad_first = v & 1, .late = (v & 2) != 0,
                     .plain = (v & 4) != 0, .run_ms = 48ull * FS_HOUR};
        bound b = {8 * FS_MIN, 8 * FS_MIN, 17 * FS_MIN, 0};
        if (o.plain) b.sent_ms = b.first_ms = b.any_ms = 125 * FS_MIN;
        if (scope == FS_BYTES || mode == FS_SLOW || mode == FS_SLOWEST) b.tip_ms = 48ull * FS_HOUR;
        (void)run_one(T, "agrees and holds back", &o, &b, &r);
      }
    }
  }
}

/* A breach both servers saw confirmed, and then no tip any more: it is told again every ten minutes, so that a penalty
 * that left the mempool is sent again. Not while the tip is read. */
static void test_told_again(test_state *T) {
  fs_result r;
  fs_opts o = {.watches = 72, .late = true, .tip_ends = true, .whole = true, .run_ms = 12ull * FS_HOUR};
  fs_run(&o, &r);
  CHECK(r.answered && r.told_again >= 40 && r.told_again <= 60);
  CHECK(r.again_gap_ms >= GZ_CHAINW_ONE_SOURCE_AGAIN_MS - 5 * FS_MIN && r.again_gap_ms <= GZ_CHAINW_ONE_SOURCE_AGAIN_MS + 5 * FS_MIN);
  /* only the slow server shows it: the quick one asked alone in between does not make it news again */
  fs_opts s = {.watches = 1, .bad = {{.mode = FS_SLOW}}, .unseen = true, .whole = true, .run_ms = 6ull * FS_HOUR};
  for (int order = 0; order < 2; order++) {
    s.bad_first = order != 0;
    fs_run(&s, &r);
    CHECK(r.alone >= 5 && r.alone_apart_ms >= GZ_CHAINW_ONE_SOURCE_AGAIN_MS);
  }
}

int main(int argc, char **argv) {
  test_state state = {0, 0, 0}, *T = &state;
  gz_network_allow_regtest(true);
  shorter = getenv("GZ_FAIR_SHORT") != NULL || (argc == 4 && strcmp(argv[3], "short") == 0);
  if (argc >= 3) {
    part = (unsigned)strtoul(argv[1], NULL, 10);
    parts = (unsigned)strtoul(argv[2], NULL, 10);
  }
  if (argc == 2 || argc > 4 || (argc == 4 && !shorter) || part < 1 || part > parts) {
    fprintf(stderr, "usage: chain_test_fair [PART OF [short]]\n");
    return 2;
  }
  if (part == 1) {
    RUN(test_failed_rests);
    RUN(test_slow_is_asked);
    RUN(test_question_ends);
    RUN(test_quorum_kept);
    RUN(test_stops);
    RUN(test_interrupted);
    RUN(test_ask_whom);
    RUN(test_broadcast_owed);
    RUN(test_broadcast_refused);
    RUN(test_broadcast_slow);
    RUN(test_broadcast_many);
    RUN(test_long_question);
    RUN(test_evidence_goes_round);
    RUN(test_tip_waits_for_rest);
    RUN(test_worker);
    RUN(test_told_again);
  }
  RUN(test_catches_up);
  if (shorter && T->failed != 0) return 1; /* a mutant is caught: the long part is not needed */
  RUN(test_hh30_scenes);
  RUN(test_hh30_one_bad_server);
  RUN(test_hh31_agrees_and_holds_back);
  for (size_t i = 0; i < 4; i++)
    printf("worst with %zu watches: breach %.1f, channel output %.1f, any output %.1f min\n", worst[i].watches,
           (double)worst[i].sent / FS_MIN, (double)worst[i].first / FS_MIN, (double)worst[i].any / FS_MIN);
  printf("part %u of %u: %u of %u cases\n", part, parts, n_cases, n_seen_cases);
  TEST_MAIN_END("chain_fair");
}

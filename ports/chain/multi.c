/*
 * The comparing backend. The rules are stated in chain_multi.h and argued in
 * docs/notes/chain-port.md; this file implements exactly those.
 */
#include "gazpacho/chain_multi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { NET_UNCHECKED = 0, NET_RIGHT = 1, NET_WRONG = 2 };

struct multi;

/* One server while fairness is on (gz_multi_set_fair). */
typedef struct server {
  struct multi *m; /* for go_on, which is given the server alone */
  size_t i;
  uint32_t fails;  /* questions in a row that failed */
  uint64_t until;  /* it failed, and is not asked before this */
  bool not_quick;  /* it was slow in its last question: not asked aside before a joint one ended in time */
  /* the question it is being asked, its own pace and the stops not counted */
  uint64_t mark;    /* its own time began here */
  uint64_t spent;   /* so far */
  uint64_t charged; /* of that, counted as waste */
  bool over;        /* one request of it took longer than GZ_MULTI_SLOW_MS */
  bool sent;        /* it has made a request: one answered from what the backend keeps says nothing of the server */
} server;

typedef struct multi {
  gz_multi_config cfg;
  size_t n;
  gz_chain servers[GZ_MULTI_MAX_SERVERS];
  size_t op[GZ_MULTI_MAX_SERVERS]; /* operator number of each server */
  size_t n_ops;
  char op_name[GZ_MULTI_MAX_SERVERS][GZ_OPERATOR_MAX];
  int net[GZ_MULTI_MAX_SERVERS];
  gz_chain_output *scratch; /* n * cfg.max_outputs entries */
  uint8_t *txbuf;           /* 2 * GZ_TX_CONSENSUS_MAX_BYTES, for a lone spender's checks; made on first use */
  gz_multi_report report;
  /* the period of lag now running, if any: since when it has been seen */
  bool lag_running;
  uint64_t lag_since_ms;
  bool fair;
  void (*stop)(void *ctx); /* gz_multi_set_stop */
  bool (*cut)(void *ctx);
  void *stop_ctx;
  bool in_stop;
  uint32_t busy;    /* the servers in the middle of a question */
  uint32_t out;     /* the servers left out of this question: they rest, or failed in it */
  bool ask_all;     /* gz_multi_ask_all: rests are passed over */
  bool ask_quick;   /* gz_multi_ask_quick: only those are asked */
  uint64_t waste;   /* gz_multi_waste_ms */
  server at[GZ_MULTI_MAX_SERVERS];
  uint8_t *stop_txbuf;     /* as txbuf, for a question asked in a stop */
  gz_multi_report kept;    /* the report of the question a stop interrupts */
} multi;

static uint64_t clock_ms(const multi *m) { return m->cfg.now_ms(m->cfg.clock_ctx); }

static uint64_t paced_ms(const gz_chain *c) { return c->ops->paced_ms != NULL ? c->ops->paced_ms(c->ctx) : 0; }

/* The server's own time: the clock, less what its pace took. */
static uint64_t own_ms(const multi *m, size_t i) { return clock_ms(m) - paced_ms(&m->servers[i]); }

/* Counts the time since the last request of server i's question began. All of
 * a question that takes longer than GZ_MULTI_SLOW_MS is waste. */
static void account(multi *m, size_t i) {
  server *q = &m->at[i];
  uint64_t now = own_ms(m, i), took = now - q->mark;
  q->mark = now;
  q->spent += took;
  if (took > GZ_MULTI_SLOW_MS) q->over = true;
  if (q->spent > GZ_MULTI_SLOW_MS) {
    m->waste += q->spent - q->charged;
    if (m->waste > (uint64_t)m->n * GZ_MULTI_QUESTION_MS) m->waste = (uint64_t)m->n * GZ_MULTI_QUESTION_MS;
    q->charged = q->spent;
  }
}

static void make_stop(multi *m) {
  if (!m->fair || m->stop == NULL || m->in_stop) return;
  uint32_t out = m->out;
  bool all = m->ask_all;
  m->kept = m->report;
  m->in_stop = true;
  m->ask_all = false;
  m->stop(m->stop_ctx);
  m->ask_all = all;
  m->in_stop = false;
  m->report = m->kept;
  m->out = out;
}

/* gz_chain_turns.go_on: before each request of server i's question. */
static bool go_on(void *ctx) {
  server *q = ctx;
  multi *m = q->m;
  account(m, q->i);
  if (q->spent >= (m->in_stop ? GZ_MULTI_ASIDE_MS : GZ_MULTI_QUESTION_MS)) return false;
  make_stop(m);
  q->mark = own_ms(m, q->i);
  q->sent = true;
  return true;
}

/* How the servers are asked from now on: `most_ms` for one request, 0 for each backend's own limit. */
static void by_turns(multi *m, uint32_t most_ms) {
  for (size_t i = 0; i < m->n; i++) {
    gz_chain_turns t = {go_on, &m->at[i], most_ms};
    if (m->servers[i].ops->by_turns != NULL) m->servers[i].ops->by_turns(m->servers[i].ctx, m->fair ? &t : NULL);
  }
}

/* Around every question to one server: how long it took and whether it failed. */
static void ask_begin(multi *m, size_t i) {
  server *q = &m->at[i];
  m->busy |= 1u << i;
  q->mark = own_ms(m, i);
  q->spent = q->charged = 0;
  q->over = q->sent = false;
}

static gz_chain_result ask_end(multi *m, size_t i, gz_chain_result r) {
  server *q = &m->at[i];
  if (!m->fair) {
    m->busy = 0;
    return r;
  }
  account(m, i);
  m->busy &= ~(1u << i);
  if (m->cut != NULL && m->cut(m->stop_ctx)) return r; /* cut short by the caller: no server's doing */
  if (r != GZ_CHAIN_UNREACHABLE) {
    q->fails = 0;
    if (q->sent) q->not_quick = q->over || (m->in_stop && q->not_quick);
    return r;
  }
  m->out |= 1u << i;
  if (q->spent > GZ_MULTI_SLOW_MS) q->not_quick = true;
  if (m->in_stop && q->spent > GZ_MULTI_SLOW_MS) return r; /* left for its slowness: it did not fail */
  uint64_t wait = (uint64_t)GZ_MULTI_REST_FIRST_MS << (q->fails < 8 ? q->fails : 8);
  /* half as long as it took, at least: one that hangs and answers in turn starts its count again each time */
  if (wait < q->spent / 2) wait = q->spent / 2;
  if (wait > GZ_MULTI_REST_FAILED_MAX_MS) wait = GZ_MULTI_REST_FAILED_MAX_MS;
  if (q->fails < 8) q->fails++;
  q->until = clock_ms(m) + wait;
  return r;
}
#define ASK(m, i, call) (ask_begin((m), (i)), ask_end((m), (i), (call)))

/* It may be asked aside: it is there, and was quick when it was last asked. */
static bool quick(const multi *m, size_t i) {
  return (m->busy & 1u << i) == 0 && !m->at[i].not_quick && m->at[i].until <= clock_ms(m) && m->net[i] != NET_WRONG;
}

static bool usable(gz_chain_result r) { return r == GZ_CHAIN_OK || r == GZ_CHAIN_NOT_FOUND; }
static bool hash_eq(const uint8_t *a, const uint8_t *b) { return memcmp(a, b, GZ_HASH_LEN) == 0; }

static void begin(multi *m, gz_chain_call call) {
  memset(&m->report, 0, sizeof m->report);
  m->report.call = call;
  m->report.server_count = m->n;
  m->report.operator_count = m->n_ops;
  m->report.verdict = GZ_CHAIN_NO_QUORUM;
  memcpy(m->report.operators, m->op_name, sizeof m->report.operators);
  /* which servers rest is settled here: one whose rest ends in the middle of
   * a question waits for the next, so that this one stays without it */
  m->out = 0;
  for (size_t i = 0; m->fair && i < m->n; i++)
    if (m->at[i].until > clock_ms(m)) m->out |= 1u << i;
}

static gz_chain_result finish(multi *m, gz_chain_result verdict) {
  m->report.verdict = verdict;
  return verdict;
}

/*
 * A server takes part only once its block 0 is the configured network's
 * genesis block. The check is made on first use and remembered when it gives
 * a definite result. Returns true if server i may be asked; otherwise stores
 * why not in its answer.
 */
static bool ready(multi *m, size_t i) {
  uint32_t bit = 1u << i;
  if (m->fair && m->net[i] != NET_WRONG &&
      ((m->busy & bit) != 0 || (!m->ask_all && (m->out & bit) != 0) || (m->ask_quick && !quick(m, i)))) {
    /* it rests, or failed in this question; or it is in the middle of another, or not quick, and this is a stop */
    m->report.answers[i].result = GZ_CHAIN_UNREACHABLE;
    m->report.skipped |= bit;
    return false;
  }
  if (m->net[i] == NET_RIGHT) return true;
  if (m->net[i] == NET_UNCHECKED) {
    gz_chain_result r = ASK(m, i, gz_chain_check_network(&m->servers[i], m->cfg.network));
    if (r == GZ_CHAIN_OK) {
      m->net[i] = NET_RIGHT;
      return true;
    }
    if (r == GZ_CHAIN_WRONG_NETWORK) {
      m->net[i] = NET_WRONG;
    } else {
      m->report.answers[i].result = r; /* could not be asked: try again next call */
      return false;
    }
  }
  m->report.answers[i].result = GZ_CHAIN_WRONG_NETWORK;
  return false;
}

/* Number of distinct operators among the servers marked in `in`. */
static size_t operators_among(const multi *m, const bool *in) {
  bool seen[GZ_MULTI_MAX_SERVERS] = {false};
  size_t count = 0;
  for (size_t i = 0; i < m->n; i++) {
    if (in[i] && !seen[m->op[i]]) {
      seen[m->op[i]] = true;
      count++;
    }
  }
  return count;
}

/* Server i answered "unreachable" or "needs another source" (chain_multi.h). */
static bool absent(const multi *m, size_t i) {
  gz_chain_result r = m->report.answers[i].result;
  return r == GZ_CHAIN_UNREACHABLE || r == GZ_CHAIN_NEEDS_OTHER_SOURCE;
}

/* What the usable replies of a call claim: something there, or something not there. */
enum { CLAIM_INCLUSION = 1, CLAIM_ABSENCE = 2 };

/*
 * Whether the usable replies marked in `in` come from enough operators: the
 * quorum; or, when every operator that did not answer is absent, the
 * person's acceptance of one source, or (an inclusion only) servers that may
 * be believed alone for it. Never lowered by itself (D-chainwire-3, fix round
 * 1). Sets the report's quorum_lowered, proved_alone or waiting.
 */
static bool quorum_met(multi *m, const bool *in, int claim) {
  bool answering[GZ_MULTI_MAX_SERVERS] = {false};
  size_t have = operators_among(m, in);
  uint32_t answered = 0, gone = 0;
  for (size_t i = 0; i < m->n; i++)
    if (in[i]) answered |= 1u << i;
  if (have >= m->cfg.quorum) {
    if (m->cfg.answered != NULL) m->cfg.answered(m->cfg.accept_ctx, answered);
    return true;
  }
  if (have == 0) return false;
  for (size_t i = 0; i < m->n; i++)
    if (in[i]) answering[m->op[i]] = true;
  for (size_t i = 0; i < m->n; i++) {
    if (in[i]) continue;
    if (!answering[m->op[i]] && !absent(m, i)) return false; /* it answered otherwise: no quorum */
    if (absent(m, i)) gone |= 1u << i;
  }
  /* exactly which servers answered and which were absent: an acceptance holds for its own case only */
  if (m->cfg.accepted != NULL && m->cfg.accepted(m->cfg.accept_ctx, answered, gone)) {
    m->report.quorum_lowered = true;
    return true;
  }
  if (claim == CLAIM_INCLUSION) {
    bool all = true;
    for (size_t i = 0; i < m->n; i++)
      if (in[i] && m->cfg.alone[i] != GZ_MULTI_ALONE_INCLUSION) all = false;
    if (all) {
      m->report.proved_alone = true;
      return true;
    }
  }
  m->report.waiting = true;
  return false;
}

/*
 * What to return when too few operators gave a usable reply. If every server
 * failed the same way, say how (all unreachable, all too large); otherwise
 * there is simply no quorum. Neither is an answer.
 */
static gz_chain_result no_quorum(const multi *m) {
  gz_chain_result first = m->report.answers[0].result;
  /* the others absent, nobody's word enough: waiting. "Needs another source" when an absent server said so (a
   * pruned node: the other watches may still be answered); no quorum when they are only unreachable, as ever */
  if (m->report.waiting) {
    for (size_t i = 0; i < m->n; i++)
      if (m->report.answers[i].result == GZ_CHAIN_NEEDS_OTHER_SOURCE) return GZ_CHAIN_NEEDS_OTHER_SOURCE;
    return GZ_CHAIN_NO_QUORUM;
  }
  if (usable(first)) return GZ_CHAIN_NO_QUORUM;
  for (size_t i = 1; i < m->n; i++) {
    if (m->report.answers[i].result != first) return GZ_CHAIN_NO_QUORUM;
  }
  return first;
}

/* ---- lag ------------------------------------------------------------------
 * A difference is lag only if it has the shape of servers behind one another
 * (chain_multi.h, "Verdicts"), within GZ_MULTI_LAG_MAX_BLOCKS and
 * GZ_MULTI_LAG_MAX_MS. Everything else is disagreement. */

/* Every server was seen at one height: nobody is behind, any lag is over. */
static void lag_over(multi *m) { m->lag_running = false; }

/* Lag of the right shape has been seen now. True while the period it
 * belongs to is not older than GZ_MULTI_LAG_MAX_MS. */
static bool lag_still_allowed(multi *m) {
  uint64_t now = m->cfg.now_ms(m->cfg.clock_ctx);
  if (!m->lag_running) {
    m->lag_running = true;
    m->lag_since_ms = now;
  }
  /* a clock that went backwards gives a huge difference: disagreement */
  return now - m->lag_since_ms <= GZ_MULTI_LAG_MAX_MS;
}

/*
 * Reads the tip of every server marked in `in` into tips[]. True only if
 * they differ, by no more than tip_slack, and lie on one chain (every higher
 * server has the lowest tip at that height). Costs a few requests; called
 * only after a mismatch.
 */
static bool tips_show_lag(multi *m, const bool *in, gz_chain_tip *tips) {
  size_t low = m->n;
  uint32_t high = 0;
  for (size_t i = 0; i < m->n; i++) {
    if (!in[i]) continue;
    if (ASK(m, i, gz_chain_tip_get(&m->servers[i], &tips[i])) != GZ_CHAIN_OK) return false;
    if (low == m->n || tips[i].height < tips[low].height) low = i;
    if (tips[i].height > high) high = tips[i].height;
  }
  if (low == m->n) return false;
  if (high == tips[low].height) { /* nobody is behind */
    lag_over(m);
    return false;
  }
  if (high - tips[low].height > m->cfg.tip_slack) return false;
  for (size_t i = 0; i < m->n; i++) {
    uint8_t at_low[GZ_HASH_LEN];
    if (!in[i] || i == low) continue;
    if (tips[i].height == tips[low].height) {
      if (!hash_eq(tips[i].hash, tips[low].hash)) return false;
    } else if (ASK(m, i, gz_chain_block_hash(&m->servers[i], tips[low].height, at_low)) != GZ_CHAIN_OK ||
               !hash_eq(at_low, tips[low].hash)) {
      return false;
    }
  }
  return true;
}

/*
 * One disputed item at `height`: the servers marked in `has` hold it, the
 * others marked in `in` do not. Lag only if it lies above the tip of every
 * server lacking it and not above the tip of any server holding it. A
 * height of 0 means the item has none (an unconfirmed transaction): never
 * lag.
 */
static bool lagging(multi *m, const bool *in, const bool *has, uint32_t height) {
  gz_chain_tip tips[GZ_MULTI_MAX_SERVERS];
  if (height == 0 || !tips_show_lag(m, in, tips)) return false;
  for (size_t i = 0; i < m->n; i++) {
    if (!in[i]) continue;
    if (has[i] ? tips[i].height < height : tips[i].height >= height) return false;
  }
  return lag_still_allowed(m);
}

typedef bool (*same_fn)(const gz_multi_answer *a, const gz_multi_answer *b);
/* The height of the item an answer is about; NULL: the height asked for. */
typedef uint32_t (*height_fn)(const gz_multi_answer *a);

/*
 * The general rule for calls whose answer is one confirmed fact: every
 * usable reply must equal every other, and they must come from a quorum of
 * operators. `height` is the height of the item asked about, or 0 if it
 * must be read from the answer with `height_of`. On success *which is the
 * index of one server holding the common answer and the result is OK or
 * NOT_FOUND.
 */
static gz_chain_result compare_all(multi *m, same_fn same, uint32_t height, height_fn height_of,
                                   size_t *which) {
  bool in[GZ_MULTI_MAX_SERVERS] = {false}, has[GZ_MULTI_MAX_SERVERS] = {false};
  size_t first_ok = m->n, first_missing = m->n;
  for (size_t i = 0; i < m->n; i++) {
    const gz_multi_answer *a = &m->report.answers[i];
    if (!usable(a->result)) continue;
    in[i] = true;
    if (a->result == GZ_CHAIN_NOT_FOUND) {
      if (first_missing == m->n) first_missing = i;
      continue;
    }
    has[i] = true;
    if (first_ok == m->n) {
      first_ok = i;
    } else if (!same(&m->report.answers[first_ok], a)) {
      return GZ_CHAIN_DISAGREE; /* two different positive answers */
    }
  }
  if (first_ok != m->n && first_missing != m->n) {
    /* one has it, another does not: a block or transaction still on its way
     * to one of them, or a server hiding it */
    if (height_of != NULL) height = height_of(&m->report.answers[first_ok]);
    return lagging(m, in, has, height) ? GZ_CHAIN_LAG : GZ_CHAIN_DISAGREE;
  }
  if (!quorum_met(m, in, first_ok != m->n ? CLAIM_INCLUSION : CLAIM_ABSENCE)) return no_quorum(m);
  *which = first_ok != m->n ? first_ok : first_missing;
  return m->report.answers[*which].result;
}

/* ---- tip ---------------------------------------------------------------- */

static gz_chain_result multi_tip(void *ctx, gz_chain_tip *out) {
  multi *m = ctx;
  gz_multi_answer *a = m->report.answers;
  bool in[GZ_MULTI_MAX_SERVERS] = {false};
  size_t lowest = m->n;
  begin(m, GZ_CALL_TIP);
  for (size_t i = 0; i < m->n; i++) {
    if (!ready(m, i)) continue;
    a[i].result = ASK(m, i, gz_chain_tip_get(&m->servers[i], &a[i].u.tip));
    if (a[i].result != GZ_CHAIN_OK) continue;
    in[i] = true;
    if (lowest == m->n || a[i].u.tip.height < a[lowest].u.tip.height) lowest = i;
  }
  if (!quorum_met(m, in, CLAIM_INCLUSION)) return finish(m, no_quorum(m));

  const gz_chain_tip *low = &a[lowest].u.tip;
  bool all_level = true;
  for (size_t i = 0; i < m->n; i++) {
    if (!in[i] || i == lowest) continue;
    const gz_chain_tip *t = &a[i].u.tip;
    if (t->height == low->height) {
      if (!hash_eq(t->hash, low->hash)) return finish(m, GZ_CHAIN_DISAGREE);
      continue;
    }
    all_level = false;
    if (t->height - low->height > m->cfg.tip_slack) return finish(m, GZ_CHAIN_DISAGREE);
    /* This server is ahead by an allowed amount. It must have the lower
     * server's tip in its own chain. */
    uint8_t at_low[GZ_HASH_LEN];
    gz_chain_result r = ASK(m, i, gz_chain_block_hash(&m->servers[i], low->height, at_low));
    if (r == GZ_CHAIN_OK) {
      if (!hash_eq(at_low, low->hash)) return finish(m, GZ_CHAIN_DISAGREE);
    } else if (r == GZ_CHAIN_NOT_FOUND) {
      return finish(m, GZ_CHAIN_DISAGREE); /* ahead, yet no block at the lower height */
    } else {
      in[i] = false; /* could not be compared: counts as no reply */
    }
  }
  if (!quorum_met(m, in, CLAIM_INCLUSION))
    return finish(m, m->report.waiting ? no_quorum(m) : GZ_CHAIN_NO_QUORUM);
  if (all_level) lag_over(m); /* every server at one tip: nobody is behind */
  *out = *low;
  return finish(m, GZ_CHAIN_OK);
}

/* ---- block hash, header, summary ----------------------------------------- */

static bool same_block_hash(const gz_multi_answer *a, const gz_multi_answer *b) {
  return hash_eq(a->u.block_hash, b->u.block_hash);
}

static gz_chain_result multi_block_hash(void *ctx, uint32_t height, uint8_t out[GZ_HASH_LEN]) {
  multi *m = ctx;
  size_t which = 0;
  begin(m, GZ_CALL_BLOCK_HASH);
  for (size_t i = 0; i < m->n; i++) {
    if (!ready(m, i)) continue;
    m->report.answers[i].result =
        ASK(m, i, gz_chain_block_hash(&m->servers[i], height, m->report.answers[i].u.block_hash));
  }
  gz_chain_result v = compare_all(m, same_block_hash, height, NULL, &which);
  if (v == GZ_CHAIN_OK) memcpy(out, m->report.answers[which].u.block_hash, GZ_HASH_LEN);
  return finish(m, v);
}

static bool same_header(const gz_multi_answer *a, const gz_multi_answer *b) {
  return memcmp(a->u.header, b->u.header, GZ_HEADER_LEN) == 0;
}

static gz_chain_result multi_block_header(void *ctx, uint32_t height, uint8_t out[GZ_HEADER_LEN]) {
  multi *m = ctx;
  size_t which = 0;
  begin(m, GZ_CALL_BLOCK_HEADER);
  for (size_t i = 0; i < m->n; i++) {
    if (!ready(m, i)) continue;
    m->report.answers[i].result =
        ASK(m, i, gz_chain_block_header(&m->servers[i], height, m->report.answers[i].u.header));
  }
  gz_chain_result v = compare_all(m, same_header, height, NULL, &which);
  if (v == GZ_CHAIN_OK) memcpy(out, m->report.answers[which].u.header, GZ_HEADER_LEN);
  return finish(m, v);
}

static bool same_summary(const gz_multi_answer *a, const gz_multi_answer *b) {
  const gz_block_summary *x = &a->u.summary, *y = &b->u.summary;
  return hash_eq(x->hash, y->hash) && x->tx_count == y->tx_count &&
         hash_eq(x->coinbase_txid, y->coinbase_txid);
}

static gz_chain_result multi_block_summary(void *ctx, uint32_t height, gz_block_summary *out) {
  multi *m = ctx;
  size_t which = 0;
  begin(m, GZ_CALL_BLOCK_SUMMARY);
  for (size_t i = 0; i < m->n; i++) {
    if (!ready(m, i)) continue;
    m->report.answers[i].result =
        ASK(m, i, gz_chain_block_summary(&m->servers[i], height, &m->report.answers[i].u.summary));
  }
  gz_chain_result v = compare_all(m, same_summary, height, NULL, &which);
  if (v == GZ_CHAIN_OK) *out = m->report.answers[which].u.summary;
  return finish(m, v);
}

/* ---- transaction status -------------------------------------------------- */

static bool same_confirmation(const gz_tx_status *x, const gz_tx_status *y) {
  return x->height == y->height && hash_eq(x->block_hash, y->block_hash);
}

static gz_chain_result multi_tx_status(void *ctx, const uint8_t txid[GZ_HASH_LEN],
                                       gz_tx_status *out) {
  multi *m = ctx;
  gz_multi_answer *a = m->report.answers;
  bool in[GZ_MULTI_MAX_SERVERS] = {false};
  size_t n_ok = 0, n_confirmed = 0, n_mempool = 0, first_confirmed = m->n;
  bool conflict = false;
  begin(m, GZ_CALL_TX_STATUS);
  for (size_t i = 0; i < m->n; i++) {
    if (!ready(m, i)) continue;
    a[i].result = ASK(m, i, gz_chain_tx_status(&m->servers[i], txid, &a[i].u.tx_status));
    if (a[i].result != GZ_CHAIN_OK) continue;
    in[i] = true;
    n_ok++;
    if (a[i].u.tx_status.state == GZ_TX_CONFIRMED) {
      n_confirmed++;
      if (first_confirmed == m->n) {
        first_confirmed = i;
      } else if (!same_confirmation(&a[first_confirmed].u.tx_status, &a[i].u.tx_status)) {
        conflict = true; /* confirmed in two different places */
      }
    } else if (a[i].u.tx_status.state == GZ_TX_MEMPOOL) {
      n_mempool++;
    }
  }
  if (conflict) return finish(m, GZ_CHAIN_DISAGREE);
  /* only "confirmed, the same, everywhere it answered" is an inclusion; unconfirmed or unknown is an absence */
  if (!quorum_met(m, in, n_confirmed != 0 && n_confirmed == n_ok ? CLAIM_INCLUSION : CLAIM_ABSENCE))
    return finish(m, no_quorum(m));

  if (n_confirmed == 0) {
    /* nothing confirmed anywhere: that much is agreed */
    memset(out, 0, sizeof *out);
    if (n_mempool == n_ok) {
      out->state = GZ_TX_MEMPOOL;
    } else {
      out->state = GZ_TX_UNKNOWN;
      if (n_mempool != 0) {
        out->unconfirmed_differs = true;
        m->report.unconfirmed_differs = true;
      }
    }
    return finish(m, GZ_CHAIN_OK);
  }
  if (n_confirmed != n_ok) {
    /* confirmed on some, not on others: lag only if the block it is in is
     * above the tip of every server that does not have it confirmed */
    bool has[GZ_MULTI_MAX_SERVERS] = {false};
    for (size_t i = 0; i < m->n; i++)
      has[i] = in[i] && a[i].u.tx_status.state == GZ_TX_CONFIRMED;
    uint32_t height = a[first_confirmed].u.tx_status.height;
    return finish(m, lagging(m, in, has, height) ? GZ_CHAIN_LAG : GZ_CHAIN_DISAGREE);
  }
  *out = a[first_confirmed].u.tx_status;
  /* the claimed count from the lowest tip any server reported */
  for (size_t i = 0; i < m->n; i++) {
    if (in[i] && a[i].u.tx_status.claimed_confirmations < out->claimed_confirmations) {
      out->claimed_confirmations = a[i].u.tx_status.claimed_confirmations;
      out->tip_height = a[i].u.tx_status.tip_height;
    }
  }
  return finish(m, GZ_CHAIN_OK);
}

/* ---- outputs paying a script --------------------------------------------- */

static bool output_eq(const gz_chain_output *x, const gz_chain_output *y) {
  return hash_eq(x->txid, y->txid) && x->vout == y->vout && x->value == y->value &&
         x->confirmed == y->confirmed && x->height == y->height &&
         hash_eq(x->block_hash, y->block_hash);
}

static int output_cmp(const void *a, const void *b) {
  const gz_chain_output *x = a, *y = b;
  int c = memcmp(x->txid, y->txid, GZ_HASH_LEN);
  if (c != 0) return c;
  if (x->vout != y->vout) return x->vout < y->vout ? -1 : 1;
  return 0;
}

/* True if the confirmed entries of two sorted lists are the same, in full. */
static bool same_confirmed_outputs(const gz_chain_output *x, size_t nx, const gz_chain_output *y,
                                   size_t ny) {
  size_t i = 0, j = 0;
  for (;;) {
    while (i < nx && !x[i].confirmed) i++;
    while (j < ny && !y[j].confirmed) j++;
    if (i == nx || j == ny) return i == nx && j == ny;
    if (!output_eq(&x[i], &y[j])) return false;
    i++;
    j++;
  }
}

static bool list_has(const gz_chain_output *list, size_t n, const gz_chain_output *want) {
  for (size_t i = 0; i < n; i++) {
    if (output_eq(&list[i], want)) return true;
  }
  return false;
}

/* The entry for the same outpoint as `o`, whatever its details, or NULL. */
static const gz_chain_output *list_find_outpoint(const gz_chain_output *list, size_t n,
                                                 const gz_chain_output *o) {
  for (size_t i = 0; i < n; i++) {
    if (output_cmp(&list[i], o) == 0) return &list[i];
  }
  return NULL;
}

/*
 * Lag for output lists: every confirmed output that one server lists and
 * another does not list as confirmed must be explained by the other being
 * behind or ahead. Either it is new (confirmed above the tip of the server
 * lacking it), or it is gone (the server lacking it shows it spent, by a
 * confirmed transaction in a block above the tip of the server listing it).
 * The same outpoint listed confirmed by both with different details is a
 * contradiction, never lag.
 */
static bool outputs_lagging(multi *m, const bool *in) {
  gz_chain_tip tips[GZ_MULTI_MAX_SERVERS];
  const gz_multi_answer *a = m->report.answers;
  if (!tips_show_lag(m, in, tips)) return false;
  for (size_t i = 0; i < m->n; i++) {
    if (!in[i]) continue;
    for (size_t k = 0; k < a[i].u.outputs.count; k++) {
      const gz_chain_output *o = &a[i].u.outputs.items[k];
      if (!o->confirmed) continue;
      for (size_t j = 0; j < m->n; j++) {
        if (!in[j] || j == i) continue;
        const gz_chain_output *p = list_find_outpoint(a[j].u.outputs.items, a[j].u.outputs.count, o);
        if (p != NULL && p->confirmed) {
          if (!output_eq(p, o)) return false;
          continue;
        }
        if (o->height > tips[j].height && o->height <= tips[i].height) continue; /* new */
        gz_outspend sp;
        if (ASK(m, j, gz_chain_outspend(&m->servers[j], o->txid, o->vout, &sp)) != GZ_CHAIN_OK) return false;
        if (sp.spent && sp.confirmed && sp.height > tips[i].height && sp.height <= tips[j].height)
          continue; /* spent in a block the lister has not seen yet */
        return false;
      }
    }
  }
  return lag_still_allowed(m);
}

static gz_chain_result multi_script_outputs(void *ctx, const uint8_t *script, size_t script_len,
                                            gz_chain_output *out, size_t cap, size_t *count,
                                            bool *unconfirmed_differs) {
  multi *m = ctx;
  gz_multi_answer *a = m->report.answers;
  bool in[GZ_MULTI_MAX_SERVERS] = {false};
  size_t first = m->n;
  begin(m, GZ_CALL_SCRIPT_OUTPUTS);
  if (cap > m->cfg.max_outputs) cap = m->cfg.max_outputs;
  for (size_t i = 0; i < m->n; i++) {
    gz_chain_output *mine = m->scratch + i * m->cfg.max_outputs;
    size_t got = 0;
    a[i].u.outputs.items = mine;
    if (!ready(m, i)) continue;
    a[i].result = ASK(m, i, gz_chain_script_outputs(&m->servers[i], script, script_len, mine, cap, &got, NULL));
    if (a[i].result == GZ_CHAIN_OK && got > cap) a[i].result = GZ_CHAIN_MALFORMED;
    if (a[i].result != GZ_CHAIN_OK) continue;
    qsort(mine, got, sizeof *mine, output_cmp); /* do not rely on the backend's order */
    for (size_t k = 1; k < got && a[i].result == GZ_CHAIN_OK; k++) {
      if (output_cmp(&mine[k - 1], &mine[k]) == 0) a[i].result = GZ_CHAIN_MALFORMED; /* listed twice */
    }
    if (a[i].result != GZ_CHAIN_OK) continue;
    a[i].u.outputs.count = got;
    in[i] = true;
    if (first == m->n) first = i;
  }
  /* a list says nothing is missing from it: an absence */
  if (!quorum_met(m, in, CLAIM_ABSENCE)) return finish(m, no_quorum(m));

  /* the confirmed outputs must be the same everywhere */
  for (size_t i = 0; i < m->n; i++) {
    if (!in[i] || i == first) continue;
    if (!same_confirmed_outputs(a[first].u.outputs.items, a[first].u.outputs.count,
                                a[i].u.outputs.items, a[i].u.outputs.count))
      return finish(m, outputs_lagging(m, in) ? GZ_CHAIN_LAG : GZ_CHAIN_DISAGREE);
  }
  /* answer: the confirmed outputs, plus the unconfirmed ones all servers list */
  size_t kept = 0;
  for (size_t k = 0; k < a[first].u.outputs.count; k++) {
    const gz_chain_output *o = &a[first].u.outputs.items[k];
    bool everywhere = true;
    if (!o->confirmed) {
      for (size_t i = 0; i < m->n && everywhere; i++) {
        if (in[i] && i != first && !list_has(a[i].u.outputs.items, a[i].u.outputs.count, o))
          everywhere = false;
      }
    }
    if (everywhere) out[kept++] = *o;
  }
  /* The answer is part of every server's list (the confirmed outputs are
   * the same everywhere; an unconfirmed one is kept only if all list it),
   * and no list names an outpoint twice. So a server's list is exactly the
   * answer if and only if it is as long: anything else differs. */
  bool differs = false;
  for (size_t i = 0; i < m->n; i++) {
    if (in[i] && a[i].u.outputs.count != kept) differs = true;
  }
  *count = kept;
  *unconfirmed_differs = differs;
  m->report.unconfirmed_differs = differs;
  return finish(m, GZ_CHAIN_OK);
}

/* ---- script history -------------------------------------------------------
 * The confirmed count must be the same on every server: a difference is lag
 * only when the tips show a server behind, else disagreement. The mempool
 * count is the highest any server gives (more "used" is the safe side). */
static gz_chain_result multi_script_history(void *ctx, const uint8_t *script, size_t script_len,
                                            gz_script_history *out) {
  multi *m = ctx;
  gz_multi_answer *a = m->report.answers;
  bool in[GZ_MULTI_MAX_SERVERS] = {false};
  size_t first = m->n;
  uint64_t mem = 0;
  begin(m, GZ_CALL_SCRIPT_HISTORY);
  for (size_t i = 0; i < m->n; i++) {
    if (!ready(m, i)) continue;
    a[i].result = ASK(m, i, gz_chain_script_history(&m->servers[i], script, script_len, &a[i].u.history));
    if (a[i].result != GZ_CHAIN_OK) continue;
    in[i] = true;
    if (first == m->n) first = i;
  }
  if (!quorum_met(m, in, CLAIM_ABSENCE)) return finish(m, no_quorum(m));
  for (size_t i = 0; i < m->n; i++) {
    if (!in[i]) continue;
    if (a[i].u.history.confirmed_txs != a[first].u.history.confirmed_txs) {
      gz_chain_tip tips[GZ_MULTI_MAX_SERVERS];
      return finish(m, tips_show_lag(m, in, tips) && lag_still_allowed(m) ? GZ_CHAIN_LAG : GZ_CHAIN_DISAGREE);
    }
    if (a[i].u.history.mempool_txs > mem) mem = a[i].u.history.mempool_txs;
  }
  out->confirmed_txs = a[first].u.history.confirmed_txs;
  out->mempool_txs = mem;
  return finish(m, GZ_CHAIN_OK);
}

/* ---- outspend ------------------------------------------------------------ */

static bool same_spender(const gz_outspend *x, const gz_outspend *y) {
  return hash_eq(x->spender_txid, y->spender_txid) && x->spender_vin == y->spender_vin;
}

static bool same_confirmed_spend(const gz_outspend *x, const gz_outspend *y) {
  return same_spender(x, y) && x->height == y->height && hash_eq(x->block_hash, y->block_hash);
}

static gz_chain_result outspend_compare(multi *m, const uint8_t txid[GZ_HASH_LEN], uint32_t vout,
                                        gz_outspend *out);
static void seen_spender(multi *m, const uint8_t txid[GZ_HASH_LEN], uint32_t vout, gz_outspend *out);
static multi *multi_of(const gz_chain *c);

/* A settled "spent" answer: agreed by a quorum (or the person's acceptance, or an own node's proof). Anything
 * else, whatever its verdict, may still carry a lone server's checked spender (D-chainwire-17). */
static gz_chain_result multi_outspend(void *ctx, const uint8_t txid[GZ_HASH_LEN], uint32_t vout,
                                      gz_outspend *out) {
  multi *m = ctx;
  gz_chain_result v = outspend_compare(m, txid, vout, out);
  if (v == GZ_CHAIN_OK && out->spent) return v;
  /* the checks ask single servers directly: the comparing report stays this call's */
  seen_spender(m, txid, vout, out);
  return v;
}

gz_chain_result gz_multi_outspend_evidence(const gz_chain *c, const uint8_t txid[GZ_HASH_LEN], uint32_t vout,
                                           gz_outspend *out) {
  multi *m = multi_of(c);
  if (m == NULL) return gz_chain_outspend(c, txid, vout, out);
  memset(out, 0, sizeof *out);
  gz_chain_result v = outspend_compare(m, txid, vout, out);
  seen_spender(m, txid, vout, out);
  return v;
}

static gz_chain_result outspend_compare(multi *m, const uint8_t txid[GZ_HASH_LEN], uint32_t vout,
                                        gz_outspend *out) {
  gz_multi_answer *a = m->report.answers;
  bool in[GZ_MULTI_MAX_SERVERS] = {false};
  size_t n_ok = 0, n_confirmed = 0, n_pending = 0;
  size_t first_confirmed = m->n, first_pending = m->n;
  bool pending_same = true, conflict = false;
  begin(m, GZ_CALL_OUTSPEND);
  for (size_t i = 0; i < m->n; i++) {
    if (!ready(m, i)) continue;
    a[i].result = ASK(m, i, gz_chain_outspend(&m->servers[i], txid, vout, &a[i].u.outspend));
    if (a[i].result != GZ_CHAIN_OK) continue;
    const gz_outspend *o = &a[i].u.outspend;
    in[i] = true;
    n_ok++;
    if (o->spent && o->confirmed) {
      n_confirmed++;
      if (first_confirmed == m->n) {
        first_confirmed = i;
      } else if (!same_confirmed_spend(&a[first_confirmed].u.outspend, o)) {
        conflict = true; /* two different confirmed spends */
      }
    } else if (o->spent) {
      n_pending++;
      if (first_pending == m->n) {
        first_pending = i;
      } else if (!same_spender(&a[first_pending].u.outspend, o)) {
        pending_same = false;
      }
    }
  }
  if (conflict) return finish(m, GZ_CHAIN_DISAGREE);
  /* only a confirmed spend, the same everywhere it answered, is an inclusion; "unspent" is an absence */
  if (!quorum_met(m, in, n_confirmed != 0 && n_confirmed == n_ok ? CLAIM_INCLUSION : CLAIM_ABSENCE))
    return finish(m, no_quorum(m));

  if (n_confirmed == 0) {
    /* no confirmed spend anywhere: that much is agreed */
    memset(out, 0, sizeof *out);
    if (n_pending == n_ok && pending_same) {
      *out = a[first_pending].u.outspend; /* all see the same unconfirmed spend */
    } else if (n_pending != 0) {
      out->unconfirmed_differs = true;
      m->report.unconfirmed_differs = true;
    }
    return finish(m, GZ_CHAIN_OK);
  }
  if (n_confirmed != n_ok) {
    /* a confirmed spend on some servers only: lag only if it is in a block
     * above the tip of every server that does not report it */
    bool has[GZ_MULTI_MAX_SERVERS] = {false};
    for (size_t i = 0; i < m->n; i++)
      has[i] = in[i] && a[i].u.outspend.spent && a[i].u.outspend.confirmed;
    uint32_t height = a[first_confirmed].u.outspend.height;
    return finish(m, lagging(m, in, has, height) ? GZ_CHAIN_LAG : GZ_CHAIN_DISAGREE);
  }
  *out = a[first_confirmed].u.outspend;
  return finish(m, GZ_CHAIN_OK);
}

/* ---- verified spends from one source (D-chainwire-17, fix round 3) ------- */

static bool rd_var(const uint8_t *raw, size_t len, size_t *off, uint64_t *out) {
  if (*off >= len) return false;
  uint8_t first = raw[(*off)++];
  unsigned width = first < 0xfd ? 0 : first == 0xfd ? 2 : first == 0xfe ? 4 : 8;
  uint64_t v = first;
  if (width != 0) {
    if (len - *off < width) return false;
    v = 0;
    for (unsigned i = 0; i < width; i++) v |= (uint64_t)raw[*off + i] << (8 * i);
    *off += width;
  }
  *out = v;
  return true;
}

/* Skips `n` bytes; false if they are not there. */
static bool skip(size_t len, size_t *off, uint64_t n) {
  if (n > len - *off) return false;
  *off += (size_t)n;
  return true;
}

/* What the checks read from a transaction: input `vin`'s outpoint, scriptSig
 * length and witness items (up to WIT_MAX, offsets into raw), and output
 * `vout`'s script. Every read is bounds-checked. */
#define WIT_MAX 16
typedef struct {
  uint8_t prev[GZ_HASH_LEN];
  uint32_t prev_vout;
  uint64_t script_sig_len;
  size_t n_wit;          /* items in input vin's witness (may exceed WIT_MAX) */
  size_t wit_off[WIT_MAX], wit_len[WIT_MAX];
  bool have_out;
  uint64_t out_value;      /* output vout's amount */
  size_t out_off, out_len; /* output vout's scriptPubKey */
} tx_view;

static bool tx_read(const uint8_t *raw, size_t len, uint32_t vin, uint32_t vout, tx_view *v) {
  size_t off = 4;
  uint64_t n_in = 0, n_out = 0;
  bool segwit = false;
  memset(v, 0, sizeof *v);
  if (raw == NULL || len < 10) return false;
  if (raw[4] == 0x00 && raw[5] == 0x01) {
    segwit = true;
    off = 6;
  }
  if (!rd_var(raw, len, &off, &n_in) || n_in == 0 || n_in > len) return false;
  for (uint64_t i = 0; i < n_in; i++) {
    uint64_t sl = 0;
    if (len - off < 36) return false;
    if (i == vin) {
      memcpy(v->prev, raw + off, GZ_HASH_LEN);
      v->prev_vout = (uint32_t)raw[off + 32] | (uint32_t)raw[off + 33] << 8 | (uint32_t)raw[off + 34] << 16 |
                     (uint32_t)raw[off + 35] << 24;
    }
    off += 36;
    if (!rd_var(raw, len, &off, &sl) || !skip(len, &off, sl) || !skip(len, &off, 4)) return false;
    if (i == vin) v->script_sig_len = sl;
  }
  if (vin >= n_in) return false;
  if (!rd_var(raw, len, &off, &n_out) || n_out > len) return false;
  for (uint64_t i = 0; i < n_out; i++) {
    uint64_t sl = 0;
    if (i == vout && len - off >= 8)
      for (unsigned b = 0; b < 8; b++) v->out_value |= (uint64_t)raw[off + b] << (8 * b);
    if (!skip(len, &off, 8) || !rd_var(raw, len, &off, &sl) || sl > len - off) return false;
    if (i == vout) {
      v->have_out = true;
      v->out_off = off;
      v->out_len = (size_t)sl;
    }
    off += (size_t)sl;
  }
  if (segwit) {
    for (uint64_t i = 0; i < n_in; i++) {
      uint64_t items = 0;
      if (!rd_var(raw, len, &off, &items) || items > len) return false;
      for (uint64_t k = 0; k < items; k++) {
        uint64_t il = 0;
        if (!rd_var(raw, len, &off, &il) || il > len - off) return false;
        if (i == vin && k < WIT_MAX) {
          v->wit_off[k] = off;
          v->wit_len[k] = (size_t)il;
        }
        off += (size_t)il;
      }
      if (i == vin) v->n_wit = (size_t)items;
    }
  }
  return skip(len, &off, 4) && off == len;
}

bool gz_multi_spender_checks(const uint8_t *raw, size_t len, const uint8_t spender_txid[GZ_HASH_LEN],
                             uint32_t vin, const uint8_t txid[GZ_HASH_LEN], uint32_t vout,
                             const uint8_t *prev, size_t prev_len, gz_multi_verify_spend_fn verify,
                             void *verify_ctx) {
  uint8_t check[GZ_HASH_LEN];
  tx_view sp, pv;
  if (raw == NULL || spender_txid == NULL || txid == NULL || prev == NULL || verify == NULL) return false;
  if (!gz_txid_from_raw(raw, len, check) || !hash_eq(check, spender_txid)) return false;
  if (!tx_read(raw, len, vin, UINT32_MAX, &sp)) return false;
  if (!hash_eq(sp.prev, txid) || sp.prev_vout != vout) return false;
  /* the spent transaction: the one named (its txid covers its outputs), with that output */
  if (!gz_txid_from_raw(prev, prev_len, check) || !hash_eq(check, txid)) return false;
  if (!tx_read(prev, prev_len, 0, vout, &pv) || !pv.have_out) return false;
  return verify(verify_ctx, raw, len, vin, pv.out_value, prev + pv.out_off, pv.out_len);
}

/*
 * The outpoint gave no settled "spent" answer. Every server that answered
 * and named a spender not already kept is asked for the spender's bytes and
 * the spent transaction's; each distinct spender that passes the checks goes
 * in out->seen[] (a liar's spender, failing them, never takes a place, and
 * never hides another server's: fix round 3, the Medium).
 */
static void seen_spender(multi *m, const uint8_t txid[GZ_HASH_LEN], uint32_t vout, gz_outspend *out) {
  out->n_seen = 0;
  m->report.n_seen = 0;
  uint8_t **buf = m->in_stop ? &m->stop_txbuf : &m->txbuf;
  if (m->cfg.verify_spend == NULL) return;
  for (size_t i = 0; i < m->n && out->n_seen < GZ_OUTSPEND_SEEN_MAX; i++) {
    const gz_multi_answer *a = &m->report.answers[i];
    size_t len = 0, prev_len = 0, k;
    if (a->result != GZ_CHAIN_OK || !a->u.outspend.spent) continue;
    for (k = 0; k < out->n_seen && !hash_eq(out->seen[k].txid, a->u.outspend.spender_txid); k++)
      ;
    if (k < out->n_seen) continue; /* kept already, from another server */
    if (*buf == NULL && (*buf = malloc(2u * GZ_TX_CONSENSUS_MAX_BYTES)) == NULL) return;
    uint8_t *raw = *buf, *prev = raw + GZ_TX_CONSENSUS_MAX_BYTES;
    if (ASK(m, i, gz_chain_raw_tx(&m->servers[i], a->u.outspend.spender_txid, raw, GZ_TX_CONSENSUS_MAX_BYTES, &len)) !=
            GZ_CHAIN_OK ||
        len > GZ_TX_CONSENSUS_MAX_BYTES)
      continue;
    if (ASK(m, i, gz_chain_raw_tx(&m->servers[i], txid, prev, GZ_TX_CONSENSUS_MAX_BYTES, &prev_len)) != GZ_CHAIN_OK ||
        prev_len > GZ_TX_CONSENSUS_MAX_BYTES)
      continue; /* the spent transaction withheld: nothing can be verified */
    if (!gz_multi_spender_checks(raw, len, a->u.outspend.spender_txid, a->u.outspend.spender_vin, txid, vout,
                                 prev, prev_len, m->cfg.verify_spend, m->cfg.verify_ctx))
      continue;
    memcpy(out->seen[out->n_seen].txid, a->u.outspend.spender_txid, GZ_HASH_LEN);
    out->seen[out->n_seen].vin = a->u.outspend.spender_vin;
    m->report.seen_server[out->n_seen] = i;
    out->n_seen++;
    m->report.n_seen = out->n_seen;
  }
}

/* ---- raw transaction ----------------------------------------------------- */

/* The same transaction: the same txid, which covers every byte but the
 * witness. Two valid witnesses for one transaction (another wtxid, which its
 * maker can produce at will and give each server its own) are agreement,
 * not a disagreement: nothing here reads the witness (C-2). */
static bool same_raw_tx(const gz_multi_answer *a, const gz_multi_answer *b) {
  return hash_eq(a->u.raw_tx.digest, b->u.raw_tx.digest);
}

static gz_chain_result multi_raw_tx(void *ctx, const uint8_t txid[GZ_HASH_LEN], uint8_t *buf,
                                    size_t cap, size_t *len) {
  multi *m = ctx;
  size_t which = 0, last_len = 0;
  begin(m, GZ_CALL_RAW_TX);
  /* Each server writes into the caller's buffer in turn; its txid (every
   * byte but the witness) is kept for the comparison. */
  for (size_t i = 0; i < m->n; i++) {
    gz_multi_answer *a = &m->report.answers[i];
    uint8_t check[GZ_HASH_LEN];
    size_t got = 0;
    if (!ready(m, i)) continue;
    a->result = ASK(m, i, gz_chain_raw_tx(&m->servers[i], txid, buf, cap, &got));
    if (a->result != GZ_CHAIN_OK) continue;
    /* do not take the backend's word that the bytes are this transaction */
    if (got > cap || !gz_txid_from_raw(buf, got, check) || !hash_eq(check, txid)) {
      a->result = GZ_CHAIN_MALFORMED;
      continue;
    }
    a->u.raw_tx.len = got;
    memcpy(a->u.raw_tx.digest, check, GZ_HASH_LEN);
    last_len = got;
  }
  /* a transaction has no height to judge lag by: one lacking it disagrees */
  gz_chain_result v = compare_all(m, same_raw_tx, 0, NULL, &which);
  if (v == GZ_CHAIN_OK) {
    /* A server that failed after the last good one may have left its own
     * bytes in the buffer. Make sure the buffer holds a whole agreed answer:
     * bytes that are this transaction (one server's witness, whichever). */
    const gz_multi_answer *a = &m->report.answers[which];
    uint8_t check[GZ_HASH_LEN];
    if (last_len > cap || !gz_txid_from_raw(buf, last_len, check) || !hash_eq(check, a->u.raw_tx.digest)) {
      size_t got = 0;
      gz_chain_result r = ASK(m, which, gz_chain_raw_tx(&m->servers[which], txid, buf, cap, &got));
      if (r != GZ_CHAIN_OK || got > cap || !gz_txid_from_raw(buf, got, check) ||
          !hash_eq(check, a->u.raw_tx.digest))
        v = GZ_CHAIN_NO_QUORUM;
      last_len = got;
    }
  }
  if (v == GZ_CHAIN_OK) {
    *len = last_len;
  } else {
    memset(buf, 0, cap);
  }
  return finish(m, v);
}

/* ---- Merkle proof -------------------------------------------------------- */

static bool same_proof(const gz_multi_answer *a, const gz_multi_answer *b) {
  const gz_merkle_proof *x = &a->u.proof, *y = &b->u.proof;
  if (x->block_height != y->block_height) return false;
  if (x->pos != y->pos) return false;
  if (x->depth != y->depth || x->depth > GZ_MERKLE_MAX_DEPTH) return false;
  return memcmp(x->nodes, y->nodes, (size_t)x->depth * GZ_HASH_LEN) == 0;
}

static uint32_t proof_height(const gz_multi_answer *a) { return a->u.proof.block_height; }

static gz_chain_result multi_merkle_proof(void *ctx, const uint8_t txid[GZ_HASH_LEN],
                                          gz_merkle_proof *out) {
  multi *m = ctx;
  size_t which = 0;
  begin(m, GZ_CALL_MERKLE_PROOF);
  for (size_t i = 0; i < m->n; i++) {
    if (!ready(m, i)) continue;
    m->report.answers[i].result =
        ASK(m, i, gz_chain_merkle_proof(&m->servers[i], txid, &m->report.answers[i].u.proof));
  }
  gz_chain_result v = compare_all(m, same_proof, 0, proof_height, &which);
  if (v == GZ_CHAIN_OK) *out = m->report.answers[which].u.proof;
  return finish(m, v);
}

/* ---- broadcast ----------------------------------------------------------- */

static gz_chain_result multi_broadcast(void *ctx, const uint8_t *raw, size_t len,
                                       gz_broadcast_result *out) {
  multi *m = ctx;
  uint8_t txid[GZ_HASH_LEN];
  size_t accepted = m->n, refused = m->n;
  begin(m, GZ_CALL_BROADCAST);
  memset(out, 0, sizeof *out);
  if (!gz_txid_from_raw(raw, len, txid)) return finish(m, GZ_CHAIN_INVALID_ARG);
  for (size_t i = 0; i < m->n; i++) {
    gz_multi_answer *a = &m->report.answers[i];
    /* a server on another chain is never sent the transaction */
    if (!ready(m, i)) {
      a->u.broadcast.result = a->result;
      continue;
    }
    a->result = ASK(m, i, gz_chain_broadcast(&m->servers[i], raw, len, &a->u.broadcast));
    if (a->result == GZ_CHAIN_OK && !hash_eq(a->u.broadcast.txid, txid)) {
      a->result = GZ_CHAIN_MALFORMED; /* accepted something else */
      a->u.broadcast.result = GZ_CHAIN_MALFORMED;
    }
    if (a->result == GZ_CHAIN_OK && accepted == m->n) accepted = i;
    if (a->result == GZ_CHAIN_REJECTED && refused == m->n) refused = i;
  }
  /* Accepted by any server is success: one honest relay is enough to reach
   * the network. Whether it then appears is a question for tx_status. */
  if (accepted != m->n) {
    *out = m->report.answers[accepted].u.broadcast;
  } else if (refused != m->n) {
    *out = m->report.answers[refused].u.broadcast;
  } else {
    *out = m->report.answers[0].u.broadcast;
    out->result = m->report.answers[0].result;
  }
  return finish(m, out->result);
}

/*
 * A package goes to every server on the right network. Accepted by any one
 * is success, as for a single transaction. If no server took it, a refusal
 * is reported before anything else; GZ_CHAIN_UNSUPPORTED only when every
 * server that could be asked has no package endpoint, so that "nobody here
 * relays packages" is never mistaken for a server being down. The report
 * holds, per server, its whole result (`package`) and, as for a single
 * transaction, the child's result under the pair's result code.
 */
static gz_chain_result multi_broadcast_package(void *ctx, const uint8_t *parent, size_t parent_len,
                                               const uint8_t *child, size_t child_len,
                                               gz_package_result *out) {
  multi *m = ctx;
  gz_package_result one, accepted, refused, other;
  uint8_t ptxid[GZ_HASH_LEN], ctxid[GZ_HASH_LEN];
  bool have_accepted = false, have_refused = false, have_other = false;
  size_t asked = 0, unsupported = 0;
  memset(&accepted, 0, sizeof accepted);
  memset(&refused, 0, sizeof refused);
  memset(&other, 0, sizeof other);
  begin(m, GZ_CALL_BROADCAST);
  m->report.package = true;
  memset(out, 0, sizeof *out);
  if (!gz_txid_from_raw(parent, parent_len, ptxid) || !gz_txid_from_raw(child, child_len, ctxid))
    return finish(m, out->result = out->parent.result = out->child.result = GZ_CHAIN_INVALID_ARG);
  for (size_t i = 0; i < m->n; i++) {
    gz_multi_answer *a = &m->report.answers[i];
    /* a server on another chain is never sent the transactions */
    if (!ready(m, i)) {
      a->u.broadcast.result = a->result;
      a->package.result = a->package.parent.result = a->package.child.result = a->result;
      continue;
    }
    asked++;
    a->result = ASK(m, i, gz_chain_broadcast_package(&m->servers[i], parent, parent_len, child, child_len, &one));
    /* "took it" under other txids is not taking it, as for one transaction */
    if (a->result == GZ_CHAIN_OK &&
        (!hash_eq(one.parent.txid, ptxid) || !hash_eq(one.child.txid, ctxid))) {
      a->result = one.result = one.parent.result = one.child.result = GZ_CHAIN_MALFORMED;
    }
    a->package = one;
    a->u.broadcast = one.child;
    a->u.broadcast.result = a->result;
    a->u.broadcast.server_status = one.server_status;
    if (a->result == GZ_CHAIN_UNSUPPORTED) unsupported++;
    if (a->result == GZ_CHAIN_OK && !have_accepted) {
      accepted = one;
      have_accepted = true;
    } else if (a->result == GZ_CHAIN_REJECTED && !have_refused) {
      refused = one;
      have_refused = true;
    } else if (a->result != GZ_CHAIN_OK && a->result != GZ_CHAIN_REJECTED &&
               a->result != GZ_CHAIN_UNSUPPORTED && !have_other) {
      other = one;
      have_other = true;
    }
  }
  if (have_accepted) {
    *out = accepted;
  } else if (have_refused) {
    *out = refused;
  } else if (have_other) {
    *out = other;
  } else if (asked > 0 && unsupported == asked) {
    out->result = out->parent.result = out->child.result = GZ_CHAIN_UNSUPPORTED;
  } else {
    out->result = out->parent.result = out->child.result = m->report.answers[0].result;
  }
  return finish(m, out->result);
}

/* ---- fee estimates ------------------------------------------------------- */

/* What a server's answer says for `target`: its estimate for the highest
 * target it lists that is not above `target` (the target itself or a
 * faster one), or NULL if it lists none. */
static const gz_fee_estimate *fee_for(const gz_fee_estimates *f, uint16_t target) {
  const gz_fee_estimate *best = NULL;
  for (size_t i = 0; i < f->count; i++) {
    const gz_fee_estimate *e = &f->entries[i];
    if (e->target <= target && (best == NULL || e->target > best->target)) best = e;
  }
  return best;
}

static int target_cmp(const void *a, const void *b) {
  uint16_t x = *(const uint16_t *)a, y = *(const uint16_t *)b;
  return x < y ? -1 : x > y;
}

static gz_chain_result multi_fee_estimates(void *ctx, gz_fee_estimates *out) {
  multi *m = ctx;
  gz_multi_answer *a = m->report.answers;
  bool in[GZ_MULTI_MAX_SERVERS] = {false};
  uint16_t targets[GZ_MULTI_MAX_SERVERS * GZ_FEE_MAX_TARGETS];
  size_t n_targets = 0;
  begin(m, GZ_CALL_FEE_ESTIMATES);
  for (size_t i = 0; i < m->n; i++) {
    if (!ready(m, i)) continue;
    a[i].result = ASK(m, i, gz_chain_fee_estimates(&m->servers[i], &a[i].u.fees));
    if (a[i].result != GZ_CHAIN_OK) continue;
    if (a[i].u.fees.count > GZ_FEE_MAX_TARGETS) a[i].result = GZ_CHAIN_MALFORMED;
    for (size_t k = 0; a[i].result == GZ_CHAIN_OK && k < a[i].u.fees.count; k++) {
      if (a[i].u.fees.entries[k].sat_per_kvb > GZ_FEE_MAX_SAT_PER_KVB)
        a[i].result = GZ_CHAIN_MALFORMED; /* beyond what any backend may report */
    }
    if (a[i].result != GZ_CHAIN_OK) continue;
    in[i] = true;
    for (size_t k = 0; k < a[i].u.fees.count; k++) targets[n_targets++] = a[i].u.fees.entries[k].target;
  }
  /* opinions, not facts: the full quorum, absent servers or not, accepted or not (D-chainwire-3) */
  if (operators_among(m, in) < m->cfg.quorum) return finish(m, no_quorum(m));

  /* Every target any answering server lists, lowest first. For each, only
   * the servers that answer for it count (fee_for): fewer than a quorum of
   * operators and it is left out; otherwise the lowest rate, cut at the
   * ceiling. Servers too far apart on any target: no combined answer. */
  qsort(targets, n_targets, sizeof targets[0], target_cmp);
  gz_fee_estimates combined;
  memset(&combined, 0, sizeof combined);
  for (size_t t = 0; t < n_targets && combined.count < GZ_FEE_MAX_TARGETS; t++) {
    if (t > 0 && targets[t] == targets[t - 1]) continue;
    bool answered[GZ_MULTI_MAX_SERVERS] = {false};
    uint64_t lowest = UINT64_MAX, highest = 0;
    for (size_t i = 0; i < m->n; i++) {
      const gz_fee_estimate *e = in[i] ? fee_for(&a[i].u.fees, targets[t]) : NULL;
      if (e == NULL) continue;
      answered[i] = true;
      if (e->sat_per_kvb < lowest) lowest = e->sat_per_kvb;
      if (e->sat_per_kvb > highest) highest = e->sat_per_kvb;
    }
    if (operators_among(m, answered) < m->cfg.quorum) continue;
    /* rates are at most 5,000,000 and the factor at most 100: no overflow */
    if (highest > lowest * m->cfg.fee_disagree_factor + m->cfg.fee_disagree_slack_sat_per_kvb)
      return finish(m, GZ_CHAIN_DISAGREE);
    if (lowest > m->cfg.fee_ceiling_sat_per_kvb) lowest = m->cfg.fee_ceiling_sat_per_kvb;
    combined.entries[combined.count].target = targets[t];
    combined.entries[combined.count].sat_per_kvb = lowest;
    combined.count++;
  }
  *out = combined;
  return finish(m, GZ_CHAIN_OK);
}

/* ---- creation ------------------------------------------------------------ */

static void multi_destroy(void *ctx) {
  multi *m = ctx;
  if (m == NULL) return;
  free(m->scratch);
  free(m->txbuf);
  free(m->stop_txbuf);
  free(m);
}

static const gz_chain_ops multi_ops = {
    .tip = multi_tip,
    .block_hash = multi_block_hash,
    .block_header = multi_block_header,
    .block_summary = multi_block_summary,
    .tx_status = multi_tx_status,
    .script_outputs = multi_script_outputs,
    .script_history = multi_script_history,
    .outspend = multi_outspend,
    .raw_tx = multi_raw_tx,
    .merkle_proof = multi_merkle_proof,
    .broadcast = multi_broadcast,
    .fee_estimates = multi_fee_estimates,
    .broadcast_package = multi_broadcast_package,
    .describe = NULL,
    .destroy = multi_destroy,
};

void gz_multi_config_default(gz_multi_config *cfg, gz_network network) {
  if (cfg == NULL) return;
  memset(cfg, 0, sizeof *cfg);
  cfg->network = network;
  cfg->quorum = 2;
  cfg->tip_slack = GZ_MULTI_LAG_MAX_BLOCKS;
  cfg->max_outputs = 256;
  cfg->fee_ceiling_sat_per_kvb = 200000; /* 200 sat/vB */
  cfg->fee_disagree_factor = 3;
  cfg->fee_disagree_slack_sat_per_kvb = 1000; /* 1 sat/vB */
}

gz_chain_result gz_multi_create(const gz_multi_config *cfg, const gz_chain *servers, size_t count,
                                gz_chain *out) {
  gz_chain_info info[GZ_MULTI_MAX_SERVERS];
  bool described[GZ_MULTI_MAX_SERVERS];
  if (out != NULL) {
    out->ctx = NULL;
    out->ops = NULL;
  }
  if (cfg == NULL || servers == NULL || out == NULL) return GZ_CHAIN_INVALID_ARG;
  if (count < 1 || count > GZ_MULTI_MAX_SERVERS) return GZ_CHAIN_INVALID_ARG;
  if (!gz_network_valid(cfg->network)) return GZ_CHAIN_INVALID_ARG;
  if (cfg->quorum < 2 || cfg->quorum > GZ_MULTI_MAX_SERVERS || cfg->max_outputs == 0 ||
      cfg->max_outputs > 4096 || cfg->tip_slack > GZ_MULTI_LAG_MAX_BLOCKS)
    return GZ_CHAIN_INVALID_ARG;
  if (cfg->now_ms == NULL) return GZ_CHAIN_INVALID_ARG; /* lag must be timed */
  if (cfg->fee_ceiling_sat_per_kvb == 0 || cfg->fee_ceiling_sat_per_kvb > GZ_FEE_MAX_SAT_PER_KVB ||
      cfg->fee_disagree_factor < 1 || cfg->fee_disagree_factor > 100 ||
      cfg->fee_disagree_slack_sat_per_kvb > GZ_FEE_MAX_SAT_PER_KVB)
    return GZ_CHAIN_INVALID_ARG;
  for (size_t i = 0; i < count; i++) {
    if (servers[i].ctx == NULL || servers[i].ops == NULL) return GZ_CHAIN_INVALID_ARG;
    described[i] = gz_chain_describe(&servers[i], &info[i]);
    if (described[i]) {
      /* compare hosts in their one canonical form, whatever the backend
       * wrote; accept operator names only in canonical form */
      char host[GZ_HOST_MAX];
      if (info[i].host[0] != '\0') {
        if (!gz_host_normalise(info[i].host, strlen(info[i].host), host)) return GZ_CHAIN_INVALID_ARG;
        memcpy(info[i].host, host, sizeof host);
      }
      if (info[i].operator_id[0] != '\0' && !gz_operator_name_valid(info[i].operator_id))
        return GZ_CHAIN_INVALID_ARG;
    }
    /* the same server must never be compared with itself */
    for (size_t j = 0; j < i; j++) {
      if (servers[j].ctx == servers[i].ctx) return GZ_CHAIN_INVALID_ARG;
      if (!described[i] || !described[j]) continue;
      if (info[i].endpoint[0] != '\0' && strcmp(info[i].endpoint, info[j].endpoint) == 0)
        return GZ_CHAIN_INVALID_ARG;
      if (info[i].host[0] != '\0' && strcmp(info[i].host, info[j].host) == 0)
        return GZ_CHAIN_INVALID_ARG;
    }
  }
  multi *m = calloc(1, sizeof *m);
  if (m == NULL) return GZ_CHAIN_NO_MEMORY;
  m->scratch = calloc(count * cfg->max_outputs, sizeof *m->scratch);
  if (m->scratch == NULL) {
    free(m);
    return GZ_CHAIN_NO_MEMORY;
  }
  m->cfg = *cfg;
  m->n = count;
  memcpy(m->servers, servers, count * sizeof *servers);
  /* number the operators: servers naming the same operator share a number */
  for (size_t i = 0; i < count; i++) {
    bool named = described[i] && info[i].operator_id[0] != '\0';
    if (named) {
      snprintf(m->op_name[i], GZ_OPERATOR_MAX, "%s", info[i].operator_id);
    } else {
      snprintf(m->op_name[i], GZ_OPERATOR_MAX, "unnamed-%u", (unsigned)i);
    }
    m->op[i] = m->n_ops;
    for (size_t j = 0; j < i; j++) {
      if (named && strcmp(m->op_name[j], m->op_name[i]) == 0) m->op[i] = m->op[j];
    }
    if (m->op[i] == m->n_ops) m->n_ops++;
  }
  out->ctx = m;
  out->ops = &multi_ops;
  return GZ_CHAIN_OK;
}

/* ---- fairness (gz_multi_set_fair) ----------------------------------------- */

static multi *multi_of(const gz_chain *c) {
  return c != NULL && c->ops == &multi_ops ? (multi *)c->ctx : NULL;
}

void gz_multi_set_fair(const gz_chain *c, bool on) {
  multi *m = multi_of(c);
  if (m == NULL) return;
  m->fair = on;
  m->busy = m->out = 0;
  m->waste = 0;
  memset(m->at, 0, sizeof m->at);
  for (size_t i = 0; i < m->n; i++) {
    m->at[i].m = m;
    m->at[i].i = i;
  }
  by_turns(m, 0);
}

bool gz_multi_is_fair(const gz_chain *c) {
  const multi *m = multi_of(c);
  return m != NULL && m->fair;
}

void gz_multi_set_stop(const gz_chain *c, void (*stop)(void *ctx), bool (*cut)(void *ctx), void *ctx) {
  multi *m = multi_of(c);
  if (m == NULL) return;
  m->stop = stop;
  m->cut = cut;
  m->stop_ctx = ctx;
}

void gz_multi_stop(const gz_chain *c) {
  multi *m = multi_of(c);
  if (m != NULL) make_stop(m);
}

void gz_multi_ask_all(const gz_chain *c, bool on) {
  multi *m = multi_of(c);
  if (m != NULL) m->ask_all = on;
}

void gz_multi_ask_quick(const gz_chain *c, bool on) {
  multi *m = multi_of(c);
  if (m != NULL) m->ask_quick = on;
}

uint32_t gz_multi_quick(const gz_chain *c) {
  const multi *m = multi_of(c);
  uint32_t set = 0;
  for (size_t i = 0; m != NULL && m->fair && i < m->n; i++)
    if (quick(m, i)) set |= 1u << i;
  return set;
}

bool gz_multi_soon(const gz_chain *c) {
  const multi *m = multi_of(c);
  for (size_t i = 0; m != NULL && m->fair && i < m->n; i++) {
    const server *q = &m->at[i];
    if ((m->busy & 1u << i) != 0 && !q->over && q->spent <= GZ_MULTI_SLOW_MS) return true;
  }
  return false;
}

bool gz_multi_missed(const gz_chain *c) {
  const multi *m = multi_of(c);
  for (size_t i = 0; m != NULL && m->fair && i < m->n; i++)
    if ((m->report.skipped & 1u << i) != 0 && !m->at[i].not_quick) return true;
  return false;
}

uint64_t gz_multi_quick_at(const gz_chain *c) {
  const multi *m = multi_of(c);
  uint64_t at = UINT64_MAX;
  for (size_t i = 0; m != NULL && m->fair && i < m->n; i++)
    if (!m->at[i].not_quick && m->net[i] != NET_WRONG && m->at[i].until < at) at = m->at[i].until;
  return at;
}

uint64_t gz_multi_waste_ms(const gz_chain *c) {
  const multi *m = multi_of(c);
  return m != NULL && m->fair ? m->waste : 0;
}

void gz_multi_forgive_waste(const gz_chain *c) {
  multi *m = multi_of(c);
  if (m != NULL) m->waste = 0;
}

void gz_multi_outspend_aside(const gz_chain *c, const uint8_t txid[GZ_HASH_LEN], uint32_t vout, gz_outspend *out) {
  multi *m = multi_of(c);
  memset(out, 0, sizeof *out);
  if (m == NULL || !m->fair || !m->in_stop) return;
  uint64_t from = clock_ms(m), waste = m->waste;
  m->ask_quick = true;
  by_turns(m, GZ_MULTI_ASIDE_MS);
  begin(m, GZ_CALL_OUTSPEND);
  for (size_t i = 0; i < m->n; i++) {
    gz_multi_answer *a = &m->report.answers[i];
    if (ready(m, i)) a->result = ASK(m, i, gz_chain_outspend(&m->servers[i], txid, vout, &a->u.outspend));
  }
  seen_spender(m, txid, vout, out);
  by_turns(m, 0);
  m->ask_quick = false;
  /* the time the quick servers were given: all of it but what one of them wasted itself */
  uint64_t took = clock_ms(m) - from, wasted = m->waste - waste;
  uint64_t given = took > wasted ? 2 * (took - wasted) : 0;
  m->waste -= given < m->waste ? given : m->waste;
}

uint64_t gz_multi_free_at(const gz_chain *c, uint32_t servers, bool all) {
  const multi *m = multi_of(c);
  uint64_t at = 0;
  bool any = false;
  if (m == NULL || !m->fair) return 0;
  for (size_t i = 0; i < m->n; i++) {
    uint64_t u = m->at[i].until;
    if (!(servers & 1u << i)) continue;
    if (!any || (all ? u > at : u < at)) at = u;
    any = true;
  }
  return at;
}

uint32_t gz_multi_send_left(const gz_chain *c, uint32_t servers, const uint8_t *parent, size_t parent_len,
                            const uint8_t *tx, size_t len) {
  multi *m = multi_of(c);
  if (m == NULL) return 0;
  uint32_t left = 0;
  begin(m, GZ_CALL_BROADCAST);
  for (size_t i = 0; i < m->n; i++) {
    gz_chain_result r;
    if (!(servers & 1u << i)) continue;
    if (!ready(m, i)) {
      if (m->report.answers[i].result == GZ_CHAIN_UNREACHABLE) left |= 1u << i;
      continue;
    }
    if (parent == NULL) {
      gz_broadcast_result one;
      r = ASK(m, i, gz_chain_broadcast(&m->servers[i], tx, len, &one));
    } else {
      gz_package_result one;
      r = ASK(m, i, gz_chain_broadcast_package(&m->servers[i], parent, parent_len, tx, len, &one));
    }
    if (r == GZ_CHAIN_UNREACHABLE) left |= 1u << i;
  }
  return left;
}

const gz_multi_report *gz_multi_last_report(const gz_chain *c) {
  if (c == NULL || c->ops != &multi_ops || c->ctx == NULL) return NULL;
  return &((const multi *)c->ctx)->report;
}

size_t gz_multi_operator_count(const gz_chain *c) {
  if (c == NULL || c->ops != &multi_ops || c->ctx == NULL) return 0;
  return ((const multi *)c->ctx)->n_ops;
}

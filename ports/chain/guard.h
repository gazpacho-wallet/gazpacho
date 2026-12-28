/*
 * The guards: one thread per chain server that looks at the channels'
 * funding outputs and sends copies of the broadcasts, each at its own server
 * alone. Internal to ports/chain; chainw.c owns them, and in a header so
 * that the tests can drive a guard without its thread.
 *
 * Why. The engine (watch.c) asks its questions of all servers together, so
 * one server that answers slowly, or without end, holds up everything
 * behind the question. A breach must be answered in time whatever the other
 * servers do. A guard waits for its own server only, so the honest server's
 * guard finds the breach and carries the penalty in a time that names no
 * other server (docs/notes/chain-port.md, "The guards").
 *
 * What a guard may do is small on purpose: it reports a spend whose
 * signature verified, as GZ_CHAINW_SPEND_ONE_SOURCE, and it sends bytes the
 * program has already decided to send. It never reports a tip, a depth, an
 * "unspent", an agreement or TIP_SYNCED, and it changes no quorum.
 *
 * Locking. Everything shared is under the caller's mutex (cfg.mu), held for
 * memory copies only: never over a request, a signature check or a large
 * allocation. Functions marked "mu held" are called with it.
 */
#ifndef GAZPACHO_CHAIN_GUARD_INTERNAL_H
#define GAZPACHO_CHAIN_GUARD_INTERNAL_H

#include <pthread.h>

#include "gazpacho/chain_watch.h"

typedef struct gz_guards gz_guards;

typedef struct gz_guards_config {
  const gz_chainw_guard_source *sources; /* copied */
  size_t n;                              /* 1..GZ_MULTI_MAX_SERVERS */
  gz_network network;
  gz_multi_verify_spend_fn verify; /* required */
  void *verify_ctx;
  /* Tries per copy, and the wait after the first, doubled up to the most. */
  uint32_t attempts, backoff_ms, backoff_max_ms;
  uint64_t (*now_ms)(void *clock_ctx); /* required */
  void *clock_ctx;
  pthread_mutex_t *mu; /* required */
  /* Queues an event for the loop. mu held. 1: queued. 0: there was no room;
   * mu was let go while it waited, and the guard looks at everything again
   * before it asks once more. */
  int (*put)(void *put_ctx, const gz_chainw_event *ev);
  void *put_ctx;
} gz_guards_config;

/* NULL on an invalid configuration or no memory. Starts no thread, sends
 * nothing. */
gz_guards *gz_guards_new(const gz_guards_config *cfg);
/* Starts one thread per server. False, with none running, if one cannot be
 * started. */
bool gz_guards_start(gz_guards *gs);
/* mu held. Every request in progress ends, and every thread after it. */
void gz_guards_stop(gz_guards *gs);
/* mu not held, after gz_guards_stop. Waits for the threads and lets the
 * clients be used again. */
void gz_guards_join(gz_guards *gs);
/* After gz_guards_join (or without a start). */
void gz_guards_free(gz_guards *gs);

/* mu held, from the loop. The watches with GZ_CHAINW_FIRST; the meaning of
 * setting again, of `held` and of a release is the engine's (watch.h). False:
 * there is no room for one more (GZ_CHAINW_GUARDED_MAX). */
bool gz_guards_watch(gz_guards *gs, const uint8_t txid[GZ_HASH_LEN], uint32_t vout, bool held);
void gz_guards_unwatch(gz_guards *gs, const uint8_t txid[GZ_HASH_LEN], uint32_t vout);
void gz_guards_release(gz_guards *gs, const uint8_t txid[GZ_HASH_LEN], uint32_t delay_ms);
/* mu held. A new generation: no watch, no copy; every request in progress
 * ends. Never waits. */
void gz_guards_reset(gz_guards *gs);
/* mu held, from the engine: what it told, and when it last read the tip. */
void gz_guards_note(gz_guards *gs, const gz_chainw_event *ev);
void gz_guards_tip_read(gz_guards *gs, uint64_t at_ms);

/* One transaction's bytes, shared by the guards' queues. */
typedef struct gz_guard_tx gz_guard_tx;
/* mu not held. NULL if the bytes are no transaction, or no memory. */
gz_guard_tx *gz_guard_tx_new(const uint8_t *raw, size_t len);
/* mu held. Gives every guard a copy to send; takes `tx` over. */
void gz_guards_copy(gz_guards *gs, gz_guard_tx *tx, gz_chainw_copy_info *out);

/* mu not held, one caller per guard (its thread, or a test). At most one
 * piece of work: one question with what it takes to verify its answer, or
 * one copy. */
void gz_guard_step(gz_guards *gs, size_t i);
/* mu held. Milliseconds until gz_guard_step has work (0: now; UINT32_MAX:
 * nothing until something is set). */
uint32_t gz_guard_wait_ms(gz_guards *gs, size_t i);
/* mu held. */
void gz_guard_stats_get(const gz_guards *gs, size_t i, gz_chainw_guard_stats *out);

#endif /* GAZPACHO_CHAIN_GUARD_INTERNAL_H */

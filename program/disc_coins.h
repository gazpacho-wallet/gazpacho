/* SPDX-License-Identifier: MIT */
/* Discovery's coin desk (review of #404): what a member knows about the
 * coins of listing anchors, and when it may ask the chain source again.
 * Memory only: nothing here waits, reads the network or calls the chain.
 *
 * The reader's chain view (gz_disc_chain_t) is answered from this desk
 * (gzp_coins_get): an answer of the chain source read at the current tip (or
 * one block either side) is used; anything else is "cannot answer now"
 * (the reader fails closed: a new listing is parked, a held one is hidden)
 * and the coin is put on the list to be asked. The program (disc.c) takes at
 * most GZP_DISC_COIN_ASKS_TURN coins a turn from gzp_coins_due and hands each
 * to the chain worker (gzp_chain_coin); the answer comes back as an event
 * (gzp_coins_answer).
 *
 * Bounds:
 *  - at most GZP_DISC_COIN_FLIGHT lookups in flight, at most one per host;
 *  - a lookup unanswered after GZP_DISC_COIN_WAIT_MS counts as failed;
 *  - a failed lookup (not known, or timed out) of a coin is asked again after
 *    30 s, 60 s, 120 s, 240 s (doubling from GZP_DISC_COIN_BACKOFF_MS, at most
 *    GZP_DISC_COIN_BACKOFF_MAX_MS); after GZP_DISC_COIN_TRIES failures the
 *    coin is given up for GZP_DISC_COIN_DEAD_MS: its parked listings are
 *    dropped and the reader's lookups of it fail at once;
 *  - a host whose coins failed twice or more in a row waits 30 s, then 60 s,
 *    ... (at most GZP_DISC_HOST_BACKOFF_MAX_MS) before any coin of its is
 *    asked again, and among coins due the ones of hosts with fewer failures
 *    go first (deprioritised); a coin known resets its host's count;
 *  - at most GZP_DISC_PARKED listings wait for their coin, at most
 *    GZP_DISC_PARKED_HOST of one host, each at most GZP_DISC_PARKED_MS. */
#ifndef GZP_DISC_COINS_H
#define GZP_DISC_COINS_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/listing.h"

#define GZP_DISC_COINS               32u        /* coins known or wanted */
#define GZP_DISC_COIN_HOSTS          32u        /* hosts counted */
#define GZP_DISC_COIN_FLIGHT         4u         /* lookups in flight */
#define GZP_DISC_COIN_ASKS_TURN      2u         /* lookups handed to the chain worker per loop turn */
#define GZP_DISC_COIN_WAIT_MS        120000u    /* an unanswered lookup counts as failed */
#define GZP_DISC_COIN_BACKOFF_MS     30000u     /* after the first failure */
#define GZP_DISC_COIN_BACKOFF_MAX_MS 1800000u
#define GZP_DISC_COIN_TRIES          5u         /* failures before a coin is given up */
#define GZP_DISC_COIN_DEAD_MS        3600000u   /* a coin given up stays so */
#define GZP_DISC_COIN_REFUSED_MS     5000u      /* the worker refused (full): asked again, no failure counted */
#define GZP_DISC_HOST_BACKOFF_MS     30000u     /* from a host's second failure in a row */
#define GZP_DISC_HOST_BACKOFF_MAX_MS 3600000u
#define GZP_DISC_PARKED              16u        /* listings waiting for their coin */
#define GZP_DISC_PARKED_HOST         4u         /* of one host (A4's places) */
#define GZP_DISC_PARKED_MS           900000u
#define GZP_DISC_REOFFER_TURN        4u         /* parked listings offered to the reader again per turn */

enum { GZP_COIN_FREE = 0, GZP_COIN_WANT, GZP_COIN_ASKED, GZP_COIN_KNOWN, GZP_COIN_DEAD };

typedef struct {
    int state;
    uint8_t outpoint[36];
    uint8_t host[33];          /* whose listing asked for it (all zero: none known) */
    uint64_t id;               /* GZP_COIN_ASKED: the lookup's id */
    uint64_t asked_ms;         /* GZP_COIN_ASKED: when */
    uint64_t next_ms;          /* GZP_COIN_WANT: not before; GZP_COIN_DEAD: until */
    uint64_t used_ms;          /* last asked for by the reader */
    uint32_t tries;            /* failures in a row */
    uint32_t tip;              /* GZP_COIN_KNOWN: the tip it was read at */
    gz_disc_coin_t coin;       /* GZP_COIN_KNOWN */
} gzp_coin_t;

typedef struct {
    int used;
    uint8_t key[33];
    uint32_t fails;            /* failures in a row of its coins */
    uint64_t next_ms;          /* none of its coins asked before */
    uint64_t used_ms;
} gzp_coin_host_t;

typedef struct {
    int used;
    uint8_t host[33];
    uint8_t outpoint[36];
    int carrier;               /* gz_disc_carrier_t */
    uint64_t at_ms;
    size_t n;
    uint8_t b[GZ_DISC_LISTING_MAX];
} gzp_parked_t;

typedef struct {
    gzp_coin_t c[GZP_DISC_COINS];
    gzp_coin_host_t h[GZP_DISC_COIN_HOSTS];
    gzp_parked_t p[GZP_DISC_PARKED];
    uint64_t next_id;
} gzp_coins_t;

void gzp_coins_init(gzp_coins_t *k);

/* The reader's question (gz_disc_chain_t's coin). 1 and *out: an answer read
 * at `tip` +- 1. 0: none now; the coin is wanted (unless given up, or the
 * desk is full of coins in use), its host recorded (`host` may be NULL). */
int gzp_coins_get(gzp_coins_t *k, const uint8_t outpoint[36], const uint8_t *host, uint32_t tip, uint64_t now_ms,
                  gz_disc_coin_t *out);
/* 1 if the coin is given up (GZP_COIN_DEAD and not yet expired). */
int gzp_coins_dead(const gzp_coins_t *k, const uint8_t outpoint[36], uint64_t now_ms);

/* Lookups that have waited GZP_DISC_COIN_WAIT_MS: failed. */
void gzp_coins_tick(gzp_coins_t *k, uint64_t now_ms);
/* Up to `max` coins to ask now, into out[] (pointers into the desk), each
 * marked asked with a new id. Respects the flight caps and the back-offs;
 * hosts with fewer failures first, then the coin wanted longest. */
size_t gzp_coins_due(gzp_coins_t *k, uint64_t now_ms, gzp_coin_t **out, size_t max);
/* The chain worker refused the lookup (gzp_chain_coin -1): wanted again in
 * GZP_DISC_COIN_REFUSED_MS, no failure counted. */
void gzp_coins_refused(gzp_coins_t *k, gzp_coin_t *c, uint64_t now_ms);
/* The worker's answer for lookup `id`: `coin` NULL when not known. An id no
 * longer asked (timed out, or the desk forgot it) is ignored: 0; else 1. */
int gzp_coins_answer(gzp_coins_t *k, uint64_t id, const gz_disc_coin_t *coin, uint32_t tip, uint64_t now_ms);

/* A listing the reader could not check for want of its coin's answer: kept
 * to be offered again. 0, or -1 (given up coin, or no room: dropped). */
int gzp_coins_park(gzp_coins_t *k, const uint8_t host[33], int carrier, const uint8_t outpoint[36],
                   const uint8_t *b, size_t n, uint64_t now_ms);
/* The next parked listing to act on, or NULL: its coin known at `tip` +- 1
 * (*drop 0: offer it to the reader), or given up, or parked too long (*drop
 * 1). Either way the caller frees it (gzp_coins_unpark). */
gzp_parked_t *gzp_coins_ready(gzp_coins_t *k, uint32_t tip, uint64_t now_ms, int *drop);
void gzp_coins_unpark(gzp_parked_t *p);
/* 1 if something is in flight, wanted or parked (the loop turns every second). */
int gzp_coins_busy(const gzp_coins_t *k);

#endif

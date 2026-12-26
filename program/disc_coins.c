/* SPDX-License-Identifier: MIT */
/* Discovery's coin desk: see disc_coins.h. Memory only. */
#include <string.h>

#include "disc_coins.h"

void gzp_coins_init(gzp_coins_t *k)
{
    memset(k, 0, sizeof *k);
}

/* base, doubled n times, at most max. */
static uint64_t backoff(uint64_t base, uint32_t n, uint64_t max)
{
    uint64_t v = base;
    while (n-- > 0 && v < max) v *= 2;
    return v < max ? v : max;
}

/* Read at `tip` or one block either side. */
static int fresh(const gzp_coin_t *c, uint32_t tip)
{
    return (uint64_t)c->tip + 1 >= tip && (uint64_t)tip + 1 >= c->tip;
}

static gzp_coin_t *find(gzp_coins_t *k, const uint8_t outpoint[36])
{
    for (size_t i = 0; i < GZP_DISC_COINS; i++)
        if (k->c[i].state != GZP_COIN_FREE && !memcmp(k->c[i].outpoint, outpoint, 36)) return &k->c[i];
    return NULL;
}

static gzp_coin_host_t *host_of(gzp_coins_t *k, const uint8_t key[33], uint64_t now_ms)
{
    gzp_coin_host_t *v = NULL;
    for (size_t i = 0; i < GZP_DISC_COIN_HOSTS; i++)
        if (k->h[i].used && !memcmp(k->h[i].key, key, 33)) {
            k->h[i].used_ms = now_ms;
            return &k->h[i];
        }
    /* a free place, else the one with no failure counted used longest ago, else the one used longest ago */
    for (size_t i = 0; i < GZP_DISC_COIN_HOSTS; i++) {
        gzp_coin_host_t *h = &k->h[i];
        if (!h->used) {
            v = h;
            break;
        }
        if (!v || (h->fails == 0 && v->fails != 0) || ((h->fails == 0) == (v->fails == 0) && h->used_ms < v->used_ms))
            v = h;
    }
    memset(v, 0, sizeof *v);
    v->used = 1;
    memcpy(v->key, key, 33);
    v->used_ms = now_ms;
    return v;
}

/* Coins of `host` the desk holds wanted, asked or given up. */
static size_t host_coins(const gzp_coins_t *k, const uint8_t host[33])
{
    size_t n = 0;
    for (size_t i = 0; i < GZP_DISC_COINS; i++)
        if (k->c[i].state != GZP_COIN_FREE && k->c[i].state != GZP_COIN_KNOWN && !memcmp(k->c[i].host, host, 33)) n++;
    return n;
}

/* A place for a new coin: a free one, else a known or given-up one used
 * longest ago. Never one wanted or asked. NULL: none. */
static gzp_coin_t *place(gzp_coins_t *k)
{
    gzp_coin_t *v = NULL;
    for (size_t i = 0; i < GZP_DISC_COINS; i++) {
        gzp_coin_t *c = &k->c[i];
        if (c->state == GZP_COIN_FREE) return c;
        if ((c->state == GZP_COIN_KNOWN || c->state == GZP_COIN_DEAD) && (!v || c->used_ms < v->used_ms)) v = c;
    }
    return v;
}

int gzp_coins_get(gzp_coins_t *k, const uint8_t outpoint[36], const uint8_t *host, uint32_t tip, uint64_t now_ms,
                  gz_disc_coin_t *out)
{
    static const uint8_t none[33];
    gzp_coin_t *c = find(k, outpoint);
    memset(out, 0, sizeof *out);
    if (!host) host = none;
    if (c) {
        c->used_ms = now_ms;
        if (c->state == GZP_COIN_KNOWN) {
            if (fresh(c, tip)) {
                *out = c->coin;
                return 1;
            }
            c->state = GZP_COIN_WANT;   /* read at another tip: asked again */
            c->tries = 0;
            c->next_ms = now_ms;
        } else if (c->state == GZP_COIN_DEAD && now_ms >= c->next_ms) {
            c->state = GZP_COIN_WANT;
            c->tries = 0;
            c->next_ms = now_ms;
        }
        return 0;
    }
    /* One host fills at most a quarter of the desk with coins not known. */
    if (host_coins(k, host) >= GZP_DISC_COINS / 4 || !(c = place(k))) return 0;
    memset(c, 0, sizeof *c);
    c->state = GZP_COIN_WANT;
    memcpy(c->outpoint, outpoint, 36);
    memcpy(c->host, host, 33);
    c->next_ms = now_ms;
    c->used_ms = now_ms;
    (void)host_of(k, host, now_ms);
    return 0;
}

int gzp_coins_dead(const gzp_coins_t *k, const uint8_t outpoint[36], uint64_t now_ms)
{
    for (size_t i = 0; i < GZP_DISC_COINS; i++)
        if (k->c[i].state == GZP_COIN_DEAD && !memcmp(k->c[i].outpoint, outpoint, 36)) return now_ms < k->c[i].next_ms;
    return 0;
}

/* A lookup that failed (not known, or no answer in time). */
static void fail(gzp_coins_t *k, gzp_coin_t *c, uint64_t now_ms)
{
    gzp_coin_host_t *h = host_of(k, c->host, now_ms);
    c->tries++;
    h->fails++;
    if (h->fails >= 2) h->next_ms = now_ms + backoff(GZP_DISC_HOST_BACKOFF_MS, h->fails - 2, GZP_DISC_HOST_BACKOFF_MAX_MS);
    if (c->tries >= GZP_DISC_COIN_TRIES) {
        c->state = GZP_COIN_DEAD;
        c->next_ms = now_ms + GZP_DISC_COIN_DEAD_MS;
    } else {
        c->state = GZP_COIN_WANT;
        c->next_ms = now_ms + backoff(GZP_DISC_COIN_BACKOFF_MS, c->tries - 1, GZP_DISC_COIN_BACKOFF_MAX_MS);
    }
}

void gzp_coins_tick(gzp_coins_t *k, uint64_t now_ms)
{
    for (size_t i = 0; i < GZP_DISC_COINS; i++)
        if (k->c[i].state == GZP_COIN_ASKED && now_ms - k->c[i].asked_ms >= GZP_DISC_COIN_WAIT_MS) fail(k, &k->c[i], now_ms);
}

static size_t flying(const gzp_coins_t *k, const uint8_t *host)
{
    size_t n = 0;
    for (size_t i = 0; i < GZP_DISC_COINS; i++)
        if (k->c[i].state == GZP_COIN_ASKED && (!host || !memcmp(k->c[i].host, host, 33))) n++;
    return n;
}

static const gzp_coin_host_t *host_find(const gzp_coins_t *k, const uint8_t key[33])
{
    for (size_t i = 0; i < GZP_DISC_COIN_HOSTS; i++)
        if (k->h[i].used && !memcmp(k->h[i].key, key, 33)) return &k->h[i];
    return NULL;
}

size_t gzp_coins_due(gzp_coins_t *k, uint64_t now_ms, gzp_coin_t **out, size_t max)
{
    size_t n = 0;
    gzp_coins_tick(k, now_ms);
    while (n < max && flying(k, NULL) < GZP_DISC_COIN_FLIGHT) {
        gzp_coin_t *best = NULL;
        uint32_t best_fails = 0;
        for (size_t i = 0; i < GZP_DISC_COINS; i++) {
            gzp_coin_t *c = &k->c[i];
            const gzp_coin_host_t *h;
            uint32_t f;
            if (c->state != GZP_COIN_WANT || c->next_ms > now_ms) continue;
            h = host_find(k, c->host);
            if ((h && h->next_ms > now_ms) || flying(k, c->host) > 0) continue;
            f = h ? h->fails : 0;
            if (!best || f < best_fails || (f == best_fails && c->next_ms < best->next_ms)) {
                best = c;
                best_fails = f;
            }
        }
        if (!best) break;
        best->state = GZP_COIN_ASKED;
        best->id = ++k->next_id;
        best->asked_ms = now_ms;
        out[n++] = best;
    }
    return n;
}

void gzp_coins_refused(gzp_coins_t *k, gzp_coin_t *c, uint64_t now_ms)
{
    (void)k;
    if (c->state != GZP_COIN_ASKED) return;
    c->state = GZP_COIN_WANT;
    c->next_ms = now_ms + GZP_DISC_COIN_REFUSED_MS;
}

int gzp_coins_answer(gzp_coins_t *k, uint64_t id, const gz_disc_coin_t *coin, uint32_t tip, uint64_t now_ms)
{
    for (size_t i = 0; i < GZP_DISC_COINS; i++) {
        gzp_coin_t *c = &k->c[i];
        if (c->state != GZP_COIN_ASKED || c->id != id) continue;
        if (!coin) {
            fail(k, c, now_ms);
        } else {
            gzp_coin_host_t *h = host_of(k, c->host, now_ms);
            c->state = GZP_COIN_KNOWN;
            c->coin = *coin;
            c->tip = tip;
            c->tries = 0;
            h->fails = 0;
            h->next_ms = 0;
        }
        return 1;
    }
    return 0;
}

int gzp_coins_park(gzp_coins_t *k, const uint8_t host[33], int carrier, const uint8_t outpoint[36],
                   const uint8_t *b, size_t n, uint64_t now_ms)
{
    gzp_parked_t *v = NULL;
    size_t mine = 0;
    if (n > sizeof k->p[0].b || gzp_coins_dead(k, outpoint, now_ms) || !find(k, outpoint)) return -1;
    for (size_t i = 0; i < GZP_DISC_PARKED; i++) {
        gzp_parked_t *p = &k->p[i];
        if (!p->used) {
            if (!v) v = p;
            continue;
        }
        if (memcmp(p->host, host, 33)) continue;
        if (p->n == n && !memcmp(p->b, b, n)) return 0;   /* already waiting */
        mine++;
    }
    if (mine >= GZP_DISC_PARKED_HOST || !v) return -1;
    memset(v, 0, sizeof *v);
    v->used = 1;
    memcpy(v->host, host, 33);
    memcpy(v->outpoint, outpoint, 36);
    v->carrier = carrier;
    v->at_ms = now_ms;
    v->n = n;
    memcpy(v->b, b, n);
    return 0;
}

gzp_parked_t *gzp_coins_ready(gzp_coins_t *k, uint32_t tip, uint64_t now_ms, int *drop)
{
    for (size_t i = 0; i < GZP_DISC_PARKED; i++) {
        gzp_parked_t *p = &k->p[i];
        gzp_coin_t *c;
        if (!p->used) continue;
        c = find(k, p->outpoint);
        if (now_ms - p->at_ms >= GZP_DISC_PARKED_MS || !c || c->state == GZP_COIN_DEAD) {
            *drop = 1;
            return p;
        }
        if (c->state == GZP_COIN_KNOWN && fresh(c, tip)) {
            *drop = 0;
            return p;
        }
    }
    return NULL;
}

void gzp_coins_unpark(gzp_parked_t *p)
{
    if (p) memset(p, 0, sizeof *p);
}

int gzp_coins_busy(const gzp_coins_t *k)
{
    for (size_t i = 0; i < GZP_DISC_COINS; i++)
        if (k->c[i].state == GZP_COIN_WANT || k->c[i].state == GZP_COIN_ASKED) return 1;
    for (size_t i = 0; i < GZP_DISC_PARKED; i++)
        if (k->p[i].used) return 1;
    return 0;
}

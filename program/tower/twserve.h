/* The tower's member-facing listener (TOWER-BUILD.md TB-P3; spec/
 * watchtower.md 3.4 "Limits at the tower", 11). BOLT 8 on ports/net, the
 * tower's static key; one thread per connection; every request handed to the
 * engine under the program's engine lock, so the watch loop and the
 * listener never run the engine at once. Built on tentative owner decisions
 * (2026-12-07). */
#ifndef GZ_TWSERVE_H
#define GZ_TWSERVE_H

#include <pthread.h>
#include <stdint.h>

#include "gazpacho/tower.h"

typedef struct gz_twsrv_limits {
    unsigned per_addr_per_minute;   /* requests from one address in any 60 s (60) */
    unsigned per_conn_requests;     /* requests on one connection (600); the next is refused, then closed */
    unsigned max_conns;             /* connections at once (64) */
    unsigned max_conns_per_addr;    /* from one address at once (4) */
    int idle_ms;                    /* silence that closes a connection (30,000) */
    int handshake_ms;               /* the BOLT 8 handshake (10,000) */
} gz_twsrv_limits;

void gz_twsrv_default_limits(gz_twsrv_limits *l);

typedef struct gz_twsrv gz_twsrv;

/* Listens on a numeric host and port (0: any free port). The secret is
 * copied into locked memory and wiped at stop. NULL on failure. */
gz_twsrv *gz_twsrv_start(const char *host, uint16_t port, const uint8_t secret[32], uint8_t network,
                         gz_tw_engine *e, pthread_mutex_t *engine_lock, const gz_twsrv_limits *lim,
                         void (*log)(const char *line));
uint16_t gz_twsrv_port(const gz_twsrv *s);
/* fn(ctx, locator) is called under the engine lock each time a state blob
 * is acknowledged, so the watch loop can look it up among transactions it
 * has already seen (rev2nd196 F3). Set before the loop runs. */
void gz_twsrv_on_store(gz_twsrv *s, void (*fn)(void *ctx, const uint8_t loc[16]), void *ctx);
/* Counters for the log and the tests. */
void gz_twsrv_counts(gz_twsrv *s, unsigned long *served, unsigned long *rate_limited, unsigned long *refused_conns);
/* Stops accepting, closes every connection, joins every thread. */
void gz_twsrv_stop(gz_twsrv *s);

/* The rate limiter alone (for the unit test): 1 when a request from addr at
 * now_ms is allowed. */
typedef struct gz_twrl gz_twrl;
gz_twrl *gz_twrl_new(unsigned per_minute);
int gz_twrl_allow(gz_twrl *r, const uint8_t addr[16], uint64_t now_ms);
void gz_twrl_free(gz_twrl *r);

#endif

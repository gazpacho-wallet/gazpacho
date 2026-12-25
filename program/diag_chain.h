/* SPDX-License-Identifier: MIT */
/* The diagnostic trace at the chain and the API (spec/diagnostics.md B16,
 * B17, B19): chain.http, chain.watch, chain.broadcast, chain.report and
 * api.request. Never a URL, an address, transaction bytes, a body, a header
 * value or a query value. */
#ifndef GZP_DIAG_CHAIN_H
#define GZP_DIAG_CHAIN_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/api.h"
#include "gazpacho/chain.h"
#include "gazpacho/chain_http.h"
#include "gazpacho/event.h"

#include "diag.h"

enum { GZPC_CLIENT_CHAIN, GZPC_CLIENT_WALLET };
enum { GZPC_WATCH_TX, GZPC_WATCH_OUTPOINT, GZPC_UNWATCH };
enum { GZPC_QUEUED, GZPC_NO_CHAIN, GZPC_REFUSED, GZPC_FAILED };

/* B16: a tracing gz_http over inner. t must outlive every user of *out; the
 * inner one stays the caller's (to stop and destroy it). */
typedef struct {
    gz_http inner;
    int client;
    /* the servers' base URLs, by index (the server field); kept by the caller */
    const char *const *bases;
    size_t n_bases;
    uint64_t calls; /* the call number this transport last gave (atomic); numbered per kind of client, run-wide */
} gzpc_http_t;
void gzpc_http_wrap(gzpc_http_t *t, const gz_http *inner, int client, gz_http *out);
/* The servers this transport is used for: a request's server is the index
 * of the base its URL starts with; none matching, no server is written. */
void gzpc_http_set_servers(gzpc_http_t *t, const char *const *bases, size_t n);
/* Requests made before the program decides the mode (the chain open) are
 * kept, at most GZPC_EARLY_CAP; gzpc_early_end writes them if the mode is on,
 * drops them if not, and ends the keeping. It returns how many did not fit. */
#define GZPC_EARLY_CAP 32
uint64_t gzpc_early_end(void);
#ifdef GZP_TEST_BUILD
void gzpc_test_early_reset(void);
#endif
/* The endpoint template of an Esplora URL's path (GZD_E_HTTP_OP's index). */
int gzpc_http_op(const char *url, int post);

/* B17, caused by the runner.carry being carried out. */
void gzpc_watch(int op, const uint8_t txid[32], int is_outpoint, uint32_t vout, int have_depth, uint32_t depth,
                uint32_t gen, int outcome);
/* vsize: what the bytes handed over weigh, in virtual bytes (a package's two
 * together); 0 when they are not a transaction. */
void gzpc_broadcast(const uint8_t *txid, const uint8_t *child_txid, size_t size, uint64_t vsize, int outcome);
/* The virtual size of a serialized transaction, with or without witness
 * data, or 0 if the bytes do not parse; every read is bounds-checked. 0 with
 * the mode off: the broadcast's caller computes it for the hook. */
uint64_t gzpc_vsize(const uint8_t *tx, size_t len);
/* The parse itself, whatever the mode (gzpc_vsize answers 0 with the mode
 * off, DG-T6a). */
uint64_t gzpc_tx_vsize(const uint8_t *tx, size_t len);
/* chain.tip: the best block the chain view holds and what its servers are
 * worth (state); written at the start, at each new tip and at each change of
 * state. chain.reorg: blocks left the best chain; from the tip held before
 * to the new one, depth blocks removed. Both roots. */
int gzpc_state_index(gz_chain_result r);
void gzpc_tip(uint32_t height, const uint8_t hash[32], gz_chain_result state);
void gzpc_reorg(uint32_t from_height, const uint8_t from_hash[32], uint32_t to_height, const uint8_t to_hash[32],
                uint32_t depth);
/* A chain event the node gets: a root, the cause of the step it brings. */
gzd_ref_t gzpc_report(const gz_chain_event_t *ev);

/* B19: the API server's on_response. The program sets the step a request's
 * command brought (gzpc_api_step) before its answer is written. */
void gzpc_api_response(const gz_api_response_info *r);
void gzpc_api_step(uint64_t handle, gzd_ref_t step);
/* The step of the last USER_COMMAND delivered (taken once). */
gzd_ref_t gzpc_take_command_step(void);
gzd_ref_t gzpc_peek_command_step(void);
void gzpc_note_command_step(gzd_ref_t step);

#endif

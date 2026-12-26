/* SPDX-License-Identifier: MIT */
/* Discovery in the running program (spec/discovery.md design C, sections 3,
 * 6.1, 6.3 to 6.5 and 14 DQ2; local-api.md 21): the glue between the
 * transport (program/net.h, the discovery hooks), the pure module
 * (core/discovery: gazpacho/listing.h, gazpacho/query.h), the chain source
 * and the local API.
 *
 * Host. Every lobby the host has marked listed and that is Open (messages.md
 * lobby state 1) gets a listing (5.1: start at the tip, expiry 144 blocks
 * later, renewed 6 blocks before), every lobby that started or was cancelled
 * a withdrawal (W7), and the index is signed again at each block (6.1;
 * D-disc2-4). Requests (kinds 129 and 133) are answered by the module under
 * H1 to H6's budgets (gz_disc_host_receive, gz_disc_host_next).
 *
 * The host's signatures over these records (TH tags gazpacho/listing,
 * gazpacho/withdrawal, gazpacho/index) are asked of the signature port
 * below. The signer has no purpose for them yet (D-disc1-1, an open owner
 * decision): the release program's port answers GZP_DISC_SIG_NOT_ENABLED,
 * the host serves nothing and says once "listing signing is not enabled".
 * The test build's hook (GZP_DISC_SIG_INPUT, compiled into the test program
 * only) answers GZP_DISC_SIG_LATER, writes the digest to the output and
 * takes the signature from the test's commands (gzp_disc_sig_in), made with
 * the test's own keys; each module seal verifies it under the host key
 * before anything is served. This file makes no signature and reaches no
 * secret.
 *
 * Member. The hosts it polls are the built-in list (DQ2; empty until a
 * public host exists, D-disc3-3), the hosts given with --disc-host, and the
 * hosts the person asks through POST /api/v1/discovery/query, which are
 * chosen (M-2: their coinless listings go first). Each poll is the asker's
 * (DQ2's once per host per hour, 32 hosts per hour, F3), over a connection
 * of its own with a fresh key (net.h), closed when nothing is pending.
 * Every listing passes the reader (L1 to L8: the signature, the chain, the
 * expiry, a coin anchor through the chain source, withdrawals) before it is
 * shown; what is shown is the reader's choice at the current tip and clock
 * (gz_disc_reader_shown), as lobby items of GET /api/v1/lobbies with
 * "source": "listing" and a "lobby" event when the set changes.
 *
 * Display and reachability only: a lobby found here is joined through the
 * host's own terms (POST /api/v1/discovery/query, then join), which run
 * every creation check (terms.md 7); no query carries a secret or a wallet
 * detail. */
#ifndef GZP_DISC_H
#define GZP_DISC_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/api_json.h"
#include "view.h"

#define GZP_DISC_HOSTS      16u    /* hosts a member polls */
#define GZP_DISC_LIFETIME   144u   /* blocks a host's listing lives (D-disc3-2) */
#define GZP_DISC_RENEW      6u     /* blocks before expiry it is renewed */
#define GZP_DISC_SHOWN      32u    /* listings one GET /lobbies shows */
#define GZP_DISC_PENDING    12u    /* signatures waiting at once (host) */
#define GZP_DISC_QUERIED_S  86400u /* a host the person queried is polled for a day after the last query */

/* What the signature port says for one digest. */
enum { GZP_DISC_SIG_NOT_ENABLED = 0, GZP_DISC_SIG_LATER = 1 };
enum { GZP_DISC_WHAT_LISTING = 1, GZP_DISC_WHAT_WITHDRAWAL = 2, GZP_DISC_WHAT_INDEX = 3 };

typedef struct gzp_disc gzp_disc_t;

#if defined(GZP_NET_H) && defined(GZP_PCHAIN_H)   /* for the program's start (main.c) and disc.c */
/* host_key: the host's long-term key (a host), ignored on a member.
 * `chain` may be NULL (no chain source: every coin anchor fails closed).
 * Sets the transport's hooks and bit 449 (gzp_net_disc_enable): call before
 * gzp_net_open. NULL on failure. */
gzp_disc_t *gzp_disc_new(int host, gzp_net_t *net, gzp_chain_t *chain, const uint8_t host_key[33]);
#endif
void gzp_disc_free(gzp_disc_t *d);

/* The tip the chain source last gave. */
void gzp_disc_tip(gzp_disc_t *d, uint32_t height);
/* One turn of the loop: a host follows its lobbies in `view` and answers
 * what may be answered; a member polls, sends and drops what lapsed, and
 * calls `changed` (may be NULL) when what it shows has changed. */
void gzp_disc_turn(gzp_disc_t *d, const gzp_view_t *view, void (*changed)(void *ctx), void *ctx);
/* ms until the next turn is needed, -1 for none. */
int gzp_disc_timeout(const gzp_disc_t *d);

/* Member: a host to poll, "key" as 66 hex and "host:port". `chosen`: the
 * person added it (M-2). `permanent`: the built-in list or --disc-host,
 * polled for as long as the program runs; otherwise (POST
 * /api/v1/discovery/query) the host is forgotten GZP_DISC_QUERIED_S after
 * it was last added, once nothing is pending with it (review of #404). 0, or
 * -1 (bad key or address, list full). */
int gzp_disc_add_host(gzp_disc_t *d, const uint8_t key[33], const char *address, int chosen, int permanent);
/* Member: the person asked this (added) host now (POST /api/v1/discovery/query):
 * its index is asked at the next turn, outside DQ2's limits and within the
 * API's own once per 10 s (gz_disc_ask_index_now). */
void gzp_disc_ask_now(gzp_disc_t *d, const uint8_t key[33]);

/* Member: GET /api/v1/lobbies's items found by listing (into an open
 * array), and GET /api/v1/lobbies/{id} for one ("lob_listing_" ids). */
void gzp_disc_items(gzp_disc_t *d, gz_jw *w);
int gzp_disc_item(gzp_disc_t *d, const char *id, gz_jw *w);
/* Host: "listed" for a host lobby object: "not_enabled" (the signature
 * port), "listed", "waiting" (its signature is asked), "withdrawn", or NULL
 * when not listed. */
const char *gzp_disc_listed_state(const gzp_disc_t *d, const uint8_t outer_digest[32]);

/* The API's "lobby" event when what a member shows has changed (`api` is
 * the gzp_api_t). */
void gzp_disc_api_changed(void *api);

#ifdef GZP_TEST_BUILD
/* The test commands (--test-commands): "disc-sig DIGEST SIG" (the hook
 * below; without it the line is answered "listing signing is not
 * enabled"), "disc-lie HOW", "disc-anchor HEX". */
void gzp_disc_test_line(gzp_disc_t *d, const char *w, const char *a1, const char *a2);
#endif

#if defined(GZP_DISC_SIG_INPUT) && !defined(GZP_TEST_BUILD)
#error "the discovery signature hook is for the test program only"
#endif
#ifdef GZP_DISC_SIG_INPUT
/* The test build's hook: a signature for a digest the output named
 * ("disc-sig-wanted"). 0 if it was waiting and the seal took it, else -1. */
int gzp_disc_sig_in(gzp_disc_t *d, const uint8_t digest[32], const uint8_t sig[64]);
/* Tests: the lying host's tricks (multi-process test), one at a time:
 * "badsig" serves its listings with one signature bit flipped, "expired"
 * lists with an expiry at the tip, "oversize" answers listing requests with
 * a record over the limit, "flood" sends 64 unasked answers (bad signature)
 * to every asker, "anchor" serves its (anchored) listing as it is. */
void gzp_disc_test_lie(gzp_disc_t *d, const char *how);
/* Tests: an anchor value (9.1) for the listings this host makes from now on. */
int gzp_disc_test_anchor(gzp_disc_t *d, const uint8_t *anchor, size_t len);
#endif

#endif

/* SPDX-License-Identifier: MIT */
/* The host's funding fault switches, test build only (Slice 1.5 plan, P6;
 * docs/notes/integration.md). Each one makes the host misbehave in one way
 * that a member must survive, for the S tests on the local test chain:
 *
 *   --test-never-fund   the funding is never broadcast (S5), nor any
 *                       spend-back of its inputs: the inputs are spent only
 *                       by the test (--test-spend-coin, which with this
 *                       switch also broadcasts its spend).
 *   --test-fund-after-blocks N
 *                       the funding is held when the engine broadcasts it
 *                       (right after the last ack) and sent once the chain
 *                       tip is N blocks above the tip it was held at (S6);
 *                       the engine's spend-backs of its inputs are held for
 *                       good, so that the funding can still be mined late.
 *   --test-replace-funding SATKVB
 *                       right after the funding is queued, a replacement of it
 *                       is queued too (S8): the wallet's spend-back builder
 *                       (the engine's own, funding.h) spends the funding's
 *                       input 0 back to the host at SATKVB sat/kvB, as one
 *                       transaction that conflicts with the funding.
 *   --test-funding-rate SATKVB
 *                       the funding is planned at SATKVB sat/kvB instead of
 *                       the engine's rate, below the term's floor too (S7's
 *                       negative half); the funds check asks at it as well.
 *   --test-funding-child SATKVB
 *                       before the funding goes out alone, it is sent with a
 *                       child as one package (gz_chain_broadcast_package): the
 *                       child spends the funding's change (output 1) whole
 *                       back to its own script, at SATKVB sat/kvB on its own
 *                       size (S7). The funding's own broadcast follows as usual.
 *   --test-withhold-ack member: signs as usual, but every round_ack (kind
 *                       76) it would send is dropped (S10 part 2): the host
 *                       never has its ack.
 *   --test-replay-propose
 *                       host: every round_propose (kind 64) it sends is kept
 *                       as sent. When a peer connects afterwards, it is sent
 *                       again, once, unchanged: its own proposals if it was a
 *                       recipient (it connects again), else every one kept
 *                       (S11: a member restored from a backup gets the old
 *                       round's proposal). The peer's round_abort is written
 *                       with its reason.
 *   --test-withhold-result tier|complete
 *                       host: every round_tier_result (kind 72) and
 *                       round_complete (74) it would send, resends included,
 *                       is dropped ("tier"); or round_complete only
 *                       ("complete"). The members never hold the result (the
 *                       hostile-host suite, HH-3).
 *
 * The funding is known by its txid: a plan the wallet port signed (the
 * engine broadcasts what sign_plan gave it, at once). A spend-back is a
 * broadcast that spends an input of such a funding. Everything else the
 * node broadcasts goes out as usual. None of this is in the release build. */
#ifndef GZP_FAULTS_H
#define GZP_FAULTS_H

#ifdef GZP_TEST_BUILD
#include <stddef.h>
#include <stdint.h>

#include "gazpacho/event.h"
#include "gazpacho/funding.h"
#include "gzp.h"
#include "net.h"
#include "pchain.h"

/* The wallet port the node is given: `real`, or one that notes every txid
 * sign_plan returns, when a switch needs to know the fundings. Kept for the
 * whole run (the in-process restarts too). */
const gz_wallet_port_t *gzp_fault_port(const gzp_options_t *o, const gz_wallet_port_t *real);
/* A BROADCAST action: 1 if a switch took it (it is not sent), 0 to send it as
 * usual. */
int gzp_fault_broadcast(gzp_chain_t *c, const gzp_options_t *o, const uint8_t *tx, size_t len);
/* After a BROADCAST action was sent (queued through `c`): what a switch sends
 * right after it. */
void gzp_fault_after_broadcast(gzp_chain_t *c, const gzp_options_t *o, const uint8_t *tx, size_t len);
/* A SEND action: 1 if a switch took it (it is not sent), 0 to send it as usual. */
int gzp_fault_send(const gzp_options_t *o, const gz_link_t *link, uint16_t kind, const uint8_t scope[32],
                   const uint8_t *records, size_t len);
/* A peer connected (after the node was told): what a switch sends it. */
void gzp_fault_connected(gzp_net_t *net, const gzp_options_t *o, const gz_link_t *link);
/* A message received (before the node is given it): what a switch writes of it. */
void gzp_fault_message(const gzp_options_t *o, const gz_link_t *link, uint16_t kind, const uint8_t *records,
                       size_t len);
/* A chain event the node has been given: a new tip may send what is held
 * (through `c`, as a BROADCAST would). */
void gzp_fault_chain(gzp_chain_t *c, const gzp_options_t *o, const gz_event_t *ev);
/* Sends `tx` now, through the loop thread's own client (pchain.h, lookup),
 * and writes the outcome: "LABEL-broadcast txid=.. outcome=accepted|refused
 * reason=..". 1 accepted, 0 refused, -1 not sent (no chain, mainnet, not a
 * transaction, no answer). */
int gzp_fault_send_now(gzp_chain_t *c, const char *label, const uint8_t *tx, size_t len);
#endif

#endif

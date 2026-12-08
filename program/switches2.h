/* SPDX-License-Identifier: MIT */
/* Slice 2's test switches (docs/SLICE-2-PLAN.md, SL2-E4), test build only.
 *
 *   --test-kill-after-send KIND:M
 *                       once the M-th message of KIND (the envelope's kind,
 *                       counted over every peer, first incarnation only) has
 *                       been handed to the transport, nothing more the node
 *                       asks is carried out: no save, no send, no broadcast.
 *                       That connection sends what it has queued and closes;
 *                       when it has closed (or the send time has passed) the
 *                       program exits at once (GZP_EXIT_TEST), as a kill
 *                       would. The peer has the message; the journal holds
 *                       nothing written after it (executor.c).
 *
 * The payment switches below are parsed, checked for their role and kept in
 * the options for the channel and payment engines (SL2-B4a2, SL2-A5), which
 * read them there. Until those engines exist nothing reads them, and the
 * program says so at its start, one line per switch given:
 *
 *   test-switch name=--test-host-no-remove value=1 acts=no why=no-payment-engine
 *
 * so that no test can take a switch for one that acted (tests/program/
 * slice2.py skips the scenarios that need them on that line).
 *
 *   --test-final-cltv-short N        member (payer)
 *   --test-host-accept-short-delta N host (S2-D9)
 *   --test-host-no-remove            host
 *   --test-host-publish-revoked N    host
 *   --test-payee-hold                member (payee)
 *   --test-payer-claim-timeout       member (payer)
 */
#ifndef GZP_SWITCHES2_H
#define GZP_SWITCHES2_H

#ifdef GZP_TEST_BUILD
#include "gzp.h"

/* 1 once the payment engine reads the payment switches (SL2-E1a sets it). */
#define GZP_PAYMENT_ENGINE 0

/* The start's lines for the Slice 2 switches given (see above). */
void gzp_switches2_announce(const gzp_options_t *o);
#endif

#endif

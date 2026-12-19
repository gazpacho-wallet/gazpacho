/* User commands and notices (contract-v2.md section 11; composite-node.md
 * section 5).
 *
 * A GZ_EVENT_USER_COMMAND carries a TLV stream (envelope.h):
 *
 *   0  request_id  printable ASCII, 1 to 64 bytes (the client's), required
 *   2  method      ASCII
 *   4  path        ASCII
 *   6  digest      32 bytes
 *   8  command     u16, big-endian: a GZ_CMD_* code, required
 *   10 and up      the command's arguments
 *
 * The composite routes a command by its code's high byte, the AREA RANGE:
 * 0x01xx lobby (the command names the slot), 0x03xx funding, 0x04xx node
 * (the signing gate), 0x05xx channel (the program's own: the locked
 * watcher's claims at an unlocked start), 0x0dxx local API, 0x7exx test
 * (test builds only). A
 * code no engine takes, or a command without a code, is answered with the
 * command-result notice `unknown_command` (status 404): a user can send
 * anything, so it is never an error (node.h, the engine rule).
 *
 * A NOTIFY's code says what its bytes are; the bytes are a TLV stream:
 *
 *   GZ_NOTIFY_VIEW(k)        a view object of kind k: 0 id (1 to 64 bytes of
 *                            printable ASCII), required; 2 gone (empty) when
 *                            the object is removed; 4 version (u64), which
 *                            grows with every change of the object (the
 *                            simulator checks that a view rebuilt at start is
 *                            never older than one released before a stop);
 *                            then the object's own fields from 6.
 *   GZ_NOTIFY_COMMAND_RESULT 0 request_id, required; 2 status (u16: 200, 202,
 *                            or the error status); 4 error (an error code of
 *                            local-api.md 8.1, ASCII), absent on success;
 *                            6 object; 8 params.
 *   GZ_NOTIFY_LOG            0 text, printable ASCII, never a secret. */
#ifndef GAZPACHO_COMMAND_H
#define GAZPACHO_COMMAND_H

#include "gazpacho/types.h"

#define GZ_NOTIFY_VIEW(k)          (0x00010000u + (uint32_t)(k))
#define GZ_NOTIFY_COMMAND_RESULT   0x00020000u
#define GZ_NOTIFY_LOG              0x00030000u

/* View object kinds (contract-v2.md section 11). */
#define GZ_VIEW_STATUS      1
#define GZ_VIEW_LOBBY       2
#define GZ_VIEW_HOST_LOBBY  3
#define GZ_VIEW_FACTORY     4
#define GZ_VIEW_WALLET      5
#define GZ_VIEW_ACTIVITY    6
#define GZ_VIEW_ATTENTION   7
#define GZ_VIEW_DOING       8
#define GZ_VIEW_CONNECTION  9
#define GZ_VIEW_DISCOVERY   10  /* a query to a host for its lobbies (view.h) */
#define GZ_VIEW_PAYMENT     11  /* a payment sent (view.h, SL2-E2b) */
#define GZ_VIEW_INVOICE     12  /* an invoice and its payment received */
#define GZ_VIEW_CHANNEL     13  /* a channel: what it can send and receive (row 234) */

/* Records of a view object. */
#define GZ_VIEW_REC_ID      0
#define GZ_VIEW_REC_GONE    2
#define GZ_VIEW_REC_VERSION 4

/* Records of a USER_COMMAND. */
#define GZ_CMD_REC_REQUEST_ID 0
#define GZ_CMD_REC_METHOD     2
#define GZ_CMD_REC_PATH       4
#define GZ_CMD_REC_DIGEST     6
#define GZ_CMD_REC_COMMAND    8
#define GZ_CMD_REC_ARGS       10   /* the first argument's type */

/* Records of a command-result notice. */
#define GZ_RESULT_REC_REQUEST_ID 0
#define GZ_RESULT_REC_STATUS     2
#define GZ_RESULT_REC_ERROR      4
#define GZ_RESULT_REC_OBJECT     6
#define GZ_RESULT_REC_PARAMS     8

#define GZ_CMD_MAX_REQUEST_ID 64

/* The area range of a command code. */
#define GZ_CMD_RANGE(code)   ((uint16_t)(code) >> 8)
#define GZ_CMD_RANGE_LOBBY   0x01
#define GZ_CMD_RANGE_FUNDING 0x03
#define GZ_CMD_RANGE_NODE    0x04
#define GZ_CMD_RANGE_PAYMENT 0x06   /* the payment part (chanpart.c, SL2-E2b) */
#define GZ_CMD_RANGE_CHANNEL 0x05   /* the program's own, never the API's (chanpart.c) */
/* The locked watcher's claims (storage 8.7.4 rule 6; rev2nd203 M-6): record
 * 12 holds every claim of watch.gzl, each GZ_CHPF_CLAIM_LEN bytes. The node
 * records those that name its own penalties, in one batch, as
 * written_while_locked, and shows each as fact only once the chain shows it. */
#define GZ_CMD_CHAN_LOCKED_CLAIMS 0x0501
/* The idle lock's step 3 (local-api.md 4.10 IL-5): the payment engine's own
 * step at once, so the freeze's fail-backs go out now. No argument. */
#define GZ_CMD_CHAN_PAY_TICK 0x0502
#define GZ_CMD_RANGE_EXIT    0x07

/* Leaving alone (local-api.md 16.3; the exit engine, P4). Argument 12: the
 * factory's scope (32). Preview: 200, its params {"preview_id" (32 hex),
 * "amount_sat_estimate", "fee_sat_estimate", "blocks"}, or the refusal the
 * confirm would give. Confirm: argument 14 the preview's id (16 bytes, from
 * its hex), argument 16 confirm_amount_sat_estimate (u64), both required;
 * 202 and the exit begins. Refusals: 404 no_such_factory; 409
 * already_exiting, host_factory, not_tree_half, no_exit_plan; 410
 * preview_expired (no id, or not the plan held now); 422 confirm_mismatch
 * (no amount, or not the preview's); 503 exit_unavailable (no exit memory),
 * chain_in_doubt (no tip yet). */
#define GZ_CMD_LEAVE_ALONE_PREVIEW 0x0701u
#define GZ_CMD_LEAVE_ALONE         0x0702u
/* The host's recovery (exit.md 6.8, "The host's recovery in the program"; P5,
 * INTERIM): argument 12 the scope, 14 the sweeps' rate (u32, sat/kvB; 0: the
 * exit port's fee_rate, else 100). The person's recover call (the preview's
 * binding is the program's, api_recover.c): starts the factory's planned
 * recovery engine. 202 started; 400 bad_request; 404 no_recovery_plan (no
 * plan for the scope); 409 payout_tree, chain_in_doubt (no tip yet), not_yet
 * (already started: the call would add nothing), nothing_to_recover (the
 * recovery has ended); 503 exit_unavailable (no recovery engine: a member, or
 * a host without exit memory or slots). In the node's bracket, like
 * leave-alone, so a retry of its request id is answered again. */
#define GZ_CMD_EXIT_RECOVER        0x0703u
/* The cooperative close (spec/close.md; local-api.md 16.5). A member's word on
 * a close of one factory: argument 12 the scope, 14 the value (u8: 1 approve,
 * 2 decline, 0 withdraw), saved as close_approval. While it stands (1 or 2)
 * the member keeps a link to the factory's host, so that a close check can
 * reach it, and answers the check by it. 200; 400 bad_request; 404
 * no_such_factory (no Live factory of this member for the scope); 409
 * factory_ended; 503 close_unavailable (no close memory). */
#define GZ_CMD_CLOSE_APPROVE       0x0704u
/* The host's close of one factory: argument 12 the scope, 14 the close's rate
 * (u32, sat/kvB; absent: 100, the owner's 0.1 sat/vB). Sends close_check to
 * every member; with every answer ready, saves close_plan and proposes. 202
 * begun; 400 bad_request (a rate below 100); 404 no_such_factory (no Live
 * factory hosted for the scope); 409 close_in_progress, recovering (the
 * host's recovery has started), too_late (the tip past close.md H40 item 8's
 * bound), factory_ended; 503 close_unavailable, chain_in_doubt (no tip). */
#define GZ_CMD_CLOSE               0x0705u
#define GZ_CMD_RANGE_API     0x0d
#define GZ_CMD_RANGE_TEST    0x7e

#endif

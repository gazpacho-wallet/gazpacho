/* The composite node's side of the idle lock (spec/local-api.md 4.10;
 * B0-4, B0-13): the freeze, the holds and N. Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers. */
#ifndef GAZPACHO_NODE_LOCK_H
#define GAZPACHO_NODE_LOCK_H

#include "gazpacho/node.h"
#include "gazpacho/idle_lock.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the idle lock (local-api.md 4.10; B0-4, B0-13) ----
 * Loop-thread calls between events, the channel engine's serialisation:
 * nothing else runs the node meanwhile (gazpacho/idle_lock.h). */
/* N from the settings record (0 null), 900 when none was saved (7.5). */
uint32_t gz_node_lock_after_s(const gz_node_t *node);
/* IL-5 step 1: no new release, no new outgoing payment, no new ready-check
 * answer; every incoming payment whose secret is not released is failed
 * back once committed. Takes effect at the next step of the payment engine
 * (GZ_CMD_CHAN_PAY_TICK runs one at once). Memory only. */
void gz_node_il_freeze(gz_node_t *node, int on);
int gz_node_il_frozen(const gz_node_t *node);
/* IL-4: the holds now, from the node's confirmed state. */
void gz_node_il_holds(const gz_node_t *node, gz_il_holds_t *h);
/* IL-8 (B10): the released incoming payments a payment record of a batch
 * names, as payment_claim items (its own snapshot, not the engine's memory,
 * which may be ahead of that batch). -1 when `rec` is not a payment
 * record; 0 for a host's; 1 otherwise. */
int gz_node_il_claims_rec(const gz_node_t *node, const gz_record_t *rec, gz_il_holds_t *h);
/* IL-5 step 3: incoming payments not released whose fail-back is not taken. */
uint32_t gz_node_il_unreleased(const gz_node_t *node);
/* A lobby's local id ("lob_..."), for IL-6's lobby_ids; NULL if none. */
const char *gz_node_lobby_id(gz_node_t *node, const uint8_t scope[32]);

#ifdef __cplusplus
}
#endif

#endif

/* The host's exit port (gz_node_config_t.exit_port): what the composite asks of
 * the program for its exit engines (spec/exit.md 6.8; P5 build step 5).
 *
 * Every call is made inside a node call, on the node's thread, and returns at
 * once: the program answers from its signer and its wallet port. A refusal is
 * never an error of the node: the engine tries again at the next tip. */
#ifndef GAZPACHO_NODE_EXIT_H
#define GAZPACHO_NODE_EXIT_H

#include "gazpacho/exit_engine.h"
#include "gazpacho/tree.h"

#include <stddef.h>
#include <stdint.h>

/* A hosted factory's signer slot: the lobby's scope and the key pair it was
 * opened with (the host's factory key is at key_index + 1). */
typedef struct {
    uint8_t scope[32];
    uint32_t epoch, key_index;
} gz_node_exit_key_t;

#define GZ_NODE_EXIT_NO_PIN 0xffffffffu   /* no destination saved for the factory yet */

/* The composite's own exit records (journal.md 9.1; exit.md 3.4), beside core/exit's. */
#define GZ_XS_REC_DEST 0x00070014u   /* exit_destination: 0 scope, 2 the receive index */
#define GZ_XS_REC_HOLD 0x00070024u   /* exit_hold (TENTATIVE): the tree's build inputs (exit.md 6.8); 0x0007001a is payouts_held */

typedef struct {
    /* Hold the factory's tree in the signer (gz_sg_sweep_hold): `in` the build
     * inputs saved in exit_hold, `tree` the composite's rebuild of them, `pin`
     * the factory's saved destination or GZ_NODE_EXIT_NO_PIN. Called when the
     * factory goes live and once at every start. 1 held, 0 refused. Required. */
    int (*hold)(void *ctx, const gz_node_exit_key_t *k, const gz_tree_build_in_t *in, const gz_tree_t *tree,
                uint32_t pin);
    /* Take the factory's sweep destination (exit.md 6.8, "The sweep
     * destination"): a receive index of the wallet's BIP 86 chain, the receive
     * mark raised past it and kept before this returns 1. Called once per
     * factory, before its first sweep is signed; the composite then saves
     * exit_destination. 0: none now (asked again at the next tip). Required. */
    int (*take_dest)(void *ctx, const uint8_t scope[32], uint32_t *index);
    /* Build and sign ONE sweep, as gz_xe_port_t.sweep (exit_engine.h), paying
     * the receive index `dest` (the factory's saved destination). Required. */
    int (*sweep)(void *ctx, const gz_node_exit_key_t *k, uint32_t dest, const gz_xe_sweep_in_t *in, size_t n,
                 uint32_t locktime, uint32_t rate, uint8_t *tx, size_t cap, size_t *tx_len);
    /* The wallet's fee rate, sat/kvB, read at an automatic start; NULL or 0:
     * GZ_XE_RATE_DEFAULT. */
    uint32_t (*fee_rate)(void *ctx);
    void *ctx;
    /* Give back the tree of `scope` the signer holds (gz_sg_slot_drop): called
     * when its engine has ended and when its slot is reused, so that a run that
     * sees many factories never fills the signer's bounded room
     * (GZ_SG_SWEEP_MAX_TREES; rev2nd181 M2). NULL: nothing to give back. */
    void (*release)(void *ctx, const uint8_t scope[32]);
    /* At every start, once the journal is loaded and before any sweep: one
     * past the highest receive index any exit_destination names (exit.md 6.8,
     * "The sweep destination": after a rollback of the mark file no taken index
     * is given again; rev2nd181 L1). Not called when none is saved. NULL: none. */
    void (*dest_floor)(void *ctx, uint32_t next);
} gz_node_exit_port_t;

/* The host's recovery engine of `scope`, for the local API's reads (spec/local-api.md 15.6; P5 build step 6,
 * TENTATIVE 2026-12-08), on the executor's thread between node calls, never kept: NULL when the node has no
 * exit engine for it. `key` (optional) gets the signer slot; `dest` (optional) the saved destination index, or
 * GZ_NODE_EXIT_NO_PIN; `held` (optional) 1 when the signer holds the tree this start. The engine is opaque to
 * the caller's writes: a preview (gz_xe_preview_host) reads it, nothing more. */
struct gz_node;
const gz_xe_t *gz_node_exit_engine(const struct gz_node *c, const uint8_t scope[32], gz_node_exit_key_t *key,
                                uint32_t *dest, int *held);

#endif

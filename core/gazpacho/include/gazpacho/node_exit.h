/* The host's exit port (gz_node_config_t.exit_port): what the composite asks of
 * the program for its exit engines (spec/exit.md 6.8; P5 build step 5).
 *
 * Every call is made inside a node call, on the node's thread, and returns at
 * once: the program answers from its signer and its wallet port. A refusal is
 * never an error of the node: the engine tries again at the next tip. */
#ifndef GAZPACHO_NODE_EXIT_H
#define GAZPACHO_NODE_EXIT_H

#include "gazpacho/exit_engine.h"
#include "gazpacho/pset.h"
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
    /* The cooperative close (spec/close.md, H40): the P2TR script (34 bytes) of receive index `index` of the
     * wallet's BIP 86 chain, the factory's destination, so that its close pays the host where its recovery
     * would. 1, or 0 when it cannot be had. NULL: the host does not close (503 close_unavailable). */
    int (*dest_script)(void *ctx, uint32_t index, uint8_t script[34]);
} gz_node_exit_port_t;

/* What a member's end-date walk of a solo-tree factory asks of the program (gz_node_config_t.exit_solo), each part
 * optional; as built nothing in program/ gives one yet (D-enddatewalk-2). `wallet` goes to every member's engine of a
 * build that loads a solo tree, a leaf pair's too (its own bump, exit.md 5.3). Read when an engine's place is made:
 * a setting changed later counts from the next start (D-fix460-4). */
typedef struct {
    gz_xe_port_t wallet;               /* bump: a child on the member's own output, from the unlocked wallet (0: locked);
                                        * verify: its signature. The rest is not used by a member. */
    gz_xe_solo_port_t servers;         /* what the wallet's own fee servers say of the payout due at this block */
    const gz_xso_setting_t *setting;   /* the person's fee help setting; NULL: the default preset */
} gz_node_exit_solo_t;

/* The host's recovery engine of `scope`, for the local API's reads (spec/local-api.md 15.6; P5 build step 6,
 * TENTATIVE 2026-12-08), on the executor's thread between node calls, never kept: NULL when the node has no
 * exit engine for it. `key` (optional) gets the signer slot; `dest` (optional) the saved destination index, or
 * GZ_NODE_EXIT_NO_PIN; `held` (optional) 1 when the signer holds the tree this start. The engine is opaque to
 * the caller's writes: a preview (gz_xe_preview_host) reads it, nothing more. */
struct gz_node;
const gz_xe_t *gz_node_exit_engine(const struct gz_node *c, const uint8_t scope[32], gz_node_exit_key_t *key,
                                uint32_t *dest, int *held);

/* The cooperative close of `scope` as the local API shows it (local-api.md 16.1's `close`, 16.5; closeslot.c),
 * read on the executor's thread between node calls like gz_node_exit_engine. */
typedef struct {
    int host;                  /* the host's own view of its factory */
    const char *approval;      /* member: "needed", "given" or "declined" (Slice 1.5: E_life is never reached) */
    const char *state;         /* "asked", "signing", "unfinished", "held", "broadcast", "confirming", "buried",
                                * "dead", or NULL: no close */
    uint64_t amount_sat;       /* b: what the close pays this party (the host: its output) */
    int has_txid;
    uint8_t txid[32];          /* the latest signed close, internal order */
    int has_check;
    uint8_t check_id[32];
    int payments_paused;
    uint32_t n_members;
    gz_pset_t ready, answered; /* host: member j (1-based) is in the set */
    uint64_t feerate;          /* host: the check's rate, sat/kvB */
    uint64_t fee_sat;          /* host: the close's fee at that rate, once a check is out */
    uint32_t end_height;       /* E: the factory's end */
    uint32_t tip;              /* the node's tip, 0 when in doubt */
} gz_node_close_view_t;

/* 1 with `v` filled when the node holds the close basis of `scope` (a Live factory); 0 otherwise. */
int gz_node_close_view(const struct gz_node *c, const uint8_t scope[32], gz_node_close_view_t *v);

/* The host's close preview (local-api.md 16.5): the close the host would propose now at `rate` sat/kvB, with
 * every member's amount from its own records (Slice 1.5, INTERIM: 0). NULL with `pv` filled, or the error
 * code: "member_factory", "not_live", "too_late", "already_closing", "recovering", "chain_in_doubt",
 * "too_large", "bad_value". */
typedef struct {
    uint32_t n_members;
    uint64_t member_sat[32];   /* member j at [j - 1] */
    uint64_t host_sat, fee_sat, anchor_sat;
    uint32_t vsize;
    uint64_t rate;
    uint32_t tip;
} gz_node_close_preview_t;
const char *gz_node_close_preview(const struct gz_node *c, const uint8_t scope[32], uint64_t rate,
                                  gz_node_close_preview_t *pv);

#endif

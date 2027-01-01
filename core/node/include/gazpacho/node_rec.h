/* The host's design-2 recovery in the composite node (core/node/recslot.c; docs/design-2026-12/HOST-RECOVERY.md
 * section 5, part 2; spec/exit.md 4.4a, 4.6, 6.8). TEST BUILDS ONLY (GZ_TEST_KINDS): no release program loads or funds a
 * solo factory, and a release node given this memory refuses to start (D-hostrec2-2).
 *
 * WHO CALLS. The check before funding (exit.md 6.8; exitslot.c gz_xs_check): for a solo tree the node makes the
 * definition below from the round itself (gz_rec_check), rebuilds the tree and its payouts from it, checks every
 * signature, makes the plan and saves the inputs, before the funding is signed. A test of the recovery alone hands a
 * definition over (gz_node_rec_arm, then the command GZ_TE_CMD_REC_ARM; an answer of 200 means "may be funded").
 *
 * [MILESTONE-ONLY] MT-86. Real 1.0: the switch lifts the build guard. */
#ifndef GAZPACHO_NODE_REC_H
#define GAZPACHO_NODE_REC_H

#include <stddef.h>
#include <stdint.h>

/* The records (spec/journal.md 9.1, area Exit). Known to every program's journal; a node without the engine refuses to
 * start over one (GZ_ERR_VERSION): it must not run a host whose coins it would let go. */
#define GZ_REC_INPUTS 0x00070032u        /* recovery_inputs: what the plan is rebuilt from */
#define GZ_REC_STATE 0x00070034u         /* host_recovery: gz_xhr_encode */
#define GZ_REC_TIP 0x00070036u           /* recovery_tip: the saved half of T_dl, one per host */
#define GZ_REC_LOSS_VOID 0x00070038u     /* end_loss_withdrawn: 0 scope, 2 member (u32), 4 height (u32) */
#define GZ_REC_LOSS 0x0007001eu          /* end_loss (exit_force.h) */

#if defined(GZ_TEST_KINDS) || defined(GZP_TEST_BUILD)
#include "gazpacho/exit_hostrec.h"
#include "gazpacho/exit_tdl.h"
#include "gazpacho/node.h"
#include "gazpacho/tree.h"

#define GZ_REC_MAX 2u                    /* factories at once */
#define GZ_REC_MAX_MEMBERS 8u
#define GZ_REC_MAX_NODES 16u

/* What the check before funding makes of a round with every item signed. `in`: the tree's build inputs (solo form, design 2). */
typedef struct {
    const uint8_t *scope;                /* 32 */
    const gz_tree_build_in_t *in;
    const uint8_t (*sigs)[64];           /* n_nodes: one per tree transaction */
    uint32_t n_nodes;
    const uint8_t (*scripts)[34];        /* the members' payout scripts, member order */
    uint64_t payout_rate;                /* sat per 1,000 vbytes */
    uint32_t end_height, wind_down;      /* E, E_wd */
    gz_xf_consts_t k;
} gz_rec_def_t;

/* The host's channel with one member, as the engine asks for it. Not set: the node's own channel part (chanpart.c).
 * `read` answers 0 for no channel; `stop` returns once the stop is durable. */
typedef struct {
    void *ctx;
    int (*read)(void *ctx, const uint8_t scope[32], uint32_t member, const uint8_t script[34], gz_xhr_chan_t *out,
                uint8_t *tx, size_t cap);
    void (*stop)(void *ctx, const uint8_t scope[32], uint32_t member);
} gz_rec_channels_t;

typedef struct {
    uint32_t noticed_at, started_at, loss_at;
    uint32_t notice_from, notice_by;     /* 0: none this run */
    uint8_t notice_sent;                 /* handed to a live connection, this run */
    uint32_t force_by;                   /* the last height it may start at, as the chain stands */
    gz_xhr_why_t why;                    /* the last alert, or NONE */
    gz_xhr_where_t where;
} gz_rec_status_t;

void gz_node_rec_arm(gz_node_t *node, const gz_rec_def_t *d);                 /* kept until the command */
void gz_node_rec_channels(gz_node_t *node, const gz_rec_channels_t *port);    /* copied */
void gz_node_rec_rules(gz_node_t *node, const gz_tdl_rules_t *r);             /* regtest's, a test's */
int gz_node_rec_status(gz_node_t *node, const uint8_t scope[32], uint32_t member, gz_rec_status_t *out);
uint32_t gz_node_rec_t_dl(gz_node_t *node);
#endif
#endif

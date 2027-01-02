/* Read-only answers the local API's factory calls take from the node
 * (spec/local-api.md 16.1). Loop-thread calls between events;
 * each reads memory only and changes nothing. */
#ifndef GAZPACHO_NODE_READ_H
#define GAZPACHO_NODE_READ_H

#include <stdint.h>

#include "gazpacho/node.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What the funding engine knows of one factory's funding now (16.1 `funding`). Chain facts are memory only: the
 * watches report them again after every start, so `seen` is 0 until the first answer of this run. */
typedef struct {
    int seen;                   /* the funding txid was reported this run (confirmed or not) */
    uint32_t conf_height;       /* its block, 0 while unconfirmed or unknown */
    uint32_t tip;               /* the funding engine's tip, 0 when none is known */
    uint32_t needed;            /* the burial it goes (or went) Live at: the guard's depth, else the member's
                                 * larger of B and the floor, else the floor */
    int guard;                  /* the live-funding guard's word (GZ_FUND_G_*), 0 when it guards none */
} gz_node_funding_t;

/* 1 with `out` filled when the funding engine follows (or guards) the factory of `scope` whose funding txid is
 * `txid`; 0 otherwise (no funding engine, or neither table holds it). */
int gz_node_funding_read(const gz_node_t *node, const uint8_t scope[32], const uint8_t txid[32],
                         gz_node_funding_t *out);

#ifdef GZ_SOLO_TEST_BUILD
#ifndef GZ_SOLO_COPY_NOT_A_RELEASE
#error "the solo tree's switch outside the test builds' own copies"
#endif
/* The test builds' node of the solo tree alone (docs/design-2026-12/SOLO-SWITCHES.md row 45): the form of the tree of
 * the factory of `scope` funded by `txid`, by the records of the proposal this node signed and saved (gz_tree_saved_form:
 * GZ_TREE_FORM_D2_RULE0, _D2_RULE1 or _SOLO), or 0 (GZ_TREE_FORM_NONE) when the node holds no such design-2 round or
 * its engine is at work. It uses the node's work space for the proposal, so it is not const. */
uint8_t gz_node_factory_form(gz_node_t *node, const uint8_t scope[32], const uint8_t txid[32]);
#endif

/* THE WATCH DUTIES THE NODE HOLDS NOW, BY FACTORY (local-api.md 11.2, 16.1 "When a factory stops being
 * watched"). The program's list of factories asks this and works out no rule of its own: a factory named here
 * is watched, whatever its exit_ended says. Each answer is the node's own, from the state it acts on:
 *   - GZ_NODE_DUTY_BREACH: a member's channel of the factory has a breach in its table (channel.md 10.3b): a
 *     revoked commitment took the channel output and no OTHER spender is final. The table is the one the
 *     penalties are sent from at every tip and a start arms again;
 *   - GZ_NODE_DUTY_CLAIM, GZ_NODE_DUTY_EXIT, GZ_NODE_DUTY_PENALTY: the holds of gz_node_il_holds (node_lock.h)
 *     named for the factory: a released incoming payment whose claim is owed, an exit started and not ended,
 *     a breach whose penalties are not all buried;
 *   - GZ_NODE_DUTY_CHANNEL: the output of a member's channel of the factory is spent, and the exit core's
 *     own rule (gz_xd_duty, exit_drain.h) holds a duty on it: the spend is not buried, or it is a revoked
 *     commitment (its outputs are owed), or nothing the member's records explain, or it is known from the
 *     record alone and the chain has not answered yet this run.
 * WHEN THE DUTY HAS ENDED. An entry with `why` 0 and `ended` 1 names a factory for which nothing above holds
 * and gz_xd_duty says the watch duty has ENDED for every member's channel of it the node has (at least one):
 * each one's output spent by a commitment that is not revoked, buried. The node says this of no factory with
 * a channel whose output is not reported spent, and of none it has no channel of: a list that needs the word
 * (an exit_ended that says the channel output was taken) keeps the factory watched without it.
 * `*unknown` is 1 when a duty could not be named or did not fit (the holds were full, `cap` too small, a hold
 * on a channel the node no longer has): then no factory may be taken as having none. */
#define GZ_NODE_DUTY_BREACH  1u
#define GZ_NODE_DUTY_CLAIM   2u
#define GZ_NODE_DUTY_EXIT    4u
#define GZ_NODE_DUTY_PENALTY 8u
#define GZ_NODE_DUTY_CHANNEL 16u
#define GZ_NODE_DUTIES_MAX 40u      /* GZ_IL_MAX_ITEMS and a channel table each: every duty at once fits */
typedef struct {
    uint8_t scope[32];
    uint8_t why;                /* GZ_NODE_DUTY_*: 0 only with `ended` */
    uint8_t ended;              /* 1: no duty, and gz_xd_duty has ended it for every channel of the factory */
} gz_node_duty_t;
/* How many of `out` are filled, one per factory (those with a duty, and those whose duty has ended). A NULL
 * node holds none. */
uint32_t gz_node_duties(const gz_node_t *node, gz_node_duty_t *out, uint32_t cap, int *unknown);

#ifdef __cplusplus
}
#endif

#endif

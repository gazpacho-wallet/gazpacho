/* The fake host's node of spec/host-node.md HN-9, behind the port of
 * gazpacho/host_node.h, for the simulator. Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 *
 * It keeps a ledger, in msat, of the node, the outside payees, the route,
 * and the public payers of hold invoices; answers each operation from a
 * script (an outside invoice succeeds, fails with a class, or stays in
 * flight until resolved; a held invoice is paid, cancelled by the node at
 * h_ext − K_node; a call is lost before it reaches the node, or after it took
 * effect); and has its own copies of HN-1a and HN-1b as a guard switch:
 *   guard on (default): a second payment for a hash that is in flight or
 *     succeeded is refused already_paid, and a route above the fee or CLTV
 *     limit, or in more than one part, fails no_route, as a real node is
 *     expected to;
 *   guard off: the fake pays whatever it is asked and counts each violation
 *     (a second payment for a hash, a fee or CLTV above the limit).
 * Invoices are real BOLT 11 strings (core/superscalar's codec): outside ones
 * are made by the test with a payee key, held ones by the fake with its node
 * key. */
#ifndef GZ_TEST_FAKE_NODE_H
#define GZ_TEST_FAKE_NODE_H

#include "gazpacho/host_node.h"

#include <secp256k1.h>

#define FN_MAX 8
#define FN_INV_LEN 1024

typedef enum { FN_SUCCEED = 1, FN_FAIL, FN_IN_FLIGHT } fn_script_t;

typedef struct {
    char inv[FN_INV_LEN];
    uint8_t hash[32], preimage[32];
    uint64_t amt_msat;
    uint64_t route_fee_msat;       /* what the route takes */
    uint32_t route_cltv;           /* blocks of time lock the route needs, from the node's tip */
    uint8_t script;                /* fn_script_t */
    uint8_t fail_cls;              /* FN_FAIL's class */
} fn_payee_t;

typedef struct {
    uint8_t hash[32];
    uint8_t state;                 /* gz_hn_pay_state_t: SUCCEEDED, FAILED, IN_FLIGHT */
    uint8_t cls;
    uint64_t route_fee_msat;
    uint32_t expiry;               /* the node's outgoing expiry */
    int payee;                     /* index in payees */
} fn_pay_t;

typedef struct {
    char inv[FN_INV_LEN];
    uint8_t hash[32];
    uint64_t amt_msat;
    uint32_t c_ext;
    uint8_t state;                 /* gz_hn_held_state_t */
    uint64_t paid_msat;            /* the public payer's parts, locked */
    uint32_t h_ext;
} fn_hold_t;

typedef struct {
    secp256k1_context *ctx;
    uint8_t node_sec[32];
    gz_hn_info_t info;             /* what info answers */
    uint8_t guard;                 /* HN-9's guard switch */
    uint32_t K_node;               /* the node cancels an accepted hold at h_ext − K_node */
    /* faults, each for the next call of that operation only */
    uint8_t lose_before;           /* the next pay or hold_invoice never reaches the node: no answer, no effect */
    uint8_t lose_after;            /* the next pay takes effect, its answer is lost */
    uint8_t unreachable;           /* every call: no answer, no effect, until cleared */
    uint8_t hold_bad_c, hold_bad_amt, hold_bad_hash, hold_long_expiry;   /* the next hold invoice wrong */
    uint8_t answer_node_unready;   /* the next pay answers node_unready without starting */
    uint8_t track_blind;           /* the next track answers unknown whatever the node holds */
    uint8_t track_lost;            /* the next track gives no answer and has no effect; pay still works */
    uint8_t pay_late;              /* the next pay gives no answer and takes effect only at fn_deliver_late */
    uint8_t hold_lose_after;       /* the next hold invoice is made, its answer lost */
    uint8_t hold_future_ts;        /* the next hold invoice dated 31 s after the fake's clock */
    uint8_t decode_lost;           /* the next decode gives no answer (review B of #279, M-b1) */
    uint8_t track_lie, pay_lie;    /* the next track's, or pay's, success carries a wrong preimage (M-b2) */
    uint8_t hold_add_dh, hold_other_dh;   /* the next hold invoice carries a description hash not asked, or another */
    /* the world */
    fn_payee_t payees[FN_MAX];
    int n_payees;
    fn_pay_t pays[FN_MAX * 2];
    int n_pays;
    fn_hold_t holds[FN_MAX];
    int n_holds;
    /* ledger, msat */
    int64_t node, payee, route, payer;
    /* counters */
    uint32_t violations;           /* guard off: what a real node would have refused */
    uint32_t pay_calls, track_calls, cancel_calls;
    struct {                       /* the late request (pay_late) */
        int pending;
        char inv[FN_INV_LEN];
        uint64_t amt_msat, fee_limit_msat;
        uint32_t cltv_limit, max_parts;
    } late;
    uint32_t calls_log[16];        /* the order of pay (1) and track (2) calls */
    uint32_t n_log;
} fake_node_t;

/* A fake node on `network` ("bcrt", ...), its key from `node_sec`, its tip `tip`, synced, guard on. */
void fn_init(fake_node_t *f, secp256k1_context *ctx, const uint8_t node_sec[32], const char *network, uint32_t tip);
/* The port's operations bound to f (enforces_limits 1). */
gz_hn_port_t fn_port(fake_node_t *f);
/* An outside invoice for `amt_msat` with min_final_cltv_expiry `c`, signed by
 * `payee_sec`, that the fake can pay: the route takes `route_fee_msat` and
 * needs `route_cltv` blocks. Returns its index; *inv points at the string. */
int fn_add_payee(fake_node_t *f, const uint8_t payee_sec[32], const uint8_t preimage[32], uint64_t amt_msat,
                 uint32_t c, uint64_t route_fee_msat, uint32_t route_cltv, uint8_t script, uint8_t fail_cls,
                 const char **inv);
/* The request held back by pay_late reaches the node now and takes effect
 * as a pay call would; 1 if there was one. */
int fn_deliver_late(fake_node_t *f);
/* An in-flight payment ends: succeeded (money moves) or failed with cls. */
void fn_resolve(fake_node_t *f, const uint8_t hash[32], int succeed, uint8_t cls);
/* The public payer pays hold invoice `hash` (amt_msat in total, lowest expiry h_ext). */
void fn_hold_paid(fake_node_t *f, const uint8_t hash[32], uint64_t amt_msat, uint32_t h_ext);
/* The node's chain moves to `tip`; it cancels accepted holds at h_ext − K_node. */
void fn_tip(fake_node_t *f, uint32_t tip);
/* Payments the node made for `hash` that moved money (succeeded) */
int fn_paid_count(const fake_node_t *f, const uint8_t hash[32]);
const fn_hold_t *fn_hold(const fake_node_t *f, const uint8_t hash[32]);

#endif

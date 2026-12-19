/* The host's Lightning node as a port of the host's program (spec/host-node.md;
 * spec/payment.md Part 2), Slice 5 piece 2. Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 *
 * Two layers:
 *   gz_hn_port_t  the operations HN-1 to HN-8, one adapter per node software
 *                 (LND first: a later piece; tests use the fake node of HN-9,
 *                 tests/payment/fake_node.h). An adapter only reports
 *                 (HN-D2): it decides nothing about money.
 *   gz_hn_*()     the rules every adapter follows (host-node.md 2), applied
 *                 once here, between the payment engine and any adapter:
 *                 one payment per hash (HN-1a), hard limits (HN-1b), no answer
 *                 is never a failure (HN-1c), the hold invoice read back
 *                 (HN-3b), idempotent settle and cancel (HN-4a, HN-5a), the
 *                 node matching the wallet (HN-7a, HN-7b), holds kept short
 *                 (HN-9b), and the restore guard (host-node.md 4, H22).
 *
 * Every call here is made by the host's payment engine only after the record
 * payment.md 25 names is journaled (P8 before gz_hn_pay, P10 before
 * gz_hn_hold_invoice, P12 before gz_hn_settle); that order is the engine's
 * (a later piece). Pure core: strict C11, no allocation, no I/O of its own:
 * every effect goes through the port. Amounts msat, heights block heights,
 * times Unix seconds. */
#ifndef GAZPACHO_HOST_NODE_H
#define GAZPACHO_HOST_NODE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GZ_HN_TIP_SKEW 2u          /* HN-7a: the node's tip within 2 blocks of the host's counted tip */
#define GZ_HN_HOLD_MAX_S 600u      /* HN-9b, payment.md PW-16: hold_max_s is never above 600 s */
#define GZ_HN_CLOCK_SLACK_S 30u    /* HN-3b: a hold invoice's timestamp at most 30 s after the host's clock */
#define GZ_HN_LATE_SLACK_S 600u    /* a lost pay request may still start until its invoice expired, plus 10 min [U] */
#define GZ_HN_NETWORK_LEN 8u       /* the BOLT 11 currency prefix ("bc", "tb", "tbs", "bcrt", ...), NUL-terminated */

/* host-node.md 3: the classes every node error maps to */
typedef enum {
    GZ_HN_OK = 0,
    GZ_HN_NO_ROUTE,                /* no route within the limits, or the node's own liquidity short */
    GZ_HN_TIMEOUT,                 /* the node gave up before any part left it */
    GZ_HN_PAYEE_REFUSED,           /* the outside payee failed it: unknown or wrong details */
    GZ_HN_ALREADY_PAID,            /* the node has a payment for this hash in flight or done */
    GZ_HN_NODE_UNREADY,            /* HN-7a failed, the node unreachable, or wider payments stopped */
    GZ_HN_INVOICE_REFUSED,         /* the node will not pay or create this invoice */
    GZ_HN_CANCELLED,               /* a held invoice was cancelled */
    GZ_HN_OTHER
} gz_hn_class_t;

/* HN-1, HN-2: a payment's state as the node reports it. */
typedef enum {
    GZ_HN_PAY_NO_ANSWER = 0,       /* no answer reached the engine (HN-1c): only track can say */
    GZ_HN_PAY_SUCCEEDED,
    GZ_HN_PAY_FAILED,              /* final: `cls` says why */
    GZ_HN_PAY_IN_FLIGHT,
    GZ_HN_PAY_UNKNOWN              /* track: the node has no payment for the hash */
} gz_hn_pay_state_t;

typedef struct {
    uint8_t state;                 /* gz_hn_pay_state_t */
    uint8_t cls;                   /* gz_hn_class_t, for GZ_HN_PAY_FAILED */
    uint8_t preimage[32];          /* GZ_HN_PAY_SUCCEEDED */
    uint64_t route_fee_msat;       /* GZ_HN_PAY_SUCCEEDED: the route fee actually paid */
    uint8_t fee_over_limit;        /* gz_hn_pay: succeeded with a route fee above fee_limit_msat: the
                                      adapter or node broke HN-1b; the excess is the host's loss (PW-10),
                                      to be journaled as such (review B of #279, L-b3) */
} gz_hn_pay_res_t;

/* HN-6: a held invoice's state. */
typedef enum {
    GZ_HN_HELD_UNKNOWN = 0,
    GZ_HN_HELD_OPEN,
    GZ_HN_HELD_ACCEPTED,
    GZ_HN_HELD_SETTLED,
    GZ_HN_HELD_CANCELLED
} gz_hn_held_state_t;

typedef struct {
    uint8_t state;                 /* gz_hn_held_state_t */
    uint64_t amt_msat;             /* accepted: the parts' sum */
    uint32_t h_ext;                /* accepted: the lowest cltv_expiry of the accepted parts */
} gz_hn_held_t;

/* HN-7 */
typedef struct {
    uint8_t node_id[33];           /* ext_node_id */
    char network[GZ_HN_NETWORK_LEN];
    uint32_t tip;
    uint8_t synced;
} gz_hn_info_t;

/* HN-8: the fields of a BOLT 11 invoice the engine reads. */
typedef struct {
    char network[GZ_HN_NETWORK_LEN];
    uint8_t payment_hash[32];
    uint64_t amount_msat;          /* 0: none */
    uint32_t c;                    /* min_final_cltv_expiry_delta */
    uint64_t timestamp;
    uint64_t expiry_s;
    uint8_t payee_id[33];
    uint8_t has_description_hash;
    uint8_t description_hash[32];
} gz_hn_decoded_t;

/* The port (host-node.md 1). Each operation returns 0 when the node
 * answered, with the answer in its output, and nonzero when no answer
 * reached the caller (a lost connection, a crash between call and answer):
 * the operation may or may not have taken effect at the node. */
typedef struct {
    void *ctx;
    /* HN-1b: 1 only if the adapter makes the node enforce fee_limit_msat,
     * cltv_limit and max_parts as hard limits. 0: gz_hn_pay is refused. */
    uint8_t enforces_limits;
    /* HN-1: pay `invoice`; out->state SUCCEEDED, FAILED or IN_FLIGHT */
    int (*pay)(void *ctx, const char *invoice, uint64_t amt_msat, uint64_t fee_limit_msat, uint32_t cltv_limit,
               uint32_t max_parts, uint32_t timeout_s, gz_hn_pay_res_t *out);
    /* HN-2: out->state SUCCEEDED, FAILED, IN_FLIGHT or UNKNOWN. A SUCCEEDED
     * whose SHA256(preimage) is not the hash is read as no answer (M-b2). */
    int (*track)(void *ctx, const uint8_t payment_hash[32], gz_hn_pay_res_t *out);
    /* HN-3: the invoice string in out (NUL-terminated) and *cls GZ_HN_OK, or *cls the failure */
    int (*hold_invoice)(void *ctx, const uint8_t payment_hash[32], uint64_t amt_msat, uint64_t expiry_s, uint32_t c_ext,
                        const uint8_t *description_hash, char *out, size_t cap, uint8_t *cls);
    /* HN-4: *cls GZ_HN_OK (settled) or the failure (GZ_HN_CANCELLED: the node had cancelled it) */
    int (*settle)(void *ctx, const uint8_t preimage[32], uint8_t *cls);
    /* HN-5: *cls GZ_HN_OK (cancelled, or nothing left to cancel) or the failure */
    int (*cancel)(void *ctx, const uint8_t payment_hash[32], uint8_t *cls);
    /* HN-6 */
    int (*held_status)(void *ctx, const uint8_t payment_hash[32], gz_hn_held_t *out);
    /* HN-7 */
    int (*info)(void *ctx, gz_hn_info_t *out);
    /* HN-8: 0 with *out filled; positive: the node answered, not an invoice it
     * reads; negative: no answer (review B of #279, M-b1) */
    int (*decode)(void *ctx, const char *invoice, gz_hn_decoded_t *out);
} gz_hn_port_t;

/* The engine's view of its node. */
typedef struct {
    const gz_hn_port_t *port;
    char network[GZ_HN_NETWORK_LEN];   /* the wallet's own network, as the wallet's setting names it */
    uint8_t node_id[33];               /* the ext_node_id the operator confirmed (HN-7b) */
    uint8_t seen_id[33];               /* the key the node reported at start */
    uint8_t started;                   /* gz_hn_start answered */
    uint8_t wrong_network;             /* HN-7a: the port is stopped */
    uint8_t id_changed;                /* HN-7b: wider payments stopped until gz_hn_confirm_node_id */
    uint8_t records_current;           /* host-node.md 4, H22: the guard has proved the records current */
} gz_hn_t;

/* Start the link: ask `info` and compare the node's network with the
 * wallet's `network` (any other stops the port) and its key with
 * `known_id`, the key last confirmed (NULL on the first start: the reported
 * key is taken). `records_current` 0 after a restore until the guard proves
 * them (gz_hn_records_current). Returns GZ_HN_OK, or GZ_HN_NODE_UNREADY when
 * the node did not answer, is on another network, or reports another key. */
uint8_t gz_hn_start(gz_hn_t *h, const gz_hn_port_t *port, const char *network, const uint8_t known_id[33],
                    int records_current);
/* HN-7b: the operator confirms the key the node now reports. */
void gz_hn_confirm_node_id(gz_hn_t *h);
/* H22: the restore guard proved the host's records current. */
void gz_hn_records_current(gz_hn_t *h);

/* HN-7a: GZ_HN_OK when the node may pay or hold now: started, on the
 * wallet's network, its key the confirmed one, synced, its tip within 2
 * blocks of `host_tip`; else GZ_HN_NODE_UNREADY. `info` (may be NULL)
 * receives the node's answer. */
uint8_t gz_hn_ready(const gz_hn_t *h, uint32_t host_tip, gz_hn_info_t *info);

/* HN-1 with HN-1a, HN-1b, HN-1c: pay `invoice` for `payment_hash`, exactly
 * `amt_msat`, within `fee_limit_msat` and `cltv_limit` (blocks from the
 * node's tip; payment.md PW-8 step 5), in one part. `limit_tip` is the tip
 * the limit was counted from (max(tip, node tip) at PW-8 step 5): if the
 * node's tip has moved past it, the limit is lowered by the difference, so
 * the node's expiry stays at most h_in − Δ_pay (review A of #279, L-2). In
 * order:
 *   - refused GZ_HN_NODE_UNREADY, nothing asked of the node, when the
 *     adapter cannot enforce the limits, the records are not proved current,
 *     gz_hn_ready fails, or the lowered limit would be 0;
 *   - `track` first, always, before anything else that could fail: a
 *     payment the node knows (in flight, succeeded or failed) is reported
 *     and never started again; no answer: NO_ANSWER (review B, M-b1);
 *   - the invoice decoded by the node must name `payment_hash` and
 *     `amt_msat` on the wallet's network, else GZ_HN_INVOICE_REFUSED; a
 *     decode with no answer is NO_ANSWER;
 *   - then `pay`. No answer, `already_paid` or `node_unready` from the call:
 *     `track` decides. A failure is reported only when the node itself says
 *     the payment failed, or answered node_unready and then knows none.
 *     A pay that got no answer, followed by track's `unknown`, is NO_ANSWER,
 *     never UNKNOWN: the request may still reach the node late (review A of
 *     #279, L-1). The engine keeps tracking and neither fails the member
 *     back nor pays again until track answers or gz_hn_lost_pay_final.
 * A SUCCEEDED answer counts only with SHA256(preimage) = payment_hash;
 * otherwise `track` decides, and a wrong preimage there is NO_ANSWER
 * (review B, M-b2). A SUCCEEDED with a route fee above fee_limit_msat sets
 * fee_over_limit (L-b3).
 * The result is never FAILED for a payment the node may still make. */
void gz_hn_pay(const gz_hn_t *h, uint32_t host_tip, uint32_t limit_tip, const uint8_t payment_hash[32],
               const char *invoice, uint64_t amt_msat, uint64_t fee_limit_msat, uint32_t cltv_limit,
               uint32_t timeout_s, gz_hn_pay_res_t *out);
/* After a pay sent at `sent_at`, at host tip `sent_tip`, got no answer: 1
 * once a track's `unknown` means the node can no longer start it, that is
 * when `now` is at least GZ_HN_LATE_SLACK_S past both the invoice's expiry
 * (`inv_expires_at`, timestamp + expiry) and sent_at + timeout_s, AND the
 * chain has moved on with it: `tip` at least `sent_tip` + max(2, that span /
 * 1,200 s), half the blocks the span should hold, so a wall clock jumping
 * forward alone never makes it final (review B of #279, L-b2). A node
 * refuses to start a payment of an expired invoice [U, HN-OP-1]. */
int gz_hn_lost_pay_final(uint64_t sent_at, uint32_t sent_tip, uint32_t timeout_s, uint64_t inv_expires_at,
                         uint64_t now, uint32_t tip);
/* HN-2: as the node answers (NO_ANSWER when none). */
void gz_hn_track(const gz_hn_t *h, const uint8_t payment_hash[32], gz_hn_pay_res_t *out);

/* HN-3 with HN-3a (the hash only) and HN-3b: a hold invoice for
 * `payment_hash`, `amt_msat`, at most `expiry_s`, min_final_cltv_expiry_delta
 * exactly `c_ext`, `description_hash` (32 bytes, or NULL). The string the
 * node returns is decoded again and refused unless every field is the
 * engine's, its timestamp at most `now` + GZ_HN_CLOCK_SLACK_S, the payee the
 * confirmed key and the network the wallet's; a refused one is cancelled at
 * the node at once, and so is one whose answer was lost (review A of #279,
 * L-3, L-4) while `held_status` shows it open or unknown; an accepted or
 * settled hold for the hash is never cancelled here (review B, L-b1). The
 * engine never asks again for a hash whose string it delivered. GZ_HN_OK with `out` NUL-terminated; else the class (`out`
 * emptied): GZ_HN_NODE_UNREADY when not ready (nothing asked) or no answer
 * came. */
uint8_t gz_hn_hold_invoice(const gz_hn_t *h, uint32_t host_tip, uint64_t now, const uint8_t payment_hash[32],
                           uint64_t amt_msat, uint64_t expiry_s, uint32_t c_ext, const uint8_t *description_hash,
                           char *out, size_t cap);
/* HN-4, HN-4a: GZ_HN_OK (settled, also when already settled), GZ_HN_CANCELLED
 * (the node had cancelled it: the host's loss, which the engine journals),
 * GZ_HN_NODE_UNREADY before the records are proved current or when no
 * answer came (the engine retries), or the node's class. */
uint8_t gz_hn_settle(const gz_hn_t *h, const uint8_t preimage[32]);
/* HN-5, HN-5a: always allowed, idempotent. GZ_HN_OK, GZ_HN_NODE_UNREADY when
 * no answer came (the engine retries), or the node's class. */
uint8_t gz_hn_cancel(const gz_hn_t *h, const uint8_t payment_hash[32]);
/* HN-6: GZ_HN_OK with *out, or GZ_HN_NODE_UNREADY when no answer came. */
uint8_t gz_hn_held_status(const gz_hn_t *h, const uint8_t payment_hash[32], gz_hn_held_t *out);

/* HN-9b, payment.md PW-16: 1 when a held public payment accepted at
 * `accepted_at` must be ended now (failed toward the member if still
 * uncommitted, and cancelled at the node): `hold_max_s` (never above 600 s)
 * has passed, the clock reads before `accepted_at`, or
 * `tip > h_ext − Δ_ext − c_m` (no offer could pass the member's L8). */
int gz_hn_hold_due(uint64_t accepted_at, uint64_t now, uint32_t hold_max_s, uint32_t tip, uint32_t h_ext,
                   uint32_t delta_ext, uint32_t c_m);

/* payment.md PW-22: the BOLT 4 code the host fails the member's payment
 * back with, for a final failure of class `cls` (the node's own failure
 * message is never passed on). */
uint16_t gz_hn_fail_code(uint8_t cls);

#ifdef __cplusplus
}
#endif

#endif

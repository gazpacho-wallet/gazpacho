/* Payments out to the wider network, piece 1: the host's signed quote and
 * the arithmetic both sides run on it (spec/payment.md Part 2, sections 17
 * to 19: PW-1, PW-3, PW-4, PW-5, PW-8 steps 2 to 6). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 *
 * What is here: the quote's 165 signed bytes and digest (vector PW-V1); its
 * BIP 340 check under the host's long-term key; the host's quote from figures
 * it is given; the member's checks of a quote and the expiry `h_in` it then
 * pays with; the host's checks of the member's add and the CLTV limit it
 * hands its node. Pure functions: no record, no message, no node call.
 *
 * What is not here (later pieces): the messages (messages.md 14.11, vectors
 * PW-V3 to PW-V6), the journal records (P2's quote, P8, P9), the onion's
 * quote TLV, the payment engine's use of these (PW-8 steps 1 and 1a, the
 * channel engine's state), the node's port and its fake (host-node.md), the
 * receiving side (sections 20 and 21), and the signing of the quote, which is
 * the signer's (the caller signs `gz_pw_quote_digest`).
 *
 * Money: no figure a member pays is chosen here. `host_fee` is the frozen
 * terms' fee (types 66, 68), `route_fee_limit` and the route's time lock are
 * the caller's (the host's policy for them is not built: PW-3 "from a route
 * probe or an estimate"), and the member pays exactly the quoted total in
 * msat. */
#ifndef GAZPACHO_PAYMENT_EXT_H
#define GAZPACHO_PAYMENT_EXT_H

#include "gazpacho/payment.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GZ_PW_QUOTE_SIGNED_LEN 165u   /* PW-3's S */
#define GZ_PW_QUOTE_TTL 60u           /* QUOTE_TTL, s (PW-3) */
#define GZ_PW_MEMBER_MARGIN_S 5u      /* PW-4 step 6: refused from quote_expiry − 5 s */
#define GZ_PW_HOST_GRACE_S 30u        /* PW-8 step 2: accepted until quote_expiry + 30 s */
#define GZ_PW_CLOCK_SLACK_S 30u       /* PW-4 step 6, D-273-2 (tentative): quote_expiry at most now + QUOTE_TTL + 30 s */
#define GZ_PW_NODE_TIP_SKEW 2u        /* host-node.md HN-7a: the node's tip within 2 of the host's */

/* BOLT 4 codes of PW-22 beyond Part 1's (gazpacho/payment.h) [U, PW-OP-4] */
enum {
    GZ_PW_F_PERMANENT_NODE_FAILURE = 0x4002,
    GZ_PW_F_TEMPORARY_NODE_FAILURE = 0x2002
};

/* PW-OP-1's new reasons, numbered after local-api.md 17's (gazpacho/payment.h
 * GZ_PAY_WHY_*); the API shows them once local-api.md lists them, `failed`
 * until then. */
enum {
    GZ_PW_WHY_QUOTE_MISMATCH = 32,
    GZ_PW_WHY_QUOTE_EXPIRED = 33,
    GZ_PW_WHY_QUOTE_ABOVE_CONFIRMED = 34
};

/* PW-3's refusal codes in ext_quote */
enum {
    GZ_PW_REFUSE_NO_ROUTE = 1,
    GZ_PW_REFUSE_INVOICE = 2,
    GZ_PW_REFUSE_PAUSED = 3,
    GZ_PW_REFUSE_AMOUNT = 4
};

/* The signed quote, PW-3's fields in its order. */
typedef struct {
    uint8_t channel_id[32];
    uint8_t quote_id[32];
    uint8_t payment_hash[32];
    uint64_t amt_out_msat;
    uint64_t route_fee_limit_msat;
    uint64_t host_fee_msat;
    uint32_t cltv_budget;            /* blocks: the node's route room plus K_out (PW-D13) */
    uint64_t quote_expiry;           /* Unix seconds */
    uint8_t ext_node_id[33];
    uint8_t sig[64];                 /* quote_sig */
} gz_pw_quote_t;

/* S, exactly 165 bytes, integers big-endian (messages.md 1). */
void gz_pw_quote_signed_bytes(const gz_pw_quote_t *q, uint8_t out[GZ_PW_QUOTE_SIGNED_LEN]);
/* TH("gazpacho/ext-quote", S): what the host's long-term key signs. */
void gz_pw_quote_digest(const gz_pw_quote_t *q, uint8_t out[32]);
/* 1 if q->sig is a BIP 340 signature of the digest under host_id (compressed;
 * its x-only key), else 0. */
int gz_pw_quote_sig_ok(const secp256k1_context *ctx, const uint8_t host_id[33], const gz_pw_quote_t *q);

/* Δ_pay(m) = Δ_in(m) + K_out (PW-8 step 5, PW-D12): the host's side only. */
uint32_t gz_pw_pay_delta(uint32_t n, uint32_t A, uint32_t B, uint32_t M_host, uint32_t K_out);
/* h_in = tip + cltv_budget + Δ_in(m) + PAY_PAD (PW-5): the member's own tip
 * and tree, and the signed budget. 0 when it would not fit 32 bits. */
uint32_t gz_pw_h_in(uint32_t tip, uint32_t cltv_budget, uint32_t n, uint32_t A, uint32_t B, uint32_t M_host);

/* ---- the host (writer, PW-3) ---- */

/* What the host quotes from: the decoded invoice and its own figures. */
typedef struct {
    uint8_t payment_hash[32];
    uint64_t amt_out_msat;           /* the invoice's amount */
    uint32_t c;                      /* the invoice's min_final_cltv_expiry_delta */
    uint64_t route_fee_limit_msat;   /* the caller's (a route probe or an estimate) */
    uint32_t route_cltv;             /* blocks of route time lock the host allows its node, at least c */
    uint32_t K_out;                  /* the node's outgoing margin (PW-2 terms; placeholder 24 until measured) */
} gz_pw_quote_ask_t;

/* The host's quote, unsigned (q->sig zeroed): host_fee from the member's
 * channel's frozen terms (c->fee_base_msat, c->fee_ppm), cltv_budget =
 * route_cltv + K_out, quote_expiry = now + QUOTE_TTL. Returns 0, or a PW-3
 * refusal code: GZ_PW_REFUSE_AMOUNT outside payment_min_sat to
 * payment_max_sat; GZ_PW_REFUSE_NO_ROUTE when the budget passes
 * CLTV_MAX − Δ_in(m) − PAY_PAD, or route_cltv is below the invoice's c. */
uint8_t gz_pw_quote_make(const gz_pay_chan_t *c, const uint8_t channel_id[32], const uint8_t quote_id[32],
                         const uint8_t ext_node_id[33], uint64_t now, const gz_pw_quote_ask_t *a, gz_pw_quote_t *q);

/* ---- the member (reader, PW-4 steps 2 to 7, PW-5) ---- */

/* What the member pays with, from its own figures and the quote. */
typedef struct {
    uint64_t amt_in_msat;            /* amt_out + route_fee_limit + host_fee: the add's amount */
    uint32_t h_in;                   /* the add's expiry (PW-5) */
    uint32_t outgoing_cltv;          /* the onion's outgoing_cltv_value: h_in − Δ_in(m) (PW-6) */
} gz_pw_pay_t;

/* The member's checks of a quote for the decoded invoice `inv` (PW-4 step 1,
 * the invoice's own checks and "no payment for the hash", are the payer's,
 * gz_pay_check's, run first): GZ_PAY_WHY_NONE with `out` filled, or the
 * reason, in PW-4's order. `channel_id` and `c` are the member's own channel;
 * `routing_limit_msat` the person's limit on fees for this amount;
 * `can_send_msat` what the channel can send; `confirmed_msat` the total the
 * person confirmed for this invoice (PW-5), 0 when none yet. Step 6 also
 * refuses (GZ_PW_WHY_QUOTE_MISMATCH) a quote_expiry past now + QUOTE_TTL +
 * GZ_PW_CLOCK_SLACK_S (D-273-2, tentative, Slice 5 piece 2). */
uint8_t gz_pw_quote_check(const secp256k1_context *ctx, const gz_pay_chan_t *c, const uint8_t channel_id[32],
                          const gz_pay_invoice_t *inv, const gz_pw_quote_t *q, uint64_t routing_limit_msat,
                          uint64_t can_send_msat, uint64_t confirmed_msat, uint32_t tip, uint64_t now,
                          gz_pw_pay_t *out);

/* ---- the host (PW-8 steps 2 to 6) ---- */

/* The host's own record of a quote it issued (its signed figures plus the
 * invoice's c, which the signature does not carry). */
typedef struct {
    gz_pw_quote_t q;
    uint32_t inv_c;
} gz_pw_issued_t;

/* The member's add as the host reads it. */
typedef struct {
    uint8_t channel_id[32];
    uint8_t payment_hash[32];
    uint64_t amount_msat;
    uint32_t cltv_expiry;            /* h_in */
    uint64_t amt_to_forward_msat;    /* the onion's */
} gz_pw_add_t;

/* The host's checks of an add carrying a quote id, PW-8 steps 2 to 6 (steps
 * 1 and 1a, the onion and the payer's channel engine, are the engine's):
 * 0 with *node_cltv_limit set (blocks from the node's tip, HN-1), or the
 * BOLT 4 code of PW-22 to fail it back with. The limit is h_in − Δ_pay −
 * max(tip, node_tip), capped at the quoted route room cltv_budget − K_out +
 * PAY_PAD (D-273-1, tentative, Slice 5 piece 2), and at least c + 1. `iss` is the host's record of
 * the quote named (NULL: unknown); `quote_used` 1 when an ext_pay names it;
 * `hash_busy` 1 when another ext_pay for the hash is pending or succeeded;
 * `c` the payer's channel; `tip` the host's counted tip, `node_tip` its
 * node's (HN-7). */
uint16_t gz_pw_host_check(const gz_pay_chan_t *c, const gz_pw_issued_t *iss, int quote_used, int hash_busy,
                          const gz_pw_add_t *add, uint32_t K_out, uint32_t tip, uint32_t node_tip, uint64_t now,
                          uint32_t *node_cltv_limit);

#ifdef __cplusplus
}
#endif

#endif

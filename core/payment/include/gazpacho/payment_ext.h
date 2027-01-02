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
    GZ_PW_WHY_QUOTE_ABOVE_CONFIRMED = 34,
    /* Slice 5 piece 3: PW-22's and PW-13's */
    GZ_PW_WHY_NO_ROUTE_IN_QUOTE = 35,
    GZ_PW_WHY_PAYEE_REFUSED = 36,
    GZ_PW_WHY_BAD_HOST_INVOICE = 37
};

/* PW-3's refusal codes in ext_quote */
enum {
    GZ_PW_REFUSE_NO_ROUTE = 1,
    GZ_PW_REFUSE_INVOICE = 2,
    GZ_PW_REFUSE_PAUSED = 3,
    GZ_PW_REFUSE_AMOUNT = 4
};

/* The signed quote, PW-3's fields in its order: gz_pw_quote_t, in
 * gazpacho/payment.h (the records keep it). */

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


/* ---- the hold invoice's signature (PW-12 step 4, vector PW-V2) ---- */

#define GZ_PW_C_EXT_MAX 288u          /* C_EXT_MAX (PW-13 step 4) */

/* TH("gazpacho/ext-invoice", S), S = channel_id ‖ payment_hash ‖ amt_ext (u64)
 * ‖ fee_in (u64) ‖ c_ext (u16) ‖ ext_node_id (33) ‖ the invoice string's
 * bytes, no length prefix. */
void gz_pw_invoice_digest(const uint8_t channel_id[32], const uint8_t payment_hash[32], uint64_t amt_ext_msat,
                          uint64_t fee_in_msat, uint16_t c_ext, const uint8_t ext_node_id[33], const char *inv,
                          uint8_t out[32]);
/* 1 if sig is a BIP 340 signature of that digest under host_id (compressed). */
int gz_pw_invoice_sig_ok(const secp256k1_context *ctx, const uint8_t host_id[33], const uint8_t channel_id[32],
                         const uint8_t payment_hash[32], uint64_t amt_ext_msat, uint64_t fee_in_msat, uint16_t c_ext,
                         const uint8_t ext_node_id[33], const char *inv, const uint8_t sig[64]);

/* ==== Slice 5 piece 3: the payment engine's wider payments ====
 *
 * The engine of gazpacho/payment.h, on both sides, with the host's node
 * behind gazpacho/host_node.h (cfg.node). Every record of payment.md 25 is
 * saved before what it guards:
 *   P2  the member's payment_out with the signed quote, before its add;
 *   P8  the host's ext_pay, before the node's pay (HN-1): the node is called
 *       at the engine's next call, after the caller has run the SAVE;
 *   P9  ext_pay_result, before the fulfil or the failure toward the member;
 *   P10 ext_hold, before the node's hold_invoice (HN-3), likewise deferred;
 *   P11 ext_hold_add, before the offer toward the member;
 *   P12 ext_hold_end with the preimage on receipt of the member's fulfil,
 *       before the node's settle (HN-4), likewise deferred.
 * Restart (payment.md 25, D-s5p2-7): an ext_pay with no result is only
 * tracked (HN-2), never paid again: the record's existence means the node
 * may have been asked, and a request that got no answer may still reach
 * it. track's `unknown` becomes a failure only at gz_hn_lost_pay_final.
 * In flight, nothing is failed back, whatever the time (PW-9 step 5). A
 * hash with an ext_pay on record, whatever its end, is never paid again
 * (D-s5p2-8, as built). A host not proved current (H22) pays, settles,
 * offers and quotes nothing (D-s5p2-9, as built).
 *
 * Money: no figure a member pays is chosen here. route_fee_limit and the
 * route's time lock are the caller's (gz_pw_quote_ask_t); fee_in is the
 * frozen terms' (PW-D4); amounts that are not whole satoshis on the
 * member's channel are refused, never rounded (D-s5build-3 (a)). */

/* The member's ext_invoice_request (PW-11 step 2). */
typedef struct {
    uint8_t channel_id[32];
    uint8_t payment_hash[32];
    uint64_t amt_ext_msat;           /* what the public payer pays */
    uint64_t expiry_s;
    uint32_t c_m;
    uint8_t payment_secret[32];
    uint8_t has_dh;
    uint8_t dh[32];                  /* the description hash, if any */
} gz_pw_hold_req_t;

/* The host's ext_invoice as the member reads it (PW-13). The string's
 * decoding and its own signature are the caller's codec (as gz_pay_send's
 * PM-4): `d` is what it decoded, `decoded_ok` 1 when its signature verified. */
typedef struct {
    const char *inv;
    uint8_t decoded_ok;
    gz_hn_decoded_t d;
    uint64_t fee_in_msat;
    uint32_t c_ext;
    uint8_t ext_node_id[33];
    uint8_t invoice_sig[64];
} gz_pw_hold_inv_t;

/* ---- the host ---- */

/* PW-3: a quote for `invoice` on the member's channel `ch`. The node decodes
 * the string (HN-8): it must name a's hash, amount and c on the wallet's
 * network and not be expired; a hash with an ext_pay on record is refused
 * (refusal 2). The quote id is drawn from the secret class. The issued quote
 * is saved, then RETURN: q (unsigned: the caller signs gz_pw_quote_digest
 * with the host's long-term key) may be sent only after the actions up to
 * RETURN. GZ_PAY_E_REFUSED with *refusal (PW-3's codes): 3 when the node is
 * not ready, the channel cannot pay or the host is not proved current; 4
 * when amt_in is not whole satoshis. */
gz_pay_err_t gz_pay_ext_quote(gz_pay_t *p, uint32_t ch, const char *invoice, const gz_pw_quote_ask_t *a,
                              gz_pw_quote_t *q, uint8_t *refusal, gz_pay_out_t *out);
/* PW-12: the member asks for a hold invoice. Checks (step 1), then ext_hold
 * (P10) saved; the node is asked at the next call, and GZ_PAY_ACT_EXT says
 * when the answer is ready (gz_pay_ext_hold_answer). A request for a hash
 * already asked on the same channel returns GZ_PAY_OK and does nothing (the
 * engine never asks the node twice for one hash); on another channel it is
 * refused with *refusal 2. GZ_PAY_E_REFUSED with *refusal 2, 3 or 4. */
gz_pay_err_t gz_pay_ext_hold_request(gz_pay_t *p, uint32_t ch, const gz_pw_hold_req_t *r, uint8_t *refusal,
                                     gz_pay_out_t *out);
/* The hold for `hash`: inv is the string to sign (gz_pw_invoice_digest) and
 * send once state is OPEN or later; state END with end REFUSED: refused. */
const gz_pay_xhold_t *gz_pay_ext_hold_answer(const gz_pay_t *p, const uint8_t hash[32]);
/* The host's ext_pay for `hash`, or NULL. */
const gz_pay_ext_t *gz_pay_ext_find(const gz_pay_t *p, const uint8_t hash[32]);

/* ---- the member ---- */

/* PW-4, PW-5, PW-6, PW-7: pay `inv` (decoded by the caller's codec, PM-4's
 * codec checks the caller's) with the host's signed quote `q`: PW-4's checks
 * (gz_pw_quote_check), then payment_out with the quote (P2) saved, then
 * update_add_htlc of amt_in with expiry h_in and a one-hop onion to the
 * host carrying the quote id. `confirmed_msat` the total the person
 * confirmed (PW-5), 0 when none yet. Idempotent by request_id; a hash paid
 * or pending is refused GZ_PAY_WHY_ALREADY_PAID. No record free: as
 * gz_pay_send (PM-4a). */
gz_pay_err_t gz_pay_ext_send(gz_pay_t *p, uint32_t ch, const uint8_t request_id[GZ_PAY_REQ_LEN],
                             const gz_pay_invoice_t *inv, const gz_pw_quote_t *q, uint64_t routing_limit_msat,
                             uint64_t confirmed_msat, uint8_t *why, gz_pay_out_t *out);
/* PW-11: an invoice to be paid from the wider network on channel `ch`: the
 * public payer pays amt_ext_msat, the member receives amt_ext − fee_in (the
 * frozen terms' fee, PW-D4), which PM-3's room must hold. The invoice record
 * (P1, kind external) is saved, then RETURN: `req` may be sent only after.
 * `dh` the description hash or NULL. */
gz_pay_err_t gz_pay_ext_invoice(gz_pay_t *p, uint32_t ch, uint64_t amt_ext_msat, uint64_t expires_in_s,
                                const uint8_t *dh, gz_pw_hold_req_t *req, uint8_t *why, gz_pay_out_t *out);
/* PW-13: the member's check of the host's hold invoice for its invoice of
 * hi->d.payment_hash, `network` the wallet's. Refused GZ_PW_WHY_BAD_HOST_INVOICE
 * with nothing saved; else the checked string journaled in the invoice
 * record (SAVE), then RETURN: it may be shown only after. */
gz_pay_err_t gz_pay_ext_invoice_accept(gz_pay_t *p, uint32_t ch, const gz_pw_hold_inv_t *hi, const char *network,
                                       uint8_t *why, gz_pay_out_t *out);

#ifdef __cplusplus
}
#endif

#endif

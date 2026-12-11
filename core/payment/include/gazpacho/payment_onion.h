/* The payment engine's onion port bound to the BOLT 4 onion (core/onion;
 * docs/SLICE-2-PLAN.md SL2-C4b's glue). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers.
 *
 * The payer's build draws a fresh session key from the randomness port for
 * every onion (a re-add builds a new one, payment.md 9) and wipes it. The
 * associated data is the payment hash. A peel's ECDH is the signer's: the
 * host's long-term key, or a member's node_key(ch) (PM-6). */
#ifndef GAZPACHO_PAYMENT_ONION_H
#define GAZPACHO_PAYMENT_ONION_H

#include "gazpacho/onion.h"
#include "gazpacho/payment.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const secp256k1_context *secp;
    gz_onion_ecdh_t ecdh;            /* the signer's */
    gz_pay_random_t random;          /* session keys */
} gz_pay_bolt4_t;

/* Fill `port` (ctx = g, which must outlive it). */
void gz_pay_bolt4_port(gz_pay_bolt4_t *g, gz_pay_onion_t *port);

#ifdef __cplusplus
}
#endif

#endif

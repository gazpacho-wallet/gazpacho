/* The BOLT 4 onion (spec/payment.md PM-6; docs/SLICE-2-PLAN.md SL2-C4b).
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * Gazpacho's own Sphinx packet: upstream's onion.c failed its review
 * (docs/reviews/review-onion-upstream.md), so this is S2-D6's option (b).
 * It is held to BOLT 4's test vector (bolts 191462825a, bolt04/onion-test.json).
 *
 *   - build: the payer's. ECDH with the session key (secp256k1), the
 *     blinded ephemeral keys, the `pad` key's starting bytes, the filler,
 *     and an HMAC per layer over hop_payloads ‖ associated data (the
 *     payment hash).
 *   - peel: a hop's. The ECDH with the node key is a port (the signer's),
 *     so no node key enters the core. The HMAC is checked in constant time
 *     before anything is read; the final hop is the one whose next HMAC is
 *     all zeros (BOLT 4 "Onion Decryption").
 *   - the hop payload: BOLT 4's TLV records 2, 4, 6 and 8, read under BOLT
 *     1's rules (types strictly increasing, minimal BigSize, minimal tu64
 *     and tu32, an unknown even type refused).
 *
 * Not here: failure packets (the failure code travels beside the message,
 * spec/payment.md), route blinding, the replay check on a seen HMAC.
 *
 * Pure core: strict C11, no allocation, no I/O; ChaCha20 (RFC 8439) and
 * HMAC-SHA256 (RFC 2104 over core/signing's SHA-256) are its own. */
#ifndef GAZPACHO_ONION_H
#define GAZPACHO_ONION_H

#include <stddef.h>
#include <stdint.h>
#include <secp256k1.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GZ_ONION_LEN 1366u        /* version, point, hop_payloads, hmac */
#define GZ_ONION_HOPS_LEN 1300u   /* hop_payloads */
#define GZ_ONION_MAX_HOPS 20u

typedef enum {
    GZ_ONION_OK = 0,
    GZ_ONION_E_ARG,               /* a bad argument, or the payloads do not fit */
    GZ_ONION_E_VERSION,           /* version not 0 */
    GZ_ONION_E_KEY,               /* the point is not a valid public key */
    GZ_ONION_E_HMAC,              /* the HMAC differs */
    GZ_ONION_E_PAYLOAD,           /* the hop payload is malformed */
    GZ_ONION_E_ECDH               /* the ECDH port failed */
} gz_onion_err_t;

/* ---- the primitives (exposed for their vectors) ---- */

/* XOR `len` bytes of `buf` with ChaCha20's stream (RFC 8439 2.4) from block
 * `counter` under `key` and `nonce`. */
void gz_onion_chacha20(const uint8_t key[32], uint32_t counter, const uint8_t nonce[12], uint8_t *buf, size_t len);
/* HMAC-SHA256 (RFC 2104) of the two parts m1 ‖ m2. */
void gz_onion_hmac(const uint8_t *key, size_t key_len, const uint8_t *m1, size_t n1, const uint8_t *m2, size_t n2,
                   uint8_t out[32]);

/* ---- the packet ---- */

typedef struct {
    uint8_t pubkey[33];           /* the hop's node id */
    const uint8_t *payload;       /* its TLV stream, without the length prefix */
    size_t len;                   /* at least 2 */
} gz_onion_hop_t;

/* Build the packet for hops[0..n) (hops[0] the first to peel it). The
 * session key must be a valid secret key; the caller draws it fresh for
 * every packet and wipes it. */
gz_onion_err_t gz_onion_build(const secp256k1_context *ctx, const uint8_t session_key[32], const gz_onion_hop_t *hops,
                              size_t n, const uint8_t *ad, size_t ad_len, uint8_t out[GZ_ONION_LEN]);

/* The peel's ECDH: ss = SHA256(compressed(point · node_key)) with the node
 * key of channel slot `ch`, as secp256k1_ecdh's default hash. 0 on success. */
typedef struct {
    void *ctx;
    int (*ecdh)(void *ctx, uint32_t ch, const uint8_t point[33], uint8_t ss[32]);
} gz_onion_ecdh_t;

typedef struct {
    uint8_t payload[GZ_ONION_HOPS_LEN];   /* this hop's TLV stream */
    size_t len;
    uint8_t final;                        /* the next HMAC is all zeros */
    uint8_t next[GZ_ONION_LEN];           /* not final: the packet for the next hop */
} gz_onion_peeled_t;

/* `in` must not overlap `out` (out->next in particular): `out` is cleared
 * before `in` is read, so an overlapping call fails closed, never open. */
gz_onion_err_t gz_onion_peel(const secp256k1_context *ctx, const gz_onion_ecdh_t *ecdh, uint32_t ch,
                             const uint8_t in[GZ_ONION_LEN], const uint8_t *ad, size_t ad_len, gz_onion_peeled_t *out);

/* ---- the hop payload (BOLT 4 "payload format") ---- */

typedef struct {
    uint64_t amt_msat;            /* 2: amt_to_forward */
    uint32_t cltv;                /* 4: outgoing_cltv_value */
    uint8_t has_scid;             /* 6: short_channel_id */
    uint64_t scid;
    uint8_t has_payment_data;     /* 8: payment_data */
    uint8_t secret[32];
    uint64_t total_msat;
} gz_onion_payload_t;

#define GZ_ONION_PAYLOAD_MAX 64u  /* the largest this writes: 2 + 8, 2 + 4, 2 + 8, 2 + 40 */

/* Write records 2, 4, then 6 or 8 (whichever is present), minimally. The
 * length in *len. */
gz_onion_err_t gz_onion_payload_write(const gz_onion_payload_t *p, uint8_t out[GZ_ONION_PAYLOAD_MAX], size_t *len);
/* Read under BOLT 1's rules and BOLT 4's for the hop: 2 and 4 required; a
 * hop that is not final needs 6 and has no 8; the final hop has no 6. */
gz_onion_err_t gz_onion_payload_read(const uint8_t *in, size_t len, int final, gz_onion_payload_t *p);

#ifdef __cplusplus
}
#endif

#endif

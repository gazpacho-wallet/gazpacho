/* A stand-in for the signing engine's signer port (core/signing's
 * gz_sign_signer_t), for the engine's own tests only (S1-A A1a part 2,
 * D-s1a1b-7).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * The engine's tests run rounds of every shape the engine takes, most of
 * which are no tree the signer would sign (signer-process.md 5.12). This
 * stand-in signs any round the engine opens, with the keys a test gives it,
 * and checks nothing of the round (but C6 for a round_ack when strict,
 * below): the real checks are the signer's
 * (gz_sg_round_open, tests/signer). It lives here, under signer/, because it
 * makes nonces and signatures, which nothing outside signer/ may (the signer
 * boundary, tools/check-signer-boundary.sh). Never linked into a program. */
#ifndef GAZPACHO_SIGN_STANDIN_H
#define GAZPACHO_SIGN_STANDIN_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/signing.h"

/* A test's keys: party's secret under `scope` (factory 1: its factory key
 * for `terms_digest`, which may be NULL when only the contribution key is
 * asked; factory 0: its contribution key). 1 with `sk` filled, 0 for none. */
typedef int (*gz_sst_key_fn)(void *ctx, int factory, const uint8_t scope[32], const uint8_t *terms_digest,
                             uint8_t sk[32]);

typedef struct gz_sst gz_sst_t;

/* A stand-in for one party. `ctx` is the test's context (not randomised;
 * its illegal callback is the test's). `rnd` fills `n` bytes. NULL when
 * out of memory. */
gz_sst_t *gz_sst_new(const secp256k1_context *ctx, gz_sst_key_fn key, void *key_ctx,
                     void (*rnd)(void *ctx, uint8_t *out, size_t n), void *rnd_ctx);
/* Forget every round, as a signer that restarts with its program. */
void gz_sst_reset(gz_sst_t *s);
void gz_sst_free(gz_sst_t *s);
/* The port, every hook set, on `s`. */
void gz_sst_port(gz_sst_t *s, gz_sign_signer_t *out);

/* For tests: rounds opened and refused, nonces and partials made, finals
 * taken, and rounds open now; public keys given (pubs) and envelopes signed
 * (sign_msg), each call counted; round_acks refused by C6 when strict. */
typedef struct { uint32_t opened, refused, nonces, partials, finals, open_now, closed, pubs, signs, acks_refused; } gz_sst_counts_t;
gz_sst_counts_t gz_sst_counts(const gz_sst_t *s);
/* For tests: refuse every open (1) or none (0), as a signer whose own
 * checks refuse the round. */
void gz_sst_refuse_open(gz_sst_t *s, int refuse);
/* For tests: one fault from now on (0: none): a refused nonce, partial or
 * final; or a nonce attestation or partial signature with one bit wrong; or
 * a nonce, partial or envelope signature refused with a good one written out
 * all the same (the engine goes by the refusal, not by what it finds in the
 * buffer). */
enum { GZ_SST_REFUSE_NONCE = 1, GZ_SST_REFUSE_PARTIAL, GZ_SST_REFUSE_FINAL, GZ_SST_BAD_ATTEST, GZ_SST_BAD_PARTIAL,
       GZ_SST_REFUSE_NONCE_FILLED, GZ_SST_REFUSE_PARTIAL_FILLED, GZ_SST_REFUSE_SIGN_FILLED };
void gz_sst_fault(gz_sst_t *s, int fault);
/* For the routing tests: 1 to refuse a round_ack as the signer does (C6,
 * signer/round.c sg_ack_ok): only for an open round of the scope whose
 * partials this stand-in made, every final of its own items taken; a round
 * rebuilt at a start has none. 0 (the default): every ack is signed, as for
 * the engine's other tests, whose pinned transcripts restart members after
 * their partials. */
void gz_sst_strict_ack(gz_sst_t *s, int strict);
/* For the engine tests' "secrets never leave" check: every live secret
 * nonce as (8-byte little-endian serial, its 132 bytes); 0 if `cap` is too
 * small. */
size_t gz_sst_inspect(const gz_sst_t *s, uint8_t *out, size_t cap);

#endif

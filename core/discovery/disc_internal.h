/* Discovery's TLV reader and writer, shared by the listing (piece 1) and the
 * queries (piece 2). Internal to core/discovery. */
#ifndef GZ_DISC_INTERNAL_H
#define GZ_DISC_INTERNAL_H

#include "gazpacho/listing.h"

/* One record at *at: canonical BigSize type and length, the value inside
 * b[0..n). Advances *at; `start` gets where the type began. */
gz_disc_err_t gz_disc_tlv_next(const uint8_t *b, size_t n, size_t *at, uint64_t *type, size_t *start,
                               const uint8_t **v, size_t *len);
/* A record of type below 253 and length at most 65,535; the new length, or 0
 * if it does not fit in `cap`. */
size_t gz_disc_tlv_put(uint8_t *out, size_t at, size_t cap, uint8_t type, const uint8_t *v, size_t len);
void gz_disc_th(const char *tag, const uint8_t *b, size_t n, uint8_t out[32]);
int gz_disc_verify(const gz_tree_crypto_t *c, const uint8_t msg[32], const uint8_t pub[33], const uint8_t sig[64]);
int gz_disc_point_ok(const gz_tree_crypto_t *c, const uint8_t pub[33]);

#endif

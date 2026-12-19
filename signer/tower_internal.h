/* Shared by signer/tower.c (the tower's static key) and signer/tower_session.c
 * (a member's session keys, derived by the wallet's signer): the one table of
 * tower kinds. Private to signer/; never installed. */
#ifndef GAZPACHO_SIGNER_TOWER_INTERNAL_H
#define GAZPACHO_SIGNER_TOWER_INTERNAL_H

#include "gazpacho/signer_tower.h"

/* TH(tag(kind), pre), BIP 340's tagged hash; kind must be known and len its own. */
void gz_sg_tw_tagged(gz_sg_tw_kind kind, const uint8_t *pre, size_t len, uint8_t out[32]);
/* 1 for the five kinds a session key signs (1 to 5), 0 for every other value. */
int gz_sg_tw_kind_is_session(gz_sg_tw_kind kind);

#endif

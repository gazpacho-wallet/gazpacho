#ifndef GAZPACHO_SIGNER_TOWER_H
#define GAZPACHO_SIGNER_TOWER_H

/* The tower keys behind the signer boundary (spec/watchtower.md WT-8,
 * gap G25; docs/notes/signer.md 7.1). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers.
 *
 * Two keys sign tower messages, and only here:
 *   - the tower's static key (watchtower.md 3.1): its acknowledgements,
 *     check answers and status answers;
 *   - a member's session key toward one tower (3.1): its session_open,
 *     store, extend, delete and query requests.
 * Neither is a wallet key: neither is derived from the seed, and neither
 * ever signs a transaction or anything outside the tower's eight tags.
 *
 * A key enters through gz_sg_tw_key_import, from the store that holds it
 * (the tower's key file; the member's journal), as the seed enters the
 * signer from its seed source (signer.md 1). From then on the secret stays
 * in this library's guarded memory (sodium_malloc: mlock'd, no core dump,
 * guard pages) and no call returns it. Operations are typed: the caller
 * names the message kind and gives its preimage, and the signer checks the
 * preimage's length for that kind, the kind against the key's role, and
 * makes the tagged hash itself. A key can therefore never sign a bare
 * 32-byte digest, and a session key can never sign a tower answer (nor the
 * reverse). */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    GZ_SG_TW_ROLE_TOWER = 1,     /* the tower's static key */
    GZ_SG_TW_ROLE_SESSION = 2    /* a member's session key toward one tower */
} gz_sg_tw_role;

/* The message kinds, each with its tag (spec/PROTOCOL.md 8.2) and the exact
 * preimage length of watchtower.md 3.2, 5 and 6. */
typedef enum {
    GZ_SG_TW_SESSION = 1,   /* gazpacho/tower-session, 69 bytes, session key */
    GZ_SG_TW_STORE = 2,     /* gazpacho/tower-store,   53 bytes, session key */
    GZ_SG_TW_EXTEND = 3,    /* gazpacho/tower-extend,  85 bytes, session key */
    GZ_SG_TW_DELETE = 4,    /* gazpacho/tower-delete,  81 bytes, session key */
    GZ_SG_TW_QUERY = 5,     /* gazpacho/tower-query,  113 bytes, session key */
    GZ_SG_TW_ACK = 6,       /* gazpacho/tower-ack,     89 bytes, tower key */
    GZ_SG_TW_CHECK = 7,     /* gazpacho/tower-check,  112 bytes, tower key */
    GZ_SG_TW_STATUS = 8     /* gazpacho/tower-status, 104 bytes, tower key */
} gz_sg_tw_kind;

/* The longest preimage of any kind. */
#define GZ_SG_TW_PRE_MAX 113

typedef struct gz_sg_tw_key gz_sg_tw_key;

/* 1 when secret is a valid secp256k1 secret key (nonzero, below the order),
 * else 0. For the store that draws a new key: it draws random bytes until
 * this answers 1, writes them to its own file and imports them. */
int gz_sg_tw_secret_ok(const uint8_t secret[32]);

/* Takes a copy of secret into guarded memory, under role. NULL when the
 * role is unknown, the secret is not a valid key, or memory runs out. The
 * caller wipes its own copy. */
gz_sg_tw_key *gz_sg_tw_key_import(gz_sg_tw_role role, const uint8_t secret[32]);

/* Wipes and frees. NULL is allowed. */
void gz_sg_tw_key_free(gz_sg_tw_key *k);

gz_sg_tw_role gz_sg_tw_key_role(const gz_sg_tw_key *k);

/* The key's x-only public key (BIP 340, 32 bytes) and compressed key (33).
 * Either output may be NULL. 0 on success, -1 on failure (outputs zeroed). */
int gz_sg_tw_key_pubkeys(const gz_sg_tw_key *k, uint8_t xonly[32], uint8_t compressed[33]);

/* BIP 340 over TH(tag(kind), pre), deterministic (no auxiliary data). 0 on
 * success. -1, with sig zeroed, when: k is NULL; kind is unknown; len is
 * not the kind's length; the kind is not the role's (a session kind under
 * a tower key, or the reverse); or signing fails. */
int gz_sg_tw_sign(const gz_sg_tw_key *k, gz_sg_tw_kind kind, const uint8_t *pre, size_t len, uint8_t sig[64]);

/* The tag and preimage length of a kind, for callers that verify. NULL and
 * 0 for an unknown kind. */
const char *gz_sg_tw_kind_tag(gz_sg_tw_kind kind);
size_t gz_sg_tw_kind_len(gz_sg_tw_kind kind);

#ifdef __cplusplus
}
#endif

#endif

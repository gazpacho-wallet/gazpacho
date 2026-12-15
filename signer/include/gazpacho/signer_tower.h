#ifndef GAZPACHO_SIGNER_TOWER_H
#define GAZPACHO_SIGNER_TOWER_H

/* The tower keys behind the signer boundary (spec/watchtower.md WT-8,
 * gap G25; docs/notes/signer.md 7.1). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers.
 *
 * Two kinds of key sign tower messages, and only here:
 *   - the tower's static key (watchtower.md 3.1): its acknowledgements,
 *     check answers and status answers. It enters through
 *     gz_sg_tw_key_import from the tower's key file, in the gazpacho-tower
 *     service's own process, which holds no seed and no coins
 *     (docs/notes/signer-process.md 5.9, D-s1design-9);
 *   - a member's session key toward one tower and one factory (3.1): its session_open,
 *     store, extend, delete and query requests. Since B0-6 it is derived by
 *     the wallet's signer at m/254315617'/net'/9'/epoch'/t' (docs/notes/keys.md
 *     14) and used only by gz_sg_tw_session_sign: the program holds the
 *     session number t and the public key, never the secret (5.9).
 * Neither ever signs a transaction or anything outside the tower's eight tags.
 *
 * The secret stays in signer memory (the tower key: sodium_malloc, mlock'd,
 * no core dump, guard pages; a session key: derived per call and wiped) and
 * no call returns it. Operations are typed: the caller names the message
 * kind and gives its preimage, and the signer checks the preimage's length
 * for that kind, the kind against the key's role, and makes the tagged hash
 * itself. A key can therefore never sign a bare 32-byte digest, and a
 * session key can never sign a tower answer (nor the reverse). Every
 * signature draws 32 fresh bytes of aux_rand (decision K20) and is verified
 * before it is returned.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    GZ_SG_TW_ROLE_TOWER = 1,     /* the tower's static key */
    GZ_SG_TW_ROLE_SESSION = 2    /* a member's session key toward one tower and factory */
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

/* Takes a copy of secret into guarded memory, under role. Only
 * GZ_SG_TW_ROLE_TOWER is imported: NULL for GZ_SG_TW_ROLE_SESSION (a session
 * key is the wallet signer's own, gz_sg_tw_session_sign) or any other role,
 * a secret that is not a valid key, or no memory. The caller wipes its own
 * copy. */
gz_sg_tw_key *gz_sg_tw_key_import(gz_sg_tw_role role, const uint8_t secret[32]);

/* Wipes and frees. NULL is allowed. */
void gz_sg_tw_key_free(gz_sg_tw_key *k);

gz_sg_tw_role gz_sg_tw_key_role(const gz_sg_tw_key *k);

/* The key's x-only public key (BIP 340, 32 bytes) and compressed key (33).
 * Either output may be NULL. 0 on success, -1 on failure (outputs zeroed). */
int gz_sg_tw_key_pubkeys(const gz_sg_tw_key *k, uint8_t xonly[32], uint8_t compressed[33]);

/* BIP 340 over TH(tag(kind), pre), with 32 fresh bytes of aux_rand from
 * the system's random source (K20), verified before it is returned. 0 on
 * success. -1, with sig zeroed, when: k is NULL; kind is unknown; len is
 * not the kind's length; the kind is not the role's (a session kind under
 * the tower key); libsecp256k1's illegal-argument callback fired during
 * the call (signer-process.md 9, option (c)); or signing fails. */
int gz_sg_tw_sign(const gz_sg_tw_key *k, gz_sg_tw_kind kind, const uint8_t *pre, size_t len, uint8_t sig[64]);

/* The tag and preimage length of a kind, for callers that verify. NULL and
 * 0 for an unknown kind. */
const char *gz_sg_tw_kind_tag(gz_sg_tw_kind kind);
size_t gz_sg_tw_kind_len(gz_sg_tw_kind kind);

/* ---- a member's session keys, on the wallet's signer (signer-process.md
 * 5.9, requests 0x0801 to 0x0803) ----
 *
 * session key (member, toward one tower and one factory) = the BIP 32 secret key at
 *     m / 254315617' / net' / 9' / epoch' / t'          (every step hardened)
 * epoch is the signer's own restore epoch (gz_sg_config_t.epoch), so a
 * restore, which starts a new epoch, derives new session keys and none can
 * extend the old blobs (watchtower.md 2.4.1). t, the session number, is
 * allocated by the program, journalled before first use and never reused in
 * an epoch (one limit until the signer keeps its own state, S1-7: 5.9).
 *
 * Each returns GZ_SG_OK (0) or a gz_sg_err_t refusal (gazpacho/signer.h),
 * with every output zeroed on a refusal. They are defined by gazpacho_signer
 * (signer/tower_session.c), not by gazpacho_signer_tower. */
struct gz_signer;

/* The session numbers: 0 to GZ_SG_TW_T_LIMIT - 1. */
#define GZ_SG_TW_T_LIMIT 0x80000000u

/* 0x0801: session t's x-only (BIP 340) and compressed public keys (either
 * may be NULL, not both). Refusals: GZ_SG_E_ARG (no signer, both outputs
 * NULL, t not below GZ_SG_TW_T_LIMIT), GZ_SG_E_EPOCH (frozen),
 * GZ_SG_E_NO_SEED (locked). */
int gz_sg_tw_session_pub(struct gz_signer *sg, uint32_t t, uint8_t xonly[32], uint8_t compressed[33]);

/* 0x0802: BIP 340 by session t's key over TH(tag(kind), pre), with 32 fresh
 * bytes of aux_rand from the signer's random port (K20), verified before it
 * is returned. Checks, in order (5.9): 1. a live, unlocked signer, not
 * frozen: GZ_SG_E_NO_SEED or GZ_SG_E_EPOCH; 2. t below GZ_SG_TW_T_LIMIT:
 * GZ_SG_E_ARG; 3. kind is one of the five session kinds (1 to 5); a tower
 * kind (6 to 8) or any other value: GZ_SG_E_KIND; 4. len is exactly the
 * kind's length: GZ_SG_E_ARG. sig is zeroed on every refusal. */
int gz_sg_tw_session_sign(struct gz_signer *sg, uint32_t t, gz_sg_tw_kind kind, const uint8_t *pre, size_t len,
                          uint8_t sig[64]);

/* 0x0803: backup_root = TH("gazpacho/tower-backup-root", k), k the secret
 * at m / 254315617' / net' / 8' / 0' (docs/notes/keys.md 13; no epoch, so a
 * seed-only restore finds it again; given while frozen too, for the
 * restore's read). A symmetric read capability that signs nothing
 * (D-s1design-8). Refusals: GZ_SG_E_ARG, GZ_SG_E_NO_SEED. */
int gz_sg_tw_backup_root(struct gz_signer *sg, uint8_t root[32]);

#ifdef __cplusplus
}
#endif

#endif

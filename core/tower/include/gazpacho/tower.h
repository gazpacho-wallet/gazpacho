/* The key-less watchtower's library (spec/watchtower.md draft 2.1;
 * docs/design-2026-12/TOWER-BUILD.md pieces TB-L1 to TB-L6 and TB-M4's pure
 * half).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * No input or output, no clock and no randomness of its own: every random
 * value (a nonce, a shuffle seed) and every height comes from the caller, and
 * durability comes through a callback the caller implements (the program's
 * store, program/tower/). Allocation is with malloc and free.
 *
 * Parts:
 *   blob crypto      locators and keys of state, backup and factory backup
 *                    blobs; ChaCha20-Poly1305 (zero nonce) and XChaCha20 (2.1,
 *                    2.4, 2.4.1)
 *   transactions     a strict parser of the transactions a ladder holds and of
 *                    the triggers: txid, outpoints, values, sequence, size
 *   plaintext        the state blob's records: canonical build, parse (2.2)
 *   record checks    4.2 and 11's bounds (E8)
 *   engine           sessions, store, extend, delete, check, status,
 *                    backup_read, expiry, admission (3, 5, 6, 11)
 *   scheduler        the ladders in flight: per (session, blob, record), rung
 *                    0 first in a random order across sessions (4.2, 4.3, 11)
 *   factory backups  the member's j sequence: the scan, what to re-store, when
 *                    a factory counts (2.4.1)
 */
#ifndef GAZPACHO_TOWER_H
#define GAZPACHO_TOWER_H

#include <stddef.h>
#include <stdint.h>
#include <secp256k1.h>
#include "gazpacho/signer_tower.h"

/* ---------------------------------------------------------------- crypto */

#define GZ_TW_LOCATOR_LEN 16
#define GZ_TW_TAG_LEN 16      /* Poly1305 */
#define GZ_TW_XNONCE_LEN 24   /* XChaCha20 */
#define GZ_TW_TOWER_KEY_LEN 33

/* State blob (2.1): locator = T[0..16], key = SHA256(T), T in internal order. */
void gz_tw_state_locator(const uint8_t txid[32], uint8_t loc[GZ_TW_LOCATOR_LEN]);
void gz_tw_state_key(const uint8_t txid[32], uint8_t key[32]);
/* out holds len + 16 bytes. */
void gz_tw_state_seal(const uint8_t txid[32], const uint8_t *pt, size_t len, uint8_t *out);
/* 0 and len - 16 bytes in out, or -1 when authentication fails (out wiped). */
int gz_tw_state_open(const uint8_t txid[32], const uint8_t *ct, size_t len, uint8_t *out);

/* Backup blob (2.4): ref = u32 epoch || u32 channel index; counter i. */
void gz_tw_backup_locator(const uint8_t root[32], const uint8_t tower_key[33], const uint8_t ref[8],
                          uint64_t i, uint8_t loc[GZ_TW_LOCATOR_LEN]);
void gz_tw_backup_key(const uint8_t root[32], const uint8_t tower_key[33], const uint8_t ref[8],
                      uint64_t i, uint8_t key[32]);
/* Zero-nonce ChaCha20-Poly1305 under any 32-byte key (backup blobs). */
void gz_tw_seal_zero(const uint8_t key[32], const uint8_t *pt, size_t len, uint8_t *out);
int gz_tw_open_zero(const uint8_t key[32], const uint8_t *ct, size_t len, uint8_t *out);

/* Factory backup blob (2.4.1). blob = nonce || XChaCha20-Poly1305(...). */
void gz_tw_fb_locator(const uint8_t root[32], const uint8_t tower_key[33], uint64_t j,
                      uint8_t loc[GZ_TW_LOCATOR_LEN]);
void gz_tw_fb_key(const uint8_t root[32], const uint8_t tower_key[33], uint64_t j, uint8_t key[32]);
/* out holds 24 + len + 16 bytes; nonce from the caller's randomness. */
void gz_tw_fb_seal(const uint8_t key[32], const uint8_t nonce[GZ_TW_XNONCE_LEN], const uint8_t *pt,
                   size_t len, uint8_t *out);
/* 0 and len - 40 plaintext bytes in out, or -1. */
int gz_tw_fb_open(const uint8_t key[32], const uint8_t *blob, size_t len, uint8_t *out);

void gz_tw_sha256(const uint8_t *in, size_t len, uint8_t out[32]);
void gz_tw_tagged(const char *tag, const uint8_t *in, size_t len, uint8_t out[32]);

/* ---------------------------------------------------------- transactions */

#define GZ_TW_TX_MAX 100000u     /* a rung larger than this is refused */
#define GZ_TW_TX_MAX_IO 4096u

typedef struct gz_tw_txin {
    uint8_t prev_txid[32];
    uint32_t prev_vout;
    uint32_t sequence;
} gz_tw_txin;

typedef struct gz_tw_txout {
    uint64_t value;
    const uint8_t *spk;   /* points into the parsed bytes */
    size_t spk_len;
} gz_tw_txout;

typedef struct gz_tw_tx {
    uint32_t version;
    uint32_t locktime;
    size_t n_in, n_out;
    gz_tw_txin *in;       /* malloc'd; gz_tw_tx_free */
    gz_tw_txout *out;
    uint8_t txid[32];     /* internal order */
    uint64_t weight;
    uint64_t vsize;       /* ceil(weight / 4) */
} gz_tw_tx;

/* Parses exactly len bytes as one transaction from the chain, within
 * consensus bounds only: any size, any number of inputs and outputs the bytes
 * hold. 0, or -1 for anything malformed or trailing bytes. */
int gz_tw_tx_parse(const uint8_t *raw, size_t len, gz_tw_tx *tx);
/* The same, for a rung a member gave: also refuses more than GZ_TW_TX_MAX
 * bytes, more than GZ_TW_TX_MAX_IO inputs or outputs, an output script over
 * 10,000 bytes. */
int gz_tw_tx_parse_rung(const uint8_t *raw, size_t len, gz_tw_tx *tx);
void gz_tw_tx_free(gz_tw_tx *tx);
/* Parses the chain transaction at raw[*off] and advances *off (a block's
 * list), within consensus bounds only. */
int gz_tw_tx_parse_at(const uint8_t *raw, size_t len, size_t *off, gz_tw_tx *tx);

/* BIP 68 relative lock in blocks of an input's sequence: the lock, or 0 for
 * none (disable flag set). -1 for a time-based lock (refused in a rung). */
long gz_tw_seq_blocks(uint32_t sequence, uint32_t tx_version);

/* ------------------------------------------------------------- plaintext */

#define GZ_TW_KIND_PADDING 0
#define GZ_TW_KIND_HEADER 1
#define GZ_TW_KIND_LADDER 2
#define GZ_TW_KIND_OLD_STATE 3     /* reserved for 1.1.0 */

#define GZ_TW_TARGET_TO_LOCAL 0
#define GZ_TW_TARGET_PAYMENT 1
#define GZ_TW_TARGET_SECOND 2

#define GZ_TW_MAX_RUNGS 32
#define GZ_TW_MAX_LADDERS 49        /* 1 + 2 * 24 (E8) */
#define GZ_TW_MAX_TARGET2 24

typedef struct gz_tw_header {
    uint8_t version;          /* 1 */
    uint32_t send_by_delta;
    uint16_t rush;
} gz_tw_header;

typedef struct gz_tw_ladder {
    uint8_t target;
    uint8_t spent_txid[32];
    uint32_t spent_vout;
    uint8_t n_rungs;
    const uint8_t *rung[GZ_TW_MAX_RUNGS];   /* point into the plaintext */
    uint32_t rung_len[GZ_TW_MAX_RUNGS];
} gz_tw_ladder;

typedef struct gz_tw_record_in {   /* what a member's builder takes */
    uint8_t kind;                   /* 2 only; 3 is refused in 1.0.0 */
    gz_tw_ladder ladder;
} gz_tw_record_in;

/* Canonical build (2.2): header, then records in the order given, then one
 * kind-0 record padding to exactly blob_size. 0, or -1 when it does not fit,
 * a record is of kind 3 (1.0.0 builds none) or of any kind but 2, or a ladder
 * has 0 or more than 32 rungs. out holds blob_size bytes. */
int gz_tw_blob_build(const gz_tw_header *h, const gz_tw_record_in *recs, size_t n, size_t blob_size,
                     uint8_t *out);

typedef enum gz_tw_parse_status {
    GZ_TW_PARSE_OK = 0,
    GZ_TW_PARSE_NO_HEADER,        /* header missing, not first, or not version 1: nothing usable */
    GZ_TW_PARSE_TOO_MANY,         /* over 49 ladders or 24 target-2 ladders: bad_record as a whole (E8) */
    GZ_TW_PARSE_TRUNCATED         /* framing broke: the ladders before the break are kept */
} gz_tw_parse_status;

typedef struct gz_tw_parsed {
    gz_tw_header header;
    size_t n_ladders;
    gz_tw_ladder ladder[GZ_TW_MAX_LADDERS];
    uint8_t ladder_ok[GZ_TW_MAX_LADDERS];  /* 0: the ladder's body was malformed */
    size_t n_ignored;                      /* records of kinds the tower does not implement */
} gz_tw_parsed;

gz_tw_parse_status gz_tw_blob_parse(const uint8_t *pt, size_t len, gz_tw_parsed *out);

/* --------------------------------------------------------- record checks */

typedef enum gz_tw_check {
    GZ_TW_CHECK_OK = 0,
    GZ_TW_CHECK_TARGET,          /* unknown target */
    GZ_TW_CHECK_SPENT_TXID,      /* targets 0 and 1: spent_txid is not T */
    GZ_TW_CHECK_NO_OUTPUT,       /* the spent output does not exist */
    GZ_TW_CHECK_RUNG_PARSE,      /* a rung is not one complete transaction */
    GZ_TW_CHECK_SHAPE,           /* not one input and one output */
    GZ_TW_CHECK_OUTPOINT,        /* a rung spends another outpoint */
    GZ_TW_CHECK_LOCK,            /* a rung after rung 0 without a block lock, or locks decreasing */
    GZ_TW_CHECK_FEE,             /* a rung pays more than the spent value, or fees do not rise */
    GZ_TW_CHECK_EMPTY,
    GZ_TW_CHECK_ORDER            /* a target-2 ladder not right after a target-1 ladder of its blob (2.2, 4.2) */
} gz_tw_check;

/* Structural checks only (E8's cheap first pass): rungs parse, one input
 * and one output, the named outpoint, locks present and not decreasing. */
gz_tw_check gz_tw_check_structure(const gz_tw_ladder *l, const uint8_t trigger_txid[32]);
/* The fee check against the spent output's value: every rung's fee is
 * positive, and each rung's fee exceeds the rung below by at least
 * incr_sat_per_kvb * vsize / 1000 (rounded up), at a higher rate. */
gz_tw_check gz_tw_check_fees(const gz_tw_ladder *l, uint64_t spent_value, uint64_t incr_sat_per_kvb);
/* Both, with targets 0 and 1 checked against the trigger transaction T. */
gz_tw_check gz_tw_check_ladder(const gz_tw_ladder *l, const gz_tw_tx *trigger, uint64_t incr_sat_per_kvb);

/* lock_k of 2.2 (E5): 0 for k = 0 or R = 1. */
uint32_t gz_tw_lock(uint32_t k, uint32_t n_rungs, uint32_t send_by_delta, uint32_t rush);

/* ---------------------------------------------------------------- engine */

#define GZ_TW_BLOB_STATE 1
#define GZ_TW_BLOB_BACKUP 2

enum {
    GZ_TW_OK = 0,
    GZ_TW_R_QUOTA_FULL = 1,
    GZ_TW_R_TOO_LARGE = 2,
    GZ_TW_R_RETENTION_TOO_LONG = 3,
    GZ_TW_R_UNKNOWN_SESSION = 4,
    GZ_TW_R_BAD_SIGNATURE = 5,
    GZ_TW_R_RATE_LIMITED = 6,
    GZ_TW_R_DIFFERENT_BLOB = 7,
    GZ_TW_R_WRONG_NETWORK = 8,
    GZ_TW_R_SHUTTING_DOWN = 9,
    GZ_TW_R_RETENTION_LOWERED = 10,
    GZ_TW_R_WRONG_SIZE = 11,
    GZ_TW_R_BAD_REQUEST = 12,
    GZ_TW_R_NOT_FOUND = 13,
    GZ_TW_R_STORAGE = 100          /* the durable write failed: nothing acknowledged */
};

typedef struct gz_tw_terms {
    uint8_t network;                 /* 1 signet, 2 testnet, 3 regtest; never mainnet */
    uint32_t max_blob;
    uint32_t max_blobs_per_session;
    uint32_t max_retention;
    uint16_t max_sessions_per_connection;
    /* admission (E6) */
    uint64_t storage_budget;         /* bytes of blobs held, all sessions */
    uint64_t storage_reserve;        /* session_open refused when budget - used < reserve */
    uint32_t max_sessions_per_addr;
    uint32_t max_sessions_per_prefix;
    uint32_t empty_session_expiry;   /* 144 */
} gz_tw_terms;

/* What the engine asks the program to make durable before it answers.
 * Each call returns 0 only once the record is synced; any other value and
 * the engine acknowledges nothing and changes nothing. */
typedef enum gz_tw_persist_kind {
    GZ_TW_P_SESSION = 1,
    GZ_TW_P_STORE = 2,
    GZ_TW_P_EXTEND = 3,
    GZ_TW_P_DELETE = 4,
    GZ_TW_P_ARM = 5,      /* a state blob armed: held past retain_until until its ladders stop (E5) */
    GZ_TW_P_DISARM = 6    /* every ladder of that blob stopped */
} gz_tw_persist_kind;

typedef struct gz_tw_persist_rec {
    uint8_t kind;                    /* gz_tw_persist_kind */
    uint8_t session[32];
    /* session */
    uint32_t state_blob_size;
    uint32_t opened_height;
    uint8_t addr[16];                /* the network address the session was opened from */
    uint8_t prefix[16];              /* its /24 or /48 */
    uint8_t used;                    /* has held a blob (11): never expired as empty */
    /* store, extend, delete, arm, disarm */
    uint8_t locator[GZ_TW_LOCATOR_LEN];
    uint8_t blob_kind;
    uint32_t retain_until;
    uint32_t start_height;
    const uint8_t *blob;
    size_t blob_len;
} gz_tw_persist_rec;

typedef int (*gz_tw_persist_fn)(void *ctx, const gz_tw_persist_rec *rec);

typedef struct gz_tw_engine gz_tw_engine;

/* A small open-addressing map from keys of keylen bytes to values of -1 or
 * more (the engine's, shared with the scheduler and the program, so a lookup
 * per transaction or ladder is O(1), never a scan). get answers -1 for a key
 * never put; put refuses a value below -1; clear empties it. */
typedef struct gz_tw_map {
    size_t keylen, cap, used;
    uint8_t *keys;      /* cap * keylen */
    int64_t *vals;      /* INT64_MIN: an empty slot */
} gz_tw_map;
int gz_tw_map_init(gz_tw_map *m, size_t keylen);
void gz_tw_map_free(gz_tw_map *m);
int64_t gz_tw_map_get(const gz_tw_map *m, const uint8_t *key);
int gz_tw_map_put(gz_tw_map *m, const uint8_t *key, int64_t value);
void gz_tw_map_clear(gz_tw_map *m);

typedef struct gz_tw_ack {           /* `stored` (5) */
    uint8_t locator[GZ_TW_LOCATOR_LEN];
    uint8_t kind;
    uint32_t retain_until;
    uint32_t start_height;
    uint8_t blob_hash[32];
    uint8_t sig[64];
} gz_tw_ack;

/* tower_key: the tower's static key, held by signer/ (gazpacho/signer_tower.h,
 * WT-8) under GZ_SG_TW_ROLE_TOWER; the engine borrows it, so it must outlive
 * the engine. persist may be NULL in tests that need no durability. NULL on
 * a key of another role or none, or terms naming mainnet (network 0) or an
 * unknown network. */
gz_tw_engine *gz_tw_engine_new(const gz_sg_tw_key *tower_key, const gz_tw_terms *terms,
                               gz_tw_persist_fn persist, void *persist_ctx);
void gz_tw_engine_free(gz_tw_engine *e);
void gz_tw_engine_tower_key(const gz_tw_engine *e, uint8_t out[33]);
const gz_tw_terms *gz_tw_engine_terms(const gz_tw_engine *e);
/* The chain tip the engine signs and expires against. */
void gz_tw_engine_set_tip(gz_tw_engine *e, uint32_t height, const uint8_t hash[32]);

/* Requests. sig: the session's BIP 340 signature over the request's digest
 * (3.2). Each returns GZ_TW_OK or a reason. */
int gz_tw_session_open(gz_tw_engine *e, const uint8_t session[32], uint32_t state_blob_size,
                       const uint8_t sig[64], const uint8_t addr[16], const uint8_t prefix[16]);
int gz_tw_store(gz_tw_engine *e, const uint8_t session[32], uint8_t kind, const uint8_t locator[16],
                uint32_t retain_until, const uint8_t *blob, size_t len, const uint8_t sig[64], gz_tw_ack *ack);
int gz_tw_extend(gz_tw_engine *e, const uint8_t session[32], const uint8_t locator[16], uint32_t retain_until,
                 const uint8_t sig[64], gz_tw_ack *ack);
int gz_tw_delete(gz_tw_engine *e, const uint8_t session[32], const uint8_t locator[16], const uint8_t sig[64]);
/* answer: SHA256(challenge || blob) or 32 zero bytes; tower_sig over 6's digest. */
int gz_tw_check_blob(gz_tw_engine *e, const uint8_t session[32], const uint8_t locator[16],
                     const uint8_t challenge[32], const uint8_t sig[64], uint8_t answer[32], uint8_t tower_sig[64]);
int gz_tw_status(gz_tw_engine *e, const uint8_t session[32], const uint8_t challenge[32], const uint8_t sig[64],
                 uint32_t *tip_height, uint8_t tip_hash[32], uint32_t *blob_count, uint8_t tower_sig[64]);

/* backup_read: every live kind-2 blob under the locator, from every session.
 * Calls fn per blob; returns the count (0 is "none"). Never a state blob. */
size_t gz_tw_backup_read(const gz_tw_engine *e, const uint8_t locator[16],
                         void (*fn)(void *ctx, const uint8_t *blob, size_t len), void *ctx);

/* Restores one durable record at start (the program's store, replayed in
 * order) without persisting or signing. 0, or -1 for a record that does not
 * apply (it is skipped). */
int gz_tw_engine_replay(gz_tw_engine *e, const gz_tw_persist_rec *rec);

/* The engine's live state as records (sessions first, then each live blob
 * with its current retain_until), for the store's compaction. Returns the
 * first non-zero value fn returns, or 0. */
int gz_tw_engine_export(const gz_tw_engine *e, int (*fn)(void *ctx, const gz_tw_persist_rec *rec), void *ctx);

/* Forgets blobs whose retain_until the tip has passed, unless armed, and
 * sessions still empty empty_session_expiry blocks after opening. Returns
 * blobs dropped. */
size_t gz_tw_engine_expire(gz_tw_engine *e);

/* E5: an armed state blob stays held, past its retain_until, until every
 * ladder of it has stopped, across restarts. on = 1 when the scheduler arms
 * the blob, 0 when its ladders have all stopped; persisted (ARM, DISARM)
 * only when the state changes. 0, or -1 when the store refused the record
 * (the scheduler keeps its own copy meanwhile). */
int gz_tw_engine_pin(gz_tw_engine *e, uint64_t blob_id, int on);
/* The blob's retain_until; -1 when blob_id is not a live blob. */
int gz_tw_engine_retain(const gz_tw_engine *e, uint64_t blob_id, uint32_t *retain_until);
/* The network prefix (/24 or /48) the session holding blob_id was opened
 * from, the unit of the admission quotas, for a tick's rounds (11, "The work
 * per block"). O(1). 0, or -1 when blob_id is no blob. */
int gz_tw_engine_blob_prefix(const gz_tw_engine *e, uint64_t blob_id, uint8_t prefix[16]);
/* The pin's bound for a blob pinned in the store that no scheduler holds
 * (armed before a restart, its trigger not seen again since): unpins every
 * such state blob once the tip is past its retain_until and more than
 * GZ_TW_PIN_UNSEEN blocks past since (the tip the program started at).
 * held(ctx, blob_id) says whether a scheduler holds it (asked once per
 * such blob, so it must answer in constant time, as gz_tw_sched_holds does).
 * Only blobs whose retain_until has come due are looked at, from an index by
 * date, never every stored blob (11, "The work per block"). Returns the
 * blobs unpinned. */
size_t gz_tw_engine_unpin_unheld(gz_tw_engine *e, uint32_t since, int (*held)(void *ctx, uint64_t blob_id),
                                 void *ctx);

/* A match (4.1, 4.2): every live state blob held under the trigger's
 * locator, from every session. fn gets the session, the blob and an index
 * the scheduler keys on (stable while the blob is held). */
typedef void (*gz_tw_match_fn)(void *ctx, const uint8_t session[32], uint64_t blob_id,
                               const uint8_t *blob, size_t len);
size_t gz_tw_engine_match(const gz_tw_engine *e, const uint8_t txid[32], gz_tw_match_fn fn, void *ctx);
int gz_tw_engine_has_locator(const gz_tw_engine *e, const uint8_t loc[16]);

/* Counters for tests and the operator. */
size_t gz_tw_engine_sessions(const gz_tw_engine *e);
size_t gz_tw_engine_blobs(const gz_tw_engine *e);
uint64_t gz_tw_engine_bytes(const gz_tw_engine *e);

/* Digests the member signs (3.2), for the client side and tests. */
void gz_tw_digest_session(const uint8_t tower_key[33], const uint8_t session[32], uint32_t size, uint8_t out[32]);
void gz_tw_digest_store(const uint8_t locator[16], uint8_t kind, uint32_t retain_until, const uint8_t blob_hash[32],
                        uint8_t out[32]);
void gz_tw_digest_extend(const uint8_t tower_key[33], const uint8_t session[32], const uint8_t locator[16],
                         uint32_t retain_until, uint8_t out[32]);
void gz_tw_digest_delete(const uint8_t tower_key[33], const uint8_t session[32], const uint8_t locator[16],
                         uint8_t out[32]);
void gz_tw_digest_query(const uint8_t tower_key[33], const uint8_t session[32], const uint8_t challenge[32],
                        const uint8_t locator[16], uint8_t out[32]);
/* Digests the tower signs (5, 6), for the member's checks. */
void gz_tw_digest_ack(const uint8_t session[32], const uint8_t locator[16], uint8_t kind, uint32_t retain_until,
                      uint32_t start_height, const uint8_t blob_hash[32], uint8_t out[32]);
void gz_tw_digest_check(const uint8_t session[32], const uint8_t challenge[32], const uint8_t locator[16],
                        const uint8_t answer[32], uint8_t out[32]);
void gz_tw_digest_status(const uint8_t session[32], const uint8_t challenge[32], uint32_t tip_height,
                         const uint8_t tip_hash[32], uint32_t blob_count, uint8_t out[32]);
/* The digests' preimages, for signing through signer/ (gz_sg_tw_sign with
 * the matching GZ_SG_TW_* kind). Each fills p and returns its length; each
 * digest above is TH(its tag, its preimage). */
size_t gz_tw_pre_session(const uint8_t tower_key[33], const uint8_t session[32], uint32_t size,
                         uint8_t p[GZ_SG_TW_PRE_MAX]);
size_t gz_tw_pre_store(const uint8_t locator[16], uint8_t kind, uint32_t retain_until, const uint8_t blob_hash[32],
                       uint8_t p[GZ_SG_TW_PRE_MAX]);
size_t gz_tw_pre_extend(const uint8_t tower_key[33], const uint8_t session[32], const uint8_t locator[16],
                        uint32_t retain_until, uint8_t p[GZ_SG_TW_PRE_MAX]);
size_t gz_tw_pre_delete(const uint8_t tower_key[33], const uint8_t session[32], const uint8_t locator[16],
                        uint8_t p[GZ_SG_TW_PRE_MAX]);
size_t gz_tw_pre_query(const uint8_t tower_key[33], const uint8_t session[32], const uint8_t challenge[32],
                       const uint8_t locator[16], uint8_t p[GZ_SG_TW_PRE_MAX]);
size_t gz_tw_pre_ack(const uint8_t session[32], const uint8_t locator[16], uint8_t kind, uint32_t retain_until,
                     uint32_t start_height, const uint8_t blob_hash[32], uint8_t p[GZ_SG_TW_PRE_MAX]);
size_t gz_tw_pre_check(const uint8_t session[32], const uint8_t challenge[32], const uint8_t locator[16],
                       const uint8_t answer[32], uint8_t p[GZ_SG_TW_PRE_MAX]);
size_t gz_tw_pre_status(const uint8_t session[32], const uint8_t challenge[32], uint32_t tip_height,
                        const uint8_t tip_hash[32], uint32_t blob_count, uint8_t p[GZ_SG_TW_PRE_MAX]);
int gz_tw_verify(const secp256k1_context *ctx, const uint8_t xonly[32], const uint8_t digest[32],
                 const uint8_t sig[64]);
/* Verifies a tower signature with the tower's compressed key (its x-only form). */
int gz_tw_verify_tower(const secp256k1_context *ctx, const uint8_t tower_key[33], const uint8_t digest[32],
                       const uint8_t sig[64]);

/* ------------------------------------------------------------- scheduler */

#define GZ_TW_HEIGHT_NONE 0xffffffffu     /* not seen */
#define GZ_TW_HEIGHT_MEMPOOL 0xfffffffeu  /* seen, unconfirmed */

typedef enum gz_tw_stop {
    GZ_TW_RUNNING = 0,
    GZ_TW_STOP_DONE,             /* one of its rungs buried B deep */
    GZ_TW_STOP_MEMBER,           /* spent_by_member: pays the rungs' own output script */
    GZ_TW_STOP_SECOND_STAGE,     /* target 1 spent by the host's HTLC transaction */
    GZ_TW_STOP_OTHER,            /* spent_by_other */
    GZ_TW_STOP_BAD_RECORD,       /* failed 4.2's checks: never sends */
    GZ_TW_STOP_LAPSED            /* its blob's retain_until and the pin's bound are past (4.3) */
} gz_tw_stop;

/* The bound on a pin (4.3, "The pin's bound"; D-muttower-4). Past its blob's
 * retain_until, a running ladder is held while its trigger (T; for target 2,
 * its HTLC transaction once seen, T before) is confirmed at h and the tip is
 * at most h + sbd' + GZ_TW_PIN_MARGIN, sbd' = min(send_by_delta,
 * GZ_TW_PIN_SBD_CAP), or until it has been unconfirmed (in the mempool or
 * nowhere) for GZ_TW_PIN_UNSEEN blocks since it was last confirmed. The blob
 * itself is held no longer than its own bound, from T alone: T confirmed at
 * c, to c + 2 (sbd' + GZ_TW_PIN_MARGIN); T unconfirmed, GZ_TW_PIN_UNSEEN
 * blocks. Once the tip is past retain_until and every running ladder of an
 * armed blob is past its bound, or the blob past its own, its ladders stop
 * (lapsed) and the blob is unpinned. */
#define GZ_TW_PIN_UNSEEN 2016u     /* the restart window (rescan_depth) and the mempool's 336 hours */
#define GZ_TW_PIN_MARGIN 2016u     /* covers W - send_by_delta + B = 2B + A + M with room, W's own floor proposal */
#define GZ_TW_PIN_SBD_CAP 52560u   /* the floor of max_retention (2.5): a header's send_by_delta counts to here */

/* What the chain says about a txid or outpoint, read from the active chain
 * at every block (E5): the program answers from its own view. */
typedef struct gz_tw_chain_ops {
    /* height of the block holding txid on the active chain, GZ_TW_HEIGHT_MEMPOOL
     * or GZ_TW_HEIGHT_NONE; raw: the transaction's bytes when known (for T's and
     * an HTLC transaction's outputs), else NULL. */
    uint32_t (*tx_height)(void *ctx, const uint8_t txid[32], const uint8_t **raw, size_t *raw_len);
    /* the spender of an outpoint: its txid and height (as above), or NONE */
    uint32_t (*spender)(void *ctx, const uint8_t txid[32], uint32_t vout, uint8_t spender_txid[32],
                        const uint8_t **raw, size_t *raw_len);
} gz_tw_chain_ops;

typedef struct gz_tw_sched gz_tw_sched;

typedef struct gz_tw_send {          /* one broadcast the program makes */
    uint8_t session[32];
    uint64_t blob_id;
    uint16_t record;
    uint8_t target;
    uint8_t rung;
    const uint8_t *tx;               /* valid until the next gz_tw_sched_tick */
    size_t tx_len;
} gz_tw_send;

/* B: the depth at which a spend of a ladder's outpoint is final (4.3). */
gz_tw_sched *gz_tw_sched_new(uint32_t bury_depth, uint64_t incr_sat_per_kvb);
void gz_tw_sched_free(gz_tw_sched *s);

/* Arms every state blob under the trigger's locator that decrypts under T
 * and passes the cheap checks (E8): its ladders join the scheduler, each
 * keyed by (session, blob, record). A blob already armed is not armed twice.
 * A blob with a running ladder is pinned in the engine (gz_tw_engine_pin),
 * so it outlives its retain_until and a restart (E5). trigger_raw: T's
 * bytes. Returns the ladders added. */
size_t gz_tw_sched_arm(gz_tw_sched *s, gz_tw_engine *e, const uint8_t *trigger_raw, size_t trigger_len);

/* Unpins every armed blob whose ladders have all stopped, so the engine may
 * expire it; and, at the tip of the last tick, every armed blob whose
 * retain_until is past and whose running ladders are all past the pin's
 * bound, stopping them as lapsed. Call after each tick. Returns the blobs
 * released. */
size_t gz_tw_sched_release(gz_tw_sched *s, gz_tw_engine *e);

/* True while the scheduler holds the pinned blob blob_id (it releases it).
 * Constant time: an index by blob id. */
int gz_tw_sched_holds(const gz_tw_sched *s, uint64_t blob_id);

/* One pass at a new tip or a new mempool transaction: re-reads every
 * running ladder's heights from ops (E5) and counts its bounds (4.3); then
 * gives at most the cap's ladders a block (gz_tw_sched_set_cap; the ticks at
 * one tip share it) their checks and moves them, chosen in rounds of one
 * ladder per network prefix, the prefix served least recently first, a
 * prefix's places going to its sessions likewise, and a session's own
 * ladders in its own order (confirmed triggers first, then the nearest
 * send-by date, ties in an order drawn from seed) (11, "The work per
 * block"; reviews rev381e and rev381f H-1); and lists their sends:
 * first rung 0 of every target-0 and target-1 ladder that sends rung 0,
 * interleaved across sessions in an order drawn from seed, then every other
 * send in another such order (E8). Linear in the running ladders, plus the
 * candidates sorted when they are more than the places left. Returns the
 * number of sends; *sends points into the scheduler. */
size_t gz_tw_sched_tick(gz_tw_sched *s, uint32_t tip, const gz_tw_chain_ops *ops, void *ctx, uint64_t seed,
                        const gz_tw_send **sends);

/* The work of one block (11, "The work per block"; reviews rev381a M4,
 * rev381b M-1, rev381e M-1): at most cap ladders are given their checks and
 * a broadcast at one tip, over every tick at it; the rest wait for the next
 * block. GZ_TW_TICK_CAP unless set; cap 0 means GZ_TW_TICK_CAP. */
#define GZ_TW_TICK_CAP 4096u
void gz_tw_sched_set_cap(gz_tw_sched *s, size_t cap);

/* Inspection, for the program's log and tests. */
typedef struct gz_tw_ladder_state {
    uint8_t session[32];
    uint64_t blob_id;
    uint16_t record;
    uint8_t target;
    uint8_t spent_txid[32];
    uint32_t spent_vout;
    uint8_t n_rungs;
    uint32_t trigger_height;   /* c or s, or a GZ_TW_HEIGHT_ value */
    int current_rung;          /* the rung last sent, -1 none */
    uint8_t stop;              /* gz_tw_stop */
    uint8_t check;             /* gz_tw_check of the last check */
} gz_tw_ladder_state;

size_t gz_tw_sched_count(const gz_tw_sched *s);
int gz_tw_sched_get(const gz_tw_sched *s, size_t i, gz_tw_ladder_state *out);
/* True while any ladder runs (nothing may be forgotten yet). */
int gz_tw_sched_busy(const gz_tw_sched *s);
/* Calls fn(ctx, i) for every ladder i that stopped, or was armed stopped (a
 * bad_record), since the last call, in the order they stopped; for the
 * program's log, so it never scans every ladder per block. */
void gz_tw_sched_drain_stops(gz_tw_sched *s, void (*fn)(void *ctx, size_t record), void *ctx);

/* -------------------------------------------- factory backups (member side) */

#define GZ_TW_FB_GAP 8   /* the scan stops after 8 consecutive missing locators */

/* The seed-only scan of 2.4.1: reads j = 0, 1, ... through present(ctx, j)
 * (1: at least one blob decrypts under key_j at that tower) until 8
 * consecutive j are missing. found[] gets each present j (up to cap).
 * Returns the count; *next_j is the first j a new factory may take there
 * (one above the highest found, or 0). */
size_t gz_tw_fb_scan(int (*present)(void *ctx, uint64_t j), void *ctx, uint64_t *found, size_t cap,
                     uint64_t *next_j);

/* One tower's view of the member's sequence, for the counting rule and the
 * repair plan. */
typedef enum gz_tw_fb_have {
    GZ_TW_FB_MISSING = 0,     /* not held live at the tower */
    GZ_TW_FB_ACKED = 1        /* acknowledged, retain_until not past */
} gz_tw_fb_have;

typedef enum gz_tw_fb_action {
    GZ_TW_FB_NOTHING = 0,
    GZ_TW_FB_RESTORE = 1,     /* re-store the kept ciphertext byte for byte */
    GZ_TW_FB_TOMBSTONE = 2,   /* no ciphertext anywhere: write a tombstone */
    GZ_TW_FB_EXTEND = 3       /* held: extend with the shared retain_until */
} gz_tw_fb_action;

/* For j = 0 .. top at one tower: what to do for each j. have[j]: the
 * tower's state; kept[j]: 1 when the member holds j's ciphertext (journal or
 * backup_read). Writes actions[0..top]. */
void gz_tw_fb_plan(uint64_t top, const uint8_t *have, const uint8_t *kept, uint8_t *actions);

/* The counting rule: the factory with counter j counts at a tower only when
 * every j' <= j is acknowledged and live there. */
int gz_tw_fb_counts(uint64_t j, const uint8_t *have);

#endif /* GAZPACHO_TOWER_H */

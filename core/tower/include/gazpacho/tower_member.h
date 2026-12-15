/* The member's side of the tower (docs/design-2026-12/TOWER-BUILD.md TB-M1,
 * TB-M3, TB-M4, TB-M5; spec/watchtower.md 2.4, 2.4.1, 3, 5, 6, 7.2). Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers.
 *
 * Pure: no input or output. The program journals through a callback and
 * moves the messages (program/tower/twlink.h).
 *
 *   plaintexts   the backup blob (2.4) and the factory backup blob (2.4.1),
 *                padded to a power of two of at least 1,024 bytes
 *   requests     session_open, store, extend, check, tower_status_request,
 *                signed by the session key (3.2)
 *   answers      `stored` verified against the request and the tower key
 *                (5); `checked` against the member's own copy (6);
 *                `tower_status` against the challenge (6)
 *   ledger       per tower: every blob journaled (bytes included) before it
 *                is sent, acknowledgements journaled, resend with backoff of
 *                exactly the journaled bytes (5, 2.4, 2.4.1)
 *   liveness     6's live / behind / not answering / lost data; counting
 *                copies (7.2); watch_by (2.5) */
#ifndef GAZPACHO_TOWER_MEMBER_H
#define GAZPACHO_TOWER_MEMBER_H

#include <stddef.h>
#include <stdint.h>
#include <secp256k1.h>

#include "gazpacho/tower.h"
#include "gazpacho/tower_wire.h"

/* ------------------------------------------------------------ plaintexts */

#define GZ_TWM_VERSION 1
#define GZ_TWM_FB_LIVE 1
#define GZ_TWM_FB_ENDED 2          /* the tombstone */
#define GZ_TWM_MAX_CHAN 64
#define GZ_TWM_PAD_MIN 1024u

/* The next power of two of at least max(n, 1,024). */
size_t gz_twm_pad_size(size_t n);

typedef struct gz_twm_chan {
    uint8_t ref[8];                /* u32 restore epoch || u32 channel index (2.4) */
    uint64_t lo, hi;               /* the backup counters written so far (hi < lo: none yet) */
} gz_twm_chan;

/* The factory backup blob's plaintext (2.4.1, byte layout in 2.4.1). */
typedef struct gz_twm_fb {
    uint64_t j;
    uint8_t status;                /* GZ_TWM_FB_LIVE or GZ_TWM_FB_ENDED */
    uint8_t factory_id[32];
    const uint8_t *held;           /* DESIGN-2-BUILD JR-1's payouts_held record, its bytes (journal 0x0007001a) */
    size_t held_len;
    size_t n_chan;
    gz_twm_chan chan[GZ_TWM_MAX_CHAN];
} gz_twm_fb;

/* Encodes and pads (*len is the padded size). -1 when cap is short or a
 * field is out of range. A tombstone carries version, j and status only. */
int gz_twm_fb_encode(const gz_twm_fb *fb, uint8_t *out, size_t cap, size_t *len);
/* Decodes a plaintext; `held` points into pt. -1 on any malformation,
 * including padding that is not zero or not to the padded size. */
int gz_twm_fb_decode(const uint8_t *pt, size_t len, gz_twm_fb *out);

/* The sealed factory blob for one tower: nonce || XChaCha20-Poly1305. The
 * caller gives the random nonce (and journals it with the bytes). *blob is
 * malloc'd. */
int gz_twm_fb_seal(const uint8_t root[32], const uint8_t tower_key[33], const uint8_t nonce[24], const gz_twm_fb *fb,
                   uint8_t **blob, size_t *len, uint8_t locator[16]);
/* Decrypts and decodes a blob read under locator_j. *pt is malloc'd and
 * holds what out points into. -1 when it does not decrypt or decode. */
int gz_twm_fb_open(const uint8_t root[32], const uint8_t tower_key[33], uint64_t j, const uint8_t *blob, size_t len,
                   gz_twm_fb *out, uint8_t **pt);

typedef struct gz_twm_secret_entry {
    uint64_t number;               /* the commitment number revoked */
    uint8_t secret[32];            /* the host's revocation secret for it */
} gz_twm_secret_entry;

#define GZ_TWM_MAX_ENTRIES 4096

/* The backup blob's plaintext (2.4). */
typedef struct gz_twm_bk {
    uint8_t ref[8];
    uint8_t factory_id[32];
    uint8_t channel[4];            /* the channel index within the factory */
    const uint8_t *fixed;          /* CH-19's fixed fields, as the channel engine encodes them */
    size_t fixed_len;              /* at most 4,096 */
    size_t n;
    const gz_twm_secret_entry *e;  /* the entries this tower has not acknowledged */
    uint64_t highest;              /* the highest commitment number revoked */
} gz_twm_bk;

int gz_twm_bk_encode(const gz_twm_bk *b, uint8_t *out, size_t cap, size_t *len);
/* out->e points into pt (decoded copies are made in `entries`, cap of them). */
int gz_twm_bk_decode(const uint8_t *pt, size_t len, gz_twm_bk *out, gz_twm_secret_entry *entries, size_t cap);
/* Sealed under key_i with the zero nonce (2.4). */
int gz_twm_bk_seal(const uint8_t root[32], const uint8_t tower_key[33], uint64_t i, const gz_twm_bk *b,
                   uint8_t **blob, size_t *len, uint8_t locator[16]);
int gz_twm_bk_open(const uint8_t root[32], const uint8_t tower_key[33], const uint8_t ref[8], uint64_t i,
                   const uint8_t *blob, size_t len, gz_twm_bk *out, gz_twm_secret_entry *entries, size_t cap,
                   uint8_t **pt);

/* The read after a restore (2.4, 2.4.1): i (or j) from 0 until 8 consecutive
 * are missing. present(ctx, i) answers 1 when the tower returned a blob that
 * decrypts, 0 when it answered that none is there (or none decrypts), and -1
 * when it did not answer: refused (rate_limited, shutting_down), a dropped
 * connection, an answer that does not parse. Not answered is never taken
 * for missing (rev2nd196 F2): the scan stops and says so, and is resumed
 * from the same i by calling it again with the same state. Start with a
 * zeroed state. found[] gets each present i (cap of them; st->n counts all).
 * Returns GZ_TWM_SCAN_DONE (st->next is the next free i) or
 * GZ_TWM_SCAN_RETRY (incomplete: the restore is not finished, fail closed). */
typedef struct gz_twm_scan_state {
    uint64_t i;          /* the next i to ask */
    uint64_t missing;    /* consecutive missing so far */
    uint64_t next;       /* when done: one past the highest present i, or 0 */
    size_t n;            /* present so far */
} gz_twm_scan_state;
enum { GZ_TWM_SCAN_DONE = 0, GZ_TWM_SCAN_RETRY = 1 };
int gz_twm_scan(gz_twm_scan_state *st, int (*present)(void *ctx, uint64_t i), void *ctx, uint64_t *found, size_t cap);

/* ---------------------------------------------------- sessions, requests */

struct gz_signer;

/* A member's session toward one tower and one factory (watchtower.md 3.1). Its key is the
 * wallet signer's session key t (gazpacho/signer_tower.h; signer-process.md
 * 5.9): derived at m/254315617'/net'/9'/epoch'/t' and used only inside the
 * signer. The session holds the signer's handle, t and the public key; no
 * secret byte of the key is ever here, in the journal or anywhere in the
 * program (WT-8, B0-6). */
typedef struct gz_twm_session {
    uint8_t tower_key[33];
    struct gz_signer *sg;          /* the wallet's signer; borrowed, outlives the session */
    uint32_t t;                    /* the session number: public, journalled before first use */
    uint8_t pub[32];               /* x-only, from the signer */
    uint32_t state_blob_size;
} gz_twm_session;

/* What the program journals for a session before its first use (5.9):
 * t, the tower, the public key and the size. Never a secret. */
typedef struct gz_twm_session_rec {
    uint32_t t;
    uint8_t tower_key[33];
    uint8_t pub[32];
    uint32_t state_blob_size;
} gz_twm_session_rec;
/* Return 0 only once the record is synced; anything else and the session is
 * not opened. */
typedef int (*gz_twm_session_journal_fn)(void *ctx, const gz_twm_session_rec *r);

/* A new session t toward tower_key: the public key comes from the signer,
 * the record is journalled (journal must not be NULL), and only then is the
 * session usable. t is allocated by the program, wallet-wide, and never
 * reused in an epoch. [MILESTONE-ONLY] MT-73 (docs/notes/keys.md 14): the
 * program allocates t until the signer keeps its own state; a rolled-back
 * journal can then reuse a t and link two towers, or two factories at one
 * tower (privacy, not money). Real 1.0: the signer allocates t per tower and
 * factory (0x0804, S1-7).
 * -1, with *s zeroed, when the signer refuses (locked, frozen, t not below
 * 2^31), or the journal fails. */
int gz_twm_session_open(gz_twm_session *s, struct gz_signer *sg, uint32_t t, const uint8_t tower_key[33],
                        uint32_t state_blob_size, gz_twm_session_journal_fn journal, void *journal_ctx);
/* A session again from its journalled record (after a restart). -1, with *s
 * zeroed, when the signer refuses or its key for r->t is not r->pub (another
 * seed, network or restore epoch: that session's blobs cannot be extended,
 * watchtower.md 2.4.1). */
int gz_twm_session_resume(gz_twm_session *s, struct gz_signer *sg, const gz_twm_session_rec *r);
/* Zeroes the session (it holds no secret; the signer is not touched). */
void gz_twm_session_wipe(gz_twm_session *s);

/* Terms the member accepts (TB-M1): its network, max_blob at least the
 * session's state_blob_size plus the tag, max_retention at least 52,560 off
 * regtest. 0 or a reason-like code (1 network, 2 max_blob, 3 retention). */
int gz_twm_terms_ok(const gz_tww_msg *terms, uint8_t network, uint32_t state_blob_size);

int gz_twm_req_open(const secp256k1_context *ctx, const gz_twm_session *s, uint8_t network, gz_tww_msg *m);
int gz_twm_req_store(const secp256k1_context *ctx, const gz_twm_session *s, uint8_t kind, const uint8_t loc[16],
                     uint32_t retain_until, const uint8_t *blob, size_t len, gz_tww_msg *m);
int gz_twm_req_extend(const secp256k1_context *ctx, const gz_twm_session *s, const uint8_t loc[16],
                      uint32_t retain_until, gz_tww_msg *m);
int gz_twm_req_check(const secp256k1_context *ctx, const gz_twm_session *s, const uint8_t loc[16],
                     const uint8_t challenge[32], gz_tww_msg *m);
int gz_twm_req_status(const secp256k1_context *ctx, const gz_twm_session *s, const uint8_t challenge[32],
                      gz_tww_msg *m);

/* ------------------------------------------------------------- answers */

enum {
    GZ_TWM_OK = 0,
    GZ_TWM_REFUSED = 1,            /* tower_reject: *reason set */
    GZ_TWM_BAD = -1,               /* a wrong kind, a field that does not match, a bad signature */
    GZ_TWM_NONE = 2,               /* checked: "none" */
    GZ_TWM_LOST = 3                /* checked: an answer that is not over our bytes */
};

typedef struct gz_twm_ack {
    uint8_t locator[16];
    uint8_t kind;
    uint32_t retain_until, start_height;
    uint8_t blob_hash[32];
    uint8_t sig[64];
} gz_twm_ack;

/* `stored` for a store (or an extend: blob is the journaled bytes): the
 * locator, kind and retain_until must be the request's, blob_hash
 * SHA256(blob), and tower_sig must verify under the tower key. */
int gz_twm_check_stored(const secp256k1_context *ctx, const gz_twm_session *s, uint8_t kind, const uint8_t loc[16],
                        uint32_t retain_until, const uint8_t *blob, size_t len, const gz_tww_msg *ans,
                        gz_twm_ack *ack, uint16_t *reason);
/* `checked` against our own copy of the blob (6). */
int gz_twm_check_checked(const secp256k1_context *ctx, const gz_twm_session *s, const uint8_t loc[16],
                         const uint8_t challenge[32], const uint8_t *blob, size_t len, const gz_tww_msg *ans,
                         uint16_t *reason);
/* `tower_status` over our challenge. */
int gz_twm_check_status(const secp256k1_context *ctx, const gz_twm_session *s, const uint8_t challenge[32],
                        const gz_tww_msg *ans, uint32_t *tip_height, uint8_t tip_hash[32], uint32_t *blob_count,
                        uint16_t *reason);

/* -------------------------------------------------------------- ledger */

/* What the ledger asks the program to make durable before it acts. Return 0
 * only once synced; anything else and the ledger changes nothing. */
enum { GZ_TWM_J_ITEM = 1, GZ_TWM_J_ACK = 2, GZ_TWM_J_RETAIN = 3 };
typedef struct gz_twm_jrec {
    uint8_t type;
    uint8_t locator[16];
    uint8_t kind;
    uint32_t retain_until;
    const uint8_t *blob;           /* ITEM: the exact bytes to send, ever */
    size_t blob_len;
    const gz_twm_ack *ack;         /* ACK */
} gz_twm_jrec;
typedef int (*gz_twm_journal_fn)(void *ctx, const gz_twm_jrec *r);

typedef struct gz_twm_item {
    uint8_t locator[16];
    uint8_t kind;
    uint32_t retain_until;         /* wanted */
    uint8_t *blob;
    size_t blob_len;
    int acked;                     /* an acknowledgement for retain_until is journaled */
    gz_twm_ack ack;
    uint64_t next_ms;              /* resend not before */
    unsigned tries;
} gz_twm_item;

typedef struct gz_twm_ledger {
    gz_twm_item *it;
    size_t n, cap;
    gz_twm_journal_fn journal;
    void *journal_ctx;
} gz_twm_ledger;

void gz_twm_ledger_init(gz_twm_ledger *l, gz_twm_journal_fn fn, void *ctx);
void gz_twm_ledger_free(gz_twm_ledger *l);
/* Journals and adds a blob to send. A locator already held: refused (-1)
 * unless the bytes are identical (a resend, 0). */
int gz_twm_ledger_add(gz_twm_ledger *l, const uint8_t loc[16], uint8_t kind, uint32_t retain_until,
                      const uint8_t *blob, size_t len);
/* Journals a new shared retain_until for one item (2.5, 2.4.1): it is then
 * unacknowledged until the tower acknowledges the new value. */
int gz_twm_ledger_retain(gz_twm_ledger *l, const uint8_t loc[16], uint32_t retain_until);
/* Journals a verified acknowledgement; only one for the item's bytes and
 * wanted retain_until counts. */
int gz_twm_ledger_ack(gz_twm_ledger *l, const gz_twm_ack *ack);
/* Rebuilds from the journal at start (no journaling). */
int gz_twm_ledger_replay(gz_twm_ledger *l, const gz_twm_jrec *r);
gz_twm_item *gz_twm_ledger_find(gz_twm_ledger *l, const uint8_t loc[16]);
/* The next unacknowledged item due at now_ms, or NULL. Marks the try: the
 * next is after min(2^tries s, 1 hour). */
gz_twm_item *gz_twm_ledger_due(gz_twm_ledger *l, uint64_t now_ms);
/* Acknowledged and not past retain_until at tip. */
int gz_twm_item_live(const gz_twm_item *it, uint32_t tip);
size_t gz_twm_ledger_live(const gz_twm_ledger *l, uint32_t tip);
/* Every item to send again (after lost data): unacknowledged, due now. */
void gz_twm_ledger_resend_all(gz_twm_ledger *l);

/* ----------------------------------------------------- liveness, counting */

typedef enum gz_twm_state {
    GZ_TWM_UNCHECKED = 0,
    GZ_TWM_LIVE = 1,
    GZ_TWM_BEHIND = 2,
    GZ_TWM_NOT_ANSWERING = 3,
    GZ_TWM_LOST_DATA = 4
} gz_twm_state;

/* One status check (6): status_rc and check_rc are the results of
 * gz_twm_check_status and gz_twm_check_checked (check_rc GZ_TWM_OK when no
 * blob is held to check). our_hash_at(ctx, h, out) gives the member's own
 * chain view (0, or -1 when h is above its tip). acked_live: the blobs this
 * session holds acknowledgements for whose retain_until is not past. */
gz_twm_state gz_twm_liveness(int status_rc, uint32_t tip_height, const uint8_t tip_hash[32], uint32_t blob_count,
                             uint32_t our_tip, int (*our_hash_at)(void *ctx, uint32_t h, uint8_t out[32]),
                             void *chain_ctx, size_t acked_live, int check_rc);

/* 7.2: a tower counts only when it is live, not marked as the host's, and
 * its key is none of the host's keys (its node key, any key it announced). */
int gz_twm_counts(gz_twm_state st, int marked_host, const uint8_t tower_key[33], const uint8_t (*host_keys)[33],
                  size_t n_host_keys);

/* 2.5: the earliest retain_until among the given (counting towers' state
 * blobs of unspent channels) less 144, capped by `watch_by`; 0 if none. */
uint32_t gz_twm_watch_by(uint32_t watch_by, const uint32_t *retain, size_t n);

/* The tower list's last-heard light (local-api.md 20.2.1): green within one
 * status interval of the last answer, amber within a day, red beyond, grey
 * when never heard (last_heard 0). Times in seconds; a last answer dated
 * after now (a clock step) is green. */
typedef enum gz_twm_light { GZ_TWM_GREY = 0, GZ_TWM_GREEN = 1, GZ_TWM_AMBER = 2, GZ_TWM_RED = 3 } gz_twm_light;
gz_twm_light gz_twm_last_heard(uint64_t last_heard, uint64_t now, uint64_t interval);

#endif

/* The tower's wire format (spec/watchtower.md 3.4, the build plan's E1,
 * TB-S1). Built on tentative owner decisions (2026-12-07); to be compared
 * with the owner's final answers.
 *
 * A tower message is a Lightning message of type 47999:
 *     type (u16) || protocol "gzt\x01" (4) || kind (u16) || records (TLV)
 * Records: one type space for every kind, each record of one size or a
 * range (gz_tww_records). A whole message is at most 1 MiB of records; one
 * above 65,535 bytes on the wire travels as parts (kind 2), in order.
 *
 * No input or output: the program reads and writes the bytes. */
#ifndef GAZPACHO_TOWER_WIRE_H
#define GAZPACHO_TOWER_WIRE_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/tower.h"

#define GZ_TWW_TYPE 47999u
#define GZ_TWW_HDR 8u                    /* type, protocol, kind */
#define GZ_TWW_LN_MAX 65535u             /* one Lightning message, type included */
#define GZ_TWW_WHOLE_MAX 1048576u        /* records of a joined message */
#define GZ_TWW_PART_DATA 65000u
#define GZ_TWW_MAX_PARTS 17u
#define GZ_TWW_BLOB_MAX 1048000u
#define GZ_TWW_BLOBS_MAX_COUNT 16u
#define GZ_TWW_TEXT_MAX 256u

enum {
    GZ_TWW_K_PART = 2,
    GZ_TWW_K_TERMS_REQUEST = 16,
    GZ_TWW_K_TERMS = 18,
    GZ_TWW_K_SESSION_OPEN = 20,
    GZ_TWW_K_SESSION_OPENED = 22,
    GZ_TWW_K_STORE = 24,
    GZ_TWW_K_STORED = 26,
    GZ_TWW_K_EXTEND = 28,
    GZ_TWW_K_DELETE = 30,
    GZ_TWW_K_DELETED = 32,
    GZ_TWW_K_CHECK = 34,
    GZ_TWW_K_CHECKED = 36,
    GZ_TWW_K_STATUS_REQUEST = 38,
    GZ_TWW_K_STATUS = 40,
    GZ_TWW_K_BACKUP_READ = 42,
    GZ_TWW_K_BACKUP_BLOB = 44,
    GZ_TWW_K_REJECT = 46
};

/* Record types (3.4 "Records"). */
enum {
    GZ_TWW_R_SESSION = 2,
    GZ_TWW_R_LOCATOR = 4,
    GZ_TWW_R_SIGNATURE = 6,
    GZ_TWW_R_RETAIN_UNTIL = 8,
    GZ_TWW_R_BLOB_KIND = 10,
    GZ_TWW_R_BLOB = 12,
    GZ_TWW_R_CHALLENGE = 14,
    GZ_TWW_R_STATE_BLOB_SIZE = 16,
    GZ_TWW_R_START_HEIGHT = 18,
    GZ_TWW_R_BLOB_HASH = 20,
    GZ_TWW_R_TOWER_SIG = 22,
    GZ_TWW_R_ANSWER = 24,
    GZ_TWW_R_TIP_HEIGHT = 26,
    GZ_TWW_R_TIP_HASH = 28,
    GZ_TWW_R_BLOB_COUNT = 30,
    GZ_TWW_R_REASON = 32,
    GZ_TWW_R_TEXT = 35,
    GZ_TWW_R_NETWORK = 36,
    GZ_TWW_R_MAX_BLOB = 38,
    GZ_TWW_R_MAX_BLOBS = 40,
    GZ_TWW_R_MAX_RETENTION = 42,
    GZ_TWW_R_MAX_SESSIONS = 44,
    GZ_TWW_R_PRICE = 46,
    GZ_TWW_R_REQUEST_KIND = 48,
    GZ_TWW_R_BLOBS = 50
};
/* The part's records reuse types 2 to 12 with their own meaning. */
enum {
    GZ_TWW_P_TRANSFER_ID = 2,
    GZ_TWW_P_INNER_KIND = 4,
    GZ_TWW_P_TOTAL_LEN = 6,
    GZ_TWW_P_INDEX = 8,
    GZ_TWW_P_COUNT = 10,
    GZ_TWW_P_DATA = 12
};

typedef enum gz_tww_err {
    GZ_TWW_OK = 0,
    GZ_TWW_IGNORE = 1,       /* an unknown odd kind: ignore the message */
    GZ_TWW_E_HEADER = -1,    /* not type 47999, or not "gzt\x01": close */
    GZ_TWW_E_RECORDS = -2,   /* a malformed stream, order, size, or unknown even record */
    GZ_TWW_E_MISSING = -3,   /* a required record is absent */
    GZ_TWW_E_KIND = -4,      /* an unknown even kind */
    GZ_TWW_E_SPACE = -5      /* the output does not fit */
} gz_tww_err;

/* One message, decoded or to encode. `has` is a bit per record type
 * (bit type/2 for the even types, bit 17 for `text`); pointers point into
 * the decoded bytes. */
typedef struct gz_tww_msg {
    uint16_t kind;
    uint32_t has;
    uint8_t session[32], locator[16], signature[64], challenge[32];
    uint8_t blob_hash[32], tower_sig[64], answer[32], tip_hash[32];
    uint32_t retain_until, state_blob_size, start_height, tip_height, blob_count;
    uint32_t max_blob, max_blobs, max_retention;
    uint16_t max_sessions, reason, request_kind;
    uint8_t blob_kind, network;
    uint64_t price;
    const uint8_t *blob;
    size_t blob_len;
    const uint8_t *text;
    size_t text_len;
    const uint8_t *blobs;          /* the `blobs` record: u16 count, then u32 length and bytes each */
    size_t blobs_len;
} gz_tww_msg;

/* The bit for a record type in `has`. */
uint32_t gz_tww_bit(unsigned type);
/* Marks a record present (for encoding). */
void gz_tww_set(gz_tww_msg *m, unsigned type);

/* The records table, for tests generated from it. */
typedef struct gz_tww_record_def {
    unsigned type;
    const char *name;
    size_t min, max;                /* min == max: a fixed size */
} gz_tww_record_def;
extern const gz_tww_record_def gz_tww_records[];
extern const size_t gz_tww_n_records;
/* Required records per kind: a bit set over `has`; 0 and -1 for an unknown kind. */
int gz_tww_required(uint16_t kind, uint32_t *bits);

/* Encodes the whole message (header and records) into out. Every record the
 * kind requires must be marked in `has`, and nothing else the kind does not
 * know; then *len is the size, which may exceed 65,535 (split it). */
gz_tww_err gz_tww_encode(const gz_tww_msg *m, uint8_t *out, size_t cap, size_t *len);

/* Decodes one whole message (header included). Checks the header, the TLV
 * rules, each record's size and the kind's required records. Never kind 2:
 * a part is read with gz_tww_reasm_add. */
gz_tww_err gz_tww_decode(const uint8_t *in, size_t len, gz_tww_msg *m);

/* ---------------------------------------------------------------- parts */

/* Number of Lightning messages a whole message of `len` bytes (header
 * included) needs: 1 when it fits, else ceil(records / 65,000), or 0 when
 * the records exceed 1 MiB. */
unsigned gz_tww_part_count(size_t len);

/* Writes part `index` of a whole message into out (at most 65,535 bytes). */
gz_tww_err gz_tww_part(const uint8_t *whole, size_t len, unsigned index, uint8_t *out, size_t cap, size_t *out_len);

typedef struct gz_tww_reasm {
    uint8_t *buf;                   /* the joined message, header first */
    size_t have;                    /* bytes of records joined */
    uint32_t total;
    uint16_t inner_kind, count, next;
    uint8_t transfer_id[32];
    int open;
} gz_tww_reasm;

void gz_tww_reasm_init(gz_tww_reasm *r);
void gz_tww_reasm_free(gz_tww_reasm *r);
/* Feeds one Lightning message. Returns 1 with *whole (header and records,
 * owned by r until the next call) once a message is complete, whether it came
 * whole or in parts; 0 when more parts are needed; GZ_TWW_IGNORE for an
 * unknown odd kind; a negative gz_tww_err to close the connection (a part out
 * of order, too long, a transfer id that does not match, a whole message
 * while a transfer is open). */
int gz_tww_reasm_add(gz_tww_reasm *r, const uint8_t *msg, size_t len, const uint8_t **whole, size_t *whole_len);

/* ------------------------------------------------------- the `blobs` record */

/* Iterates the `blobs` record: returns the count, or -1 when malformed;
 * fn is called per blob. */
int gz_tww_blobs_each(const uint8_t *rec, size_t len, void (*fn)(void *ctx, const uint8_t *b, size_t n), void *ctx);

/* -------------------------------------------------------------- serving */

/* The tower's answer to one decoded request (3.2): the engine's call and
 * its answer message. addr and prefix are the connection's network address
 * and its /24 or /48 (11). buf (cap bytes, at least 2) holds a backup_blob's
 * `blobs` record, which ans->blobs then points into. An answer kind the
 * member may not send, or any request the engine refuses, is answered
 * tower_reject with the reason. Returns 0 (ans is always set). */
int gz_tw_serve(gz_tw_engine *e, const gz_tww_msg *req, const uint8_t addr[16], const uint8_t prefix[16],
                gz_tww_msg *ans, uint8_t *buf, size_t cap);
/* A tower_reject for a request kind and reason (no locator, no text). */
void gz_tw_reject(uint16_t request_kind, uint16_t reason, gz_tww_msg *ans);

#endif

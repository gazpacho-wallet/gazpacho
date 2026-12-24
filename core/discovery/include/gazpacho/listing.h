/* Discovery, piece 1: the lobby listing and its withdrawal (spec/discovery.md
 * draft 4.1, sections 5 and 9; docs/full-scope/07-discovery.md 13, design C
 * row "listing and withdrawal records, checks L1 to L8, W1 to W7").
 *
 * What this module does:
 *   - builds a listing (5.1), a withdrawal (5.3) and a coin anchor (9.1),
 *     and signs none of them: a builder writes the bytes to be signed and
 *     their digest, and takes the signature as an input that it verifies
 *     before writing it (secret-key operations live in signer/ only,
 *     docs/notes/signer.md 7.1);
 *   - decodes each record strictly (canonical TLV, sizes, required records);
 *   - checks one record as a reader does: L1 to L5 for a listing (with A1 for
 *     a coin anchor, against chain facts handed in through gz_disc_chain_t),
 *     W1 for a withdrawal;
 *   - holds what a reader has seen (gz_disc_reader_t) and says which listings
 *     are shown: L6 (one version per lobby), L7 and A3 to A5 (caps, latest
 *     start first), W2 (tombstones kept 1,014 blocks), W3 (a withdrawal hides
 *     every copy, in either order), A2 (anchor re-checked when older than 6
 *     blocks) and A6 (one coin, one host).
 *
 * What it leaves to later pieces: the native kinds 129 to 135 and the asker's
 * rules Q1 to Q5 (piece 2), the chain lookups behind gz_disc_chain_t, the
 * Nostr annex (base64, #d queries), and the member's find screen (the fit of
 * terms.md 9). Nothing found here is relied on: a member joins only through
 * hello with the listing's outer_digest as scope, checked by terms.md 7.
 *
 * Pure C11 like core/tree: no allocation, no input or output, no clock, no
 * global state. The tip and the clock are arguments. Signature and point
 * checks go through core/tree's crypto provider (gz_tree_crypto_t), which
 * only verifies. */
#ifndef GAZPACHO_LISTING_H
#define GAZPACHO_LISTING_H

#include <stddef.h>
#include <stdint.h>
#include "gazpacho/terms.h"
#include "gazpacho/tree.h"

#define GZ_DISC_LISTING_MAX     4817u  /* 5.1 (vector D4: the largest listing) */
#define GZ_DISC_WITHDRAWAL_MAX  256u   /* 5.3 */
#define GZ_DISC_WITHDRAWAL_LEN  141u   /* 5.3 (vector D4w): the record with no unknown records */
#define GZ_DISC_ANCHOR_MAX      600u   /* 5.1 record 10; 9.1 */
#define GZ_DISC_LIFETIME_MAX    1008u  /* 5.1 record 8; L4 */
#define GZ_DISC_AHEAD           6u     /* L4, W1: start or withdrawal at most 6 blocks above the tip */
#define GZ_DISC_WD_KEEP         1014u  /* W2 */
#define GZ_DISC_HOST_CAP        4u     /* A4 */
#define GZ_DISC_RECHECK         6u     /* A2: "unspent" re-checked after 6 blocks */
#define GZ_DISC_MIN_CONF        6u     /* A1 */
#define GZ_DISC_UNIT_SIGNET     10000u /* 8.2, A3: unit on signet (discovery runs on signet only, section 2) */

/* Records: one field table per record type (each record is its own TLV
 * stream, so the same number may appear in two tables). */
enum { /* listing (5.1) */
    GZ_DL_HOST_KEY = 2, GZ_DL_OUTER = 4, GZ_DL_START = 6, GZ_DL_EXPIRY = 8, GZ_DL_ANCHOR = 10, GZ_DL_SIG = 240
};
enum { /* withdrawal (5.3) */
    GZ_DW_HOST_KEY = 2, GZ_DW_LISTING_ID = 4, GZ_DW_HEIGHT = 6, GZ_DW_SIG = 240
};
enum { /* anchor (9.1) */
    GZ_DA_CHANNEL = 2, GZ_DA_OUTPOINT = 4, GZ_DA_VALID_UNTIL = 6, GZ_DA_COIN_SIG = 8
};

/* Why a record was dropped. One code per rule, so a test can show that the
 * drop came from the rule it targets. */
typedef enum {
    GZ_DISC_OK = 0,
    /* L1 / W1: the encoding */
    GZ_DISC_E_TOO_LONG,        /* over 4,817 (listing), 256 (withdrawal) or 600 (anchor) bytes */
    GZ_DISC_E_TRUNCATED,       /* a BigSize or a value runs past the end */
    GZ_DISC_E_NOT_MINIMAL,     /* a BigSize not minimally encoded */
    GZ_DISC_E_ORDER,           /* types not strictly increasing (also: repeated) */
    GZ_DISC_E_UNKNOWN_EVEN,    /* an even type this record does not define */
    GZ_DISC_E_AFTER_SIG,       /* a record after record 240 (it would not be signed) */
    GZ_DISC_E_LENGTH,          /* a value of the wrong size */
    GZ_DISC_E_MISSING,         /* a required record is absent */
    /* L2 */
    GZ_DISC_E_OUTER,           /* the outer record fails terms.md 2, or 7 steps 4 and 5 */
    GZ_DISC_E_CIRCLE,          /* outer profile 4: never listed */
    GZ_DISC_E_CHAIN,           /* the outer chain is not the reader's */
    /* L3 / W1 */
    GZ_DISC_E_HOST_KEY,        /* host_key is not the outer record's, or not a valid point */
    GZ_DISC_E_SIG,             /* listing_sig or withdrawal_sig does not verify */
    /* L4 / W1 */
    GZ_DISC_E_AHEAD,           /* start_height or withdrawn_height above tip + 6 */
    GZ_DISC_E_HEIGHTS,         /* expiry below start, or above start + 1,008 */
    GZ_DISC_E_EXPIRED,         /* the tip has reached expiry_height */
    GZ_DISC_E_DEADLINE,        /* the clock has reached the outer deadline */
    /* L5 / section 9 */
    GZ_DISC_E_ANCHOR,          /* the anchor value is not one kind of 9.1 */
    GZ_DISC_E_ANCHOR_MISSING,  /* the carrier requires an anchor (Nostr) and there is none */
    GZ_DISC_E_ANCHOR_KIND,     /* a channel anchor on a carrier that needs a checked anchor (14.1) */
    GZ_DISC_E_ANCHOR_UNKNOWN,  /* the chain view cannot say anything about the coin (fail closed) */
    GZ_DISC_E_ANCHOR_SCRIPT,   /* not a P2TR output (5120 || Q) */
    GZ_DISC_E_ANCHOR_SIG,      /* coin_sig does not verify under Q (D11: another host key) */
    GZ_DISC_E_ANCHOR_SPENT,    /* the coin is spent */
    GZ_DISC_E_ANCHOR_CONF,     /* fewer than 6 confirmations */
    GZ_DISC_E_ANCHOR_UNTIL,    /* coin_valid_until below expiry_height, or not above the tip */
    /* The reader */
    GZ_DISC_E_WITHDRAWN,       /* W3: a withdrawal for this lobby is held */
    GZ_DISC_E_SUPERSEDED,      /* L6: the version held has the smaller expiry (or digest) */
    GZ_DISC_E_FULL,            /* the reader's table is full (L8: a reader may drop more) */
    GZ_DISC_E_OVER_CAP,        /* over its host's cap (A4) or its coin's allowance (A3), and not among the latest starts (A5) */
    /* Piece 2: the queries (gazpacho/query.h). Each means "ignore". */
    GZ_DISC_E_KIND,            /* not one of the design-C kinds 129 to 135 */
    GZ_DISC_E_DIRECTION,       /* a kind sent the wrong way (6.3) */
    GZ_DISC_E_SCOPE,           /* a nonzero scope (6.3) */
    GZ_DISC_E_RESERVED,        /* index record 10 (draft 1's card): never sent (6.1, 15) */
    GZ_DISC_E_ENTRIES,         /* index entries: not 49 bytes each, more than 4, or not strictly increasing */
    GZ_DISC_E_AS_OF,           /* as_of_height more than 6 blocks from the asker's tip (Q1) */
    GZ_DISC_E_UNASKED,         /* no request of this kind pending to that node (Q5) */
    GZ_DISC_E_LATE,            /* the request is older than 30 s (Q5) */
    GZ_DISC_E_WRONG_HOST,      /* signed by a key other than the node asked (Q1, Q4) */
    GZ_DISC_E_NOT_ASKED,       /* a lobby other than the one asked (Q4) */
    GZ_DISC_E_BUDGET,          /* over the source's budget (H2) */
    GZ_DISC_E_RATE,            /* the asker may not ask that node now (DQ2, F3) */
    GZ_DISC_E_NONE,            /* nothing to answer now */
    GZ_DISC_E_ONE_OF,          /* a listing answer without exactly one of records 2, 4, 6, 8 (6.1) */
    GZ_DISC_E_SIG_IN,          /* a signature handed to a builder does not verify under the key it must be by */
    GZ_DISC_E_ARGUMENT         /* a NULL pointer, a buffer too small, a value a builder refuses */
} gz_disc_err_t;

const char *gz_disc_err_name(gz_disc_err_t e);

/* ------------------------------------------------------------ the records */

typedef enum { GZ_DISC_ANCHOR_NONE = 0, GZ_DISC_ANCHOR_COIN = 1, GZ_DISC_ANCHOR_CHANNEL = 2 } gz_disc_anchor_kind_t;

typedef struct {
    gz_disc_anchor_kind_t kind;
    uint8_t outpoint[36];          /* coin: txid (32) || u32 index, as messages.md 1 */
    uint32_t valid_until;          /* coin */
    uint8_t coin_sig[64];          /* coin */
    const uint8_t *channel;        /* channel: the channel_announcement bytes, inside the input */
    size_t channel_len;
} gz_disc_anchor_t;

/* A decoded listing. Pointers point into the decoded input. */
typedef struct {
    uint8_t host_key[33];
    const uint8_t *outer;
    size_t outer_len;
    uint32_t start_height, expiry_height;
    gz_disc_anchor_t anchor;       /* kind NONE when record 10 is absent */
    uint8_t sig[64];
    uint8_t listing_id[32];        /* the outer_digest: names the lobby */
    uint8_t listing_digest[32];    /* TH("gazpacho/listing", every byte before record 240): names this version */
    uint16_t n_unknown_odd;
} gz_disc_listing_t;

typedef struct {
    uint8_t host_key[33];
    uint8_t listing_id[32];
    uint32_t withdrawn_height;
    uint8_t sig[64];
    uint8_t digest[32];            /* TH("gazpacho/withdrawal", every byte before record 240) */
    uint16_t n_unknown_odd;
} gz_disc_withdrawal_t;

/* L1 alone (and 9.1's encoding of the anchor): canonical TLV within 4,817
 * bytes, records 2, 4, 6, 8 and 240 present with their sizes, 240 last.
 * Writes both digests. Nothing about the values is checked. */
gz_disc_err_t gz_disc_listing_parse(const uint8_t *b, size_t n, gz_disc_listing_t *out);
/* 5.3's encoding alone: within 256 bytes, records 2, 4, 6, 240, 240 last. */
gz_disc_err_t gz_disc_withdrawal_parse(const uint8_t *b, size_t n, gz_disc_withdrawal_t *out);
/* 9.1: exactly one kind (records 4, 6 and 8; or record 2 alone). */
gz_disc_err_t gz_disc_anchor_parse(const uint8_t *b, size_t n, gz_disc_anchor_t *out);

/* Telling the two apart by content (17, N12): a withdrawal has record 4 of
 * exactly 32 bytes and no record 8; a listing has records 2, 4, 6, 8, 240
 * with record 4 longer than 32 bytes. Neither decodes: NONE. */
typedef enum { GZ_DISC_REC_NONE = 0, GZ_DISC_REC_LISTING, GZ_DISC_REC_WITHDRAWAL } gz_disc_rec_t;
gz_disc_rec_t gz_disc_classify(const uint8_t *b, size_t n);

/* TH("gazpacho/anchor", chain || host_key || coin_outpoint || u32 coin_valid_until) (9.1). */
void gz_disc_anchor_digest(const uint8_t chain[32], const uint8_t host_key[33], const uint8_t outpoint[36],
                           uint32_t valid_until, uint8_t out[32]);

/* ---------------------------------------------------------- the ports */

/* What the chain view says about a coin (A1). */
typedef struct {
    int spent;                     /* 1: spent */
    uint32_t confirmations;        /* 0: unconfirmed or unknown */
    uint64_t value_sat;
    uint8_t script[34];            /* the output's script */
    size_t script_len;
} gz_disc_coin_t;

/* The chain view (the wallet's own, DESIGN.md 10). `coin` returns 1 and
 * fills `out` when it knows the output; 0 when it cannot answer (no server,
 * no such output). The reader fails closed on 0. It is called on the
 * program's loop, so it must answer from memory and never wait on a server
 * (the program's coin desk, program/disc_coins.h, asks the chain worker
 * and answers 0 until the answer is in). */
typedef struct gz_disc_chain {
    void *ctx;
    int (*coin)(void *ctx, const uint8_t outpoint[36], gz_disc_coin_t *out);
} gz_disc_chain_t;

/* Where a record came from (9.3). */
typedef enum {
    GZ_DISC_DIRECT = 1,            /* a listing answer from the host the member asked: anchor optional */
    GZ_DISC_NOSTR  = 2,            /* anchor required (coin only, 14.1) */
    GZ_DISC_STORE  = 4,            /* a store node (design D): anchor optional */
    GZ_DISC_CHOSEN = 8             /* with DIRECT only: from a host the user added by hand (M-2 of the review of
                                      #396: its coinless listings go before those of hosts it did not choose) */
} gz_disc_carrier_t;

/* What a reader brings to a check. */
typedef struct {
    uint8_t chain[32];             /* the reader's network: signet (gz_terms_signet()) */
    gz_terms_policy_t policy;      /* the terms policy for L2 (the lobby's: gz_lobby_policy()) */
    const gz_tree_crypto_t *crypto;
    const gz_disc_chain_t *chain_view; /* may be NULL: then every coin anchor fails closed */
} gz_disc_ctx_t;

/* ---------------------------------------------------------- one record */

/* What a successful listing check learned. */
typedef struct {
    gz_disc_listing_t l;
    uint8_t profile;
    uint64_t deadline;             /* the outer deadline, Unix seconds */
    uint64_t channel_sat;
    uint64_t anchor_value;         /* coin anchors: the output's value V; else 0 */
} gz_disc_checked_t;

/* L1 to L5 on one listing, in that order, at the reader's tip and clock
 * (Unix seconds), for one carrier. On GZ_DISC_OK `out` is filled. */
gz_disc_err_t gz_disc_listing_check(const uint8_t *b, size_t n, const gz_disc_ctx_t *ctx, gz_disc_carrier_t carrier,
                                    uint32_t tip, uint64_t now, gz_disc_checked_t *out);
/* A1 for a decoded coin anchor backing a listing of `host_key` that expires
 * at `expiry`. Writes V on success. */
gz_disc_err_t gz_disc_coin_check(const gz_disc_ctx_t *ctx, const uint8_t host_key[33], const gz_disc_anchor_t *a,
                                 uint32_t expiry, uint32_t tip, uint64_t *value);
/* W1 on one withdrawal. */
gz_disc_err_t gz_disc_withdrawal_check(const uint8_t *b, size_t n, const gz_disc_ctx_t *ctx, uint32_t tip,
                                       gz_disc_withdrawal_t *out);

/* A3: 0 if V < unit / 4, else min(4, max(1, floor(V / unit))). */
uint32_t gz_disc_allowance(uint64_t value, uint64_t unit);

/* ---------------------------------------------------------- building */

typedef struct {
    const uint8_t *outer;          /* the outer terms record, byte for byte what terms_offer carries */
    size_t outer_len;
    uint32_t start_height, expiry_height;
    const uint8_t *anchor;         /* the anchor value (9.1), or NULL */
    size_t anchor_len;
} gz_disc_listing_in_t;

/* Building is two steps, and this module signs nothing. *_prepare writes
 * every record before record 240 and the digest to be signed; the caller has
 * that digest signed by the key it must be by (the host key; for an anchor
 * 02 || Q) and hands the signature to *_seal, which verifies it under that
 * key before writing record 240. Who signs is the program's business, through
 * the signer, once its typed operation is settled (D-disc1-1); nothing here
 * reaches a secret.
 *
 * 5.1: the host key is the outer record's. Refuses (GZ_DISC_E_ARGUMENT) an
 * outer record that does not decode under terms.md 2, profile 4, heights
 * outside L4's order and 1,008, an anchor that is not one kind of 9.1, or a
 * result that would be over 4,817 bytes or `cap` once signed. `*body_len`
 * gets the length of the records before 240, `digest` TH("gazpacho/listing",
 * those bytes). */
gz_disc_err_t gz_disc_listing_prepare(const gz_disc_listing_in_t *in, uint8_t *out, size_t cap, size_t *body_len,
                                      uint8_t digest[32]);
/* Appends record 240 holding `sig` to the `body_len` bytes of `buf` that
 * gz_disc_listing_prepare wrote, if `sig` verifies under the listing's host
 * key over its digest (GZ_DISC_E_SIG_IN otherwise, and `*len` stays 0). What
 * it returns decodes as it will be read (L1). */
gz_disc_err_t gz_disc_listing_seal(uint8_t *buf, size_t cap, size_t body_len, const uint8_t sig[64],
                                   const gz_tree_crypto_t *crypto, size_t *len);
/* 5.3 (W7: the host makes one when a lobby starts or is cancelled): records
 * 2, 4 and 6 (75 bytes) and TH("gazpacho/withdrawal", them). The host key
 * must be a point. */
gz_disc_err_t gz_disc_withdrawal_prepare(const uint8_t host_key[33], const uint8_t listing_id[32], uint32_t height,
                                         const gz_tree_crypto_t *crypto, uint8_t *out, size_t cap, size_t *body_len,
                                         uint8_t digest[32]);
/* Appends record 240 (141 bytes in all) if `sig` verifies under the host key. */
gz_disc_err_t gz_disc_withdrawal_seal(uint8_t *buf, size_t cap, size_t body_len, const uint8_t sig[64],
                                      const gz_tree_crypto_t *crypto, size_t *len);
/* 9.1, a coin anchor of 110 bytes. `coin_sig` is the output key Q's (x-only)
 * signature over gz_disc_anchor_digest(chain, host_key, outpoint,
 * valid_until); it is verified under 02 || Q before anything is written. */
gz_disc_err_t gz_disc_coin_anchor_build(const uint8_t chain[32], const uint8_t host_key[33],
                                        const uint8_t outpoint[36], uint32_t valid_until, const uint8_t q[32],
                                        const uint8_t coin_sig[64], const gz_tree_crypto_t *crypto,
                                        uint8_t *out, size_t cap, size_t *len);

/* ---------------------------------------------------------- the reader */

/* Bounds of one reader. A reader keeps no listing bytes: each entry names
 * its version by listing_digest, and the caller keeps the bytes it wants to
 * show under that name. */
#define GZ_DISC_READER_LISTINGS    128u   /* places for listings backed by a checked coin */
#define GZ_DISC_READER_COINLESS    32u    /* places for listings without one (direct answers, M-2) */
#define GZ_DISC_READER_ALL         (GZ_DISC_READER_LISTINGS + GZ_DISC_READER_COINLESS)
#define GZ_DISC_READER_WITHDRAWALS 256u

typedef struct {
    uint8_t host_key[33];
    uint8_t listing_id[32];
    uint8_t listing_digest[32];
    uint32_t start_height, expiry_height;
    uint64_t deadline;
    uint8_t profile;
    uint64_t channel_sat;
    uint8_t carriers;              /* gz_disc_carrier_t bits this exact version arrived by */
    uint8_t coin;                  /* 1: backed by a coin anchor (checked) */
    uint8_t outpoint[36];
    uint32_t valid_until;
    uint64_t value;                /* V */
    uint32_t checked_height;       /* the tip when the coin was last checked (A2) */
} gz_disc_entry_t;

typedef struct {
    uint8_t host_key[33];
    uint8_t listing_id[32];
    uint32_t withdrawn_height;
    uint8_t hid;                   /* 1: it has hidden a listing (kept before others when full) */
} gz_disc_tomb_t;

typedef struct {
    gz_disc_ctx_t ctx;
    uint16_t n_listings, n_tombs;
    gz_disc_entry_t listings[GZ_DISC_READER_ALL];
    gz_disc_tomb_t tombs[GZ_DISC_READER_WITHDRAWALS];
} gz_disc_reader_t;

/* GZ_DISC_E_CHAIN unless ctx->chain is signet (section 2: unregistered
 * numbers, signet only); GZ_DISC_E_ARGUMENT without a crypto provider. */
gz_disc_err_t gz_disc_reader_init(gz_disc_reader_t *r, const gz_disc_ctx_t *ctx);
/* A listing as it arrives: L1 to L5, then W3 against the held withdrawals,
 * then L6 against the held version (a held version no longer live counts as
 * absent). A new lobby is then held under the caps, applied at insert so
 * that no host and no coin can take more places than it may show: at most 4
 * live entries per host key (A4) and, for a listing seen on Nostr alone, at
 * most its coin's allowance (A3), keeping the latest starts (A5); a newcomer
 * that is not among them gets GZ_DISC_E_OVER_CAP, else it takes the place of
 * the held one that no longer is. Listings backed by a checked coin and
 * listings without one have separate places (M-2 of the review of #396):
 * 128 and 32, so a coinless listing never takes a coin-backed one's place.
 * Full coin-backed places refuse a newcomer (GZ_DISC_E_FULL) unless it came
 * from a direct query: that one takes the place of a coin-backed entry not
 * seen directly, from the host holding the most, its last by A5. Full
 * coinless places take a newcomer only in place of an entry from a host not
 * chosen (when the newcomer's host was: carrier DIRECT | CHOSEN) or from a
 * host holding at least two more coinless places than the newcomer's host;
 * an entry not chosen goes first, then the host holding the most, its last
 * by A5; otherwise GZ_DISC_E_FULL. GZ_DISC_OK if this version is held now
 * (also when the same bytes come again, by another carrier). */
gz_disc_err_t gz_disc_reader_add_listing(gz_disc_reader_t *r, const uint8_t *b, size_t n, gz_disc_carrier_t carrier,
                                         uint32_t tip, uint64_t now);
/* A withdrawal as it arrives: W1, then held (W2) and every held version of
 * its lobby dropped (W3). From any carrier and any author. */
gz_disc_err_t gz_disc_reader_add_withdrawal(gz_disc_reader_t *r, const uint8_t *b, size_t n, uint32_t tip);
/* The listings shown at this tip and clock, at most `cap`, ordered by host
 * key and then by latest start (ties by smaller listing_id). Before choosing:
 * W2 forgets old withdrawals; expired listings are dropped; A2 re-checks a
 * coin last checked more than 6 blocks ago (a failure drops the listing; a
 * chain view that cannot answer hides it this time); A6 drops every listing
 * whose coin is presented by two host keys; then A3 (Nostr-only listings, per
 * coin) and A4 (per host) keep the latest starts. Returns how many it wrote;
 * `*total` (may be NULL) gets how many are shown in all. */
size_t gz_disc_reader_shown(gz_disc_reader_t *r, uint32_t tip, uint64_t now, gz_disc_entry_t *out, size_t cap,
                            size_t *total);

#endif

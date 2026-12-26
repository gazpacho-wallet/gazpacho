/* Discovery, piece 2: the direct queries of design C (spec/discovery.md
 * draft 4.1, sections 3, 6.1, 6.3 to 6.5 and 14; docs/full-scope/07-discovery.md
 * 13, design C row "bit 449, kinds 129 to 135").
 *
 * What this module does:
 *   - the feature bit 449 (`factory_capable`, section 3): writes and reads it
 *     in a BOLT 9 feature field;
 *   - the native message table of the four design-C kinds (6.3): which side
 *     sends which, scope all zero, and "ignore, never refuse";
 *   - the records of 6.1: lobby_index_request, the signed index record and
 *     lobby_index, listing_request, and the listing answer, each built and
 *     decoded strictly. The index is built in two steps like a listing
 *     (piece 1): this module signs nothing;
 *   - the host's side (6.4): what it answers (H1, H3 to H6) from the lobbies
 *     the program gives it, and its budgets (H2): per source, per Tor
 *     connection with a shared Tor total, served in turn, and a total per
 *     second; requests wait in a bounded queue and are answered in turn;
 *   - the asker's side (6.5, 14 DQ2): which hosts it may ask and when (once
 *     per node per hour, at most 32 nodes per hour; F3: 10 minutes after a
 *     host that did not answer), and Q1, Q2, Q4, Q5 on what comes back:
 *     an answer is taken only from the host asked, for a request still
 *     pending; a listing or withdrawal that passes goes to a piece-1 reader.
 *
 * What it leaves to later pieces: putting the bit in `init` and routing the
 * kinds to this module (the program and its transport), the onion carrier
 * (design D), the Nostr annex, and the find screen. Nothing found here is
 * relied on: a member joins through hello with the listing's outer_digest as
 * scope, checked by terms.md 7.
 *
 * Pure C11 like piece 1: no allocation, no input or output, no clock (times
 * are milliseconds handed in), no global state. */
#ifndef GAZPACHO_QUERY_H
#define GAZPACHO_QUERY_H

#include <stddef.h>
#include <stdint.h>
#include "gazpacho/listing.h"

/* Section 3 and D0: the pair 448/449, 449 sent; a field of 57 bytes. */
#define GZ_DISC_FEATURE_BIT       449u
#define GZ_DISC_FEATURE_BYTES     57u

/* 6.3: the design-C kinds. */
#define GZ_DISC_KIND_INDEX_REQ    129u
#define GZ_DISC_KIND_INDEX        131u
#define GZ_DISC_KIND_LISTING_REQ  133u
#define GZ_DISC_KIND_LISTING      135u

/* 6.1 */
#define GZ_DISC_INDEX_MAX         640u   /* the index record */
#define GZ_DISC_ENTRY_LEN         49u    /* outer_digest 32, deadline 8, profile 1, channel_sat 8 */
#define GZ_DISC_ENTRIES_MAX       4u
#define GZ_DISC_INDEX_REQ_MAX     64u    /* a request this module reads: 34 bytes and a few unknown odd records */
#define GZ_DISC_LISTING_REQ_MAX   128u
#define GZ_DISC_ANSWER_MAX        (GZ_DISC_LISTING_MAX + 4u)   /* record 2 holding the largest listing */
#define GZ_DISC_INDEX_MSG_MAX     (GZ_DISC_INDEX_MAX + 3u)

/* 6.4 H2 and 6.5 Q5, F3; 14 DQ2 (informative defaults, taken as written). */
#define GZ_DISC_WINDOW_MS         10000u /* H2's window */
#define GZ_DISC_SRC_INDEX         1u     /* per source and window */
#define GZ_DISC_SRC_LISTING       4u
#define GZ_DISC_TOR_INDEX         8u     /* every Tor connection together, per window */
#define GZ_DISC_TOR_LISTING       32u
#define GZ_DISC_PER_SECOND        50u    /* every query, per second */
#define GZ_DISC_ANSWER_WAIT_MS    30000u /* Q5, F3: an answer later than this is dropped; a request older is not answered */
#define GZ_DISC_GIVE_UP_MS        600000u   /* F3: no answer in 30 s, that node is left alone for 10 minutes */
#define GZ_DISC_POLL_NODE_MS      3600000u  /* DQ2: at most once per node per hour */
#define GZ_DISC_POLL_NODES        32u       /* DQ2: at most 32 nodes per hour */
#define GZ_DISC_AS_OF_SLACK       6u        /* Q1 */

/* ------------------------------------------------------------ the bit */

/* Sets bit 449 in the BOLT 9 feature field f[0..*n) (big-endian: the last
 * byte holds bits 0 to 7), widening it to 57 bytes if it is shorter (zero
 * bytes in front). Never sets 448, 450 or 451. GZ_DISC_E_ARGUMENT if `cap`
 * is below the result. */
gz_disc_err_t gz_disc_feature_set(uint8_t *f, size_t *n, size_t cap);
/* 1 if a peer's field says it speaks discovery (449, or 448 in case a peer
 * sets the even bit; section 3.1), else 0. */
int gz_disc_feature_has(const uint8_t *f, size_t n);

/* ------------------------------------------------------------ the table */

typedef enum { GZ_DISC_AT_HOST = 1, GZ_DISC_AT_ASKER = 2 } gz_disc_side_t;

/* 6.3 and messages.md 4.1: a discovery message arriving at `at`. GZ_DISC_OK
 * if it is one of the four kinds, sent the right way, with a zero scope;
 * otherwise a reason (GZ_DISC_E_KIND, GZ_DISC_E_DIRECTION, GZ_DISC_E_SCOPE).
 * Every reason means IGNORE: discovery is never worth a disconnect. */
gz_disc_err_t gz_disc_native_check(uint16_t kind, const uint8_t scope[32], gz_disc_side_t at);

/* ------------------------------------------------------------ records */

typedef struct {
    uint8_t outer_digest[32];
    uint64_t deadline;
    uint8_t profile;
    uint64_t channel_sat;
} gz_disc_entry_hint_t;

typedef struct {
    uint8_t chain[32];
    uint8_t profiles;              /* record 3 when has_profiles: bit (p - 1) for profile p */
    uint8_t has_profiles;
} gz_disc_index_req_t;

typedef struct {
    uint8_t chain[32];
    uint8_t host_key[33];
    uint32_t as_of_height;
    uint8_t n_entries;
    gz_disc_entry_hint_t entries[GZ_DISC_ENTRIES_MAX];
    uint8_t sig[64];
    uint8_t digest[32];            /* TH("gazpacho/index", every byte before record 240) */
} gz_disc_index_t;

typedef struct {
    uint8_t chain[32];
    uint8_t outer_digest[32];
} gz_disc_listing_req_t;

typedef enum {
    GZ_DISC_ANS_LISTING = 2, GZ_DISC_ANS_UNKNOWN = 4, GZ_DISC_ANS_WITHDRAWN = 6, GZ_DISC_ANS_TOO_LARGE = 8
} gz_disc_ans_kind_t;

typedef struct {
    gz_disc_ans_kind_t kind;
    const uint8_t *rec;            /* listing or withdrawal bytes, inside the input */
    size_t rec_len;
    uint8_t digest[32];            /* unknown: the digest it names */
    uint16_t too_large;
} gz_disc_answer_t;

/* lobby_index_request: record 2 chain, record 3 only if has_profiles. */
gz_disc_err_t gz_disc_index_req_build(const gz_disc_index_req_t *q, uint8_t *out, size_t cap, size_t *len);
/* Records 2 (32) required, 3 (one byte, bits 3 to 7 zero) optional; canonical,
 * no unknown even record, at most GZ_DISC_INDEX_REQ_MAX bytes. */
gz_disc_err_t gz_disc_index_req_parse(const uint8_t *b, size_t n, gz_disc_index_req_t *out);
/* The index record (6.1), its encoding alone: within 640 bytes; records 2, 4,
 * 6, 240 required, 240 last; record 8 a multiple of 49 bytes, at most 4
 * entries, digests strictly increasing (absent: no entries); record 10 never
 * (GZ_DISC_E_RESERVED). */
gz_disc_err_t gz_disc_index_parse(const uint8_t *b, size_t n, gz_disc_index_t *out);
/* The index in two steps, like a listing: the records before 240 (entries
 * sorted here) and TH("gazpacho/index", them); then the host key's signature,
 * verified, appended. */
gz_disc_err_t gz_disc_index_prepare(const uint8_t chain[32], const uint8_t host_key[33], uint32_t as_of,
                                    const gz_disc_entry_hint_t *entries, size_t n_entries, uint8_t *out,
                                    size_t cap, size_t *body_len, uint8_t digest[32]);
gz_disc_err_t gz_disc_index_seal(uint8_t *buf, size_t cap, size_t body_len, const uint8_t sig[64],
                                 const gz_tree_crypto_t *crypto, size_t *len);
/* lobby_index: one record, type 2, holding the index record. */
gz_disc_err_t gz_disc_index_msg_build(const uint8_t *index, size_t n, uint8_t *out, size_t cap, size_t *len);
gz_disc_err_t gz_disc_index_msg_parse(const uint8_t *b, size_t n, const uint8_t **index, size_t *index_len);
gz_disc_err_t gz_disc_listing_req_build(const gz_disc_listing_req_t *q, uint8_t *out, size_t cap, size_t *len);
gz_disc_err_t gz_disc_listing_req_parse(const uint8_t *b, size_t n, gz_disc_listing_req_t *out);
/* The listing answer: exactly one of records 2 (1 to 4,817), 4 (32),
 * 6 (1 to 256), 8 (u16). The record inside is not checked here. */
gz_disc_err_t gz_disc_answer_build(gz_disc_ans_kind_t kind, const uint8_t *v, size_t vlen, uint8_t *out,
                                   size_t cap, size_t *len);
gz_disc_err_t gz_disc_answer_parse(const uint8_t *b, size_t n, gz_disc_answer_t *out);

/* ------------------------------------------------------------ the host */

/* Who sent a request (H2). On clearnet the source is the address group
 * (13.2 P1): connections of one group share one budget. Over Tor (and other
 * privacy networks) it is the connection, and every Tor connection draws on
 * one Tor total. A connection that proves a resource (a channel with the
 * host, a seat in one of its lobbies) is served before the rest. */
typedef struct {
    uint8_t conn[33];              /* the connection's BOLT 8 key */
    uint8_t group[16];             /* clearnet: the address group; ignored over Tor */
    uint8_t tor;
    uint8_t resource;
} gz_disc_source_t;

#define GZ_DISC_HOST_LOBBIES   8u   /* listed lobbies the host serves */
#define GZ_DISC_HOST_WD        32u  /* withdrawals it serves (W7) */
#define GZ_DISC_HOST_CONNS     64u  /* connections with requests waiting or counted */
#define GZ_DISC_HOST_GROUPS    64u  /* clearnet groups counted in this window */
#define GZ_DISC_PEND_LISTING   4u   /* listing requests waiting per connection */
#define GZ_DISC_GROUP_PLACES   4u   /* places with requests waiting per clearnet address group (M-1) */

typedef struct {
    uint8_t outer_digest[32];
    uint16_t len;
    uint8_t b[GZ_DISC_LISTING_MAX];
    uint32_t start_height, expiry_height;
    gz_disc_entry_hint_t hint;     /* deadline, profile, channel_sat from the outer record */
} gz_disc_host_lobby_t;

typedef struct {
    uint8_t listing_id[32];
    uint32_t withdrawn_height;
    uint16_t len;
    uint8_t b[GZ_DISC_WITHDRAWAL_MAX];
} gz_disc_host_wd_t;

typedef struct {
    uint8_t outer_digest[32];
    uint64_t at_ms;
} gz_disc_pend_t;

typedef struct {
    gz_disc_source_t src;
    uint8_t used;                  /* slot in use */
    uint8_t idx_pending;           /* one lobby_index_request waiting */
    uint64_t idx_at_ms;
    uint8_t n_lst;
    gz_disc_pend_t lst[GZ_DISC_PEND_LISTING];
    uint64_t window;               /* the window the counters below are for (Tor: per connection) */
    uint8_t idx_used, lst_used;
    uint64_t last_served_ms;       /* in turn: the connection served longest ago goes first */
    uint8_t served_ever;
    uint64_t seen_ms;
} gz_disc_host_conn_t;

typedef struct {
    uint8_t group[16];
    uint8_t used;
    uint64_t window;
    uint8_t idx_used, lst_used;
} gz_disc_host_group_t;

typedef struct {
    gz_disc_ctx_t ctx;             /* chain (signet), crypto */
    uint8_t host_key[33];
    uint16_t n_lobbies, n_wd;
    gz_disc_host_lobby_t lobbies[GZ_DISC_HOST_LOBBIES];
    gz_disc_host_wd_t wd[GZ_DISC_HOST_WD];
    uint16_t index_len;            /* the current signed index record (0: none) */
    uint8_t index[GZ_DISC_INDEX_MAX];
    uint32_t index_as_of;
    gz_disc_host_conn_t conns[GZ_DISC_HOST_CONNS];
    gz_disc_host_group_t groups[GZ_DISC_HOST_GROUPS];
    uint64_t tor_window;
    uint8_t tor_idx_used, tor_lst_used;
    uint64_t second;
    uint32_t second_used;
} gz_disc_host_t;

/* GZ_DISC_E_CHAIN unless signet; GZ_DISC_E_ARGUMENT without crypto or with a
 * host key that is not a point. */
gz_disc_err_t gz_disc_host_init(gz_disc_host_t *h, const gz_disc_ctx_t *ctx, const uint8_t host_key[33]);
/* A lobby the host lists in state Open (H1): its own signed listing, checked
 * as the host's (decodes, its host key, its signature, its chain, not a
 * Circle). Replaces the held listing of the same lobby. GZ_DISC_E_WITHDRAWN
 * if the host already withdrew it (W4); GZ_DISC_E_FULL past 8 lobbies. */
gz_disc_err_t gz_disc_host_list(gz_disc_host_t *h, const uint8_t *listing, size_t n);
/* The lobby is no longer Open but not ended (unlisted): no longer served. */
void gz_disc_host_unlist(gz_disc_host_t *h, const uint8_t outer_digest[32]);
/* W7: the lobby started or was cancelled. Its own withdrawal, checked (W1
 * at `tip`); the listing goes, and the withdrawal is served in its place
 * until withdrawn_height + 1,014. Full: the oldest withdrawal goes. */
gz_disc_err_t gz_disc_host_withdraw(gz_disc_host_t *h, const uint8_t *withdrawal, size_t n, uint32_t tip);
/* The index the host serves now, in two steps (the host signs it through its
 * signer): the entries are the host's listed lobbies still live at `as_of`
 * and `now`, at most 4, the latest starts (A5), in increasing digest order.
 * The seal checks the signature and that the record is this host's. */
gz_disc_err_t gz_disc_host_index_prepare(const gz_disc_host_t *h, uint32_t as_of, uint64_t now, uint8_t *out,
                                         size_t cap, size_t *body_len, uint8_t digest[32]);
gz_disc_err_t gz_disc_host_index_seal(gz_disc_host_t *h, uint8_t *buf, size_t cap, size_t body_len,
                                      const uint8_t sig[64], size_t *len);
/* A request arriving (kind 129 or 133, already through gz_disc_native_check).
 * GZ_DISC_OK: it waits its turn. Otherwise it is dropped silently, with the
 * reason: a record that does not decode, another chain (H6), the source's
 * budget for this window already spent or a request of that kind already
 * waiting from it (GZ_DISC_E_BUDGET), no room (GZ_DISC_E_FULL). */
gz_disc_err_t gz_disc_host_receive(gz_disc_host_t *h, const gz_disc_source_t *src, uint16_t kind,
                                   const uint8_t *records, size_t n, uint64_t now_ms);
/* The next answer to send at `now_ms`, if any request may be answered now:
 * resource connections first, then the connection served longest ago (never
 * served first), each request within its source's budget, the Tor total
 * and the total per second (H2). Requests waiting 30 s are dropped. Writes
 * the connection, the kind (131 or 135) and the records, and returns
 * GZ_DISC_OK; GZ_DISC_E_NONE when nothing may be answered now. The answer
 * depends only on the request and the host's state, never on who asked
 * (H3); without a current index, an index request waits. `tip` and `now`
 * (Unix seconds) decide which listings are still live. */
gz_disc_err_t gz_disc_host_next(gz_disc_host_t *h, uint64_t now_ms, uint32_t tip, uint64_t now, uint8_t conn[33],
                                uint16_t *kind, uint8_t *out, size_t cap, size_t *len);
/* A connection closed: its waiting requests go. */
void gz_disc_host_gone(gz_disc_host_t *h, const uint8_t conn[33]);

/* ------------------------------------------------------------ the asker */

#define GZ_DISC_ASK_NODES    64u   /* hosts remembered (DQ2, F3) */
#define GZ_DISC_ASK_PENDING  GZ_DISC_ENTRIES_MAX   /* listing requests pending per host */

typedef struct {
    uint8_t node[33];
    uint8_t used;
    uint64_t last_asked_ms;        /* DQ2 */
    uint8_t asked_ever;
    uint64_t quiet_until_ms;       /* F3 */
    uint8_t idx_pending;
    uint64_t idx_at_ms;
    uint8_t idx_chain[32];
    uint8_t n_lst;
    gz_disc_pend_t lst[GZ_DISC_ASK_PENDING];
    uint8_t chosen;                /* the user added this host by hand (M-2): its listings go in as DIRECT | CHOSEN */
    uint64_t person_ms;            /* the last index request the person started (gz_disc_ask_index_now) */
    uint8_t person_ever;
} gz_disc_ask_node_t;

typedef struct {
    gz_disc_ctx_t ctx;
    gz_disc_ask_node_t nodes[GZ_DISC_ASK_NODES];
    uint64_t asked_ms[GZ_DISC_POLL_NODES];   /* when each of the last 32 nodes was first asked this hour */
} gz_disc_asker_t;

gz_disc_err_t gz_disc_asker_init(gz_disc_asker_t *a, const gz_disc_ctx_t *ctx);
/* May the asker send lobby_index_request to `node` now (DQ2, F3)? If so the
 * request's records are written, the request is pending, and GZ_DISC_OK is
 * returned; otherwise GZ_DISC_E_RATE (not now) and nothing is written.
 * `profiles` 0 means every profile (record 3 absent). */
gz_disc_err_t gz_disc_ask_index(gz_disc_asker_t *a, const uint8_t node[33], uint8_t profiles, uint64_t now_ms,
                                uint8_t *out, size_t cap, size_t *len);
/* The same for a query the person starts (local-api.md 21: at most once
 * per 10 s per host, that API's own limit). DQ2's limits are for the
 * asker's own polls: this request neither waits for them nor counts in
 * them. A request already pending to the node, F3's quiet time, or a
 * person's request to it under 10 s ago: GZ_DISC_E_RATE (D-disc3-4). */
#define GZ_DISC_PERSON_MS 10000u
gz_disc_err_t gz_disc_ask_index_now(gz_disc_asker_t *a, const uint8_t node[33], uint8_t profiles, uint64_t now_ms,
                                    uint8_t *out, size_t cap, size_t *len);
/* A lobby_index from `node` (the connection's BOLT 8 key). Q1 and Q5: a
 * request to that node pending and under 30 s; the index decodes within 640
 * bytes; its chain is the request's, its host key the node's, its signature
 * verifies, as_of_height within 6 blocks of `tip`. The entries are hints
 * (Q2), written to `hints` (at most 4). Anything else: dropped, with the
 * reason; the request stays pending only if the answer was not from it. */
gz_disc_err_t gz_disc_on_index(gz_disc_asker_t *a, const uint8_t node[33], const uint8_t *records, size_t n,
                               uint32_t tip, uint64_t now_ms, gz_disc_entry_hint_t hints[GZ_DISC_ENTRIES_MAX],
                               size_t *n_hints);
/* A listing_request to `node` (a hint from its index, or a digest learnt
 * elsewhere): only while fewer than 4 are pending to it, the same digest is
 * not already pending, the node is not left alone (F3), and the asker has a
 * place for the node (64, none taken from a node with a request pending or
 * left alone); GZ_DISC_E_RATE otherwise. DQ2's hourly count is for index
 * polls only. */
gz_disc_err_t gz_disc_ask_listing(gz_disc_asker_t *a, const uint8_t node[33], const uint8_t outer_digest[32],
                                  uint64_t now_ms, uint8_t *out, size_t cap, size_t *len);
/* A listing answer from `node` (Q4, Q5). It must answer a pending request
 * of that node: a listing whose outer_digest is the one asked and whose host
 * key is the node's, passed to `reader` (L1 to L8, carrier DIRECT); a
 * withdrawal of that lobby by the node's key, passed to `reader` (W1, held);
 * `unknown` naming the digest asked. `too_large` is onion only: dropped here.
 * Returns what the reader said, or the reason it was dropped; `*kind` gets
 * the answer's kind when it decoded. */
gz_disc_err_t gz_disc_on_listing(gz_disc_asker_t *a, gz_disc_reader_t *reader, const uint8_t node[33],
                                 const uint8_t *records, size_t n, uint32_t tip, uint64_t now, uint64_t now_ms,
                                 gz_disc_ans_kind_t *kind);
/* M-2: the node, once remembered (after gz_disc_ask_index took it), is a
 * host the user added by hand: the listings it answers with are passed to
 * the reader as DIRECT | CHOSEN. Nothing if the node is not remembered. */
void gz_disc_asker_choose(gz_disc_asker_t *a, const uint8_t node[33]);
/* Time passes: requests pending 30 s are dropped (Q5) and, for an index
 * request, the node is left alone for 10 minutes (F3). */
void gz_disc_asker_tick(gz_disc_asker_t *a, uint64_t now_ms);

#endif

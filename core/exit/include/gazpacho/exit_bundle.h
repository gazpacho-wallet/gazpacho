/* The watch-and-exit bundle's contents for design 2, and the locked
 * watcher's engine loaded from it (spec/exit.md 6.4, 6.6 and W1 to W5;
 * spec/storage-encryption.md 8.7; DESIGN-2-BUILD.md 4.1 piece W3). Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers.
 *
 * While the wallet is locked the program cannot read the journal and holds
 * no key that signs. The member must still be paid at E (exit.md 6.4: the
 * payout starts "without waiting for ... an unlock (when a bundle is
 * armed)"). So every design-2 factory the member holds payouts in goes into
 * the bundle as one entry: its member exit plan (the journal's exit_plan
 * record, the tree path) and its payouts (the journal's
 * payouts_held record: the distribution, the payouts of its path and the
 * leaf transaction, each fully signed). Neither holds a commitment of the
 * member's own, or anything from which one could be completed (W2).
 *
 * The locked watcher loads each entry into a fresh member engine
 * (gz_xb_load) with a port that cannot sign (no bump: exit.md 5.3's own
 * output child needs the payout key). From then on it is W1's engine: it
 * starts by itself at the first synced tip at or above E and publishes the
 * distribution, or the payout below what the host published, then the leaf
 * transaction and the channel and spare payouts, each with its anchor-only
 * child, sent again at every tip until buried. Its saves are the watcher's
 * own (the program writes them to the watcher's log, never the journal); at
 * unlock the node's own engine takes its decisions from the chain (W3).
 *
 * Contents (a TLV stream, big-endian): 0 format (u8, 2); 10 + 2i entry i
 * (i below GZ_XB_MAX_FACTORIES, no gap). An entry: 2 the exit_plan record's
 * bytes; 4 the payouts_held record's bytes; nothing else is accepted. The
 * bundle never holds a lobby id (storage-encryption.md 8.7.2, B3; rev207b
 * M-2): in both records the scope field (field 0) holds the factory's local
 * number instead (gz_xb_local_id), and the loader refuses any other value.
 * Format 1 (with the scope) is refused.
 *
 * 6, the deadline list (storage-encryption.md 8.7.2 B10; local-api.md 4.10
 * IL-8; B0-13): one entry per deadline-bound action the watcher cannot
 * derive alone, GZ_XB_DL_LEN bytes each: kind (u8: 1 a released incoming
 * payment, 2 an exit step that needs the key), a (u32: the payment's local
 * number, or the factory's), b (u32: the channel's local number, or the
 * step), h (u32: the payment's expiry, 0 for a step) and the deadline (u32,
 * go_on_chain_by(h) or the step's date; never 0). Heights and local numbers
 * only: no amount, hash, secret or transaction (invariant T). Absent when
 * there is none.
 *
 * Pure core: strict C11, no allocation, no I/O. */
#ifndef GAZPACHO_EXIT_BUNDLE_H
#define GAZPACHO_EXIT_BUNDLE_H

#include "gazpacho/exit_engine.h"

#define GZ_XB_FORMAT 2u   /* 2: no lobby id (rev207b M-2); 1 is refused */
#define GZ_XB_MAX_FACTORIES 16u   /* the node's exit plans (GZ_NODE_EXIT_PLANS) */
#define GZ_XB_MAX_DEADLINES 32u   /* B10's entries: the lock's items (GZ_IL_MAX_ITEMS) twice over */
#define GZ_XB_DL_LEN 17u

enum { GZ_XB_DL_PAYMENT = 1, GZ_XB_DL_EXIT_STEP = 2 };

/* One entry of B10, the deadline list. */
typedef struct {
    uint8_t kind;          /* GZ_XB_DL_* */
    uint32_t a, b, h, deadline;
} gz_xb_deadline_t;

/* The rule-off test builds (as core/channel's GZ_CH_RULE): GZ_XB_RULE(id) is
 * 1 in every build but the one compiled with GZ_XB_RULE_OFF=id. */
#ifndef GZ_XB_RULE_OFF
#define GZ_XB_RULE_OFF 0
#endif
#define GZ_XB_RULE(id) (GZ_XB_RULE_OFF != (id))
enum {
    /* W3, exit.md 6.4: the bundle's payouts reach the locked engine, so a
     * locked wallet is paid at E without an unlock */
    GZ_XB_RULE_PAYOUTS = 1
};

typedef enum {
    GZ_XB_OK = 0,
    GZ_XB_ARGUMENT,       /* NULL, or more entries than GZ_XB_MAX_FACTORIES */
    GZ_XB_CORRUPT,        /* not a well-formed entry, a field unknown or missing, a record the engine refuses,
                             or payouts that are not this plan's path */
    GZ_XB_NOT_PAYOUT,     /* a host plan, or a member plan with no payouts: nothing a locked wallet may run */
    GZ_XB_NO_SPACE,
    GZ_XB_FAMILY,         /* spec/safety-rule.md 3b: the register this build compiled does not admit a family of
                           * the entry (AX-5 the payouts, AX-9 the distribution); nothing is written */
    GZ_XB_VERSION         /* a solo tree's factory given to gz_xb_load: this caller does not run its walk (exit.md 6.6) */
} gz_xb_err_t;

/* The factory's local number in the bundle (storage-encryption.md 8.7.2 B3:
 * never the lobby id): its funding outpoint's txid, the first four bytes
 * XORed with the vout (big-endian), from the exit_plan record. 1, or 0 for a
 * record without a funding outpoint. Distinct outpoints give distinct
 * numbers. */
int gz_xb_local_id(gz_bytes_t plan_rec, uint8_t local[32]);

/* One entry from the factory's journal records (their bytes as saved, both
 * of `scope`, else GZ_XB_CORRUPT); the scope is written as the local number. */
gz_xb_err_t gz_xb_entry(const uint8_t scope[32], gz_bytes_t plan_rec, gz_bytes_t held_rec, uint8_t *out, size_t cap,
                        size_t *len);

/* The contents of n entries. */
gz_xb_err_t gz_xb_contents(const gz_bytes_t *entries, size_t n, uint8_t *out, size_t cap, size_t *len);

/* The contents of n entries and B10's ndl deadlines (GZ_XB_ARGUMENT for
 * more than GZ_XB_MAX_DEADLINES, an unknown kind or a deadline 0). */
gz_xb_err_t gz_xb_contents_dl(const gz_bytes_t *entries, size_t n, const gz_xb_deadline_t *dl, size_t ndl,
                              uint8_t *out, size_t cap, size_t *len);

/* B10 of contents into out (cap entries): 1 and *n (0 when absent), or -1
 * for contents that do not read or a list that is not well formed (a
 * length not a multiple of GZ_XB_DL_LEN, more than cap or
 * GZ_XB_MAX_DEADLINES, an unknown kind, a deadline 0). */
int gz_xb_deadlines_get(gz_bytes_t contents, gz_xb_deadline_t *out, size_t cap, size_t *n);

/* The design-2 unlock_by from B10 (exit.md 4.4): the earliest deadline, or
 * 0 when there is none. */
uint32_t gz_xb_unlock_by(const gz_xb_deadline_t *dl, size_t n);

/* B10's next list (local-api.md 4.10 IL-8; revlbb M2, revlba L-3), into out
 * (cap entries; returns their number). `old` is the list now; `cur` the
 * entries the engine reports now (added, or brought up to date: an entry is
 * the same entry by kind, a and b); `snap` the entries a payment record of
 * the batch being saved names, when `have_rec`. An entry of `old` is
 * removed only when the batch has such a record and neither it nor `cur`
 * names the entry: never from an engine that reports nothing (held, not set
 * up: no record), never in a batch before the one that records the end. */
size_t gz_xb_dl_merge(const gz_xb_deadline_t *old, size_t n_old, const gz_xb_deadline_t *cur, size_t n_cur,
                      const gz_xb_deadline_t *snap, size_t n_snap, int have_rec, gz_xb_deadline_t *out, size_t cap);

/* Entry i of contents: 1 and *entry, 0 when there is no entry i, -1 for
 * contents that do not read (another format, an unknown field, a gap). */
int gz_xb_contents_get(gz_bytes_t contents, size_t i, gz_bytes_t *entry);

/* A fresh member engine for the entry's factory (gz_xe_init with `port`),
 * its plan and payouts loaded as the journal's records would be. The
 * caller then calls gz_xe_resume and gives it the chain's events. */
gz_xb_err_t gz_xb_load(gz_xe_t *x, const gz_xe_port_t *port, gz_bytes_t entry);

/* ---- a solo tree's factory (exit.md 6.4a, 6.6; solo-4 part 2b) -------------------
 *
 * The same entry, its two records as part 2a writes them: a plan with field 22 (the channel output's index) and a set
 * of payouts with no field 10, since a solo tree has no leaf transaction. gz_xb_load answers GZ_XB_VERSION for one:
 * NOTHING IN A RELEASE PROGRAM RUNS THE WALK (tests/exit/check_solo_unreachable.py). gz_xb_load_solo loads it with the
 * walk's memory (`solo`, the caller's), the default parameters and no servers' port: no key, no coin and no answer of a
 * fee server, so each payout goes with its anchor-only child and nothing else. GZ_XB_ARGUMENT for an entry that is not
 * a solo tree's, and for a port that could sign or choose a fee (RULE-EXIT:SOLO_BUNDLE_KEYLESS). */
gz_xb_err_t gz_xb_load_solo(gz_xe_t *x, gz_xe_solo_t *solo, const gz_xe_port_t *port, gz_bytes_t entry);

/* Asked by the locked watcher's hand before every transaction of engine x it sends, a second lock beside the engine's
 * own rules: 1 only for a package of a payout x holds, byte for byte, with that payout's own anchor-only child, while
 * x's view stands synced at or above E. 0 for anything else of a solo tree: a transaction of the tree, a lone
 * transaction, another child, anything below E. A leaf-pair engine's packages are not judged here (1). */
int gz_xb_may_send(const gz_xe_t *x, const uint8_t *txs, size_t len, size_t parent_len);

/* The end date of an entry: 1 and *end_height, or 0 when it does not read. For an entry this program cannot run and
 * carries (GZ_XB_VERSION). */
int gz_xb_entry_end(gz_bytes_t entry, uint32_t *end_height);

/* ---- which records make the bundle's entries ---------------------------------------
 *
 * One set per ATTEMPT: the factory's scope and its funding outpoint (its local number). A lobby that starts again
 * saves a second plan and a second set of payouts under the same scope; keyed by the scope alone they would replace
 * the first attempt's, whose funding may still be the one that confirms, or pair one attempt's plan with the other's
 * payouts. The caller keeps the records' bytes, one place per set, in the same order. */
typedef struct {
    uint8_t scope[32], local[32];
    uint8_t has_plan, has_held;
    uint8_t newest;          /* the scope's newest plan */
    uint8_t current;         /* the attempt the engine holds: the newest plan's, until one goes live, then that one */
    uint8_t live;            /* its funding confirmed (exit_live) */
} gz_xb_set_t;

typedef enum {
    GZ_XB_NOTE_NONE = 0,     /* the record changes no set */
    GZ_XB_NOTE_PUT,          /* its bytes are set *at's plan or payouts now, in place of any before */
    GZ_XB_NOTE_DROP,         /* set *at is out: the last set took its place, *n is one less */
    GZ_XB_NOTE_MARK,         /* the sets' ranks changed, no bytes */
    GZ_XB_NOTE_FULL          /* no room: call again with room for one more set */
} gz_xb_note_t;

/* One journal record, in the journal's order. An exit_ended drops one set of its scope and no other: the attempt the
 * engine holds (`current`), or, when it says that the funding can never exist (GZ_XE_END_VOID_FUNDING), the newest
 * plan's: a funding recorded live since is another attempt's, and its payouts stay. Any other attempt stays until its
 * own end: a payout that can never confirm costs a place, one dropped too early could cost the money. An exit_ended
 * that does not read, or names an end this program does not know, drops nothing. */
gz_xb_note_t gz_xb_note(gz_xb_set_t *set, size_t *n, size_t cap, const gz_record_t *r, size_t *at);
/* Which sets go first when there are more than GZ_XB_MAX_FACTORIES, the lowest first (then the earliest E): 0 funded,
 * 1 the scope's newest plan, 2 an earlier attempt. */
int gz_xb_rank(const gz_xb_set_t *s);

#endif

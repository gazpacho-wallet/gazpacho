/* Ports: the functions the program around the core must supply.
 *
 * Only what the core has to call synchronously is here: randomness, the
 * current time, and reading storage back when a node starts. Writing to
 * storage, the network and the chain are not ports in this sense. The core
 * asks for them through actions (action.h) and hears back through events
 * (event.h), so it never blocks on them.
 *
 * Memory is not a port either: the core works in storage its caller provides
 * (see action.h for why).
 *
 * Each port carries a `ctx` pointer that the core passes back unchanged. The
 * caller owns it and keeps it valid for as long as the node that holds the
 * ports. */
#ifndef GAZPACHO_PORTS_H
#define GAZPACHO_PORTS_H

#include "gazpacho/action.h"

/* What a draw of random bytes is for. Every request is tagged.
 *
 * GZ_RANDOM_SECRET: the bytes become (part of) a one-time secret, such as the
 *   session_id32 from which a MuSig2 secret nonce is made, and nothing else in
 *   Slice 1. A secret request is a promise by both sides:
 *     - the program's port: in a release build it reads the operating
 *       system's random source at the moment of the call, and keeps no state
 *       from which the bytes could be produced again: no generator whose state
 *       is saved, restored or logged. A seeded source exists only in simulator
 *       builds. The port never journals, logs or puts the bytes in an event;
 *     - the engine: the bytes go into no action. They are never saved, sent,
 *       broadcast, shown or watched, as they are or copied. What is derived
 *       from them (a public nonce) may leave; the bytes themselves may not.
 *       A secret is drawn in one request of at least 16 bytes.
 *   The simulator checks part of the engine's side on every action it
 *   carries out: that no 8 contiguous bytes of a secret draw appear in it,
 *   raw, XORed with one repeated byte, reversed, as hex text or as an 8-byte
 *   integer field, and that no secret draw is shorter than 16 bytes (sim.h,
 *   "secrets never leave" lists what it does not see). Other transformations
 *   of the bytes are kept out by review.
 * GZ_RANDOM_ORDINARY: everything else, including randomness that is saved or
 *   sent on purpose: the restore epoch (safety-rule.md R2, mixed with the
 *   incarnation, below), the host's random
 *   values, check identifiers and lobby salts. Such bytes must never be drawn
 *   with the secret tag, whose bytes are never journaled.
 *
 * The tag changes nothing about the bytes and proves nothing on its own.
 * Whether one-time secrets repeat is checked on the secrets themselves, never
 * on what the port was asked for. */
typedef enum {
    GZ_RANDOM_ORDINARY = 0,
    GZ_RANDOM_SECRET = 1
} gz_random_purpose_t;

/* Randomness. `fill` writes `len` unpredictable bytes to `out`, for the
 * purpose given (above). In production this is the operating system's
 * generator; in the simulator it is a seeded generator, which is what makes a
 * run repeatable.
 *
 * The port may repeat itself: a machine restored from a snapshot comes back
 * with its generator's state, and the core cannot see that from inside. An
 * engine must therefore not derive anything whose reuse is fatal from the
 * port alone, nor from anything a restore can rewind (a counter in the
 * journal, for example). It must mix in something that never repeats, such
 * as the runner's incarnation, which the surrounding program keeps out of
 * reach of a restore (runner.h). The simulator has a fault that makes the
 * port repeat after a restore, and an invariant over the secrets nodes
 * actually used, to catch code that gets this wrong. */
typedef struct {
    void (*fill)(void *ctx, gz_random_purpose_t purpose, uint8_t *out, size_t len);
    void *ctx;
} gz_random_port_t;

/* Clock. `now_ms` returns the current time in milliseconds since an epoch of
 * the caller's choosing. The core uses it only to stamp what it records. It
 * never waits on it: waiting is done by asking for a timer. The clock may
 * jump, forwards or backwards; nothing in the core may assume it does not.
 *
 * `mono_ms` is the monotonic clock: milliseconds since a moment of the
 * caller's choosing within this run of the program, never going back,
 * whatever is done to the wall clock. The core measures intervals with it
 * and with nothing else: how long a connection has been silent, the gap
 * between two answers to `hello`. It is never saved (it means nothing to the
 * next program) and never compared with `now_ms`. The node refuses ports
 * without it. */
typedef struct {
    uint64_t (*now_ms)(void *ctx);
    uint64_t (*mono_ms)(void *ctx);
    void *ctx;
} gz_clock_port_t;

/* The secret scan's report (spec/diagnostics.md 8.3, DG-T2). `note`, when
 * set, is called with each secret an engine makes (a MuSig secret nonce, a
 * partial signature), by its kind in the registry (tools/secret-kinds.txt;
 * tools/check-secret-sources.py). Only the program's test build sets it;
 * NULL everywhere else. No engine reads back or branches on anything it
 * does. */
typedef struct {
    void (*note)(void *ctx, const char *kind, const uint8_t *p, size_t n);
    void *ctx;
} gz_secret_port_t;

typedef struct {
    gz_random_port_t random;
    gz_clock_port_t clock;
    gz_secret_port_t secret;        /* optional: zero for none */
} gz_ports_t;

/* Keys (composite-node.md section 2.5). The node part owns key allocation;
 * the program supplies the keys themselves. A per-lobby pair is the
 * contribution key at `index` and the factory key at `index + 1` of an epoch
 * (contract-v2.md section 13); the host has one long-term key.
 *
 *   pub       the 33-byte compressed public key at (epoch, index): 1, or 0
 *             if there is none (an epoch this wallet cannot derive);
 *   secret    the 32-byte secret key at (epoch, index): 1, or 0. The caller
 *             wipes it as soon as it is done;
 *   host_pub  the host's long-term public key: 1, or 0 on a member;
 *   host_secret  the host's long-term secret key (the signing engine signs
 *             the host's round messages with it): 1, or 0 on a member or if
 *             the port does not hold it now. The caller wipes it;
 *   epoch_ok  1 if this wallet can derive keys in `epoch` (P8: the epoch's
 *             hardened child is valid), 0 if not. NULL: every epoch is.
 *             A restore draws its new epoch again until this says 1
 *             (journal.md 8.2; review R2-8).
 *
 * A return of 0 is never a node error: the engine answers as its state
 * requires. Until P8 the program implements this over the stand-in key file:
 * index 0 is the transport key, and every other (epoch, index) a key derived
 * from it, so each lobby has its own pair (program/net.h, gzp_net_key). */
typedef struct {
    int (*pub)(void *ctx, uint32_t epoch, uint32_t index, uint8_t pub33[33]);
    int (*secret)(void *ctx, uint32_t epoch, uint32_t index, uint8_t sec32[32]);
    int (*host_pub)(void *ctx, uint8_t pub33[33]);
    int (*host_secret)(void *ctx, uint8_t sec32[32]);
    int (*epoch_ok)(void *ctx, uint32_t epoch);
    void *ctx;
} gz_key_port_t;

/* One batch as read back from storage. */
typedef struct {
    gz_batch_id_t id;               /* the identifier it was saved under */
    const gz_record_t *records;
    size_t n_records;
} gz_stored_batch_t;

/* Reading storage back, used only while a node starts (node.h). Storage is
 * not handed over as one array: the node walks it, batch by batch, oldest
 * first, as often as it needs to.
 *
 *   next    Fill `*batch` with the next durable batch and return 1, or return
 *           0 when there are no more. What `*batch` points to stays valid
 *           only until the next call of `next` or `rewind`.
 *   rewind  Go back to before the oldest batch.
 *
 * `incarnation` is the incarnation the node is starting under: the number
 * given to its runner. Batches saved before the start have a smaller one;
 * those its own runner saves during the start have this one. The node
 * refuses storage that holds a later one, or whose identifiers do not
 * strictly increase (GZ_ERR_CORRUPT).
 *
 * `restored` is THE RESTORE MARKER: 1 if storage was restored from a
 * backup (a backup file imported as the journal, journal.md section 8.2) and
 * the node has not yet answered that restore with a durable batch; 0
 * otherwise. The node cannot tell a restore from what it reads, so the
 * program must say so. The node's answer is its restore batch (for the
 * engines: key_epoch, restored and guard), which it puts FIRST in the actions
 * of its first start step, so that its runner issues it as sequence 1 of the
 * incarnation and holds everything outward behind its confirmation. The
 * program keeps the marker at 1, start after start, until a batch with
 * sequence 1 of an incarnation started with the marker set is durable; only
 * then is the restore answered. (A start that crashes before that batch is
 * durable has not answered it.) The marker is given at start because that is
 * before any event and before the program connects to anyone.
 *
 * THE FENCE. Before the reader is handed to the first gz_node_start call,
 * the storage layer settles everything an earlier program handed over and
 * did not see confirmed: each such batch is durable or gone for good, and
 * none can complete later. (journal.md section 5 does this: it scans, cuts
 * the torn tail and writes the new incarnation's entry before anything is
 * read.) From then on, during the start and after it, storage changes only
 * by gaining the batches the starting node's own runner hands over, as they
 * become durable; never by gaining an earlier program's batch, losing one or
 * altering one. A node refuses storage that gains a batch of an earlier
 * incarnation after its start's first call (GZ_ERR_CORRUPT). Without the
 * fence, a ping that completed between two steps could be recorded as
 * answered by a start that never resent its reply.
 *
 * `guard` is THE GUARD FILE'S CONTENTS, given with the restore marker: the
 * bytes of a guard record (journal.md section 8.3: "GZGUARD1", the chain, the
 * counter, the epochs, the rounds started) as storage's guard file holds
 * them, or empty if storage has no guard file, cannot read it, or it is for
 * another chain. The guard file is outside the backup set, so after a restore
 * it is newer than the backup: it lists the epochs used since. The node's
 * restore batch must not write over it with less: its guard record carries a
 * counter above both the file's and the backup's, the union of both epoch
 * lists and the larger count of rounds started (the node part does this).
 * Used only during the first gz_node_start call. With `restored` 0 it is
 * ignored. */
typedef struct {
    int (*next)(void *ctx, gz_stored_batch_t *batch);
    void (*rewind)(void *ctx);
    void *ctx;
    uint64_t incarnation;
    int restored;
    gz_bytes_t guard;
} gz_storage_reader_t;

#endif

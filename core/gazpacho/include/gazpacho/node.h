/* The node: the object that receives every event and returns the actions.
 *
 * The node is the composite of docs/notes/composite-node.md: one interface,
 * gz_node_start and gz_node_handle, in front of the engines. This header is
 * the contract; the library core/node (gazpacho_node) implements it. The
 * engines are named by their journal area (Lobby 0x0001, Round 0x0002,
 * Funding 0x0003, Node 0x0004, Local API 0x000d, Test 0x7e57 and 0x7e58);
 * the same number tags an engine's records, timers and commands. Since
 * P4.2 each slot holds a lobby engine (core/lobby); the test engine, the old
 * placeholder ping, and the stand-in for the signing engine are built only
 * into test builds (gazpacho_node_test). Until the signing engine lands
 * (P4.3) the release library opens no lobby: it refuses to host or join.
 *
 * WHAT EVERY ENGINE'S START STEP MUST DO
 *
 *   A node can stop at any moment: after a record is durable and before the
 *   message it justified has left, or after the message left and before
 *   anything says so. When it starts again it knows only what storage holds.
 *   So, at start, an engine must:
 *
 *   1. Send again, from the stored bytes, everything it has no stored proof
 *      was acknowledged. Not "rebuild and send": the bytes that were saved.
 *      (With rule 6, most of it is sent again when the peer asks.)
 *   2. Therefore accept that every message it sends may arrive twice, and may
 *      arrive after newer traffic. Every engine message must be safe to
 *      receive twice and out of order with what came later. A message for
 *      which that cannot be made true must not be designed.
 *   3. Store, as records, the acknowledgements that matter. Anything not in
 *      storage is not known after a restart, and will be sent again. An
 *      acknowledgement is a message from the peer, saved when it arrives.
 *      That the runner released a send, or that storage confirmed the batch
 *      it followed, says only that the program has the message: the program
 *      drops a send to a peer that is not connected, and a stop loses
 *      whatever it had not written to a socket. The program never lets a
 *      connection outlive a lost message (contract-v2.md section 1), so every
 *      loss is followed by a PEER_DISCONNECTED and, when the peer is back, a
 *      PEER_CONNECTED. No engine may save "sent" for anything it must
 *      deliver.
 *   4. Set its timers and register its watches again: the program around the
 *      core forgets them when it stops. Likewise CONNECT for every link it
 *      needs and SET_SEATED for every seat, after applying a saved pause.
 *   5. With the restore marker (ports.h), save the restore batch (key_epoch,
 *      restored, guard) first, alone, before anything else. The node part
 *      does this for every engine.
 *   6. At GZ_EVENT_PEER_CONNECTED for a link, carry out the protocol's
 *      reconnect step for that link (messages.md section 6: the member asks
 *      with `hello`, resends its saved partial signatures and asks for the
 *      round's status; the host answers and pushes nothing). Keep the
 *      protocol's rate limits per link, not per connection. Resend a stored
 *      state message only when the peer's answer shows it lacks that state.
 *   7. Emit, at start, a NOTIFY for every view object it has
 *      (contract-v2.md section 11): the program forgets the view when it
 *      stops.
 *   8. Put a view NOTIFY after the save of the state it shows, in the same
 *      list, and a command's outcome after the save of its `request_id`
 *      record, where there is one.
 *
 *   ADDRESSING. An engine addresses what it resends after a restart to a
 *   link it derives from keys it has stored: a member to (its seat's key,
 *   the host's key), a host to (its key, the seat's contribution key). Never
 *   to a connection, and never to a key it has not stored.
 *
 * THE ENGINE RULE (composite-node.md section 8.1)
 *
 *   An engine returns an error only for a bug, or for exhausted fixed memory
 *   that its own caps should have prevented. A condition that a peer, the
 *   chain, the wallet port, the key port or a user command can cause is
 *   never an error. It returns GZ_OK with one of: a refusal (DISCONNECT
 *   `refused`, or a refusing message such as `round_abort`); an outcome; a
 *   counted drop; a notice (a view object, an attention item, a command
 *   result). The composite holds every engine to it, and to the rules it can
 *   check (timer ids below 2^32, BROADCAST from the funding engine only, the
 *   bracket and re-entry checks of test builds): a breach is GZ_ERR_BUG.
 *
 * ERRORS (composite-node.md section 8.2)
 *
 *   On any error other than GZ_WAITING, the node must not be used again; the
 *   program starts a new one from storage. The list is as it was before the
 *   call: nothing of the failed step is submitted. The node is not: it
 *   poisons itself, and every later call returns GZ_ERR_FAILED.
 *   gz_node_error_area names the engine whose step failed. Two errors leave
 *   the node usable, because they are found before anything is touched:
 *   GZ_ERR_ARGUMENT for a NULL argument, and GZ_ERR_NO_SPACE for a list with
 *   less free room than GZ_NODE_LIST_ACTIONS actions and GZ_NODE_LIST_BYTES
 *   bytes.
 *
 * SIZING (composite-node.md section 8.3)
 *
 *   Each engine declares its worst step, in actions and bytes, and changes
 *   the state of at most one slot or one round per event. One node call
 *   appends at most the sum over the engines one event can reach, with the
 *   composite's own actions and the room a bracket's merge needs: the two
 *   constants below, held to that sum by a static assertion in core/node. A
 *   test build also checks every engine step against its declaration. The
 *   program gives lists of this size and sizes its runner to hold one. */
#ifndef GAZPACHO_NODE_H
#define GAZPACHO_NODE_H

#include "gazpacho/action.h"
#include "gazpacho/event.h"
#include "gazpacho/ports.h"

/* The list one node call may fill, at most (see SIZING). */
#define GZ_NODE_LIST_ACTIONS 4096  /* with the signing engine's worst step (P4.3), the exit engines' (P5) and the channel part's (its tip rebroadcasts, five revoked commitments' a channel, and its payments: SL2-E2b, channel.md 10.3b rule 8): and the first tip after a start: test builds need 3,649, other builds 3,601 */
#define GZ_NODE_LIST_BYTES   (7168u * 1024u)   /* with the signing engine's worst step (P4.3), the exit engines' and the channel part's with its payments, their journaled ladders (J-1), a member's leaving (S3-4), five revoked commitments' resends a channel (channel.md 10.3b rule 8) and the first tip after a start, which re-establishes every channel that waited for it, and every member exit changed to another attempt (docs/notes/d2-open.md 6.5): test builds need 6,881,185, other builds 6,444,801; ctest node_sizing prints the figure and holds 5 % of this free */

/* Timers the node may have set at once: the program's table holds this many.
 * core/node keeps the engines' budgets within it by a static assertion. */
#define GZ_NODE_MAX_TIMERS 66   /* with the cooperative close's one and the recovery's one (core/node/timers.c) */

/* Lobbies at once per wallet, each in its own slot (owner decision), and
 * ended lobbies whose rounds are still held (composite-node.md 2.4). */
#define GZ_NODE_MAX_SLOTS 8
#define GZ_NODE_MAX_TOMBSTONES 64

/* Factory exits at once (the exit engine's tree half, P4; owner decision
 * 2026-12-02): each a gz_xe_t (core/exit) in the caller's exit memory. */
#define GZ_NODE_MAX_EXITS 4
/* The plans the node holds: one per member factory gone Live, started or
 * not (review of #135, H2), in exit memory of up to this many gz_xe_t; an
 * exit that ends gives its place back. GZ_NODE_MAX_EXITS bounds the exits
 * STARTED at once (their watches are the budget below). */
#define GZ_NODE_EXIT_PLANS 16
/* The deepest member path the watch budget is sized for: D = 8, past any
 * tree of 256 members the terms allow. */
#define GZ_NODE_EXIT_MAX_DEPTH 8u

/* Connections a host's node holds at once (composite-node.md section 3). ONE
 * NUMBER for the three tables: the node part's, the program's adapter's and
 * the transport's (`max_conns`); the program asserts the last two against it.
 * Within it, at most 16 connections whose key holds no seat. */
#define GZ_NODE_MAX_CONNS 64

/* Journal areas: an engine's records, timers and commands are tagged with it. */
#define GZ_AREA_LOBBY     0x0001u
#define GZ_AREA_ROUND     0x0002u
#define GZ_AREA_FUNDING   0x0003u
#define GZ_AREA_NODE      0x0004u
#define GZ_AREA_CHANNEL   0x0005u   /* the channel part (journal.md 9.2; SL2-E1a) */
#define GZ_AREA_EXIT      0x0007u   /* the exit engine (spec/exit.md 6.8; journal.md 9.1) */
#define GZ_AREA_WATCH     0x0008u   /* its spend_seen records */
#define GZ_AREA_API       0x000du
#define GZ_AREA_TEST      0x7e57u
#define GZ_AREA_TEST2     0x7e58u
#define GZ_AREA_TEST_SLOT 0x7e59u   /* test builds: the stand-in for a slot's lobby */
#define GZ_AREA_RESERVED  0xffffu   /* never an engine: the program's own test timers */

/* The node part's records (journal.md section 9, Node area). Fields are TLV
 * streams; the numbers here are P4.1's, to be registered with the code
 * tables (journal.md open point 3) by P4.2:
 *   key_epoch  2: epoch (u32)
 *   restored   2: clock (u64), 4: the incarnation of the newest batch the
 *              restored journal holds (u64), whatever area its records are
 *   restore_dated  2: when the last restore was (u64 ms, never 0), a member's: written once after each restored
 *              record, at the first new tip that agrees with the clock, a channel made since shown by the chain
 *              (payment.md PM-4a)
 * The guard record is not a TLV stream: it is the guard file's contents as
 * storage reads them (journal.md section 8.3), "GZGUARD1", the chain (32),
 * the counter (u64), the number of epochs (u16), per epoch its number and
 * highest index (u32, u32; oldest first, the current one last; the newest 16
 * at most), rounds started (u64), and, in format 2 (B9b), payout_high (u32): the highest payout index ever
 * handed out. A record that ends after rounds started is format 1 and reads payout_high as 0; the node writes
 * format 2. */
#define GZ_RECORD_KEY_EPOCH 0x00040002u
#define GZ_RECORD_KEY_INDEX 0x00040004u
#define GZ_RECORD_RESTORED  0x00040006u
#define GZ_RECORD_GUARD     0x0004000au
#define GZ_RECORD_RESTORE_DATED 0x00040012u
/* A slot's two records (composite-node.md 7.3; layouts in core/node/lobbyslot.c):
 *   slot_opened  in the slot's first batch, with key_index and guard
 *   slot_closed  in the batch that ends its lobby */
#define GZ_RECORD_SLOT_OPENED 0x0004000cu
#define GZ_RECORD_SLOT_CLOSED 0x0004000eu

/* USER COMMANDS the node takes (command.h: records 0 to 8, then the
 * arguments from 12). The lobby's (0x01xx) name their lobby by its scope:
 *   LOBBY_OPEN        host: 12 the outer record, 14 the current record (both
 *                     as the person composed them), 16 listed (u8), 18
 *                     standbys (u16)
 *   LOBBY_JOIN        member: 12 scope, 14 the host's key (33), 16 its
 *                     address ("host:port"), 18 the member's conditions
 *                     (lobbyslot.c; absent: the saved conditions of
 *                     GZ_CMD_API_SET_CONDITIONS, view.h, or none), 20
 *                     auto-join (u8, default 1), 24 unlock (u8: 1 when given
 *                     with the passphrase under AT_JOIN: the lobby's gate is
 *                     open from the join, as LOBBY_READY's 14), 26 the
 *                     seen_current_digest (32, required with 24: the gate is
 *                     bound to it, so values that differ open nothing), 28
 *                     no_passphrase (u8: the API request wanted 24 but came
 *                     without the passphrase: 400 missing_field unless the
 *                     request id is a replay, local-api.md 7.4), 22 confirm_loosens. Own
 *                     conditions looser than the saved ones need an API
 *                     request (403 fresh_sign_in_needed) and in 22 exactly
 *                     what they loosen (409 confirm_mismatch, params.loosens;
 *                     view.h's codes). A later change of the saved conditions
 *                     applies to the lobby: one they then fit worse than its
 *                     copy is left before its round (local-api.md 13.2)
 *   LOBBY_READY       member: 12 scope, 14 unlock (u8: 1 when given with the
 *                     passphrase, which opens that lobby's signing gate), 16
 *                     the values digest the person reviewed (32; required
 *                     with 14 under AT_JOIN: the gate binds to it; 400
 *                     without it, 409 refused_now before the terms, and a
 *                     ready for values that have changed since is refused 409
 *                     terms_changed, the gate untouched), 28 no_passphrase as
 *                     for LOBBY_JOIN
 *   LOBBY_UNREADY, LOBBY_LEAVE   member: 12 scope
 *   LOBBY_SET_VALUES  host: 12 scope, 14 the values (u64 each)
 *   LOBBY_REMOVE      host: 12 scope, 14 the seat's contribution key (33)
 *   LOBBY_CANCEL      host: 12 scope
 *   LOBBY_OPEN and LOBBY_START, host, also ask the wallet (cfg.funds, below):
 *                     409 no_wallet with no port, funds_short when its dry run
 *                     says short (params need_sat, have_sat), coins_unknown
 *                     when it cannot tell
 *   LOBBY_START       host: 12 scope, 14 confirm_funding_max_sat (u64), as an
 *                     API request only (a digest: POST .../start, behind the
 *                     fresh sign-in). The person's early start (local-api.md
 *                     15.2): the ready check now, before the start rule. 202;
 *                     400 bad_request; 403 fresh_sign_in_needed (no digest);
 *                     409 not_open, confirm_mismatch (not the lobby's
 *                     set_aside_sat, gz_fund_set_aside_sat; params
 *                     set_aside_sat), paused, below_minimum (params ready,
 *                     minimum)
 * The signing gate's (0x04xx, composite-node.md 12.2): SIGNING_UNLOCK and
 * SIGNING_LOCK, no arguments.
 * Results: 200; 400 bad_request, bad_terms, bad_address, bad_host_key,
 * bad_conditions; 404 no_such_lobby; 409 too_many_lobbies, lobby_exists,
 * closed_seat_followed (LOBBY_JOIN: an attempt of a closed seat of the
 * lobby is still followed, safety-rule.md C7), refused_now, bad_values,
 * not_a_host, not_a_member; 503 no_key, signing_unavailable. Never a node
 * error.
 * A node built without a secp256k1 context (gz_node_config_t.secp NULL) has
 * no signing engine: its release build answers LOBBY_OPEN and LOBBY_JOIN
 * with 503 signing_unavailable, since a lobby that could start a round
 * nobody signs must not open.
 * SIGNING_SET sets member_signing at run time: 12 the setting (u8: 0
 * AT_JOIN, 1 AUTO, 2 WHEN_UNLOCKED); every gate is closed (the node-wide one
 * locked, each lobby's scoped secret wiped), and a member that is Ready with
 * no check in flight says unready reason 3. This is open point 46's runtime
 * switch, in memory only: nothing is saved, and the node's configuration
 * gives the setting again at the next start. What applies to the person is
 * local-api.md 14.3: `PUT /api/v1/signing` saves the setting and it takes
 * effect at the next start; the program uses this command only once the
 * runtime switch (open point 46) is decided. */
#define GZ_CMD_LOBBY_OPEN       0x0101u
#define GZ_CMD_LOBBY_JOIN       0x0102u
#define GZ_CMD_LOBBY_READY      0x0103u
#define GZ_CMD_LOBBY_UNREADY    0x0104u
#define GZ_CMD_LOBBY_LEAVE      0x0105u
#define GZ_CMD_LOBBY_SET_VALUES 0x0106u
#define GZ_CMD_LOBBY_REMOVE     0x0107u
#define GZ_CMD_LOBBY_CANCEL     0x0108u
#define GZ_CMD_LOBBY_START      0x0109u
/* member: ask a host for its listed lobbies (W12; messages.md 6.1): 12 the
 * host key (33), 14 its address ("host:port"). 202 with the query's id in
 * the result's object ("q_N"); the answer is the view (kind 10, and kind 2
 * for each lobby seen); 409 busy while one is asking, not_a_member. */
#define GZ_CMD_LOBBY_QUERY      0x010au
#define GZ_CMD_SIGNING_UNLOCK   0x0401u
#define GZ_CMD_SIGNING_LOCK     0x0402u
#define GZ_CMD_SIGNING_SET      0x0403u

/* Test builds: what the signing stand-in reports for a round handed to it. */
#define GZ_TEST_SIGN_FUNDING    1u
#define GZ_TEST_SIGN_RETRY      2u
#define GZ_TEST_SIGN_FAILED     3u
#define GZ_TEST_SIGN_UNFINISHED 4u   /* nothing, ever */
/* Or'ed into test_sign_outcome: the stand-in counts the round as having sent
 * its partial signatures from the hand-off on, so that a pause holds the
 * lobby until the outcome (local-api.md 11.3). */
#define GZ_TEST_SIGN_PARTIALS   0x100u

/* Signatures for the lobbies (lobby.h: the engines hold no secret key). The
 * program supplies them over the keys of its key port.
 *   verify    1 if `sig` is a valid BIP 340 signature of `msg` under the x
 *             coordinate of the 33-byte point `pub`;
 *   point_ok  1 if `pub` is a valid compressed point;
 *   sign      BIP 340 signature of `msg`: with `host` 1 by the host's
 *             long-term key, else by the key at (epoch, index); 1, or 0 if
 *             the port does not hold that key now. Never an error: the lobby
 *             gives a notice and does nothing;
 *   forget    AT_JOIN: wipe the scoped factory secret of the lobby `scope`
 *             (its signing gate closed). May be NULL;
 *   sign_env  a lobby envelope itself, by the same keys as `sign`, for the
 *             signer, which hashes and checks what it signs (signer-process.md
 *             5.10 P-2; S1-A A1a part 2, piece 3): `kind`, `scope` and the
 *             records before record 240. 1 signed; 0 refused (the lobby gives
 *             a notice and does nothing, as when `sign` refuses); -1 not a
 *             kind the port signs so: `sign` signs the envelope's hash. NULL:
 *             always `sign`. */
typedef struct {
    int (*verify)(void *ctx, const uint8_t pub[33], const uint8_t msg[32], const uint8_t sig[64]);
    int (*point_ok)(void *ctx, const uint8_t pub[33]);
    int (*sign)(void *ctx, int host, uint32_t epoch, uint32_t index, const uint8_t msg[32], uint8_t sig[64]);
    int (*sign_env)(void *ctx, int host, uint32_t epoch, uint32_t index, uint16_t kind, const uint8_t scope[32],
                    const uint8_t *records, size_t len, uint8_t sig[64]);
    void (*forget)(void *ctx, const uint8_t scope[32]);
    void *ctx;
} gz_node_crypto_t;

/* THE ROUND SIGNER (docs/notes/signer-process.md 11.1; S1-A A1a part 2,
 * step 2). Built on tentative owner decisions (2026-12-07); to be compared
 * with the owner's final answers.
 *
 * The program's signer for the signing engine's CREATION rounds. With it set
 * (every hook), the node fills the engine's signer port (signing.h,
 * gz_sign_signer_t) from it: a creation round's keys are public keys only,
 * and its nonces, partial signatures and envelope signatures come from the
 * signer, which checks the round itself first (gz_sg_round_open). The node
 * names the lobby's keys as (host, epoch, index), as for `crypto`, and checks
 * the same rules first as for the key hook (the role, BD2's epoch, AT_JOIN's
 * gate for the round's terms digest, BD5's seat key). A cooperative close
 * (purpose 4) still signs through the key hook (`keys`) until A1b moves it to
 * the signer: INTERIM (D-s1a1b-13). All NULL: the key hook signs every round
 * (tests and the simulator). Each hook answers 1 (done) or 0 (refused,
 * outputs zeroed).
 *   pubs      the contribution key (the host's long-term key) under `scope`
 *             and, when `factory` is not NULL, the lobby's factory key;
 *   sign_msg  record 240 of a round envelope (kind, scope, records);
 *   open      a creation round, as the engine holds it, with what the signer
 *             checks it against (gz_node_round_open_t); *handle never 0;
 *   nonce, partial, final, close  as the engine's port, on that handle. */
typedef struct {
    const uint8_t *propose; size_t propose_len;   /* the round_propose envelope, record 240 included */
    const uint8_t *outer; size_t outer_len; const uint8_t *outer_sig;        /* the lobby's outer terms */
    const uint8_t *current; size_t current_len; const uint8_t *current_sig;  /* its frozen current values */
    const void *def;                  /* the engine's definition (a gz_sign_def_t): compared, never used */
    const uint8_t *round_id, *host_random;        /* 32 each */
    uint32_t tip;                     /* a member's tip (the one its own checks used) */
    const void *cond;                 /* a member's conditions (a gz_tree_conditions_t); a host: NULL */
    uint32_t payout_index;            /* a member's payout_index (its ready's record 64) */
    const void *round;                /* the engine's round itself (a gz_sign_round_t), for a test's stand-in
                                         signer (signer/tests/sign_standin.h); the real signer never reads it */
} gz_node_round_open_t;
typedef struct {
    int (*pubs)(void *ctx, int host, uint32_t epoch, uint32_t index, const uint8_t scope[32], uint8_t contribution[33],
                uint8_t *factory);
    int (*sign_msg)(void *ctx, int host, uint32_t epoch, uint32_t index, const uint8_t scope[32], uint16_t kind,
                    const uint8_t *records, size_t len, uint8_t sig[64]);
    int (*open)(void *ctx, int host, uint32_t epoch, uint32_t index, const uint8_t scope[32],
                const gz_node_round_open_t *in, uint32_t *handle);
    int (*nonce)(void *ctx, uint32_t handle, uint16_t item, uint8_t pubnonce[66], uint8_t attest[64]);
    int (*partial)(void *ctx, uint32_t handle, uint16_t item, const uint8_t (*nonces)[66], uint8_t n, uint8_t psig[32]);
    int (*final)(void *ctx, uint32_t handle, uint16_t item, const uint8_t sig[64]);
    void (*close)(void *ctx, uint32_t handle);
    void *ctx;
} gz_node_round_signer_t;

typedef enum { GZ_HOST_FUNDING_AUTO = 0, GZ_HOST_FUNDING_CONFIRM } gz_host_funding_t;
typedef enum {
    GZ_MEMBER_SIGNING_AT_JOIN = 0,   /* the default (owner): unlock once at join */
    GZ_MEMBER_SIGNING_AUTO,
    GZ_MEMBER_SIGNING_WHEN_UNLOCKED
} gz_member_signing_t;

typedef struct {
    int host;                          /* 1: host, 0: member; fixed per data folder */
    uint8_t chain[32];                 /* the chain's genesis hash, as storage names it: it
                                          opens every guard record (journal.md 8.3) */
    const void *secp;                  /* a secp256k1_context with a non-aborting illegal
                                          callback: the signing engine's (NULL: no engine) */
    /* What the signing engine's builders need beyond the core (core/node,
     * signslot.c): the tree library's crypto provider (a gz_tree_crypto_t,
     * tree.h) and the imported builder a member's checks compare with
     * (gz_tree_import_build, tree_import.h: `in` a gz_tree_build_in_t, `out`
     * a gz_tree_import_t), both the program's. */
    const void *tree_crypto;
    int (*tree_import)(void *ctx, const void *in, void *out);
    /* B9-2 (design 2): the import's distribution transaction a member's design-2 check compares with
     * (gz_tree_import_distribution, tree_import.h: `in` a gz_tree_build_in_t), the program's, with
     * tree_import_ctx. NULL: every design-2 proposal is refused (reason 9). */
    int (*tree_import_dist)(void *ctx, const void *in, const uint8_t (*scripts)[34], uint32_t E, uint8_t *tx, size_t cap,
                            size_t *len, uint8_t sighash[32]);
    void *tree_import_ctx;
    uint32_t tip;                      /* the tip to start from, until the chain reports one (0: none) */
    uint32_t sign_tick_ms;             /* the signing engine's tick (0: 1,000 ms; tests shorten it) */
    /* The signing engine's memory (several MB: its rounds in full), the
     * caller's, at least gz_node_sign_size() bytes, suitably aligned, for
     * the node's whole life. NULL: no engine, as without `secp`, so a node
     * that never signs (the simulator's, most unit tests') does not carry it. */
    void *sign_mem;
    size_t sign_mem_size;
    gz_key_port_t keys;                /* per-lobby keys and the host key */
    gz_node_round_signer_t round_signer;   /* creation rounds' signer (above); all NULL: the key hook */
    gz_host_funding_t host_funding;    /* composite-node.md 12.1; AUTO by default */
    /* Host: the funding engine's wallet port (a gz_wallet_port_t, funding.h),
     * the program's, for the node's whole life (program/wport.h). Its
     * can_plan is local-api.md 15.2's funds check, asked at the funding
     * engine's own rate (gz_fund_config_default: one rate, review B of #55,
     * L-2) before an open, an early start and an automatic start. NULL, or no
     * can_plan: no wallet port, and all three are refused (no_wallet; the
     * automatic start waits); a host with no port begins no round. Members
     * need none. */
    const void *wallet;
    /* The channel part's port to the program's signer (a gz_chan_port_t,
     * core/node gazpacho/chan_port.h; SL2-E1a), for the node's whole life.
     * NULL, or no `secp` or `sign_mem`: no channel part (channel messages are
     * dropped and counted). */
    const void *chan;
    uint32_t funding_burial;           /* the burial depth B (0: Slice 1's 3) */
    gz_member_signing_t member_signing;/* composite-node.md 12.2; AT_JOIN by default */
    /* The absolute fee cap on automatic spends, sat (register row 239;
     * gazpacho/feecap.h): 0 is GZ_FC_DEFAULT_SAT. The channel part's
     * penalties and every exit engine judge their spends by it. */
    uint64_t auto_fee_cap_sat;
    gz_node_crypto_t crypto;           /* signatures for the lobbies; all NULL: no lobby opens */
    /* Member, B9-1 (exit.md 3.4, "one allocator"; docs/notes/d2-open.md 3.1 M-a): a payout index for a seat of
     * a design-2 lobby, from the wallet's receive allocator, the program's. `floor` is one past the highest
     * payout index the journal records (the node's count): the allocator gives nothing below it, raises and
     * keeps its mark before it answers, and never gives the index again. 1 with *index and the BIP 86 output
     * script at it, or 0 (none now: no ready is made). NULL: no design-2 lobby is readied for. The floor is
     * also above the guard's payout_high, which the node saves in the batch of every payout_index record
     * (B9b; journal.md 8.3), so a restore from an older backup never gives an index twice. */
    int (*payout_take)(void *ctx, uint32_t floor, uint32_t *index, uint8_t script[34]);
    /* Member, B9b (d2-open.md P-2): the BIP 86 internal key at `index` of the same receive chain, even y, no secret:
     * K, the key the member's output on the host's commitments pays to (channel.md 4.3). 1, or 0. NULL: no first
     * channel is opened. */
    int (*payout_key)(void *ctx, uint32_t index, uint8_t key[33]);
    void *payout_ctx;                  /* payout_take's and payout_key's */
    /* B9b, rev286a M-1 (exit.md 3.4; storage-encryption.md 10.5): told once per start, at the node part's
     * resume (after the load and any restore batch, before any engine resumes), the payout floor: one past
     * every payout index the journal records and the guard's payout_high. The program gives its receive
     * allocator no index below it and reads the receive chain to it plus the gap. NULL: not told. */
    void (*payout_floor)(void *ctx, uint32_t next);
    void *payout_floor_ctx;
    /* The exit engines (core/exit; exitslot.c): ONE table of engines, keyed by
     * factory, in the caller's memory, at least gz_node_exit_size() bytes,
     * suitably aligned, for the node's whole life. NULL: no exit engine;
     * leave-alone and recover then answer 503 exit_unavailable.
     *   A member's (P4): up to GZ_NODE_EXIT_PLANS plans, at most
     *   GZ_NODE_MAX_EXITS of them started; exit_slots, exit_port and exit_owed
     *   are ignored.
     *   A host's (P5; exit.md 6.8): the same table runs the host's recovery
     *   plans, at most `exit_slots` (1 to GZ_NODE_EXIT_SLOTS) at once, which
     *   D33 counts; `exit_port` is the program's exit port (a
     *   gz_node_exit_port_t, node_exit.h; its hold, take_dest and sweep
     *   required), and the host needs a signing engine. exit_slots 0: no
     *   recovery engine, so the host opens no hosted lobby (409
     *   exit_slots_full) and funds nothing: a factory never goes live without
     *   a recovery plan (D33). `exit_owed` (optional) is the owed hook of the
     *   snapshot (gz_xe_owed_fn); NULL: gz_xe_owed_no_channels, Slice 1.5's
     *   (no channels). */
    void *exit_mem;
    size_t exit_mem_size;
    uint32_t exit_slots;
    const void *exit_port;
    int (*exit_owed)(void *ctx, uint32_t member);
    void *exit_owed_ctx;
    /* A member's end-date walk of a solo-tree factory (exit.md 6.4a): a gz_node_exit_solo_t (node_exit.h), what the
     * walk asks of the program, for the node's whole life. NULL: nothing, so every payout goes with its anchor-only
     * child. Read only by a build that loads a solo-tree factory (chanterms.h GZ_CT_SOLO): no release build. */
    const void *exit_solo;
    /* The cooperative close (spec/close.md; closeslot.c): its state, in the
     * caller's memory, at least gz_node_close_size() bytes, suitably aligned,
     * for the node's whole life. NULL: no close (its commands answer 503
     * close_unavailable, its messages are dropped and counted, and a member's
     * signing engine signs no close). */
    void *close_mem;
    size_t close_mem_size;
    /* The host's design-2 recovery (docs/design-2026-12/HOST-RECOVERY.md section 5, part 2; recslot.c,
     * gazpacho/node_rec.h): its state, at least gz_node_rec_size() bytes, suitably aligned, for the node's
     * whole life. Test builds only: a release node given it refuses to start. NULL: no recovery engine, and a
     * journal that holds a recovery's records stops the start (GZ_ERR_VERSION). It takes two of the
     * GZ_NODE_EXIT_SLOTS: exit_slots is at most GZ_NODE_EXIT_SLOTS - 2 with it. */
    void *rec_mem;
    size_t rec_mem_size;
    /* Test builds only (GZ_TEST_KINDS; close.md 12.2's program switches): the
     * host proposes test_close_amount for member test_close_member (1-based;
     * 0: none); a member exits (its node stops answering) after sending its
     * nonces in a close round. */
    uint32_t test_close_member;
    uint64_t test_close_amount;
    uint32_t test_close_stop_after_nonces;
    /* More of 12.2's switches (test builds only): the host sends its check past its own refusals
     * (recovering, too late; S14f(1)); a member refuses every close proposal before its nonce (S14b(2));
     * the host's answers in the proposal: 1 member test_close_answer_member's left out, 2 its signature
     * spoiled, 3 no answer checked against the host's records; with 1 to 3 the host's own check of its
     * proposal (H40 item 10) is off, so only the members' CCL-14 stands (S14e(2)); a member's ready answers
     * state test_close_answer_balance (0: its own b). */
    uint32_t test_close_force;
    uint32_t test_close_refuse;
    uint32_t test_close_answers;
    uint32_t test_close_answer_member;
    uint64_t test_close_answer_balance;
    uint32_t test_sign_outcome;        /* test builds only: GZ_TEST_SIGN_* (0: funding) */
    uint32_t test_sign_delay_ms;       /* test builds only: how long after begin */
    uint32_t test_engines;             /* test builds only: 0, 1 or 2 test engines */
    uint32_t test_ready_cap;           /* test builds only: a member's ready is built in this many bytes (0: the
                                        * whole GZ_LOBBY_MAX_SAVED_MSG), so that an over-limit ready, a bug, is
                                        * seen as the node error it is (K1) */
    uint32_t test_close_answer_blocks; /* test builds only (GZ_TEST_KINDS): a host's CLOSE_ANSWER_BLOCKS for its
                                        * proposal's floor check (exit.md 4.3; 0: the constant, 144), so that a
                                        * test reaches the refusal (rev266a L-2) */
    uint32_t test_abort_after_partials;/* test builds only (GZ_TEST_KINDS): a host's node, once per
                                        * incarnation, does not
                                        * deliver the partial signatures that would complete a round and
                                        * cancels the round instead (Slice 1.5 P6e, S9); 2: and tells its
                                        * lobby Retry as if no partial signature were out, so the next attempt
                                        * reuses the old plan and outpoint (a host that breaks H11: S9 step 2's
                                        * member refusal) */
    uint32_t test_whole_snapshots;     /* test builds only (GZ_TEST_KINDS): channel and payment snapshots are
                                        * written whole (channel field 6, payment field 4), as before journal
                                        * step 1, so a test journals the same run both ways (spec/journal.md
                                        * 9.5; JOURNAL-STEP1 T1.2, T1.4) */
    uint32_t test_layout_skew;         /* test builds only (GZ_TEST_KINDS): GZ_TEST_SKEW_*: snapshots written and
                                        * expected as another build's would be, so a test makes the journal an
                                        * older or newer program left (T1.6) */
    uint32_t test_pay_live;            /* test builds only (GZ_TEST_KINDS): every channel is taken as a design-2
                                        * factory's past the gate, with stop dates, the package and copy checks
                                        * passed, so a payment runs end to end (rev206b M-2); a CHP_CMD_OPEN
                                        * field 28 gives the member an opening balance. Never in a release. */
    uint32_t test_watch_hand;          /* test builds only (GZ_TEST_KINDS), with test_pay_live: the stand-in
                                        * channel's funding watch is answered by the test's own chain lines, as
                                        * a release build's is by the chain view; without it a stand-in channel
                                        * (whose funding output is on no chain) counts as answered. Never in a
                                        * release (S3-4, fix round 1). */
    uint32_t test_gate_failed;         /* test builds only (GZ_TEST_KINDS): every channel's factory fails the
                                        * zero-balance gate, as after a restore or a builder change (CN-18): a
                                        * member holding a balance freezes. Never in a release. */

    uint32_t test_pay_refuse;          /* test builds only (GZ_TEST_KINDS): the payment engine's start refuses
                                        * its saved record, as a held engine's does (rev206b L-1), so the idle
                                        * lock's holds from the saved record can be tested (revlbb N1) */
    uint32_t test_final_cltv_short;    /* test builds only (GZ_TEST_KINDS): a member's payments go out with their
                                        * final expiry N blocks short of the payee's L8, N this value less one
                                        * (0: off; 1: exactly L8), whatever the invoice asks (SL2-E4, R2-3).
                                        * Never in a release. */
    uint32_t test_unfinished_ms;       /* test builds only (GZ_TEST_KINDS): a member's Unfinished round is
                                        * Abandoned after this long, not SG_UNFINISHED_MS (0: that) */
    /* Test builds only: the secret scan's note (spec/diagnostics.md 8.3). The channel part tells it every
     * secret it derives for a payment ("pay_secret": preimages, payment_secrets, onion session keys), every
     * preimage a restored channel holds ("channel_preimage_restored"), and hands it to the payment engine
     * (gz_pay_note_t), which tells it every preimage it draws, receives or restores. NULL: not told, as in
     * every release. Never changes what the node does. */
    void (*test_secret)(void *ctx, const char *what, const uint8_t *v, size_t n);
    void *test_secret_ctx;
} gz_node_config_t;

/* Opaque, caller-allocated: gz_node_size() bytes, aligned for any object
 * (malloc, or a static max_align_t array). Holds no pointers of its own
 * besides the ports' and the key port's context pointers, so it needs no
 * destroy call. */
typedef struct gz_node gz_node_t;
size_t gz_node_size(void);
/* The signing engine's memory a node with the engine needs (gz_node_config_t.sign_mem). */
size_t gz_node_sign_size(void);
/* The exit engines' memory a node with them needs (gz_node_config_t.exit_mem; aligned as malloc's, which is not checked),
 * member or host: the table of GZ_NODE_EXIT_PLANS engines and the host's
 * per-factory part and work space. */
size_t gz_node_exit_size(void);
/* The cooperative close's memory (gz_node_config_t.close_mem). */
size_t gz_node_close_size(void);
/* The host's design-2 recovery's memory (gz_node_config_t.rec_mem; test builds only, 0 in a release build). */
size_t gz_node_rec_size(void);

/* Prepare a node. `ports` and `cfg` are copied. `incarnation` is the one its
 * runner was given (runner.h).
 * Returns GZ_ERR_ARGUMENT if an argument or a port function is NULL, or a
 * test-engine count other than 0 to 2 (0 in a release build). */
gz_status_t gz_node_init(gz_node_t *node, const gz_ports_t *ports, const gz_node_config_t *cfg,
                         uint64_t incarnation);

/* Start, or start again after a stop or a crash. What a start has to do can
 * exceed one action list, so it is done in steps:
 *
 *     do {
 *         empty the list;
 *         st = gz_node_start(node, storage, list, &more);
 *         if (st == GZ_WAITING) {                       // nothing appended
 *             wait for storage to confirm a batch, and give the node that
 *             confirmation (GZ_EVENT_STORAGE_CONFIRMED, through gz_node_handle);
 *             continue;
 *         }
 *         if (st != GZ_OK) stop: the start failed;
 *         give the list to the runner;                  // must be accepted
 *     } while (more);
 *
 * The start has two phases (composite-node.md section 10). The first call
 * takes the fence and walks storage once, giving each record, in journal
 * order, to the engines that read its area (no actions). Then each call
 * resumes engines in a fixed order (the restore batch, the node part, the
 * test engines, the view) until one of them appends something: a call
 * either appends actions and returns GZ_OK with `*more` set, or appends
 * nothing and returns GZ_WAITING, or appends nothing and returns GZ_OK with
 * `*more` 0 when the start is complete.
 *
 * While a node starts, the only events it may be given are the storage
 * confirmations its runner accepts, between steps. Every other event waits
 * until a call has set `*more` to 0. A start that returns an error other than
 * GZ_WAITING, or whose list the runner refuses, is fatal.
 *
 * Storage may change between steps only by gaining the batches the node's own
 * runner hands over. Whatever an earlier program left pending is settled,
 * durable or gone for good, before the first call (the fence, ports.h). The
 * first call remembers the last batch of an earlier incarnation; a call that
 * finds a later one returns GZ_ERR_CORRUPT.
 *
 * `storage` reads back what storage holds (ports.h). It is used only during
 * the call, and may be walked more than once.
 *
 * When `storage->restored` is 1, the first actions of the start are the node
 * part's restore batch (key_epoch, restored, guard), alone in its list, so
 * the runner issues it as sequence 1 and holds everything outward behind its
 * confirmation.
 *
 * Returns GZ_OK; GZ_WAITING as above; GZ_ERR_ARGUMENT if an argument or a
 * reader function is NULL; GZ_ERR_CORRUPT if storage is not a journal
 * (identifiers not strictly increasing, or one from an incarnation later than
 * `storage->incarnation`), broke the fence, or holds a record of an area no
 * engine reads; GZ_ERR_FAILED once the node is poisoned. */
gz_status_t gz_node_start(gz_node_t *node, const gz_storage_reader_t *storage,
                          gz_action_list_t *actions_out, int *more);

/* Handle one event. Appends the resulting actions, in the order they must be
 * carried out, to `actions_out`, which the caller has initialised and normally
 * emptied. The event and everything it points to are only read during the
 * call (see event.h). Returns GZ_OK, or an error as ERRORS above says. */
gz_status_t gz_node_handle(gz_node_t *node, const gz_event_t *event,
                           gz_action_list_t *actions_out);

/* After an error: the area of the engine whose step failed (GZ_AREA_NODE for
 * the composite itself), and the status it returned; 0 and GZ_OK before any
 * error. For the program's `node-error engine=0x0002 status=...` line. */
uint16_t gz_node_error_area(const gz_node_t *node);

/* Before a start (spec/journal.md 5 step 7): one read-only walk of storage
 * for a record another version of Gazpacho wrote (a snapshot of another
 * layout or length, or an even field this build does not know). GZ_OK when
 * there is none (anything else wrong is the start's to find), GZ_ERR_VERSION
 * when there is one (gz_node_version_mismatch says which), GZ_ERR_ARGUMENT.
 * Then the builder version of every factory is compared with its signed
 * proposal (spec/journal.md 9.4): GZ_ERR_VERSION when one was made by software
 * newer than this (gz_node_version_factory says which).
 * The program calls it before it writes anything the journal feeds (the
 * penalty file, the watch bundle). Storage is rewound after. */
gz_status_t gz_node_version_scan(gz_node_t *node, const gz_storage_reader_t *storage);

/* After gz_node_version_scan or a start returned GZ_ERR_VERSION (spec/journal.md
 * 5 and 9.5): a record another version of Gazpacho wrote. 1 and, for the first
 * such record, its type, the unknown even field that stopped it (0 if the
 * snapshot did), the layout tag and struct size it carries (a whole snapshot,
 * which carries no tag, as the base tag and its field's length) and the ones
 * this build expects; 0 if none was met. Nothing was loaded, saved or sent for
 * it: the version that wrote the journal still opens it. */
int gz_node_version_mismatch(const gz_node_t *node, uint32_t *type, uint64_t *field, uint64_t *found_tag,
                             uint64_t *found_size, uint64_t *want_tag, uint64_t *want_size);

/* With gz_node_version_mismatch's 1: 1 when that record is a channel record
 * that releases a received payment with no claim ladder before it and without
 * flag bit 0x40 (spec/journal.md 9.2a rule 5): the journal was written by a
 * build of Gazpacho from before the release was journaled with its ladder
 * (J-1). The field reported is 4, the record's flags. Not corruption, and no
 * restore mends it: the build that wrote the journal still opens it. */
int gz_node_version_older(const gz_node_t *node);

/* After GZ_ERR_VERSION: the name of the finding when it was a factory's builder
 * version that refused the start ("builder-version-newer"), with the factory's
 * scope and the version met (0: its records name no tree this build knows);
 * NULL when it was not, or nothing was refused. gz_node_version_mismatch is 0
 * then: no record is of another layout. Nothing was loaded, saved or sent. */
const char *gz_node_version_factory(const gz_node_t *node, uint8_t scope[32], uint32_t *version);

/* Whether a channel record (0x0005xxxx) is this build's to read field by
 * field, reading only: 1 when its stream is well formed and every even field
 * in it is one this build knows ("it's OK to be odd", spec/journal.md 9.5;
 * D-jstep1-16); 0 otherwise, with *unknown (if not NULL) the first unknown
 * even field, or 0 for a malformed stream. The snapshot's layout is not
 * judged here. For the locked watcher's journal read on a version_mismatch
 * (program/lwatch.c), which must not read a record another version needs
 * read whole. */
int gz_node_chan_fields_known(const gz_record_t *rec, uint64_t *unknown);

/* Test builds only (GZ_TEST_KINDS; a release's node library holds no such function), as its one caller is (SOLO-SWITCHES.md
 * row 35). Member: 1 while the journal names a design-2 channel of its own that was opened and whose round was not given up
 * (a channel_index reservation in state "used"): a factory that may pay it at its end date by the script its
 * payout_index record promised, also after that factory has ended. Known once the start has read the journal. A host, or a
 * member of INTERIM factories only: 0. */
int gz_node_payout_held(const gz_node_t *node);

/* test_layout_skew (test builds only): the build a test pretends to be. */
#define GZ_TEST_SKEW_TAG 1u           /* the layout tag with its lowest bit flipped */
#define GZ_TEST_SKEW_SMALLER 2u       /* the struct 8 bytes smaller */
#define GZ_TEST_SKEW_LARGER 3u        /* the struct 8 bytes larger */
#define GZ_TEST_SKEW_BASE 4u          /* channel snapshots in the layout before CE-1 (the base tag, chanpart.c) */
#define GZ_TEST_SKEW_CHAN_TAG 5u      /* the channel layout tag alone with its lowest bit flipped (payments as this build) */
#define GZ_TEST_SKEW_HELD 6u          /* channel snapshots in CE-1's layout, before the taken-back versions were kept */

/* The member_signing in force for this run: cfg.member_signing until the
 * start's first call has walked storage, then the setting saved through the
 * local API (local-api.md 14.3, record 0x000d0024) if there is one. The
 * program sets its key routing from this, not from its own option, after the
 * first gz_node_start call returns and before it gives that call's list to
 * the runner (AT_JOIN: secrets for rounds only from the scoped table). No
 * key port secret is asked for before then. */
gz_member_signing_t gz_node_member_signing(const gz_node_t *node);
gz_status_t gz_node_error_status(const gz_node_t *node);

/* The funding engine's watch budget (core/funding, GZ_FUND_MAX_WATCHES:
 * task T-P45-1): 64, and 48 for the live-funding guard (spec/exit.md C-9;
 * 16 Live factories, each its funding txid and two inputs). */
#define GZ_NODE_FUNDING_WATCHES 112
/* The exit engines' budget, by the node's role (one engine, ENG_EXIT):
 *   a member's (P4): per member exit, each step's input and anchor and the
 *   txid watch a failed input adds, 3 (D + 2) at the deepest D;
 *   a host's (P5, D22 and D33): GZ_NODE_EXIT_HOST_WATCHES per slot, at most
 *   GZ_NODE_EXIT_SLOTS hosted factories planned or recovering at once, open
 *   hosted lobbies included. A tree is at most GZ_NODE_MAX_TREE (64)
 *   transactions and the node's rounds at most GZ_NODE_MAX_PARTICIPANTS (32)
 *   participants (core/node/internal.h, which checks this budget), so one
 *   host engine watches at most 191 outpoints and transactions at once
 *   (every node's input and txid, every leaf's two outputs, the root's
 *   anchor). */
#define GZ_NODE_EXIT_WATCHES (GZ_NODE_MAX_EXITS * 3u * (GZ_NODE_EXIT_MAX_DEPTH + 2u))
#define GZ_NODE_EXIT_SLOTS 4
#define GZ_NODE_EXIT_HOST_WATCHES 191
#define GZ_NODE_EXIT_ENGINE_WATCHES \
    (GZ_NODE_EXIT_SLOTS * GZ_NODE_EXIT_HOST_WATCHES > GZ_NODE_EXIT_WATCHES ? GZ_NODE_EXIT_SLOTS * GZ_NODE_EXIT_HOST_WATCHES \
                                                                          : GZ_NODE_EXIT_WATCHES)
/* The channel part's budget, a member's only (a host's channel part watches
 * nothing; its budget is 0): four channels, each its funding output, the 17
 * inputs of a revoked state's penalties (the to_local, 8 payment outputs, 8
 * second-stage outputs; a ladder's rungs share one; SL2-E1b, rev2nd200 M-1,
 * SL2-B6c) for each of the five revoked commitments answered in full at once
 * (the four recorded and the confirmed one over them; channel.md 10.3b rule 8)
 * and the outpoints of up to 16 locked-watcher claims (C486, qrstack M-1):
 * 4 x (1 + 5 x 17 + 16); core/node/internal.h checks it equals CHP_MAX_WATCHES. */
#define GZ_NODE_CHAN_WATCHES 408
/* The most penalties the channel part sends again at one tip, over all its
 * channels: 4 x 5 x 44 (channel.md 10.3b rule 8); core/node/internal.h checks
 * it. The last lane of the program's chain backlog holds them all at once
 * (program/pchain.c). */
#define GZ_NODE_MAX_RESENDS 880
/* Of these, the most that are the confirmed breaches', one a channel: 4 x 44.
 * They are sent as any other broadcast (action.h, A BROADCAST SENT AGAIN),
 * and no more of them than a chain guard's queue holds (program/pchain.c). */
#define GZ_NODE_MAX_CONFIRMED_RESENDS 176
/* The budgets that depend on the node's role, the larger role's: a host's
 * exit engines (P5), or a member's exit engines and channel part. */
#define GZ_NODE_ROLE_WATCHES                                                                  \
    (GZ_NODE_EXIT_SLOTS * GZ_NODE_EXIT_HOST_WATCHES > GZ_NODE_EXIT_WATCHES + GZ_NODE_CHAN_WATCHES \
         ? GZ_NODE_EXIT_SLOTS * GZ_NODE_EXIT_HOST_WATCHES                                     \
         : GZ_NODE_EXIT_WATCHES + GZ_NODE_CHAN_WATCHES)
/* The most watches a node asks for at once, over all its engines (action.h,
 * WATCHES): exactly the sum of the budgets (core/node/internal.h): 64 (the
 * test engines' and the slots'), the funding engine's, the role's
 * (GZ_NODE_ROLE_WATCHES), and the cooperative close's. A chain
 * backend must hold at least this many: the program checks it at build time
 * (program/pchain.c). */
/* The cooperative close's watches (closeslot.c), on the exit engines' budget: for each of GZ_NODE_CLOSES
 * closes at once, its funding outpoint and every signed attempt's txid (GZ_CM_MAX_ATTEMPTS, 4). A close's
 * entry is held while it has something to keep (a check, a plan to resume, a pause, a partial signature out,
 * a held close, the person's standing word); an idle one is given to another factory. As many as the exit
 * area's factories (GZ_NODE_EXIT_PLANS), so that a node can close every factory it tracks (revcl2b M1).
 * Both roles close, so it is not part of the role's share. */
#define GZ_NODE_CLOSES 16
#define GZ_NODE_CLOSE_WATCHES (GZ_NODE_CLOSES * 5u)
#define GZ_NODE_MAX_WATCHES (64 + (int)GZ_NODE_FUNDING_WATCHES + (int)GZ_NODE_ROLE_WATCHES + (int)GZ_NODE_CLOSE_WATCHES)

#endif

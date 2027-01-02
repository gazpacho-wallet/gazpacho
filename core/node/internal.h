/* core/node internals: the composite's state and the pieces that share it.
 * See docs/notes/composite-node.md. Files:
 *   composite.c  init, the stepped start, handle, poison and rollback
 *   route.c      routing by kind, then scope, then link (sections 3 to 5)
 *   timers.c     timer ids packed with area and slot generation (7.1)
 *   watches.c    the watch registry (7.2)
 *   handoff.c    engine calls, brackets and merges, confirmations (7.4, 7.5)
 *   nodepart.c   the node part: restore batch, connections, slots, limits
 *   test_engine.c, test_slot.c  test builds only */
#ifndef GZ_NODE_INTERNAL_H
#define GZ_NODE_INTERNAL_H

#include <stddef.h>

#include "gazpacho/exit_engine.h"
#include "gazpacho/exit_force.h"
#include "gazpacho/command.h"
#include "gazpacho/envelope.h"
#include "gazpacho/sparse.h"
#include "gazpacho/node.h"
#include "gazpacho/node_lock.h"
#include "gazpacho/node_read.h"
#include "gazpacho/view.h"
#include "engine.h"
#include "gazpacho/lobby.h"
#include "gazpacho/signing.h"
#include "gazpacho/funding.h"
#include "gazpacho/tree.h"
#include "gazpacho/channel_engine.h"
#include "gazpacho/channel_watch.h"
#include "gazpacho/channel_pfile.h"
#include "gazpacho/chan_port.h"
#include "gazpacho/payment.h"
#include "gazpacho/payment_onion.h"
#include "gazpacho/exit_engine.h"
#include "gazpacho/node_exit.h"
#include "gazpacho/close.h"
#include "gazpacho/close_member.h"
#include "leave.h"
#include "chanterms.h"

#ifdef GZ_TEST_KINDS
#include "gazpacho/channel_hostpub.h"
#define GZ_NODE_CHECKS 1        /* the test-build checks of 7.4 and 8.3 */
#define GZ_NODE_N_TEST 2
#else
#define GZ_NODE_CHECKS 0
#define GZ_NODE_N_TEST 0
#endif

/* The funding_unwatched attention items (one per acked round) a member remembers, to withdraw them (fundslot.c). Past
 * this many, a new item is raised and not remembered (counted): it stays up until the next start at the latest, when
 * the view is rebuilt and the pass raises only what still needs it; none is ever hidden (re-reviews of #137, round 5). */
#define GZ_NODE_FD_ATTENTION 64
/* The host key and time of the newest lobby drops (the watch_dropped notice's newest lobbies), by lobby. */
#define GZ_NODE_FD_WD GZ_FUND_MAX_DROPS
/* The watch_dropped notice: one item for every lobby dropped (re-reviews of #137, round 6, ruling 50), naming this many
 * of the newest. */
#define GZ_NODE_FD_RECENT 3
#define GZ_NODE_FD_WD_ID "att_watch_dropped"
/* The lobbies dropped under the watch budget in the bracket under way whose attempts the signing engine archives
 * after the call (fundslot.c, gz_fd_archive_dropped): at most one a factory given, a few in all. */
#define GZ_NODE_FD_ARCH 4
/* The funding engine's step in the composite (8.3), derived for the pass's worst tip (re-reviews of #137, round 6, B-N3):
 * the engine's own step on that tip (GZ_FUND_MAX_STEP_ACTIONS), the round given the place (GZ_FUND_GIVE_ACTIONS), the
 * lobby dropped whole for it (GZ_FUND_DROP_LOBBY_ACTIONS), the drop's line and notice (2), and the pass's own line and
 * item and the item withdrawn after it (3). The leave the drop makes is its slot's (gz_c_slot_inline). The bytes: the
 * engine's, a status per factory dropped, the lines, the notice and the leave's save, within 8 KiB. */
#define GZ_NODE_FD_STEP_ACTIONS (GZ_FUND_MAX_STEP_ACTIONS + GZ_FUND_GIVE_ACTIONS + GZ_FUND_DROP_LOBBY_ACTIONS + 2u + 3u)
#define GZ_NODE_FD_STEP_BYTES (GZ_FUND_MAX_STEP_BYTES + 8192u)

/* The highest key_index a slot_opened may name. Allocation counts up from 1
 * (highest_index + 1) and never comes near it; an index above it is damage:
 * the factory index (key_index + 1) would wrap, or the pair would meet the
 * indexes the program reserves at the top. A second defence after the sealed
 * journal (L4; core-slot-index-bounds). Allocation stops once highest_index
 * reaches it, so it never gives an index the next start would refuse (review
 * of PR 87, L1); the load refuses anything above it. */
#define GZ_LS_KEY_INDEX_MAX 0xfffffff0u

/* ---- the test engine (test builds) -------------------------------------- */

#define TE_MAX_PENDING     512       /* unacknowledged replies held in memory */
#define TE_MAX_PENDING_LINK 128      /* of them, on one link: no key fills the table for the others */
#define TE_MAX_WATCHES     16        /* distinct watches one test engine may ask for (7.2) */
#define TE_MAX_TARGETS     4         /* saved CONNECT targets (member) */
#define TE_MAX_LIMITS      16        /* links with a hello limit */
#define TE_MAX_SEND        70000u    /* records of a test SEND command */
#define TE_MAX_SEND_PAD    200000u   /* and a pad record after them: a message the transport splits */
#define TE_MAX_SEND_TOTAL  210000u   /* records and pad together */
#define TE_MAX_PAD         60000u    /* big-reply padding: the test kind is never split */
#define TE_CHUNK_BYTES     (70u * 1024u)
#define TE_MAX_STEP_ACTIONS 24
#define TE_MAX_STEP_BYTES  (TE_MAX_SEND_TOTAL + 8u * 1024u)
#define TE_MAX_TIMERS      4          /* ids 1 (command), 2 (continuation), 3 (hand-off), 4 (deferred hello) */

typedef struct {
    int used;
    uint64_t serial;
    gz_link_t link;
    uint8_t len;
    uint8_t payload[64];
} te_pending_t;

typedef struct {
    gz_node_id_t host;
    uint32_t epoch, index;
    uint8_t addr_len;
    uint8_t addr[64];
} te_target_t;

/* A link the engine has answered: its hello limit, and the answer still
 * going out (one chunk per step). */
typedef struct {
    gz_link_t link;
    uint64_t last_ms;
    int used;
    int resending;                         /* replies after `after` still to send */
    int deferred;                          /* a hello inside the second: answered when it is over */
    uint64_t after;
} te_limit_t;

/* The hooks the composite gives a test engine: a hand-off to another engine
 * (or to itself), bracketed and, when the target is running, deferred until
 * its call returns; and the same without deferral, which only the re-entry
 * check's test uses. */
typedef struct {
    void *ctx;
    gz_status_t (*handoff)(void *ctx, uint16_t from, uint16_t to, uint64_t tag, gz_action_list_t *out);
    gz_status_t (*handoff_now)(void *ctx, uint16_t from, uint16_t to, uint64_t tag, gz_action_list_t *out);
} te_hooks_t;

typedef struct {
    uint16_t area;
    int host;
    gz_ports_t ports;
    gz_key_port_t keys;
    te_hooks_t hooks;
    uint64_t incarnation;                  /* the high half of every serial it issues */
    uint64_t next_serial, saved;           /* saved: pings this engine ever saved (the view's version) */
    te_pending_t pending[TE_MAX_PENDING];
    size_t n_pending;
    te_target_t targets[TE_MAX_TARGETS];
    size_t n_targets;
    te_limit_t limits[TE_MAX_LIMITS];
    size_t resend_turn;                    /* round-robin over the links being answered */
    uint32_t pad;                          /* big-reply padding */
    uint32_t fail_in;                      /* fail at the fail_in-th next step; 0: never */
    uint64_t handoff_tag;
    uint64_t batches;                      /* confirmations seen (per merged batch) */
    uint64_t dropped;                      /* pings not saved: the table, or the link's share, was full */
    uint64_t skipped_targets;              /* saved CONNECT targets not issued: a bad address */
    uint8_t watches[TE_MAX_WATCHES][37];   /* the watches asked for: kind (1 tx, 0 outpoint), txid, vout */
    uint32_t watch_depth[TE_MAX_WATCHES]; /* the largest depth asked for each */
    size_t n_watches;
} te_t;

gz_status_t te_init(te_t *t, uint16_t area, int host, const gz_ports_t *ports, const gz_key_port_t *keys,
                    const te_hooks_t *hooks, uint64_t incarnation);
gz_status_t te_take_handoff(te_t *t, uint64_t tag, gz_action_list_t *out);
const gz_engine_ops_t *gz_te_ops(void);

/* ---- the slot stand-in (test builds): what a slot's lobby will be -------- */

#define TS_MAX_STEP_ACTIONS 8
#define TS_MAX_STEP_BYTES  (4u * 1024u)
#define TS_MAX_TIMERS      6           /* the lobby's: 0x4c000001 to 0x4c000006 */
#define TS_MAX_WATCHES     4           /* watches a slot's engine may ask for (7.2) */

typedef struct {
    uint16_t gen;
    int host;
    uint8_t scope[32];
    uint32_t timer_ms;
} ts_t;

gz_status_t ts_open(ts_t *s, uint16_t gen, int host, const uint8_t scope[32], uint32_t timer_ms,
                    gz_action_list_t *out);
gz_status_t ts_seat(ts_t *s, const gz_node_id_t *member, int seated, gz_action_list_t *out);
gz_status_t ts_watch(ts_t *s, const uint8_t txid[32], uint32_t depth, gz_action_list_t *out);
gz_status_t ts_save(ts_t *s, gz_action_list_t *out);
const gz_engine_ops_t *gz_ts_ops(void);

/* ---- a slot's lobby (lobbyslot.c) ---------------------------------------- */

/* The lobby's worst step (lobby.h: 256 actions; a new current version to
 * every seat), with the stand-in's records and notices. */
#define LS_MAX_STEP_ACTIONS 264
#define LS_MAX_STEP_BYTES  (320u * 1024u)
#define LS_MAX_TIMERS      GZ_LOBBY_MAX_TIMERS
#define SLOT_KIND_STANDIN 0            /* test builds: the stand-in of test_slot.c */
#define SLOT_KIND_LOBBY   1

typedef union {
    gz_lobby_host_t h;
    gz_lobby_member_t m;
} slot_lobby_t;

const gz_engine_ops_t *gz_ls_ops(void);

/* The signing stand-in (test builds): the rounds handed to it. */
#define SS_MAX 32
typedef struct {
    int used, ended;
    int partials;                      /* GZ_TEST_SIGN_PARTIALS: counted as having sent partial signatures */
    uint64_t seq, due_ms;              /* due_ms 0: no outcome is coming */
    uint8_t scope[32], check[32];
} ss_round_t;
typedef struct {
    ss_round_t r[SS_MAX];
    uint64_t seq;
    int arm, cur, force;
} ss_t;

/* ---- engines and slots -------------------------------------------------- */

/* Engine indices: one bit each in a confirmation mask. */
enum {
    ENG_NODE = 0,
    ENG_TEST0 = 1,
    ENG_TEST1 = 2,
    ENG_SIGN = 3,        /* the signing engine (signslot.c), node-wide */
    ENG_FUNDING = 4,     /* the funding engine (fundslot.c), node-wide */
    ENG_EXIT = 5,        /* the exit engines (exitslot.c): one table, member exits (P4) or the host's recovery (P5) */
    ENG_CHAN = 6,        /* the channel part (chanpart.c), node-wide */
    ENG_SLOT0 = 7,
    ENG_N = ENG_SLOT0 + GZ_NODE_MAX_SLOTS
};

/* ---- the signing engine (signslot.c) -------------------------------------- */

/* Its timing (composite-node.md 8.3, R12): one tick a second; a round's
 * resends every 5 s, so that with every slot's round visited in turn
 * (GZ_NODE_MAX_SLOTS ticks) a resend still comes well inside the shortest
 * step timeout, 60 s; a member's Unfinished creation is Abandoned after an
 * hour (the funding engine's own deadline, P4.5, comes from the chain).
 * node.h's sign_tick_ms shortens the tick in tests: the rest follows. */
#define SG_TICK_MS 1000u
#define SG_RESEND_MS 5000u
#define SG_STEP_MS 60000u
#define SG_UNFINISHED_MS 3600000u
_Static_assert((uint64_t)GZ_NODE_MAX_SLOTS * SG_RESEND_MS < SG_STEP_MS,
               "a round's resend must come inside the step timeout with every slot's round in turn (R12)");
_Static_assert(GZ_SIGN_MAX_ROUNDS >= GZ_NODE_MAX_SLOTS, "one Active round for each lobby (H8)");
/* The participants of the node's rounds. The engine takes P = N + 1 (gazpacho/signing.h, SIGNING-64.md 7.2),
 * but the node's lobbies seat at most GZ_LOBBY_MAX_SEATS members, and its exit watches and step budgets are
 * sized for rounds of 32 participants. So the node's builder refuses a proposal of more (reason 9, before any
 * nonce, as the decoder did while the engine's ceiling was 32), and so do its sign-begin, the exit plan and
 * the close's basis: fail closed. The node's arrays stay at the engine's P. Slice 2b's piece 5 (7.7) raises
 * the seats, the watches and the budgets together and sets this to GZ_SIGN_MAX_PARTICIPANTS. */
#define GZ_NODE_MAX_PARTICIPANTS 32
_Static_assert(GZ_NODE_MAX_PARTICIPANTS >= 2 && GZ_NODE_MAX_PARTICIPANTS <= GZ_SIGN_MAX_PARTICIPANTS,
               "the node's rounds are rounds the engine takes");
/* The transactions of the node's trees, and so the items of its rounds (the node's builder signs the tree's
 * transactions only, sg_def; its lobbies' M2 cap, lobbyslot.c). The engine takes I = 8N items and trees of
 * T_max = 3N - 1 (gazpacho/signing.h, Slice 2b piece 3), but the node's exit budgets (XS_STEP_*, the host
 * exit watches, xs_hmem.sigs) and its list constants (node.h, composite.c) are sized for trees of 64, the
 * engine's item ceiling before piece 3. So the node keeps 64 until piece 5 (7.7) raises the list constants
 * and the watches with the participants, and sets this to GZ_SIGN_MAX_TREE: sg_def, the exit plan, the
 * zero-balance gate and M2 refuse a larger tree, as they did while I was 64 (fail closed). */
#define GZ_NODE_MAX_TREE 64
_Static_assert(GZ_NODE_MAX_TREE >= 1 && GZ_NODE_MAX_TREE <= GZ_SIGN_MAX_TREE, "the node's trees are trees the engine signs");
/* Its worst step (8.3): a message to every member and the saves, or a
 * failed attempt's aborts with one round's resends and the abandoned rounds
 * that left memory. 2 MB holds a tier's nonce sets to every member of a
 * 32-member tree; a host begins no round whose own steps could pass the
 * bytes (signslot.c, sg_step_bytes). */
#define SG_MAX_STEP_ACTIONS (3u * GZ_NODE_MAX_PARTICIPANTS + GZ_SIGN_MAX_ROUNDS + 8u)
#define SG_MAX_STEP_BYTES (2048u * 1024u)
#define SG_MAX_QUEUED GZ_NODE_MAX_SLOTS     /* outcomes waiting for a lobby's call to return */

/* The caller's memory for the signing engine (node.h sign_mem): the engine and the builders' work
 * space, so that a node with no engine carries none of it. The signing engine, by far the largest
 * (several MB), comes last: a member's address is taken as the memory's plus its offset, and a
 * sanitized build checks that sum against minus the offset. An offset from 0x900000 up to 0xa00000
 * puts a constant of the vsyscall page's form (0xffffffffff6.....) in the code, which the isolation
 * check refuses as a jump to a fixed address (tools/check-core-isolation.sh, point 4). */
/* ---- the channel part (chanpart.c; SL2-E1a, SL2-E1b) ----------------------- */

/* Channels at once: one per live seat (member) or hosted leaf (host). The
 * signer binds GZ_SG_CH_MAX (16); this table is smaller until the opening
 * (SL2-B9) and the penalty file's storage (SL2-B7) set the real number. */
#define GZ_NODE_MAX_CHANNELS 4
/* The revoked commitments a channel answers at once (channel.md 10.3b): a breach recorded is never given up
 * for another spender that is not final, so while none is final several can be named (a replacement in the
 * mempools, a reorganisation, a source that lies). CHP_BREACHES are recorded (the table, saved in chan_spend's
 * field 11); one over the table is answered at its reports and said (chan-breach-full), and in full when it is
 * the CONFIRMED one (chp_chan_t.lead; 10.3b rule 8).
 * ROOM FOR ALL OF THEM AT ONCE (rule 8): the resend set and the watch slots hold the worst case of every
 * recorded breach AND of one commitment more, the confirmed one over the table: CHP_ROOM commitments, each
 * GZ_CH_MAX_PENALTY penalties (the penalty file refuses a longer entry) on CHP_BREACH_WATCHES inputs. So
 * nothing of a RECORDED breach ever gives way to anything, and the confirmed one over the table has its room
 * without taking any. The only places that can give way are those of a commitment that is neither recorded
 * nor the confirmed one (it was the confirmed one over the table, and another has been reported confirmed
 * since), and only when a recorded or the confirmed commitment finds no place free (retry_room, watch_room). */
#define CHP_BREACHES 4u
#define CHP_ROOM (CHP_BREACHES + 1u)
#define CHP_BREACH_WATCHES (1u + 2u * GZ_CH_MAX_PENDING)   /* one revoked commitment's penalty inputs, at most */
#define CHP_RESENDS (CHP_ROOM * GZ_CH_MAX_PENALTY)         /* the resend set of one channel */
_Static_assert(GZ_NODE_MAX_CHANNELS * CHP_RESENDS == GZ_NODE_MAX_RESENDS, "a tip's resends are the number node.h counts");
_Static_assert(GZ_NODE_MAX_CHANNELS * GZ_CH_MAX_PENALTY == GZ_NODE_MAX_CONFIRMED_RESENDS,
               "the confirmed breaches' resends are the number node.h counts");
/* Each channel's watches (7.2; rev2nd200 M-1): its funding output, and the
 * input of every penalty it is sending: the to_local, each payment output
 * of the revoked commitment and each HTLC transaction's output 0, from the
 * most payments a revoked state carries (GZ_CH_MAX_PENDING; CHP_BREACH_WATCHES
 * a revoked commitment), for each of the CHP_ROOM commitments answered in full
 * at once; the rungs of one ladder share their input's watch (10.3a). Another spender of the funding output CHP_BURY deep frees
 * the slots of every breach but its own (10.3b); a buried input frees its own. Plus one slot for each of
 * the locked watcher's claims (CHP_LWC_MAX; C486 keeps a claim's outpoint
 * watched until the claim is checked, and a claim whose breach was replaced
 * may never be): those slots are counted apart, so claims never take a slot
 * a live penalty needs (qrstack M-1). */
#define CHP_LWC_MAX 16u             /* locked-watcher claims kept per channel */
#define CHP_CH_WATCHES (1u + CHP_ROOM * CHP_BREACH_WATCHES + CHP_LWC_MAX)
#define CHP_MAX_WATCHES (GZ_NODE_MAX_CHANNELS * CHP_CH_WATCHES)
_Static_assert(CHP_MAX_WATCHES == GZ_NODE_CHAN_WATCHES, "the channel part's watch budget is the one node.h counts");
/* A penalty is sent again at every tip until its input is spent by one of the
 * member's own rungs with a confirmation, and forgotten once any spend of it
 * is CHP_BURY deep; the same depth ends a breach (channel.md 10.3b; exit.md 5.4;
 * rev2nd200 H-1). Decision C486 (3), tentative: the locked watcher's
 * LW_BURIAL (3, program/lwatch.c) and this stay apart for now; the one that
 * releases a watch is the larger: this one, which also frees the outpoints
 * the locked watcher's claims wait on (unwatch(), chanpart.c). */
#define CHP_BURY 6u
/* Its worst step (8.3): two engine calls (the member's start and the host's
 * open, a commitment after a message), each GZ_CHE_MAX_ACT actions, a log
 * line per action; a spend's broadcasts, lines and watches, and the unwatches
 * of a final spender (every slot of the channel at most); a tip's rebroadcasts
 * on every channel (its whole resend set). The bytes: a snapshot and a
 * penalty-file entry per save, the messages, the broadcasts. */
#define CHP_MAX_STEP_ACTIONS (4u * GZ_CHE_MAX_ACT + 4u * GZ_CH_MAX_PENALTY + CHP_CH_WATCHES + \
                              GZ_NODE_MAX_CHANNELS * (CHP_RESENDS + 1u) + 16u)
/* A channel record: the snapshot (sparse, or whole in an older journal; spec/journal.md 9.5: at most
 * GZ_SPARSE_MAX of it, which also holds a test build's skewed whole field), the penalty-file entry, the small
 * fields. */
#define CHP_REC_MAX (GZ_SPARSE_MAX(sizeof(gz_che_persist_t) + 8u) + GZ_CH_MAX_PENALTY * sizeof(gz_ch_penalty_signed_t) + \
                     256u)
/* J-1 (journal.md 9.2a): a release_ladder record, its small fields and every rung with its length; only the
 * payment path releases (pay_payee.c), one ladder a call, so only CHP_PAY_STEP_BYTES counts it, once */
#define CHP_J1_MAX (256u + GZ_CH_CLAIM_MAX_RUNGS * (2u + GZ_CHE_RUNG_RAW) + 48u + 64u * GZ_CH_RUNG_SIGS_MAX)
/* save_batch writes the ladder into the channel-record scratch (chp_t.rec) before the channel record itself */
_Static_assert(CHP_J1_MAX <= CHP_REC_MAX, "a release_ladder record must fit the channel-record scratch");
#define CHP_MAX_STEP_BYTES (2u * CHP_REC_MAX + 2u * GZ_CHE_MAX_ACT * 2048u + \
                            (GZ_NODE_MAX_CHANNELS * CHP_RESENDS + GZ_CH_MAX_PENALTY) * (GZ_CH_PENALTY_RAW + 512u) + 16384u)
#define CHP_OPEN_MAX 1024u          /* the channel_open record */

/* S3-4: the outputs of a revoked commitment the channel part follows for the watch duty (exit_drain.h): its
 * to_local, its payment outputs and their second stages. */
#define CHP_LV_OUTS (1u + 2u * GZ_CH_MAX_HTLC)
typedef struct {
    int used;
    int active;                     /* bound and its engine set up: messages are taken */
    int started;                    /* the member: its opening sent (on the host's open) */
    int full;                       /* the penalty file has no room for another revocation: fail closed */
    int have_link;
    /* A member whose engine knows no tip sends no channel_reestablish (channel.md 12.1): the connection is up, and
     * the host's own channel_reestablish, the only message it may send first, is kept here until the tip comes. */
    int reest_wait;
    struct {
        int have;
        uint64_t id, amount;
        uint8_t secret[32], vnonce[66];
    } reest_msg;
    /* Opened in its round: ours went out on this connection, and the other side's channel_ready, come while this one
     * waited for its funding again */
    int reest_sent;
    struct {
        int have;
        uint64_t alias;
        uint8_t point[33], vnonce[66];
    } ready_msg;
    uint8_t role;                   /* gz_ch_side_t */
    uint8_t channel_id[32];         /* the leaf transaction's txid (CN-1) */
    uint8_t scope[32];
    gz_node_id_t peer;              /* the other side's key */
    gz_link_t link;                 /* the latest link to it (member: the one it connected on) */
    uint32_t key_epoch, key_index, c;
    uint8_t other_factory[33];
    gz_ch_basepoints_t other_bp;    /* the other side's basepoints */
    uint8_t member_K[33];
    uint8_t payout[34];             /* the member's payout script */
    uint8_t kickoff[512], leaf[512];
    size_t kickoff_len, leaf_len;
    uint64_t funding_amount;
    /* B9-5 (d2-open.md 4.1; journal.md 9.2): the factory's funding outpoint, saved in channel_open's field 30
     * for a channel opened at its channel_index reservation; the gate reads the factory from it (chp_factory) */
    int have_fund_op;
    gz_outpoint_t fund_op;
    /* B9-5: the host's stop dates as its open_channel gave them (records 36, 38), the member's; the
     * member refuses no value and clamps its L8 with them in B9-6 (docs/notes/d2-open.md 8, SD-1) */
    uint32_t open_force_by, open_stop_credit;
    int have_snap;
    gz_che_persist_t snap;          /* the latest saved state (load) */
    int snap_pre_ce1;               /* snap is of the layout before CE-1 (chanpart.c's decoder): every state legacy */
    gz_che_t e;
    gz_chw_file_t *file;            /* the member's penalty file: sg_mem_t.files[its slot] (take_slot) */
    uint64_t revoked_high;          /* the guard's revoked_high for this channel (R6), GZ_CHE_NONE none */
    uint64_t dropped;               /* messages not taken */
    uint8_t watched[CHP_CH_WATCHES][36];   /* the outpoints it watches (7.2): txid, vout */
    uint8_t watch_used[CHP_CH_WATCHES];
    /* The breaches being answered (rev2nd200 H-1; channel.md 10.3b): every revoked commitment reported as the
     * funding output's spender and not given up, oldest first, and their penalties sent at every tip until
     * their inputs are spent by the member's own penalty with a confirmation. One is given up only when
     * ANOTHER spender of the funding output is CHP_BURY deep; saved in every chan_spend (field 11) and armed
     * again at a start. */
    uint32_t n_breach;
    uint8_t breach[CHP_BREACHES][32];
    /* The CONFIRMED breach (channel.md 10.3b rule 8): the revoked commitment last reported as the funding
     * output's spender with a confirmation. One at most, since two spenders of one output are never both in
     * the chain. It is answered in full also when the breach table has no place for it: the resend set and
     * the watch slots hold one commitment more than the table (CHP_ROOM), so it takes nothing from a breach
     * recorded. It stands until another revoked commitment is so reported or another spender is final; not
     * saved: the chain view's first answer after a start names it. */
    int have_lead;
    uint8_t lead[32];
    uint32_t ev_retry, ev_watch;    /* scratch of one report: the resends and watches that gave way, for its line */
    uint32_t n_retry;
    struct {
        uint32_t pen;               /* the penalty's index in the file */
        uint32_t conf;              /* its input's spend by one of the member's own rungs: confirmations, else 0 */
    } retry[CHP_RESENDS];
    int lost;                       /* a revocation's penalties did not fit at load (rev2nd200 L-1) */
    /* Row 234 (SL2-E2b): the automatic spends of this channel (its penalties
     * broadcast, its claims due), each recorded (chan_spend) before it is
     * carried out. No balance is shown while one is not recorded, nor once
     * the channel is on chain. */
    uint32_t spends;                /* recorded */
    uint32_t spends_unrecorded;     /* carried out with no record (rule 28 off only) */
    int on_chain;                   /* its funding output spent */
    /* The newest agreed report of what spent the funding output (on_spent), for the channel's watch duty
     * (gz_chp_slot_xd): what it is by the member's own penalty file and live commitments, and how deep. Memory
     * only: the funding output is watched again at every start and the chain answers anew, so every depth
     * is read afresh (exit_drain.h). */
    uint8_t fund_seen;              /* a report came, this run */
    uint8_t fund_kind;              /* gz_xd_spend_kind_t: revoked, current (the host's or the member's own), unexplained */
    uint32_t fund_conf;             /* its confirmations */
    char view_id[24];               /* "ch_" and 16 hex digits of the channel id */
    uint64_t view_last;
    /* the member's locked watcher's claims, recorded at an unlocked start
     * (storage 8.7.4 rule 6; rev2nd203 M-6): a fact only once the chain shows
     * the penalty spending the outpoint its own penalty spends */
    struct {
        gz_chpf_claim_t c;
        uint8_t prev_txid[32];
        uint32_t prev_vout;
        uint8_t checked;
    } lwc[CHP_LWC_MAX];
    uint32_t n_lwc;
    struct gz_node *node;           /* the node the channel's gate asks (chanpart.c chp_gate); set at activation */
    int gf_raised;                  /* CN-18: gate_failed raised, this run */
    int vs_only;                    /* frozen for verstart.c's lock alone: no gate failed, so no gate_failed and no leave begun */
    int gf_queued;                  /* CN-18: the leave by the held path queued with the exit slot, this run */
    /* S3-4 (docs/SLICE-3-PLAN.md 7.2, 7.3; leave.h): the member's close request (its saved entries are
     * channel_status field 26) and what the chain view said of the channel output; on a breach, what it said of
     * each output of the revoked commitment that a penalty of the file spends (kept past the watch's release, so
     * a buried penalty stays buried here) */
    gz_lv_t lv;
    struct {
        uint8_t op[36];             /* txid, vout */
        uint8_t by;                 /* gz_xd_by_t */
        uint32_t conf;
    } lv_out[CHP_LV_OUTS];
    uint32_t lv_n_out;
    gz_lv_saved_t lv_saved;         /* what the journal holds of lv's durable part (chan_spend field 10) */
    uint8_t lv_sync;                /* this run: the chain view has answered the channel output's watch (a spend
                                     * report, or WATCH_SYNCED), and has not since put it off or failed it; in a
                                     * test build a host's solo-tree channel too (host_watches) */
    uint8_t lv_reported;            /* this run: it reported the channel output spent (before its WATCH_SYNCED) */
    uint64_t lv_line;               /* the last chan-leave line's hash: logged again only when it changes */
    /* test builds only (CHP_CMD_LEAVE): the towers the channel's blobs were given to (the tower ledger comes
     * with SL2-B7), the watch disarmed, the stand-in plan's E and the payout that applies */
    gz_xd_tower_t lv_t_towers[2];
    uint8_t lv_t_n_towers, lv_t_unarmed;
    uint32_t lv_t_end;
    uint64_t lv_t_wait;
    /* J-1 (journal.md 9.2a): the ladders journaled for this channel's releases, checked (the newest
     * GZ_CHE_MAX_EACH_WAY), for the holders that take them from the journal */
    uint32_t n_lad;
    struct {
        uint64_t id, n;             /* the payment, and the host commitment its ladder spends */
        uint32_t count;             /* its rungs */
        uint8_t top[32];            /* the top rung's txid */
    } lad[GZ_CHE_MAX_EACH_WAY];
    /* B9c (chanterms.h; d2-open.md 8): the channel's terms and dates from its factory, saved beside channel_open in
     * channel_terms; n == 0: none (a factory's channel saved before the record), and the channel is not set up */
    gz_ct_t ct;
    /* channel.md CN-1a: the output the channel is, worked out from its id and its terms (chp_place) whenever
     * either is set, never saved by itself: the leaf's output 0, or in a solo tree the member's own output of its
     * last tree transaction, which its neighbour's channel shares. Everything that watches, spends or names the
     * channel output reads these, never the id with output 0 (D-solo4b-26) */
    uint8_t chan_txid[32];
    uint32_t chan_vout;
    /* B9b (d2-open.md 3.2 R5, 6): opened by its creation round. in_round is saved (channel_open field 34); the rest
     * is this run's, since no opening outlives a restart (OF-5) */
    uint8_t in_round;
    uint8_t opening;                /* O1 sent or taken, and not both commitments 0 stored */
    uint8_t unsaved;                /* host: O1 sent and channel_open not saved: its member's keys are not known */
    uint32_t k_index;               /* member: K's index in the receive chain, its seat's payout index (field 34) */
    /* The host: accept_channel's record 34 when it was not the seat's join record 10 (channel_reserve, terms.md
     * 4.2a), and whether it is still to be saved */
    uint64_t said_reserve;
    uint8_t said_have, said_unsaved;
    /* d2-open.md 3.2 R9: its own funding was Live here (channel_live, saved), with its payment address, alias(ch) of
     * payment.md 1: the host's random word, which the member has from the first channel_ready it takes (0: not yet).
     * due, this run's: it is to be re-established, which says channel_ready, once its funding stands (op_live_go) */
    struct {
        uint8_t have, due;
        uint8_t shown;              /* this run: the chain reported the funding Live (payment.md PM-4a, gz_chp_opened_since) */
        uint8_t refused;            /* this run: the funding was reported Live and the channel is not: GZ_UNUSABLE_* */
        uint8_t unbound;            /* this run: Live, and its signer did not bind it; tried again at each new tip */
        uint64_t alias;
    } live;
    uint8_t live_now;               /* within op_live_go only: re-established in this step */
#ifdef GZ_TEST_KINDS
    /* Payments on (d2-open.md 10, D-payon-1): 1 once the zero-balance gate, asked on the saved solo-tree factory in
     * this run, said yes and the host's fee was read from the terms its round froze. Never saved; a release build has
     * no such field, and its payments stay behind S-B and S-C. */
    uint8_t pay_open;
    uint32_t fee_base_msat, fee_ppm;   /* the frozen terms' (gz_ct_fee) */
    uint8_t watch_said;             /* a host: the last word its log has of this output's watch, GZ_CHAIN_WATCH_PENDING or
                                     * _FAILED; 0 when it is answered or nothing was said (host_watch_word) */
    uint8_t spent_deep;             /* a host: this run's view has the output's spend CHP_BURY deep (host_spent) */
#endif
    uint32_t snap_restores;         /* the restored records loaded before its first snapshot (np.restores_loaded) */
    int from_backup;                /* at this start: it existed before a restore, so its state may be an old one */
    /* channel.md 12.2, 12.3; exit.md CH-21: why the channel is stopped, saved with the stop (field 29), 0 none said
     * here: CHP_STOP_RESTORED or CHP_STOP_OTHER. stop_due: stopped in memory and not yet on record, so nothing of it is
     * said; stop_told: the host's word went out on the present connection (a member's is its close request);
     * stop_early: the other side's came while the channel was not bound (not on record: it is said again once a connection) */
    uint8_t stop_why, stop_due, stop_told, stop_early;
    uint8_t att_code, att_why;      /* the attention item shown for this channel, 0 none (chan_notice) */
} chp_chan_t;

/* ---- the payment part (chanpart.c; SL2-E2b): the payment engine over the
 * channel engines (core/payment), its records in area 0x0006 ---------- */
#define GZ_AREA_PAYMENT 0x0006u
/* One channel's batches of one payment-engine call, merged (the batch port):
 * the latest state, every record flag, the call's one S3 and its penalties. */
typedef struct {
    int used, s3;
    uint32_t flags;
    gz_che_persist_t snap;
    uint64_t s3_n, revoked_high, s4_id;
    uint8_t s3_secret[32];          /* the S3's revoked secret (W2-0, field 22) */
    uint32_t n_pen;
    int j1;                         /* the call's one release with a claim ladder is here (J-1): chp_t.pb_j1 */
} chp_pb_t;
typedef struct {
    char id[24];                    /* "pay_" + 16 hex of the request id's hash, or "inv_" + the hash's */
    uint64_t last;                  /* the view's hash */
} chp_pview_t;
/* Its worst step: one call's actions, a channel record per channel, the
 * payment record, a log line per channel batch, the views (an invoice's, and
 * the one its slot replaced, withdrawn: job invslots). */
#define CHP_PAY_STEP_ACTIONS (GZ_PAY_MAX_ACT + 3u * GZ_NODE_MAX_CHANNELS + 8u + GZ_PAY_MAX_OUTP + 2u * GZ_PAY_MAX_INV)
#define CHP_PAY_REC_MAX (GZ_SPARSE_MAX(sizeof(gz_pay_persist_t) + 8u) + 64u)
#define CHP_PAY_STEP_BYTES (GZ_NODE_MAX_CHANNELS * CHP_REC_MAX + CHP_J1_MAX + CHP_PAY_REC_MAX + \
                            GZ_PAY_MAX_ACT * (GZ_PAY_ONION_LEN + 512u) + \
                            (GZ_PAY_MAX_OUTP + 2u * GZ_PAY_MAX_INV + GZ_NODE_MAX_CHANNELS) * 1024u + 16384u)
/* The part's worst step, channel and payment paths together (8.3), with a
 * spend record and a channel view per channel (row 234), and CN-18's
 * gate_failed item and line per channel. */
/* S3-4: the close request's save, at most CHP_LV_SAVES in one step (a
 * request accepted on a live connection saves both its entries in one record;
 * another channel's waits for the next event, frozen meanwhile), and per
 * channel the close_request, three lines and the view again. */
#define CHP_STOP_RESTORED 1u   /* chp_chan_t.stop_why: this side came back from a backup */
#define CHP_STOP_OTHER    2u   /* the other side's close_request */
#define CHP_LV_SAVES 1u
#define CHP_LV_STEP_ACTIONS (8u * GZ_NODE_MAX_CHANNELS)
#define CHP_LV_STEP_BYTES (CHP_LV_SAVES * CHP_REC_MAX + GZ_NODE_MAX_CHANNELS * 2048u)
/* The first tip after a start (reest_go): each waiting channel's channel_reestablish, then the host's, kept, taken:
 * one save of the channel and of the payment record, what is sent again (its onions with its own payments only),
 * four lines. */
#define CHP_REEST_STEP_ACTIONS (GZ_NODE_MAX_CHANNELS * (GZ_CHE_MAX_ACT + 8u))
#define CHP_REEST_STEP_BYTES (GZ_NODE_MAX_CHANNELS * (CHP_REC_MAX + CHP_PAY_REC_MAX + \
                                                      GZ_CHE_MAX_ACT * 1024u + GZ_CHE_MAX_EACH_WAY * GZ_PAY_ONION_LEN + 4096u))
/* op_live_go: beside each channel's re-establishment, its hold and bind and its address, as lines and one save */
#define CHP_LIVE_STEP_ACTIONS (8u * GZ_NODE_MAX_CHANNELS)
/* stop_after and chan_notice, twice in a step with op_live_go: a line and a close_request a channel (the save is the
 * budget's above), an attention item withdrawn and one raised */
#define CHP_STOP_STEP_ACTIONS (8u * GZ_NODE_MAX_CHANNELS)
#define CHP_STOP_STEP_BYTES (GZ_NODE_MAX_CHANNELS * 4096u)
#define CHP_PART_STEP_ACTIONS (CHP_MAX_STEP_ACTIONS + CHP_PAY_STEP_ACTIONS + CHP_LIVE_STEP_ACTIONS + CHP_STOP_STEP_ACTIONS + 4u * GZ_NODE_MAX_CHANNELS + \
                               CHP_LV_STEP_ACTIONS + CHP_REEST_STEP_ACTIONS)
#define CHP_PART_STEP_BYTES (CHP_MAX_STEP_BYTES + CHP_PAY_STEP_BYTES + GZ_NODE_MAX_CHANNELS * 3072u + \
                             CHP_LV_STEP_BYTES + CHP_REEST_STEP_BYTES + CHP_STOP_STEP_BYTES)

/* B9-4 (docs/notes/d2-open.md 4.1; journal.md 9.2): a channel_index
 * reservation, loaded from the journal or put into a batch this run. The
 * table is the allocator's state: an entry is never removed, so the next c
 * is never lowered. */
#define CHP_IDX_MAX 256u
typedef struct {
    uint8_t used;
    uint8_t role;                   /* 1 host, 2 member (field 8) */
    uint8_t state;                  /* 1 reserved, 2 used, 3 retired (field 18): states only rise */
    uint8_t d;                      /* the member's leaf depth (field 20) */
    uint8_t refused;                /* the signer refused to record it at this start: nothing of c is derived */
    uint16_t pos;                   /* the member's participant position (field 16, host) */
    uint32_t epoch, c, key_index;   /* fields 4, 6 and 14 (the slot's key index, D-b94-1) */
    uint8_t channel_id[32];         /* field 2: the leaf txid of the proposal's tree */
    uint8_t scope[32];              /* field 10 */
    uint8_t round_id[32];           /* field 12 */
} chp_idx_t;

/* chp_index_reserve's answers */
#define CHP_IDX_OK 0        /* reserved: the record is in `out`'s batch */
#define CHP_IDX_SAME 1      /* the same (channel_id, round_id) holds it already: the same c, no new record */
#define CHP_IDX_FULL 2      /* no room, or the epoch's indexes spent */
#define CHP_IDX_DUP 3       /* the node-side check found c named already: a storage fault */
#define CHP_IDX_REFUSED 4   /* the signer refused to record it */
#define CHP_IDX_HOSTILE 5   /* channel_id reserved under another round_id, or retired */

typedef struct {
    chp_chan_t ch[GZ_NODE_MAX_CHANNELS];
    chp_idx_t idx[CHP_IDX_MAX];     /* B9-4: the channel_index reservations */
    uint32_t idx_skip_epoch, idx_skip;   /* B9-4: the highest c skipped (signer refusal) this run, and its epoch */
    gz_che_out_t out;               /* scratch: one engine call's actions */
    gz_che_msg_t msg;               /* scratch: a decoded message */
    gz_ch_commit_t live[3];         /* scratch: the commitments not revoked (gz_chw_on_spend) */
    gz_chw_out_t wout;
    gz_ch_tx_t tx[2];               /* scratch: the stand-in leaf */
    gz_ch_penalty_signed_t pen[GZ_CH_MAX_PENALTY];   /* scratch: a loaded entry */
    gz_xd_out_t lv_outs[CHP_LV_OUTS];                /* scratch: a breach's outputs (S3-4) */
    uint32_t lv_saves;                               /* the close requests' saves of this step (CHP_LV_SAVES) */
    uint8_t rec[CHP_REC_MAX];       /* scratch: one record */
    uint8_t send[8192];             /* scratch: one message's records */
    /* the payment part (SL2-E2b) */
    int pay_on;                     /* the port gives the node key: payments run over the channels */
    int pay_bad;                    /* the batch port saw what one call cannot hold: a bug */
    gz_pay_t pay;
    gz_pay_config_t pcfg;
    gz_pay_bolt4_t b4;
    gz_pay_out_t pout;
    gz_pay_wire_t wire;             /* scratch: a decoded message with its onion and failure */
    const gz_pay_wire_t *tx_wire;   /* the extras of the message being encoded, or NULL */
    gz_che_t dead;                  /* the engine of a slot with no channel: failed, never live */
    int have_psnap;
    gz_pay_persist_t psnap;         /* the latest payment record (load) */
    uint32_t psnap_restores;        /* the restored records before it in the journal (rev206b M-1) */
    int have_psaved;
    gz_pay_persist_t psaved;        /* the payment state the journal holds (the last record saved or loaded) */
    chp_pb_t pb[GZ_NODE_MAX_CHANNELS];
    gz_ch_penalty_signed_t pb_pen[GZ_NODE_MAX_CHANNELS][GZ_CH_MAX_PENALTY];
    gz_che_ladder_t *pb_j1;          /* J-1: the call's one ladder, in the payment engine's buffer (chp_pb_t.j1) */
    uint8_t prec[CHP_PAY_REC_MAX];  /* scratch: the payment record */
    /* J-1 (journal.md 9.2a) */
    gz_ch_claim_rung_t j1_rung;     /* scratch: one rung of a ladder built from public data */
    int j1_pend;                    /* load: a release_ladder read (into pay.ladder), its channel record not yet */
    const chp_chan_t *j1_pend_ch;
    /* the record another version wrote that stopped this start (GZ_ERR_VERSION, gz_node_version_mismatch) */
    int ver_have;
    int ver_older;                  /* it is a release with no ladder, written before J-1 (gz_node_version_older) */
    /* the read-only pass's own view of each channel (scan_older): which slot's snapshot it borrowed */
    struct { int used, have; uint8_t id[32]; } vs[GZ_NODE_MAX_CHANNELS];
    int vs_lad, vs_off;             /* a release_ladder was the record before; the pass may not borrow (loaded) */
    uint32_t ver_type;
    uint64_t ver_field, ver_found, ver_want, ver_found_size, ver_want_size;
    chp_pview_t pv_out[GZ_PAY_MAX_OUTP], pv_inv[GZ_PAY_MAX_INV];
    char inv_s[GZ_PAY_MAX_INV][1024]; /* each invoice's string, signed at its issue and again at a start */
    uint64_t secret_n;              /* the payment secrets drawn this run (mixed into each) */
    int pay_ready;                  /* the engine set up: at the first channel bound */
    int pay_held;                   /* rev206b L-1: the engine had state but could not be set up: no channel runs bare */
    uint8_t spend_txids[GZ_CHW_MAX_ACT][32];   /* scratch: one spend's broadcasts (row 234) */
    uint32_t spend_n;
    int spend_due;
    /* scratch: the same spend's penalties as judged by the fee cap (row 239, gazpacho/feecap.h): each one's
     * index in the penalty file and its verdict (GZ_FC_*); a GZ_FC_ASK one is recorded and never sent */
    uint32_t spend_pen[GZ_CHW_MAX_ACT];
    uint8_t spend_verdict[GZ_CHW_MAX_ACT];
    uint32_t spend_np;
    uint8_t spend_items[101u * GZ_CHW_MAX_ACT];   /* scratch: chan_spend's field 9 (GZ_CHP_SPEND_ITEM each) */
    gz_chpf_entry_t lwe;            /* scratch: a penalty-file entry, for a claim's chain check */
} chp_t;

/* The isolation check refuses a constant that reads as the vsyscall page:
 * the negation of an offset from 0x900000 to 0xa00000. The channel part's
 * fields stay below it (the four penalty files are most of it). */
_Static_assert(sizeof(chp_t) < 0x900000u, "the channel part's fields below 0x900000 (isolation check)");
_Static_assert(sizeof(gz_chw_file_t) < 0x900000u, "a penalty file's fields below 0x900000 (isolation check)");

const gz_engine_ops_t *gz_chp_ops(void);
gz_status_t gz_chp_init(gz_node_t *c);
/* One record in gz_node_version_scan's read-only pass (chanpart.c). */
gz_status_t gz_chp_version_scan(gz_node_t *c, const gz_record_t *rec);
/* Before the pass's first record and after its last: the pass's own state, and the slots it borrowed cleared. */
void gz_chp_version_scan_begin(gz_node_t *c);
void gz_chp_version_scan_end(gz_node_t *c);
/* J-1 (journal.md 9.2a rule 3): the end of a batch at the load; a
 * release_ladder whose channel record its batch did not hold is corrupt. */
gz_status_t gz_chp_batch_end(gz_node_t *c);
/* J-1: a release_ladder record's fields (journal.md 9.2a, vector J7), and
 * their reading: GZ_OK, GZ_ERR_VERSION (another version's kind or even
 * field), GZ_ERR_CORRUPT (malformed); the checks against the channel are
 * the load's. */
gz_status_t gz_chp_j1_put(const uint8_t channel_id[32], const gz_che_ladder_t *l, uint8_t *b, size_t cap,
                          size_t *len);
gz_status_t gz_chp_j1_get(gz_bytes_t b, uint8_t channel_id[32], gz_che_ladder_t *l);
/* B9-4 (docs/notes/d2-open.md 4.1): reserve the next channel index of
 * want->epoch for the channel want->channel_id of attempt want->round_id
 * (want's scope, key_index, pos and d; its c, role and state are set
 * here), before any key of it is derived: the node-side checks, then the
 * signer told (chan_port.h index), then the channel_index record put into
 * `out`'s batch. *c_out the index (also for CHP_IDX_SAME), else 0; *why
 * one of CHP_IDX_*. A refusal logs chan-index-refused and saves nothing. */
gz_status_t chp_index_reserve(gz_node_t *c, const chp_idx_t *want, uint32_t *c_out, int *why, gz_action_list_t *out);
/* SL2-B9 B9b, TH-3 (docs/notes/d2-open.md 7): the signer's tree hold of round r, for the slot pair (epoch,
 * key_index), from the round's saved proposal and its lobby's terms (chanpart.c). `at` names the moment in
 * the line ("r3", "start"). *held 1 on a hold; otherwise chan-hold-missing is said and nothing binds through
 * the scope. The status is the line's. */
gz_status_t gz_chp_hold(gz_node_t *c, const gz_sign_round_t *r, uint32_t epoch, uint32_t key_index, const char *at,
                        int *held, gz_action_list_t *out);
/* ---- the first channel opened inside its creation round (B9b; d2-open.md 3.2 R5, 6) ----
 * No engine is entered from another's call (U1): the signing engine's commit0 hook notes the round that waits for
 * its members' commitments 0 (gz_op_due), and the channel part notes what an opening came to (op_tell). After the
 * event, gz_op_drain does each in its own bracket. */
#define OP_STEP 1                   /* host: an opening message was sent or taken */
#define OP_STORED 2                 /* host: a member's channel holds both commitments 0 */
#define OP_FAILED 3                 /* the opening failed: the host's attempt, or the member's part in it */
#define OP_MAX_TELL (2u * GZ_NODE_MAX_CHANNELS + 2u)
typedef struct {
    uint8_t what, j;                /* OP_*; the participant to name (host; 0 nobody) */
    uint8_t round_id[32];
} op_tell_t;
void gz_op_due(gz_node_t *c, const gz_sign_round_t *r);
gz_status_t gz_op_drain(gz_node_t *c, gz_action_list_t *out);
/* The channel places a new round can use: the free ones, and those of attempts that can never be funded, less those
 * the rounds under way will take. `but` (NULL: none): a lobby whose own openings under way are not counted. */
uint32_t gz_op_room(const gz_node_t *c, const uint8_t *but);
/* Member: 1 while it has no place for the channel of a further attempt of design-2 lobby `scope`. */
int gz_op_member_full(const gz_node_t *c, const uint8_t scope[32]);
/* The member's attempt of this funding (op_gone_t) is Dead: its reservation retired, its channel's place free. */
typedef struct {
    const uint8_t *scope;
    const gz_outpoint_t *funding;
    const uint8_t *round_id;        /* NULL: not known */
} op_gone_t;
gz_status_t gz_op_gone(gz_node_t *c, void *arg, gz_action_list_t *out);
/* This funding is Live, at either side (op_gone_t; its round is not needed): each channel opened over it is saved Live
 * (channel_live, journal.md 9.2), and says channel_ready next. */
gz_status_t gz_op_live(gz_node_t *c, void *arg, gz_action_list_t *out);
int gz_chp_kind(uint16_t kind);

/* B9-2 (docs/notes/d2-open.md 3.2; DESIGN-2-BUILD.md 4.1 G1): a design-2 round's payouts and the held set's
 * work space, large, in the engine's memory. `ps` is the payouts of the tree in c->sg_tree after sg_tree built
 * a design-2 proposal's tree; the rest is the zero-balance gate's (zbgate.c) and the held hook's. */
typedef struct {
    gz_payouts_t ps;                /* the payouts of the tree sg_tree built last (design 2) */
    gz_tree_t t2;                   /* the held set's rebuild (gz_tree_held_d2_check) */
    gz_payouts_t ps2;
    uint8_t scripts[GZ_TREE_MAX_MEMBERS][34];   /* the payout scripts the held set's check reads back */
    uint8_t buf[GZ_PAYOUT_TX_MAX];  /* one payout's bytes */
    uint8_t rec44[4 + 255 * 43];    /* record 44 of the host's proposal, until the proposal is encoded (sign-begin);
                                     * outside it, the gate's one held item with its signature (zbgate.c, P4) */
    const uint8_t *held_tx[GZ_SIGN_MAX_ITEMS];
    size_t held_len[GZ_SIGN_MAX_ITEMS];
    gz_tree_held_d2_t held;         /* the held set's check (gz_sg_d2_held) */
    gz_tree_build_in_t bi;          /* its rules' inputs */
    gz_tree_params_t prm;           /* the profile's parameters: bi.levels points into it */
    uint8_t keys[GZ_TREE_MAX_MEMBERS][33];
    gz_sign_msg_t msg;              /* a held round's proposal, read again */
    gz_rmsg_propose_t prop;
    gz_xe_held_t xh;                /* the held hook's set (gz_xe_held_make) */
    uint8_t xh_rec[sizeof(gz_xe_held_t)];   /* payouts_held's bytes (gz_xe_held_encode), saved with the ack */
} sg_d2_t;

typedef struct {
    gz_fund_t fund;                 /* the funding engine (fundslot.c) */
    gz_tree_t tree;
    gz_tree_import_t imp;
    gz_sign_t sign;
    /* Keeps chan past 0xa00000 without moving sign's fields (and their offsets) around. 16 KiB smaller than it
     * was (0x30000): the room the channels' resend sets and watch slots took (channel.md 10.3b rule 8) */
    uint8_t chan_pad[0x2c000];
    chp_t chan;                     /* the channel part (chanpart.c) */
    sg_d2_t d2;                     /* B9-2: the design-2 round's work space (signslot.c, zbgate.c) */
    gz_rmsg_propose_t open_prop;    /* the round signer's open: a round's proposal, read again (signslot.c) */
    /* SL2-B6c: the channels' penalty files, one per slot of chan.ch, apart from chp_t so that the
     * channel part's own fields stay below 0x900000 as the ladder profile's larger files grow; each
     * reached through its slot's pointer, so no constant offset into them reaches the code */
    gz_chw_file_t files[GZ_NODE_MAX_CHANNELS];
} sg_mem_t;
/* This covers sg_mem_t's own members only. Offsets deeper in (a field of the signing engine at a
 * large offset) can make the same constant: the real guard is the isolation check itself, run on
 * the sanitized build in CI (node_isolation, node_test_isolation, signing_isolation). */
#define SG_MEM_OFFSET_OK(m) (offsetof(sg_mem_t, m) < 0x900000u || offsetof(sg_mem_t, m) > 0xa00000u)
_Static_assert(SG_MEM_OFFSET_OK(fund) && SG_MEM_OFFSET_OK(tree) && SG_MEM_OFFSET_OK(imp) && SG_MEM_OFFSET_OK(sign) &&
               SG_MEM_OFFSET_OK(chan) && SG_MEM_OFFSET_OK(d2) && SG_MEM_OFFSET_OK(open_prop) && SG_MEM_OFFSET_OK(files),
               "no member of sg_mem_t at an offset whose negation reads as the vsyscall page (isolation check)");

typedef struct {
    int kind;
    uint8_t scope[32], check[32];
    uint16_t attempt;
    uint8_t blamed[GZ_SIGN_MAX_PARTICIPANTS * 33];
    size_t n_blamed;
} sg_queued_t;
/* ---- the view and the local-API engine (P6a; view.c, api.c) --------------- */
typedef struct {
    char local_id[GZ_LOCAL_ID_MAX + 1]; /* "lob_..." (local-api.md 7.3); empty: none saved */
    uint64_t hash;                  /* of the object last emitted */
    uint64_t since_ms, gate_ms, locked_ms;
    uint32_t key;                   /* stage, seat and doing when since_ms was taken */
    int gate;
    uint8_t att_code;               /* the attention item emitted, 0 none */
    uint16_t att_count;
    uint8_t att_which;              /* watch_budget_full: GZ_WHICH_* */
} slot_view_t;

/* A member's conditions as LOBBY_JOIN, slot_opened and the conditions
 * record carry them (lobbyslot.c, gz_ls_cond_decode). */
#define COND_HEAD 27u
#define COND_TAIL 4u        /* the optional max_channel_feerate (u32) after the list (C463) */
#define COND_TAIL_D2 16u    /* design 2, after it: min_tree_feerate u32, planning_feerate u32, max_exit_cost u64 */
#define COND_TAIL_RES 1u   /* the last: require_host_reserve (u8 1), only when it is on (terms.md 4.2a) */
#define COND_MAX (COND_HEAD + 9u * GZ_TERMS_MAX_ADJ + COND_TAIL + COND_TAIL_D2 + COND_TAIL_RES)
#define COND_L_MAX (10u + GZ_TERMS_MAX_ADJ)   /* the codes a change can loosen (gz_api_loosens) */
#define API_MAX_PRESET 16
#define API_MAX_IDS (GZ_NODE_MAX_SLOTS + GZ_NODE_MAX_TOMBSTONES + 256)
#define API_MAX_METHOD 16
#define API_MAX_PATH 192
#define API_MAX_ERROR 32
/* A lobby's local id; ended_ms: when its slot ended (0 while it holds one,
 * or not yet known: an ended lobby counts from the start that loads it). */
typedef struct { int used; uint64_t seq, ended_ms; uint8_t scope[32]; char id[GZ_LOCAL_ID_MAX + 1]; } api_lid_t;
typedef struct {
    int used;
    uint64_t seq;
    char rid[GZ_CMD_MAX_REQUEST_ID + 1];
    char method[API_MAX_METHOD]; uint8_t method_len;
    char path[API_MAX_PATH]; uint16_t path_len;
    uint8_t digest[32];
    uint16_t status;
    uint64_t created_ms;
    char object[GZ_LOCAL_ID_MAX + 1];
    char error[API_MAX_ERROR + 1];  /* the first answer's error code, "" on success */
} api_req_t;
typedef struct {
    int pause;                      /* GZ_PAUSE_* */
    uint64_t pause_since;
    uint32_t pause_version;         /* the person's pause changes, saved: a resume names it (M1 of PR 75's review) */
    uint8_t held[GZ_NODE_MAX_SLOTS][32];
    int n_held;
    int have_signing;
    uint8_t signing_saved, host_funding_saved;
    /* The settings record (0x000d001a): the idle lock's N (local-api.md 4.10
     * IL-2), 0 null; 900 until a record says otherwise */
    uint32_t lock_after_s;
    int have_lock_after;            /* a settings record was loaded or saved */
    uint64_t words_checked_at;      /* the newest words_checked record (0x000d0004): seconds, 0 none */
    int il_frozen;                  /* the lock is due (4.10 IL-5 step 1): memory only, off at a start */
    uint8_t lock_note_who, lock_note_rule;   /* GZ_CMD_API_LOCK_NOTE's, for the activity entry */
    uint32_t signing_version;
    /* The person's conditions (local-api.md 13; record 0x000d0008): in force
     * for every member lobby against its own copy (lobbyslot.c, cond_apply)
     * and copied into a join that names none. */
    int have_cond;
    gz_lobby_conditions_t cond;
    uint8_t cond_bytes[COND_MAX];
    size_t cond_len;
    uint32_t cond_version;
    uint32_t cond_tightened;        /* the version of the last save that tightened anything (record field 8) */
    char preset[API_MAX_PRESET + 1];
    unsigned cond_left;             /* the slots a conditions change left (bit i) */
    api_lid_t ids[API_MAX_IDS];
    uint64_t id_seq;
    api_req_t reqs[GZ_API_MAX_REQUESTS]; /* ids with an object (a lobby): each lobby's share, kept by 7.4 */
    api_req_t ring[GZ_API_RING];    /* ids with none (pause, signing): the newest, a ring */
    int ring_next;
    uint64_t req_seq;
    /* The clock the 30 days are counted on: never back. Wall time while the
     * wall clock runs ahead of it, else the monotonic clock's progress; at a
     * load it starts at the newest time the journal holds (api.c, keep_clock). */
    uint64_t keep_now, keep_mono;
    int keep_mono_set;
    int opened;                     /* the slot a command opened, plus one */
    char object[GZ_LOCAL_ID_MAX + 1]; /* another part's object a command acted on (a payment, an invoice), or "" */
    unsigned left, aborted;         /* a pause's answer: the slots it left, and aborted (bit i) */
    int status_dirty;               /* the pause changed inside a slot's step: the status object follows it */
    char pids[GZ_NODE_MAX_SLOTS][GZ_LOCAL_ID_MAX + 1]; /* their ids, before the pause */
    uint8_t res[2400], rec[640];
    char params[2048];              /* a pause's three lists of at most 8 ids each, or a 409's first call */
} api_t;
_Static_assert(GZ_API_MAX_REQUESTS == GZ_NODE_MAX_SLOTS * (GZ_API_LOBBY_SHARE + GZ_API_LOBBY_RESERVE),
               "request ids: every slot's lobby its share and its reserve (7.4; review A of PR 55, N1)");
_Static_assert(sizeof(((api_t *)0)->rec) >= COND_MAX + 4u + API_MAX_PRESET + 12u, "the conditions record fits api.rec");

/* ---- a query to a host for its lobbies (discovery.c) ---------------------- */
#define DQ_MAX_OFFERS 16
#define DQ_QUIET_MS 1500u              /* answered this long after the last offer */
#define DQ_LIMIT_MS 10000u             /* failed when nothing came in this long */
#define DQ_ASKING 1
#define DQ_ANSWERED 2
#define DQ_FAILED 3
typedef struct {
    uint8_t scope[32];
    uint8_t outer[GZ_TERMS_OUTER_MAX]; size_t outer_len; uint8_t outer_sig[64];
    uint8_t current[GZ_TERMS_CURRENT_MAX]; size_t current_len; uint8_t current_sig[64];
    gz_terms_outer_t terms;
    gz_terms_current_t values;
    uint64_t hash;                  /* of its view object, last emitted */
} dq_offer_t;
/* A lobby seen in a query, not joined: its local id for the run (7.3), in a
 * table of its own, so that queries never fill or churn the saved ids of
 * api.ids (review of #79, M2). One query's worth; the oldest not in the
 * current query goes. */
typedef struct {
    int used;
    uint32_t seq;
    uint8_t scope[32];
    char id[GZ_LOCAL_ID_MAX + 1];
} dq_seen_t;
typedef struct {
    int state;                      /* 0 none yet, DQ_* */
    const char *why;                /* failed: no_answer, unreachable */
    uint32_t serial;
    char id[16];                    /* "q_" and the serial */
    gz_node_id_t host;
    uint8_t address[GZ_LOBBY_MAX_ADDRESS]; uint8_t address_len;
    uint32_t key_epoch, key_index;
    gz_link_t link;
    int link_wanted, connected;
    uint64_t asked_ms, ended_ms;    /* wall clock */
    uint64_t deadline, quiet;       /* the monotonic clock */
    dq_offer_t offers[DQ_MAX_OFFERS];
    int n;
    uint64_t hash;                  /* of the query's view object */
    dq_seen_t seen[DQ_MAX_OFFERS];
    uint32_t seen_seq;
} dq_t;

/* ---- the activity ledger (activity.c; local-api.md 19) --------------------- */
/* The keys of the newest entries of the kinds whose record may be saved again for the same act (a funding
 * status, a round's release, a start, a values version, a pause), read back at a start: one entry per act.
 * THE BOUND: a record saved again after 2048 newer entries of those kinds writes a second entry for its act (an
 * entry too many, never one missing); in Slice 1 a factory has at most a few such entries
 * (test_ledger_ring_bound). */
#define ACT_KEYS 2048
/* The lobbies in which this member sent a partial signature (its `signed` entries, by local id), for a
 * refusal's nothing_signed (local-api.md 14.1). Past the bound, or for a signature whose lobby is not known,
 * a refusal's fact is left out: unknown, never a false "nothing signed". */
#define ACT_SIGNED_MAX 512
/* Entries one bracket may write: every lobby's end and its drop, a ready and a status per factory, and the
 * rest. Past it the bracket fails (GZ_ERR_BUG): an act is never done without its entry. */
#define ACT_MAX_BRACKET (4u * GZ_NODE_MAX_SLOTS + 2u * GZ_FUND_MAX_FACTORIES + 16u)
#define ACT_FACTS_MAX 160
#define ACT_REC_MAX (GZ_TERMS_OUTER_MAX + GZ_TERMS_CURRENT_MAX + COND_MAX + ACT_FACTS_MAX + 2u * GZ_LOCAL_ID_MAX + 128u)
/* The entries of one save, built here and then appended to it in one go (gz_action_list_save_append): far more
 * than a bracket's acts with their saved copies need; past it the bracket fails too. */
#define ACT_BUF (256u * 1024u)
_Static_assert(ACT_BUF >= 8u * ACT_REC_MAX, "every lobby's entry with its saved copy fits one save's build space");
_Static_assert(SG_MAX_STEP_BYTES + ACT_BUF + (size_t)(GZ_NODE_LIST_ACTIONS + ACT_MAX_BRACKET) * 32u * 4u <= GZ_NODE_LIST_BYTES,
               "the signing engine's worst step and the ledger's entries fit the node's list");
typedef struct {
    uint64_t next;                  /* the next entry's number (1 + the highest read or written) */
    uint64_t keys[ACT_KEYS];        /* a ring of the newest entries' keys */
    size_t n_keys, key_at;
    uint64_t signed_in[ACT_SIGNED_MAX];   /* digests of the local ids of lobbies with a `signed` entry */
    size_t n_signed;
    int signed_lost;                /* a `signed` entry not remembered (no lobby, or past the bound) */
    uint16_t cmd;                   /* the person's command being carried out (on_command), 0: none */
    uint64_t written;               /* entries written in this run (tests) */
    size_t n_bracket;               /* entries written in the bracket under way */
    gz_record_t recs[ACT_MAX_BRACKET];
    size_t n_recs, used;
    uint8_t buf[ACT_BUF];
    uint8_t facts[ACT_FACTS_MAX];
} act_t;

#define VIEW_BODY 12288
typedef struct {
    uint8_t head[VIEW_BODY + 128];
    uint8_t body[VIEW_BODY];
    uint8_t seats[GZ_LOBBY_MAX_SEATS * GZ_VHL_SEAT_LEN + GZ_NODE_MAX_SLOTS * (11 + GZ_LOCAL_ID_MAX)];
    uint8_t list[GZ_NODE_MAX_SLOTS * (GZ_LOCAL_ID_MAX + 1)];
    uint64_t counter, status_hash;
    size_t start_step;
} view_t;

/* ---- the exit engines (exitslot.c) --------------------------------------- */

/* The exit engines' worst step (engineering review of #135, M2): each of the
 * GZ_NODE_MAX_EXITS started member exits at one event, at the exit engine's
 * own bound for a path of n = D + 2 steps (4 n + 4 n + 16 actions), and one
 * hand-off tried again (its plan's save and its log lines); each of them
 * changed to another attempt (docs/notes/d2-open.md 6.5: 4 n watches
 * dropped, a plan saved with its lines), and every attempt's watch set or
 * dropped; a wait said for each plan place (its line, its item, a line for
 * a plan that cannot be made) and a line for each Dead attempt said
 * buried. Bytes: each exit's step records and package, the plans' saves,
 * and those lines and items. */
#define XS_PATH (GZ_NODE_EXIT_MAX_DEPTH + 2u)
#define XS_MAX_STEP_ACTIONS (GZ_NODE_MAX_EXITS * (13u * XS_PATH + 24u) + XS_PATH + 8u + 2u * (GZ_NODE_EXIT_PLANS + GZ_NODE_MAX_CHANNELS) + \
                             3u * GZ_NODE_EXIT_PLANS + (GZ_NODE_EXIT_PLANS + GZ_NODE_MAX_CHANNELS))
#define XS_MAX_STEP_BYTES (GZ_NODE_MAX_EXITS * 192u * 1024u + 128u * 1024u + 16u * 1024u)

#define SLOT_FREE    0
#define SLOT_OPEN    1
#define SLOT_CLOSING 2
/* Left out at this start: the key port could not give its keys. It keeps
 * its place and its scope and does nothing else, so that no command opens
 * a second slot for the scope or one place too many, and the next start
 * loads the same journal the same way (review B of PR 44, H1). */
#define SLOT_LEFT_OUT 3
#define SLOT_MAX_SEATS 32
#define SLOT_MAX_TIMERS 8

typedef struct {
    int state;
    uint32_t serial;
    uint16_t gen;
    int host;
    uint8_t scope[32];
    gz_node_id_t host_key;          /* member: the pinned host key */
    uint32_t key_epoch, key_index;  /* member: its contribution key */
    int listed;                     /* host: answers a scope-zero hello */
    int round_ok;                   /* its lobby answered a check (member) or sent a start (host) */
    gz_node_id_t seated[SLOT_MAX_SEATS];
    size_t n_seated;
    uint64_t timers[SLOT_MAX_TIMERS]; /* packed ids set and not yet fired or cancelled */
    size_t n_timers;
#ifdef GZ_TEST_KINDS
    ts_t ts;
#endif
    /* A slot's lobby (SLOT_KIND_LOBBY). */
    int kind;
    struct gz_node *node;           /* the lobby's ports reach the node through the slot */
    gz_link_t link;                 /* member: (its contribution key, the pinned host key) */
    uint8_t address[GZ_LOBBY_MAX_ADDRESS];
    uint8_t address_len;
    uint16_t standbys;
    int auto_join;
    gz_lobby_conditions_t cond;
    int gate_open, gate_flight;     /* the per-lobby signing gate (12.2), and: its check was seen in flight */
    /* AT_JOIN: the scoped factory secret the person's ready made, for the
     * values digest it readied for (12.2); wiped when the gate closes. */
    int gate_have;
    uint8_t gate_digest[32], gate_secret[32];
    int told;                       /* the lobby's log line was given, with `last` */
    uint32_t last[5];
    int have_end;                   /* at load: the lobby's own end record was seen */
    uint8_t end_cancel[GZ_LOBBY_MAX_SAVED_MSG];
    size_t end_cancel_len;
    slot_lobby_t lobby;
    slot_view_t view;               /* P6a */
    int awake;                      /* resumed at this start, or opened in this run: the pause acts on it */
    uint64_t set_aside;             /* host: gz_fund_set_aside_sat of its terms, once known */
    int funds_blocked;              /* host: its automatic start waits for funds (host_funds_short) */
    uint64_t funds_need, funds_have; /* ... what the wallet's dry run said */
    int gate_derive;                /* member: a join ready's factory key, derived once its terms check */
    uint32_t cond_seen;             /* member: the saved conditions' version when it joined (slot_opened 24) */
    int set_aside_known;
    int stale;                      /* member: left out as a seat of an older epoch (BD2): nothing is sent for it */
    int bd5_mismatch;               /* member: the key hook found the factory key unlike seat_key (BD5); unready at the next step */
    int budget_full;                /* member: a proposal refused for want of a place to follow its factory (gz_sg_may_take,
                                       watch_budget_full); cleared when one is taken */
} slot_t;

_Static_assert(SLOT_MAX_SEATS >= GZ_LOBBY_MAX_SEATS, "a slot notes every seat its lobby can mark (T-P42-2)");
_Static_assert(GZ_LOBBY_MAX_CONNS == GZ_NODE_MAX_CONNS, "one size for the connection tables (section 3)");
_Static_assert(LS_MAX_TIMERS <= TS_MAX_TIMERS, "a lobby's timers are within a slot's budget (7.1)");

/* ---- the node part ------------------------------------------------------ */

/* CONNECTIONS (composite-node.md section 3). The table holds what the
 * transport can have open at once (GZ_NODE_MAX_CONNS, node.h: the program's
 * and the transport's tables are held to it). A connection whose key holds a
 * seat in an Open host slot is SEATED; every other one is UNSEATED, whether a
 * message has bound it to a slot or not. The one rule for the unseated: at
 * most NP_MAX_UNSEATED of them, a newcomer pushing out the oldest silent one
 * first, and each closed after NP_IDLE_MS without a message. A seated one is
 * never pushed out and never closed as idle. */
#define NP_MAX_CONNS GZ_NODE_MAX_CONNS
#define NP_MAX_UNSEATED 16            /* the lobby's numbers, moved up (reviewer B, B7) */
/* The keys the host's lobbies hold seated together, Open and Closing: the
 * entries the table keeps beside the unseated places, so that a seated
 * member always finds one (review A of PR 44, M1). A join for a key that
 * holds no seat yet is refused while this many are held. */
#define NP_MAX_SEATED (NP_MAX_CONNS - NP_MAX_UNSEATED)
#define NP_IDLE_MS 60000u
/* However much it sends, a connection without a seat goes this long after it
 * came up, or lost its seat (T-P42-7: the lobby's ten-minute rule, kept by
 * the node part; chatter does not hold a place). And for its first moments a
 * newcomer is not yet "silent": it is not pushed out before those that have
 * had the time to speak and did not. */
#define NP_UNSEATED_MAX_MS 600000u
#define NP_SILENT_GRACE_MS 2000u
/* Drop notices are rate-limited (T-P42-8): the first NP_DROP_NOTICES of a
 * reason are told, then every time the count reaches a power of two. The
 * counts themselves are exact. */
#define NP_DROP_NOTICES 64u
#define NP_HELLO_GAP_MS 1000u          /* one answer a second per link */
#define NP_HELLO_WINDOW_MS 600000u     /* 20 ignored hellos in 10 minutes close it */
#define NP_HELLO_IGNORED_MAX 20
#define NP_MAX_LISTED 4
/* The node part's worst step: every connection closed at once (the idle
 * timer, or a slot's close putting its connections over the cap), with the
 * step's notices, timer and result. Test builds hold every step to it. */
#define NP_MAX_STEP_ACTIONS (NP_MAX_CONNS + SLOT_MAX_SEATS + SLOT_MAX_TIMERS + 16)
#define NP_MAX_STEP_BYTES (16u * 1024u)
#define NP_MAX_TIMERS 4                /* the unbound idle timer, the continuation timer, ... */
#define NP_TIMER_IDLE 1u
#define NP_TIMER_CONTINUE 2u           /* the next thing due later: a Closing slot's end */
#define NP_TIMER_SIGN 3u               /* test builds: the signing stand-in's outcome */
#define NP_TIMER_DISCOVERY 4u          /* a query to a host for its lobbies (discovery.c) */
#define NP_MAX_ENDED 256               /* ended lobbies answered from the index (2.4) */

/* An ended lobby in the index: what a late hello is answered with. */
typedef struct {
    int used;
    uint64_t seq;
    uint8_t scope[32];
    uint8_t state;
    uint16_t reason, cancel_len;
    uint8_t cancel[GZ_LOBBY_MAX_SAVED_MSG];
} np_ended_t;

/* A lobby that has ended, with its keys: a round of it may still need them
 * (a status request, a resent ack, an abort) after its slot is freed, also
 * across a start (2.5: the key hook works for a closing slot's old round).
 * The newest NP_MAX_ENDED. */
typedef struct {
    int used, host;
    uint64_t seq;
    uint8_t scope[32];
    uint32_t epoch, index;
} np_keyed_t;

/* A Closing slot (2.4): what it keeps while a round's last news may come. */
typedef struct {
    int used, host;
    uint64_t seq, until_ms;         /* the monotonic clock */
    uint8_t scope[32];
    gz_link_t link;                 /* member: its CONNECT stands */
    gz_node_id_t seated[SLOT_MAX_SEATS]; /* host: its members' seats stay */
    size_t n_seated;
} np_closing_t;

typedef struct {
    int used;
    int connected;                  /* between its PEER_CONNECTED and its PEER_DISCONNECTED */
    int closing;                    /* the node part asked for its close: nothing more is taken from it */
    int seated;                     /* its key holds a seat in an Open host slot */
    int slot;                       /* bound slot, or -1 */
    gz_link_t link;
    uint64_t since_ms;              /* connected, or last message (the monotonic clock) */
    uint64_t unseated_ms;           /* connected, or lost its seat: the hard limit counts from here */
    int spoke;
    uint64_t hello_last_ms, hello_window_ms; /* the monotonic clock */
    uint32_t hello_ignored;
} np_conn_t;

/* Counted drops, by reason. */
enum {
    DROP_KIND = 0,       /* a kind no engine takes */
    DROP_DISCOVERY,
    DROP_FUNDED,         /* factory_funded: counted, nothing acted on */
    DROP_NO_SLOT,        /* a lobby or round kind for a scope with no slot or round */
    DROP_SCOPE_ZERO,
    DROP_LINK,           /* the wrong link: dropped and refused */
    DROP_REBIND,         /* a bound link sent another scope: refused */
    DROP_HELLO_LIMIT,
    DROP_NO_ENGINE,      /* routed to an engine this build does not have yet */
    DROP_TIMER,          /* a timer of a slot generation no longer in use */
    DROP_CONFIRM,        /* a confirmation with no batch awaiting */
    DROP_UNCONNECTED,    /* host: a message on a link not held as connected (closed, refused, never reported) */
    DROP_N
};

/* Epochs before the current one, oldest first, for the guard record
 * (journal.md 8.3). Past this many the oldest is forgotten. */
#define NP_MAX_OLD_EPOCHS 15
#define NP_GUARD_HEAD 58        /* magic 8, chain 32, counter 8, count 2, rounds started 8 */
/* B9b (d2-open.md 3.1 M-a; journal.md 8.3): the guard's format 2 appends payout_high (u32) after rounds
 * started. A record of NP_GUARD_HEAD + 8 n bytes is format 1 (payout_high read as 0); the node writes
 * format 2 only. */
#define NP_GUARD_PAYOUT 4
#define NP_GUARD_MAX (NP_GUARD_HEAD + 8 * (NP_MAX_OLD_EPOCHS + 1) + NP_GUARD_PAYOUT)

typedef struct {
    uint32_t epoch;
    int have_epoch;
    uint64_t guard_counter, rounds_started;
    uint32_t highest_index;
    uint32_t old_epochs[NP_MAX_OLD_EPOCHS][2]; /* epoch, its highest index */
    uint32_t n_old_epochs;
    /* The guard file as storage gave it with the restore marker (ports.h):
     * its counter, rounds started, and its newest NP_MAX_OLD_EPOCHS + 1
     * epochs, oldest first. */
    int have_file;
    uint64_t file_counter, file_rounds;
    uint32_t file_payout_high;      /* B9b: the file's payout_high (0 in format 1) */
    uint32_t file_epochs[NP_MAX_OLD_EPOCHS + 1][2];
    uint32_t n_file_epochs;
    uint64_t newest_incarnation;    /* of the newest batch storage held at load */
    /* payment.md PM-4a: when this journal was last restored, ms: the latest of the restored and restore_dated
     * records, loaded or written at this start; 0: none. `restore_open`: the last restore has no restore_dated yet,
     * so its moment is not known (np_restored_at) */
    uint64_t restored_ms;
    uint8_t restore_open;
    uint32_t restores_loaded;       /* the restored records the load walk met so far (rev206b M-1) */
    /* B9-1 (exit.md 3.4): one past the highest payout index any payout_index record of the journal names, and
     * any index taken in this run; the floor the program's receive allocator is given at each take. */
    uint32_t payout_next;
    /* B9b (journal.md 8.3; exit.md 3.4): the highest payout index ever handed out, as the newest guard record
     * (or, at a restore, the guard file) says, and every index taken in this run; written in every guard
     * record, and kept below payout_next. 0: none. */
    uint32_t payout_high;
    np_conn_t conns[NP_MAX_CONNS];
    uint64_t idle_due_ms;           /* 0: the idle timer is not set (the monotonic clock) */
    int idle_check;                 /* a seat was given up in this bracket: look at the idle timer at its end */
    uint64_t drops[DROP_N];
    np_ended_t ended[NP_MAX_ENDED];
    uint64_t ended_seq;
    np_keyed_t keyed[NP_MAX_ENDED];
    uint64_t keyed_seq;
    np_closing_t closing[GZ_NODE_MAX_TOMBSTONES];
    uint64_t closing_due_ms;        /* 0: the closing timer is not set */
    uint64_t skipped_slots;         /* slots left out at load: keys the port could not give */
    gz_node_id_t seat_key;          /* test builds: a slot-seat command being carried out */
    int seat_val;
} np_t;

/* ---- the watch registry ------------------------------------------------- */

#define MAX_WATCHES GZ_NODE_MAX_WATCHES

typedef struct {
    int used, is_tx;
    uint8_t key[36];                /* txid, or txid and vout */
    uint32_t depth;
    uint16_t mask;                  /* engines that asked */
    uint32_t need[ENG_N];           /* each engine's latest request's generation (action.h, GENERATIONS) */
} watch_t;

/* Each engine's budget of distinct watches (7.2), as for timers: an engine
 * that asks for more broke its own cap (GZ_ERR_BUG), so the registry can
 * never be full. A slot's watches are forgotten when it closes. */
_Static_assert(2 * TE_MAX_WATCHES + GZ_NODE_MAX_SLOTS * TS_MAX_WATCHES + GZ_NODE_FUNDING_WATCHES + GZ_NODE_ROLE_WATCHES +
                       GZ_NODE_CLOSE_WATCHES ==
                   MAX_WATCHES,
               "the engines' watch budgets must fit the registry (7.2)");
/* Each role's own engines within the role's share: a host's exit engines (its
 * channel part watches nothing), a member's exit engines and channel part. */
_Static_assert(GZ_NODE_EXIT_ENGINE_WATCHES <= GZ_NODE_ROLE_WATCHES && GZ_NODE_EXIT_WATCHES + CHP_MAX_WATCHES <= GZ_NODE_ROLE_WATCHES,
               "each role's engines fit the role's share of the registry (7.2)");
_Static_assert(GZ_NODE_EXIT_WATCHES + CHP_MAX_WATCHES + GZ_NODE_EXIT_PLANS + GZ_NODE_MAX_CHANNELS <= GZ_NODE_ROLE_WATCHES,
               "and a member's completed attempts, one each (XS_ATTEMPTS)");
size_t gz_xs_attempt_watches(const gz_node_t *c);

/* ---- hand-offs ---------------------------------------------------------- */

#define MAX_DEFERRED 4
#define CQ_MAX 96

typedef struct {
    int from, to;
    uint64_t tag;
} deferred_t;

/* ---- the builder version at a start (verstart.c; journal.md 9.4) --------- */

/* Factories compared at a start: a member's acked and live ones that are not over. The funding engine follows 16 and the
 * exit table plans 16; the rest is room for old entries no record ever ended. */
#define GZ_VS_MAX 64
typedef struct {
    uint8_t used, over, live;       /* over: its funding is dead or its exit ended (2); live: a live funding_status, or a tree_profile */
    uint8_t known, stray;           /* a funding_status names it; a tree_profile of its lobby does not say of which funding */
    uint8_t has_profile, profile;   /* the tree_profile saved at Live */
    uint8_t pin, doubled;           /* its builder pin is this software's; a second one says something else */
    uint8_t unfit;                  /* one of it is not as this software writes them: a field short, missing or not known */
    uint8_t plan;                   /* an exit plan is saved, of a form this software reads */
    uint8_t unread, passed;         /* an exit record of it is of a newer form; the load passed its latest plan over */
    uint8_t has_tree, acked;        /* the tree digest acked; the round of it was found */
    uint8_t seen, newer, form;      /* a proposal of it was read: of newer software, or GZ_TREE_FORM_* (NONE: no proposal) */
    uint8_t finding, told;          /* verstart.c VS_*; its notice stands */
    uint8_t no_exit;                /* a record of its exit is damaged: no exit of it runs here (gz_vs_drop_exit) */
    uint32_t version, records;      /* the version saved, and the one the proposal's records give */
    uint32_t seq, plan_seq;
    uint8_t scope[32], txid[32], tree[32], round[32];
} vs_ent_t;

typedef struct {
    vs_ent_t ent[GZ_VS_MAX];
    uint32_t seq;
    uint64_t lost;                  /* records no place was left for; the first one's factory */
    int lost_said;
    uint32_t stray;                 /* tree_profile records that name no factory, or are in a host's journal */
    int stray_said;
    uint8_t lost_scope[32], lost_txid[32];
    uint8_t dropped[GZ_NODE_EXIT_PLANS][32];   /* lobbies whose exit's records are damaged */
    uint32_t n_dropped;
    size_t said;                    /* entries gz_vs_resume has taken */
} vs_t;

/* Compares every factory's saved tree_profile with its saved proposal, reading storage alone (rewound after). */
void gz_vs_scan(gz_node_t *c, const gz_storage_reader_t *storage);
/* 1 when that start locked this factory down to its exit. */
int gz_vs_locked(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding);
/* A member acked the factory of this proposal: its tree is noted for its tree_profile. Its form (GZ_TREE_FORM_*). */
int gz_vs_acked(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, const gz_tree_proposal_t *p);
/* The builder version its tree_profile saves at Live (the funding engine's hook builder_version); 0: not known. */
uint32_t gz_vs_version(void *ctx, const uint8_t scope[32], const gz_outpoint_t *funding, uint8_t profile);
/* At a start, after the engines: each finding's line and the person's notice. One factory a call; *done after the last. */
gz_status_t gz_vs_resume(gz_node_t *c, gz_action_list_t *out, int *done);
/* While the exit engines load: 1 when this exit record is of an exit this software cannot read (passed over). */
int gz_vs_pass_exit(gz_node_t *c, const gz_record_t *rec);
/* A start: the exit engine refuses this record as damage. 1: a lobby is named by it, its factory is locked down, and the
 * start goes on. A step whose plan is held is passed over alone, and the exit stays; with a plan or payouts damaged it is not
 * run (every record of it is passed over, none is written); an exit_live (a host's too) is made good from the funding's own
 * status. 0: the start is refused. */
int gz_vs_drop_exit(gz_node_t *c, const gz_record_t *rec);
int gz_vs_dropped(const gz_node_t *c, const uint8_t scope[32]);
/* The same for a funding_guard the funding engine refuses. */
int gz_vs_guard_damaged(gz_node_t *c, const gz_record_t *rec);
/* 1 and its txid when the funding's own records say of one factory of this lobby alone that it is live. */
int gz_vs_live_funding(const gz_node_t *c, const uint8_t scope[32], uint8_t txid[32]);
/* This lobby's exit_live cannot be read: which funding went live, from gz_vs_live_funding and the plans held (exitslot.c). */
void gz_xs_live_damaged(gz_node_t *c, const uint8_t scope[32]);
/* The signing engine's hook `damaged` (signing.h). */
int gz_vs_round_damaged(void *ctx, const uint8_t *scope, const uint8_t *records, size_t len, const uint8_t *id);
/* The exit of this lobby, its plan, payouts and steps, forgotten: nothing of it is acted on (exitslot.c). A start's. */
void gz_xs_forget(gz_node_t *c, const uint8_t scope[32]);
/* The exit of this factory ended: its notice, if one stands, is withdrawn. */
gz_status_t gz_vs_over(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, gz_action_list_t *out);

/* ---- the composite ------------------------------------------------------ */

/* Timers a node-wide engine may have set at once, at most (the table that
 * holds them; each engine's own budget is below it). */
#define NW_MAX_TIMERS 4

struct gz_node {
    gz_ports_t ports;
    gz_node_config_t cfg;
    uint64_t incarnation;
    int poisoned;
    uint16_t err_area;
    gz_status_t err_status;

    /* the start */
    int fenced, loaded, started, restored;
    gz_batch_id_t fence;
    int resume_at, resume_restore_done;
    int stale_marked;                  /* BD2: the stale seats' rounds were dropped before the signing resume */
    uint32_t load_epoch;               /* the last key_epoch the journal holds (0: none), found before the walk */
    int resumed[ENG_N];
    uint32_t held[ENG_N];           /* confirmations held for an engine not yet resumed (7.5) */

    /* engines */
    int n_test;
#ifdef GZ_TEST_KINDS
    te_t test[GZ_NODE_N_TEST];
#endif
    slot_t slots[GZ_NODE_MAX_SLOTS];
    uint32_t slot_serial;
    /* the exit engines (exitslot.c, P4): the caller's memory, NULL without */
    void *xs_mem;
    /* sizeof(gz_xe_t), held at run time: with the size a constant, a loop over the
     * plans lets the compiler fold k * sizeof(gz_xe_t) into an immediate, and some
     * multiple of a stride under 1 MB lies in 0x900000..0xa00000, whose negation
     * reads as the vsyscall page to the isolation check (point 4). */
    size_t xs_stride;
    uint8_t xs_used[GZ_NODE_EXIT_PLANS];
    size_t xs_cap;                     /* the plans the exit memory holds, at most GZ_NODE_EXIT_PLANS */
    size_t xs_att_stride, xs_att_cap;  /* the member's acked attempts (xs_att_t), after the plans; their number */
    uint32_t xs_att_seq;
    uint64_t xs_failed;                /* hand-offs at Live that gave no plan (each also a log line) */
    struct { int used; uint64_t why; uint8_t scope[32]; } xs_pend[GZ_NODE_EXIT_PLANS];   /* Live without a plan yet: retried */
    uint8_t xs_ended[GZ_NODE_EXIT_PLANS][32];   /* exits that ended, their places given back (a ring) */
    size_t xs_ended_next;
    struct { int used, has_funding; uint8_t scope[32]; gz_outpoint_t funding; char id[24]; } xs_live[2 * GZ_NODE_EXIT_PLANS];
                                       /* member factories Live (GZ_XS_REC_LIVE), with the funding outpoint that went Live */
    size_t xs_live_next;
    gz_bytes_t xs_cmd;                 /* the leave-alone command being run */
    uint64_t xs_live_hash[2 * GZ_NODE_EXIT_PLANS];  /* its missing-plan object, as last emitted */
    uint8_t xs_rec[128];               /* a Live record being saved */
    size_t xs_rec_at;
    gz_record_t xs_rec_r;
    size_t xs_pend_rr;                 /* the next hand-off to try again (one a tip) */
    struct { int used, done; uint64_t said; uint8_t scope[32]; } xs_gf[GZ_NODE_EXIT_PLANS];   /* CN-18: leave alone at the next tip */
    char xs_last_id[GZ_NODE_EXIT_PLANS][24];    /* the id its object was last emitted under */
    struct { uint8_t why, no_plan, id[8]; } xs_wait[GZ_NODE_EXIT_PLANS];   /* a due exit that has not started, said (6.5): why 1 not certain, 2 no plan; its item's id */
    struct { uint8_t scope[32]; uint8_t why; } xs_mark[GZ_NODE_EXIT_PLANS];  /* why a factory has no exit */
    unsigned xs_mark_next;
    gz_xe_plan_t xs_plan;              /* a plan being made at Live */
    uint64_t xs_view_hash[GZ_NODE_EXIT_PLANS];   /* each exit's factory object, as last emitted */
    uint8_t xs_steps[34u * GZ_XE_MAX_STEPS];    /* its steps field, being made */
    char xs_id[GZ_NODE_EXIT_PLANS][24];          /* its id for the run when its lobby kept none */
    /* The Live hand-off from the signing engine's records (gz_sg_exit_input). */
    gz_xe_tree_in_t xs_tin;
    gz_sign_msg_t xs_msg;
    gz_rmsg_propose_t xs_prop;
    uint8_t xs_key[33];
    uint32_t xs_member;
#ifdef GZ_TEST_KINDS
    uint8_t xs_arm_scope[32];          /* a hand-off by scope a test armed */
    int xs_arm_by_scope;
    int xs_arm_has_funding;
    gz_outpoint_t xs_arm_funding;
    int (*xs_test_verify)(void *ctx, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34]);
    struct { int used, has; uint8_t scope[32]; uint64_t bal; } xs_chan[GZ_NODE_EXIT_PLANS];   /* the channel stand-in */
    const void *xs_arm_in;             /* the Live hand-off a test armed */
    uint32_t xs_arm_member;
    uint8_t xs_arm_key[33];
#endif
    uint32_t watch_gen;             /* the last generation stamped on a WATCH (only grows) */
    np_t np;
    watch_t watches[MAX_WATCHES];
    uint64_t nw_timers[ENG_SLOT0][NW_MAX_TIMERS]; /* node-wide engines: packed ids set, not yet fired or cancelled */
    size_t n_nw_timers[ENG_SLOT0];
    int unlocked;                   /* the node-wide signing gate (12.2): memory only, closed at a start */
    api_t api;                      /* the local-API engine (P6a) */
    act_t act;                      /* the activity ledger (activity.c) */
    dq_t dq;                        /* a query to a host for its lobbies (discovery.c, W12) */
    view_t view;                    /* the view objects (P6a) */
    struct {                        /* a lobby command being carried out */
        uint16_t code;
        int refused;
        gz_bytes_t a, b;
    } lc;
#ifdef GZ_TEST_KINDS
    ss_t ss;
#endif

    /* the signing engine (signslot.c) */
    int sign_on;                    /* built with a secp256k1 context: the engine runs */
    gz_sign_t *sign;                /* the engine, in the caller's memory (node.h sign_mem), or NULL */
    uint32_t tip;                   /* the newest tip the chain (or the configuration) gave */
    sg_queued_t sq[SG_MAX_QUEUED];
    size_t n_sq, sq_cur;
    gz_fund_t *fund;                /* the funding engine, in sign_mem, or NULL */
    int fund_on;                    /* it runs (fundslot.c, gz_fd_init) */
    chp_t *chp;                     /* the channel part, in sign_mem, or NULL (chanpart.c) */
    int chp_on;                     /* it runs: a channel port and a secp256k1 context */
    size_t fd_exposed_waiting;      /* exposures to follow for C4(d) waiting for room (fundslot.c), each once */
    size_t fd_exposure_next;        /* where the next scan for one to give starts: after the last given */
    int fd_acked_scan;              /* member: after a start, the held acked rounds are still to be checked for
                                       an acked factory the funding engine lost (fundslot.c, fd_acked_after_start) */
    uint32_t fd_acked_done;         /* the round slots that pass has taken (each at most once a pass) */
    int fd_void_scan;               /* after a start: VOID factories' exit engines still to be checked (fd_void_rescan) */
    int fd_acked_again;             /* armed while that pass ran: one more pass after it (gz_fd_acked_arm) */
    size_t fd_twice_next;           /* a start: the next exposure entry fd_live_twice looks at; the last, all looked at */
    int fd_lost_said;               /* a start: the line of records lost is said */
    size_t fd_acked_xnext;          /* that pass's next exposure entry: acked rounds that left memory */
    uint8_t fd_att_round[GZ_NODE_FD_ATTENTION][32];   /* the rounds of funding_unwatched items raised, to withdraw them */
    size_t fd_att_n;
    uint64_t fd_att_lost;           /* items raised with the list full: not remembered (RULE-NODE:ATTENTION_FULL_KEPT) */
    struct { int used, has_hk; uint64_t seq, at_ms; uint8_t scope[32], host_key[33]; } fd_wd[GZ_NODE_FD_WD];   /* drops' host keys and times */
    uint64_t fd_wd_seq;
    struct { uint8_t scope[32]; size_t from; } fd_arch[GZ_NODE_FD_ARCH];   /* drops to archive, and where each began */
    size_t fd_arch_n;
    int fd_released[GZ_NODE_MAX_SLOTS]; /* host: the slot's last attempt released a partial signature (H11) */
    gz_rmsg_propose_t fd_prop;      /* a saved proposal read again (record 18) */
    vs_t vs;                        /* the builder version of each factory, compared at the start (verstart.c) */
    /* the host's role of the exit table (exitslot.c, P5): its part of the exit memory, NULL for a member, a
     * host without exit memory or one with no exit_slots */
    struct xs_hmem *xh;
    struct cl_mem *cl;              /* the cooperative close (closeslot.c): the caller's close memory, or NULL */
#ifdef GZ_TEST_KINDS
    struct rec_mem *rec;            /* the host's design-2 recovery (recslot.c): the caller's memory, or NULL */
#endif
    uint32_t n_exit;                /* the host's slots (D33): table entries it may use, at most GZ_NODE_EXIT_SLOTS */
    int xs_resume_at;               /* the host's stepped resume: the next table entry */
    uint32_t xs_dest_next;          /* one past the highest exit_destination index loaded or taken (0: none) */
    int xs_floor_told;              /* the port has been told xs_dest_next this incarnation */
    uint64_t xs_unplanned;          /* counted: factories gone live whose plan was refused (should never be) */
    gz_action_list_t *xs_out;       /* the list of the exit engine call under way (the sweep port's saves) */
    gz_status_t xs_out_st;          /* the first failure appending to it there */
    uint32_t sg_touched;            /* slots an outcome reached in the signing call under way */
    uint32_t sg_cancel_due;         /* of those, whose lobby ended on it: its round is cancelled after the call (U1) */
    int sg_defer;                   /* a lobby called the engine: its outcomes wait (U1) */
    uint64_t sg_lost, sg_refused;   /* outcomes for a lobby that has ended; proposals the checks refused */
    uint32_t sg_refused_check;
    gz_action_list_t *sg_out;       /* the list of the engine call under way (the builder's notices) */
    gz_status_t sg_line_st;
#ifdef GZ_TEST_KINDS
    int sg_test_aborted;            /* test_abort_after_partials has cancelled its round (once per incarnation) */
#endif
    uint8_t sg_begin_scope[32];
    uint8_t sg_guard[NP_GUARD_MAX];
    uint8_t sg_blamed[GZ_SIGN_MAX_PARTICIPANTS * 33];
    uint8_t sg_keys[GZ_SIGN_MAX_PARTICIPANTS][33];
    gz_tree_participant_t sg_parts[GZ_SIGN_MAX_PARTICIPANTS];
    gz_tree_proposal_t sg_prop;
    uint8_t sg_ftx[GZ_SIGN_MAX_FUNDING_TX]; /* the proposal's funding transaction: a real plan's, up to the engine's limit */
    gz_tree_t *sg_tree;             /* the builder's work space (large), in the engine's memory */
    sg_d2_t *sg_d2;                 /* B9-2: the design-2 round's work space, in the engine's memory */
    uint8_t sg_rh_round[32];        /* B9-2: the last round whose held-back release was said (release-held) */
    uint8_t sg_pscripts[GZ_SIGN_MAX_PARTICIPANTS][34];   /* B9-2: the host's record 64, member order */
    uint32_t op_due;                /* B9b: the signing engine's rounds (by place) whose openings are to be started */
    op_tell_t op_tell[OP_MAX_TELL]; /* B9b: what the openings came to, for the signing engine */
    size_t n_op, op_cur;
    uint8_t op_round, op_pos;       /* B9b: the opening being started: the round's place, the participant */
    uint8_t op_held[32];            /* B9b: the round the host's signer holds the tree of (R4) */
    gz_tree_import_t *sg_imp;

    /* one call */
    int busy[ENG_N];
    int8_t owner[GZ_NODE_LIST_ACTIONS];
    size_t base;                    /* the list's count when the call began */
    int bracket_on, bracket_handoff, bracket_top;
    size_t bracket_from;
    deferred_t deferred[MAX_DEFERRED];
    int n_deferred;
    size_t nested_bytes;            /* test builds: bytes appended by nested calls */

    /* confirmations (7.5): per SAVE returned, the engines whose records it holds */
    uint16_t cq[CQ_MAX];
    size_t cq_head, cq_n;
#ifdef GZ_TEST_KINDS
    /* scratch (tests): a channel snapshot as the build before CE-1 wrote it (chanpart.c put_snap). Here, last, and
     * not in the signing memory: that memory is what every process of a large factory holds and node_sizing bounds,
     * and no program but a test's writes the old layout */
    gz_che_persist_t test_old_snap;
#endif
};

/* ---- the exit table's host role (exitslot.c, P5) --------------------------- */

/* One host engine's worst step in the composite: the engine's own bound (exit_engine.h, GZ_XE_MAX_STEP_ACTIONS) for a
 * tree of GZ_NODE_MAX_TREE transactions (tree transactions, not items, SIGNING-64.md 7.2; T_max from piece 5) and a host
 * plan's one step (the root kickoff), with the composite's lines (test builds check every step against it,
 * handoff.c); and its bytes: a plan record of T_max nodes, a sweep saved and sent, every live sweep sent again
 * (at most 3 x T_max inputs between them), the root kickoff and its child, lines: 1 KiB a tree transaction. */
#define XS_STEP_ACTIONS (4u * GZ_NODE_MAX_TREE + 4u * 1u + 16u + 4u + 4u)   /* + exit_hold, exit_destination, lines */
#define XS_STEP_BYTES (GZ_NODE_MAX_TREE * 1024u)
_Static_assert(GZ_NODE_MAX_TREE * 3u <= GZ_TREE_MAX_NODES, "a signed tree's transactions fit the exit engine");
_Static_assert(2u * GZ_NODE_MAX_TREE + 2u * GZ_NODE_MAX_PARTICIPANTS - 1u <= GZ_NODE_EXIT_HOST_WATCHES,
               "a host exit engine's watches fit its budget (node.h)");
/* The exit engine's worst step, the larger role's: GZ_NODE_MAX_EXITS member exits, or every host slot. */
#define XS_ENGINE_STEP_ACTIONS \
    (XS_MAX_STEP_ACTIONS > GZ_NODE_EXIT_SLOTS * XS_STEP_ACTIONS ? XS_MAX_STEP_ACTIONS : GZ_NODE_EXIT_SLOTS * XS_STEP_ACTIONS)
#define XS_ENGINE_STEP_BYTES \
    (XS_MAX_STEP_BYTES > GZ_NODE_EXIT_SLOTS * XS_STEP_BYTES ? XS_MAX_STEP_BYTES : GZ_NODE_EXIT_SLOTS * XS_STEP_BYTES)

/* A factory's tree build inputs, as exit_hold saves them (exit.md 6.8, "The signer's tree after a start"). */
typedef struct {
    uint32_t epoch, key_index;      /* the signer slot */
    uint8_t levels[GZ_TREE_MAX_LEVELS];
    uint8_t n_levels, fixed_levels;
    uint32_t n_members;
    uint8_t host_key[33];
    uint8_t member_keys[GZ_SIGN_MAX_PARTICIPANTS - 1][33];
    uint32_t end_height, lstock_csv;
    uint64_t tree_feerate;
    gz_outpoint_t funding;
    uint64_t funding_amount;
    uint8_t funding_script[34];
} xs_hold_t;

/* The host's part of table entry i (the engine itself is the table's gz_xe_t, keyed by its scope). */
typedef struct {
    struct gz_node *c;              /* the node (the port wrappers' context) */
    uint32_t i;                     /* its table entry */
    int have_hold;                  /* exit_hold saved or loaded */
    /* The tree's build inputs (exit_hold's contents). Before live, kept from the check before funding
     * (hold_kept, rev162 M1), so the plan at live is rebuilt even after the lobby has closed; from
     * live on, saved as exit_hold and loaded at every start. */
    int hold_kept;
    xs_hold_t hold;
    int held;                       /* the signer holds the tree (memory: this incarnation) */
    int hold_tried;                 /* asked of the signer this incarnation */
    int have_dest;                  /* exit_destination saved or loaded */
    uint32_t dest;
    int dest_new;                   /* taken in the call under way: its line is due */
    int unheld_said;                /* host_recovery_unheld logged this incarnation */
} xs_host_t;

/* Member, design 2: one acked attempt of a lobby (docs/notes/d2-open.md 6.4): its payouts_held and its exit plan, by
 * its own funding outpoint. Several attempts of one lobby may be acked before one is funded, and any of them can still
 * be the one that is: each is kept until its own funding is Dead (its channel's index retired) or the lobby's exit has
 * ended. A place for each factory the plans' table can hold, and for the further attempts the channel places allow. In
 * the exit memory where a host keeps its own part. */
#define XS_ATTEMPTS (GZ_NODE_EXIT_PLANS + GZ_NODE_MAX_CHANNELS)
typedef struct {
    int used, have_plan;
    uint32_t seq;                   /* the order they were acked in */
    int watched;                    /* its funding watched, to depth `depth` (docs/notes/d2-open.md 6.5) */
    uint32_t depth, conf;           /* its confirmations as told, UINT32_MAX deeper than the view follows: a failed
                                       watch, which nothing proved */
    int said;                       /* Dead, and its funding said buried: told once */
    int again;                      /* 1 its watch failed and is to be set again, 2 set again and not answered yet */
    gz_xe_held_t held;              /* its scope and funding name the attempt */
    gz_xe_plan_t plan;
} xs_att_t;

/* The host's part of the exit memory, after the table (exitslot.c): work space and each entry's host part. The
 * plan being made is the node's xs_plan, as a member's. */
struct xs_hmem {
    gz_tree_t tree;                 /* a plan's tree, rebuilt from the round (exitslot.c, xs_build) */
    uint8_t keys[GZ_SIGN_MAX_PARTICIPANTS][33];
    uint8_t sigs[GZ_NODE_MAX_TREE][64];   /* a tree transaction's final signature */
    uint8_t owed[GZ_TREE_MAX_MEMBERS / 8];
    uint8_t work[GZ_XE_MAX_SIGNED];
    xs_hold_t hold;                 /* the build inputs of the plan's tree (xs_build) */
    xs_host_t h[GZ_NODE_EXIT_PLANS];
};

/* D33: 1 when the host may take on the lobby `scope` (NULL: a new one), with
 * every other open hosted lobby, funded factory not yet live and exit engine not
 * ended counted once by scope; 0 when the slots would be full. */
int gz_xs_room(const gz_node_t *c, const uint8_t *scope);
/* Before a host's funding is signed (D33): 0 to go on, else why not (a log word). On 0 the tree's build
 * inputs (exit_hold) are appended to out as one save, to be journaled ahead of the funding's signature and
 * broadcast; *st is a failure to append (the bracket's error). */
const char *gz_xs_check(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r, gz_action_list_t *out,
                        gz_status_t *st);
/* The host's factory has gone live (in the funding engine's bracket): its plan saved. */
gz_status_t gz_xs_live(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, gz_action_list_t *out);
/* The engine of `scope` in the exit table, or NULL (tests). */
gz_xe_t *gz_xs_find(gz_node_t *c, const uint8_t scope[32]);

/* handoff.c */
uint16_t gz_c_area(const gz_node_t *c, int eng);
/* signslot.c: a member's conditions for the safe-to-sign checks, from its
 * lobby's limits (terms.md 9); exposed for the tests. */
void gz_node_sign_conditions(const gz_lobby_handoff_t *h, gz_tree_conditions_t *cond);
gz_status_t gz_c_bug(gz_node_t *c, int eng);

/* ---- the exit engines (exitslot.c; P4, docs/notes/p4-exit-wiring.md) ---- */
/* A member's factory has gone Live: make and save its exit plan (journal.md
 * 9.1: in the batch that makes it Live). `tree_in` is a gz_xe_tree_in_t
 * (core/exit); the composite fills its has_channel and balance_sat from the
 * channel state it holds (gz_c_channel_state), never from the caller (M5).
 * On integration the funding engine's LIVE report calls it; tests call it. */
gz_status_t gz_c_exit_live(gz_node_t *c, const void *tree_in, uint32_t member, const uint8_t own_key[33],
                           gz_action_list_t *out);
/* The member's channels and balance in a factory, as the channel part holds
 * them (gz_chp_owed); in a test build a stand-in a test has set
 * (gz_c_test_channel) comes first. */
void gz_c_channel_state(const gz_node_t *c, const uint8_t scope[32], int *has_channel, uint64_t *balance_sat);
/* The Live hand-off of factory `scope` from the signing engine's records: the
 * member's completed round (Complete or Live, every final signature held),
 * its open lobby's terms, the tree rebuilt from the round's proposal as C1
 * rebuilds it (signslot.c), then gz_c_exit_live. No plan, and a log line,
 * when any of them is missing. What the funding engine's LIVE report calls. */
gz_status_t gz_c_exit_live_scope(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding,
                                 gz_action_list_t *out);
/* A plan wanted before Live (the member's ack: the lobby and its round are
 * held now, maybe not at Live): tried at the next tips until saved. */
void gz_xs_want_plan(gz_node_t *c, const uint8_t scope[32]);
/* CN-18 (safety-rule.md 12): the member's factory holds a balance and failed the zero-balance gate; leave it alone
 * by its held path. Kept for the run (the channel part asks again at every start); the exit engine begins it with
 * reason gate_failed at the next tip, in its own bracket, once a current plan is held and the chain is known. */
int gz_xs_gate_failed(gz_node_t *c, const uint8_t scope[32]);
/* CN-18: 1 when a member's channel in that factory is frozen because the factory failed the gate (chanpart.c). */
int gz_chp_gate_failed(const gz_node_t *c, const uint8_t scope[32]);
/* S3-4 (exit.md CH-21, CCL-4; docs/SLICE-3-PLAN.md 7.2): 1 when a member's channel of `scope` holds a saved
 * close request: close_check answers not ready, no cooperative close starts on it. */
int gz_chp_closing(const gz_node_t *c, const uint8_t scope[32]);
/* CN-18: the gate_failed attention item (at_risk, local-api.md 11.4), "att_gf_" and 16 hex digits of the channel id,
 * naming the factory by its view id (its lobby's local id) when one is kept; never the fingerprint. */
gz_status_t gz_view_attention_gate_failed(gz_node_t *c, const uint8_t scope[32], const uint8_t channel_id[32],
                                         gz_action_list_t *out);
/* A factory a start locked down to its exit (verstart.c): the item factory_exit_only (important, local-api.md 11.4),
 * "att_xo_" and 16 hex digits of its funding txid, with that txid and the factory's view id when one is kept. `gone`:
 * withdrawn. */
gz_status_t gz_view_attention_exit_only(gz_node_t *c, const uint8_t scope[32], const uint8_t txid[32], int gone,
                                        gz_action_list_t *out);
/* A channel over a Live factory that carries no payment (local-api.md 11.4), by its name (chanpart.c chp_name):
 * restored_channel_at_risk ("att_rc_") or channel_not_usable ("att_cu_", with `why`, GZ_UNUSABLE_*), and 16 hex digits
 * of the name, with the factory's view id when one is kept. `gone`: withdrawn. */
gz_status_t gz_view_attention_channel(gz_node_t *c, const uint8_t scope[32], const uint8_t name[32], uint8_t code, uint8_t why,
                                      int gone, gz_action_list_t *out);
/* A member's exit that is due and has not started (docs/notes/d2-open.md 6.5): the item exit_not_started (at_risk,
 * local-api.md 11.4), "att_xn_" and 16 hex digits of `id` (a funding txid of the lobby's; never the fingerprint),
 * naming the factory by its view id when one is kept. `gone`: withdrawn. */
gz_status_t gz_view_attention_exit_waits(gz_node_t *c, const uint8_t scope[32], const uint8_t id8[8], int gone,
                                         gz_action_list_t *out);
/* The member's plan made at its ack, in the ack's batch (exit.md 3.3, 6.6:
 * journaled and in the bundle before round_ack; rev207b M-1); one it cannot
 * make now is wanted (gz_xs_want_plan) and tried at the next tips. */
gz_status_t gz_xs_plan_at_ack(gz_node_t *c, const uint8_t scope[32], gz_action_list_t *out);
/* Member, design 2: the payouts of the attempt being acked, kept beside those of the lobby's other acked attempts.
 * 0: no place for them, so no ack. The caller journals them in the ack's batch. */
int gz_xs_hold_attempt(gz_node_t *c, const gz_xe_held_t *h);
/* Member, for the zero-balance gate (zbgate.c): 1 when the end-date walk of the solo factory funded by `funding` can run:
 * the exit engine has its solo plan, made for this funding, and this funding's payouts in use, and it has not ended.
 * The plan is not the ack's condition (it can fail alone: no free place, a tree not read, another attempt Live) and is
 * tried again at every tip, so the answer can change. 0: no exit engine, a host, or any of it missing. */
int gz_xs_solo_walk_held(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding);
/* 1 when the channel on output `vout` of transaction `txid` can never exist: its index is retired (chanpart.c). By
 * both: in a solo tree the neighbour's channel is another output of the same transaction (channel.md CN-1a). */
int gz_chp_leaf_over(const gz_node_t *c, const uint8_t txid[32], uint32_t vout);
/* The exit commands (0x07xx: leave-alone, a member's; recover, a host's) in c->xs_cmd, as gz_c_slot_inline runs
 * them. */
gz_status_t gz_xs_command_inline(gz_node_t *c, int eng, gz_action_list_t *out);
gz_status_t gz_c_slot_inline(gz_node_t *c, int eng, gz_status_t (*fn)(gz_node_t *, int, gz_action_list_t *),
                             gz_action_list_t *out);
/* Fill the exit's tree input from those records: 0, or why not (GZ_SG_EXIT_*). */
int gz_sg_exit_input(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, gz_xe_tree_in_t *in,
                     uint32_t *member, uint8_t own_key[33]);
/* Why gz_sg_exit_input gave no input (0: it did). */
enum { GZ_SG_EXIT_NO_ROUND = 1, GZ_SG_EXIT_NO_LOBBY, GZ_SG_EXIT_PROPOSAL, GZ_SG_EXIT_NOT_OURS, GZ_SG_EXIT_TREE,
       GZ_SG_EXIT_FINALS, GZ_SG_EXIT_TOO_DEEP, GZ_SG_EXIT_OTHER_FUNDING, GZ_SG_EXIT_TERMS };
#ifdef GZ_TEST_KINDS
/* Test builds: a stand-in for a channel engine's state, so the M5 gate can be
 * seen to bite. */
void gz_c_test_channel(gz_node_t *c, const uint8_t scope[32], int has_channel, uint64_t balance_sat);
/* Arm a Live hand-off: the next GZ_TE_CMD_EXIT_LIVE command runs it, in the
 * exit engine's own bracket, as the funding engine's report would. */
void gz_c_test_exit_arm(gz_node_t *c, const void *tree_in, uint32_t member, const uint8_t own_key[33]);
/* The same, by scope: the hand-off from the signing engine's records. */
void gz_c_test_exit_arm_scope(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding);
/* A verifier in place of the node's own BIP 340 check (fixed-byte signatures). */
void gz_c_test_exit_verify(gz_node_t *c, int (*verify)(void *ctx, const uint8_t *tx, size_t len, uint64_t amount,
                                                     const uint8_t script[34]));
#endif
/* The exit table is on (exit memory given); the host's role of it is on. */
int gz_xs_on(const gz_node_t *c);
int gz_xs_host_on(const gz_node_t *c);
/* The exit table in the caller's memory; a host's role checked (GZ_ERR_ARGUMENT: a host with exit slots and
 * no signing engine, port or room). */
gz_status_t gz_xs_init(gz_node_t *c);
gz_status_t gz_xs_load(gz_node_t *c, const gz_record_t *rec, gz_batch_id_t at);
const gz_engine_ops_t *gz_xs_ops(void);
gz_status_t gz_xs_views(gz_node_t *c, int force, gz_action_list_t *out);
gz_status_t gz_c_call(gz_node_t *c, int eng, const gz_event_t *ev, gz_action_list_t *out);
gz_status_t gz_c_bracket(gz_node_t *c, int eng, const gz_event_t *ev, gz_action_list_t *out);
/* A call into the signing engine or the channel part that no event brings, in a bracket of its own (B9b). */
gz_status_t gz_c_own_bracket(gz_node_t *c, int eng, gz_status_t (*fn)(gz_node_t *, int, gz_action_list_t *),
                             gz_action_list_t *out);
gz_status_t gz_c_node_bracket_begin(gz_node_t *c, gz_action_list_t *out);
gz_status_t gz_c_node_bracket_end(gz_node_t *c, gz_action_list_t *out);
gz_status_t gz_c_handoff(void *ctx, uint16_t from, uint16_t to, uint64_t tag, gz_action_list_t *out);
gz_status_t gz_c_handoff_now(void *ctx, uint16_t from, uint16_t to, uint64_t tag, gz_action_list_t *out);
void gz_c_confirmed(gz_node_t *c, gz_action_list_t *out, gz_status_t *st);
gz_status_t gz_c_postprocess(gz_node_t *c, size_t from, int merge_all, gz_action_list_t *out);
gz_status_t gz_c_resume(gz_node_t *c, int eng, gz_action_list_t *out, int *more);
gz_status_t gz_c_release_held(gz_node_t *c, int eng, gz_action_list_t *out);
void gz_c_engine_opened(gz_node_t *c, int eng);
void gz_c_engine_closed(gz_node_t *c, int eng);
gz_status_t gz_c_slot_inline(gz_node_t *c, int eng, gz_status_t (*fn)(gz_node_t *, int, gz_action_list_t *),
                             gz_action_list_t *out);

/* timers.c */
#define TIMER_ID_MAX UINT64_C(0xffffffff)
uint64_t gz_timer_pack(uint16_t area, uint16_t gen, uint32_t id);
void gz_timer_unpack(uint64_t packed, uint16_t *area, uint16_t *gen, uint32_t *id);
int gz_timer_track(slot_t *s, uint64_t packed, int set);
gz_status_t gz_timer_cancel_slot(slot_t *s, gz_action_list_t *out);
int gz_timer_route(const gz_node_t *c, uint64_t packed, int *eng, uint32_t *id);
/* Every engine is held to its own timer budget (7.1, T-P42-6): note a timer of
 * engine `eng` set (1) or cancelled or fired (0). 0 if a set would pass the
 * engine's budget: the engine broke its own cap, a bug. */
int gz_timer_note(gz_node_t *c, int eng, uint64_t packed, int set);
size_t gz_timer_budget(const gz_node_t *c, int eng);

/* watches.c */
int gz_watch_note(gz_node_t *c, gz_action_t *a, int eng); /* 1 keep (its depth raised to the largest asked), -1 over the engine's budget */
uint16_t gz_watch_mask(const gz_node_t *c, const gz_chain_event_t *ev);
void gz_watch_forget(gz_node_t *c, int eng);
/* An engine's UNWATCH: its bit leaves the entry. 1 if nobody asks for the
 * watch any more (the entry is free and the UNWATCH goes out), 0 if others
 * still ask or it held no such watch (the UNWATCH is dropped). */
int gz_watch_unnote(gz_node_t *c, const gz_action_t *a, int eng);

/* route.c */
typedef enum {
    RT_DROP = 0,         /* counted (`drop`) */
    RT_REFUSE,           /* counted and DISCONNECT refused */
    RT_SLOT,             /* to slot `slot`'s engine */
    RT_BIND,             /* host: bind the unbound link to `slot`, then RT_SLOT */
    RT_SIGNING,          /* to the signing engine */
    RT_CHANNEL,          /* to the channel part */
    RT_TEST,             /* to test engine `eng` */
    RT_CLOSE,            /* a cooperative close's message: to the exit area (closeslot.c) */
    RT_LISTING,          /* host: a scope-zero hello, to every listed slot */
    RT_UNKNOWN_HELLO,    /* host: lobby_status state 0 for an unknown scope */
    RT_ENDED_HELLO,      /* host: a late hello for ended lobby `slot` of the index: its final state and cancel */
    RT_NOTICE,           /* test builds: force_notice, to the exit area (recslot.c) */
    RT_DISCOVERY         /* member: a message on the link of a query for a host's lobbies */
} rt_kind_t;

typedef struct {
    rt_kind_t kind;
    int slot, eng, drop;
} rt_t;

typedef enum { FAM_NONE = 0, FAM_LOBBY, FAM_ROUND, FAM_FUNDED, FAM_TEST, FAM_DISCOVERY, FAM_CHANNEL, FAM_CLOSE,
               FAM_NOTICE } rt_family_t;

rt_family_t gz_route_family(uint16_t kind, int test_build);
rt_t gz_route_message(const gz_node_t *c, int conn, const gz_link_t *link, uint16_t kind,
                      const uint8_t scope[32], gz_bytes_t records);
int gz_route_slot_by_scope(const gz_node_t *c, const uint8_t scope[32]);
int gz_route_slot_link(const gz_node_t *c, int slot, gz_link_t *link);
int gz_route_member_slot_of_link(const gz_node_t *c, const gz_link_t *link);
int gz_route_slot_seated(const gz_node_t *c, const gz_node_id_t *key);
int gz_route_closing_seated(const gz_node_t *c, const gz_node_id_t *key);
int gz_route_key_seated(const gz_node_t *c, const gz_node_id_t *key);
size_t gz_route_seats_held(const gz_node_t *c);

/* nodepart.c */
gz_status_t np_load(gz_node_t *c, const gz_record_t *rec, gz_batch_id_t at);
void np_guard_file(gz_node_t *c, gz_bytes_t guard);
void np_seat_changed(gz_node_t *c, int slot, const gz_node_id_t *member, int seated);
gz_status_t np_idle_check(gz_node_t *c, gz_action_list_t *out);
gz_status_t np_restore_batch(gz_node_t *c, gz_action_list_t *out);
gz_status_t np_resume(gz_node_t *c, gz_action_list_t *out);
/* payment.md PM-4a: when this wallet was last restored, Unix seconds rounded up, as gz_pay_set_restored takes it:
 * 0 never, UINT64_MAX not known (not dated yet, so no invoice is paid). */
uint64_t np_restored_at(const gz_node_t *c);
/* A new tip whose header says `block_time` (0: not given): a member's restore not dated yet is dated by it when the
 * clock agrees and `since` (gz_chp_opened_since) is 1, in a node bracket. */
gz_status_t np_restore_tip(gz_node_t *c, uint32_t block_time, int since, gz_action_list_t *out);
gz_status_t np_message(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out);
gz_status_t np_peer(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out);
gz_status_t np_timer(gz_node_t *c, uint32_t id, gz_action_list_t *out);
gz_status_t np_command(gz_node_t *c, uint16_t code, gz_bytes_t cmd, gz_action_list_t *out);
gz_status_t np_log(gz_node_t *c, gz_action_list_t *out, const char *text);
gz_status_t np_drop(gz_node_t *c, int why, uint16_t kind, gz_action_list_t *out);
gz_status_t np_command_result(gz_action_list_t *out, gz_bytes_t cmd, uint16_t status, const char *error);
gz_status_t np_command_result_o(gz_action_list_t *out, gz_bytes_t cmd, uint16_t status, const char *error,
                                const char *params, const char *object);
gz_status_t np_command_result_p(gz_action_list_t *out, gz_bytes_t cmd, uint16_t status, const char *error,
                                const char *params);
int np_conn_find(const gz_node_t *c, const gz_link_t *link);
int np_same_key(const gz_node_id_t *a, const gz_node_id_t *b);
int np_same_link(const gz_link_t *a, const gz_link_t *b);
uint64_t np_mono(gz_node_t *c);
gz_status_t np_set_timer(gz_action_list_t *out, uint32_t id, uint64_t delay);
gz_status_t np_disconnect(gz_action_list_t *out, const gz_link_t *link, uint16_t why);
gz_status_t np_slot_freed(gz_node_t *c, int i, gz_action_list_t *out);
gz_status_t np_save_pair(gz_node_t *c, uint32_t first, const gz_record_t *extra, gz_action_list_t *out);
uint32_t np_next_first(const gz_node_t *c, uint32_t from);

/* lobbyslot.c */
int gz_ls_init(gz_node_t *c, int i);
gz_status_t gz_ls_after(gz_node_t *c, int i, gz_action_list_t *out);
gz_status_t gz_ls_load_opened(gz_node_t *c, const gz_record_t *rec);
gz_status_t gz_ls_load_closed(gz_node_t *c, const gz_record_t *rec);
gz_status_t gz_ls_load_record(gz_node_t *c, const gz_record_t *rec);
gz_status_t gz_ls_command(gz_node_t *c, uint16_t code, gz_bytes_t cmd, gz_action_list_t *out);
int gz_ls_ended_find(const gz_node_t *c, const uint8_t scope[32]);
gz_status_t gz_ls_ended_answer(const gz_node_t *c, int idx, const gz_link_t *link, gz_action_list_t *out);
gz_status_t gz_ls_closing_timer(gz_node_t *c, gz_action_list_t *out);
int gz_ls_closing_count(const gz_node_t *c);
gz_status_t gz_ls_pause_changed(gz_node_t *c, gz_action_list_t *out);
gz_status_t gz_ls_funds_recheck(gz_node_t *c, gz_action_list_t *out);
int gz_ls_cond_decode(const uint8_t *p, size_t n, gz_lobby_conditions_t *c);
size_t gz_ls_cond_encode(const gz_lobby_conditions_t *c, uint8_t *p, size_t cap);
int gz_ls_conditions_blocked(const gz_node_t *c, const gz_lobby_conditions_t *person, unsigned *slots);
gz_status_t gz_ls_conditions_changed(gz_node_t *c, gz_action_list_t *out);
gz_status_t gz_ls_merge_saves(gz_node_t *c, gz_action_list_t *out, size_t from);
uint64_t gz_ls_set_aside(slot_t *s);

/* discovery.c */
gz_status_t gz_dq_command(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out);
int gz_dq_link(const gz_node_t *c, const gz_link_t *link);
gz_status_t gz_dq_peer(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out);
gz_status_t gz_dq_message(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out);
gz_status_t gz_dq_timer(gz_node_t *c, gz_action_list_t *out);

/* view.c */
gz_status_t gz_view_query(gz_node_t *c, gz_action_list_t *out);
gz_status_t gz_view_seen(gz_node_t *c, int k, gz_action_list_t *out);
gz_status_t gz_view_gone(gz_node_t *c, uint8_t kind, const char *id, uint64_t *last, gz_action_list_t *out);
gz_status_t gz_view_status(gz_node_t *c, int force, gz_action_list_t *out);
gz_status_t gz_view_emit(gz_node_t *c, uint8_t kind, const char *id, const uint8_t *fields, size_t n, int gone,
                         uint64_t *last, int force, gz_action_list_t *out);
gz_status_t gz_view_slot(gz_node_t *c, int i, int force, gz_action_list_t *out);
/* A node attention item of its own (kind 7: funding_unwatched, watch_dropped), naming slot s's lobby when s is
 * not NULL; `gone` withdraws it. */
gz_status_t gz_view_attention_item(gz_node_t *c, const char *id, uint8_t code, const slot_t *s, int gone, gz_action_list_t *out);
/* funded_not_live (local-api.md 11.4): an item naming slot s's lobby when s is not NULL, the funding txid (32, the
 * byte order the chain hashes) and why (GZ_FUND_NL_*). */
gz_status_t gz_view_attention_not_live(gz_node_t *c, const char *id, const slot_t *s, const uint8_t txid[32], uint8_t why,
                                       gz_action_list_t *out);
/* funding_reorganised and funding_double_spent (local-api.md 11.4; spec/exit.md C-9): an item naming slot s's lobby
 * when s is not NULL, the funding txid, and for the second the amount lost; `gone` withdraws it. */
gz_status_t gz_view_attention_funding(gz_node_t *c, const char *id, uint8_t code, const slot_t *s, const uint8_t txid[32],
                                      uint64_t lost, int gone, gz_action_list_t *out);
/* host_recovery_unswept (local-api.md 11.4): `sat` in outputs of the factory funded by `txid` that only the host can
 * spend and nothing sweeps yet (recslot.c); 0 withdraws the item. */
gz_status_t gz_view_attention_unswept(gz_node_t *c, const char *id, const uint8_t txid[32], uint64_t sat, gz_action_list_t *out);
/* The live-funding guard's word for factory `scope` (fundslot.c): 1 while its funding is reorganised out or void
 * (spec/exit.md C-9: payments stop), else 0. */
int gz_fd_payments_stopped(const gz_node_t *c, const uint8_t scope[32]);
/* The guard's attention items again at a start (fundslot.c), from its entries read back. */
gz_status_t gz_fd_guard_view(gz_node_t *c, gz_action_list_t *out);
/* What the member holds in factory `scope`'s channels, sat (chanpart.c): the guard's amount lost. */
uint64_t gz_chp_member_held(gz_node_t *c, const uint8_t scope[32]);
/* payment.md PM-4a: 1 when the chain, in this run, holds the funding of a member's channel made since the last restore. */
int gz_chp_opened_since(const gz_node_t *c);
/* b, for the member's exit (exit.md 6.4a; chanpart.c): the member's channels of factory `scope` in any saved state, or,
 * with `op`, the one that spends that output; their number. *sat: the most any commitment that can still reach the chain
 * pays the member (either side's latest, and the host's one before it until it is revoked), with every payment in
 * flight counted as its own, so a bid against the host's commitment never leaves the member less than that commitment
 * does; UINT64_MAX when a record cannot be read, and with `op`, which the end-date walk asks, when it came with a backup
 * and may be an old one. */
int gz_chp_owed(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *op, uint64_t *sat);
/* What stands against a cooperative close of factory `scope` in this member's channels (chanpart.c): in *sat the
 * amount (0: nothing stands against it), and returned, which of the close's lines says it, the gravest last.
 * Read by the close's gate before balances (closeslot.c). */
#define GZ_CHP_CLOSE_BALANCE 0       /* a member balance (or nothing: *sat is 0) */
#define GZ_CHP_CLOSE_IN_FLIGHT 1     /* a payment on either state or an update outstanding: not quiet */
#define GZ_CHP_CLOSE_UNREADABLE 2    /* a saved channel whose record cannot be read */
int gz_chp_close_held(gz_node_t *c, const uint8_t scope[32], uint64_t *sat);
#ifdef GZ_TEST_KINDS
#include "gazpacho/exit_hostrec.h"
/* The host's recovery (recslot.c) reads its channel with the member of the factory key `key` in the factory `scope` whose
 * output is `op`, and stops it: 1 and *out (its commitment's bytes in `tx`; `h` and `sc` are work space), or 0 for none. The stop saves the channel first; one already stopped, or one
 * there is none of, changes nothing. gz_chp_rec_peer: does this member hold a channel of `scope` with the link's host? */
int gz_chp_rec_read(gz_node_t *c, const uint8_t scope[32], const uint8_t key[33], const gz_outpoint_t *op, const uint8_t script[34],
                    gz_chhp_t *h, gz_chhp_scratch_t *sc, gz_xhr_chan_t *out, uint8_t *tx, size_t cap);
gz_status_t gz_chp_rec_stop(gz_node_t *c, const uint8_t scope[32], const uint8_t key[33], const gz_outpoint_t *op,
                            gz_action_list_t *out);
/* The key that member's link has, its contribution key: what its host sends the notice to. 0 for no such channel. */
int gz_chp_rec_link_key(gz_node_t *c, const uint8_t scope[32], const uint8_t key[33], const gz_outpoint_t *op, uint8_t out[33]);
int gz_chp_rec_peer(const gz_node_t *c, const uint8_t scope[32], const gz_link_t *link);
#endif
/* Design 2 (G2), the signing engine's commit0 hook (signing.h; docs/notes/d2-open.md 3.2 R6, SL2-B9 B9-5): has
 * commitment 0 been stored for round r's channels? Member: its own channel, the one its channel_index
 * reservation of r names, opened at it (state 2) and its commitment 0 complete. Host: every member's (by the
 * participant position of its reservation), both commitments 0 complete; each member j whose is not is added
 * to *missing (missing may be NULL). 1 yes, 0 no; no channel part: no. */
int gz_chp_commit0(gz_node_t *c, const gz_sign_round_t *r, gz_pset_t *missing);
/* The host's start, before any channel is set up (d2-open.md OF-6, K-H3): 1 if this journal, and no backup, holds
 * commitment 0 of every member's channel of round r, signed on both sides. */
int gz_chp_commit0_saved(const gz_node_t *c, const gz_sign_round_t *r);
#ifdef GZ_TEST_KINDS
/* The signing engine's `keep` (signing.h; ctx is the node): 1 for the round of a channel this node holds, one round a
 * channel, so at most GZ_NODE_MAX_CHANNELS of the engine's places. The zero-balance gate reads a factory from its
 * round (zbgate.c); pushed out by later rounds, the gate would say no and freeze a member's balance until E. */
int gz_chp_keeps_round(void *ctx, const gz_sign_round_t *r);
_Static_assert(GZ_NODE_MAX_CHANNELS < GZ_SIGN_MAX_ROUNDS, "rounds kept for channels leave places for new ones");
#endif
/* The watch_dropped notice (re-reviews of #137, round 6, ruling 50): `count` lobbies dropped; the newest `n`, each its
 * local id (NULL or empty: none) and host key (NULL: none), the first named as the item's lobby; since `since`. */
gz_status_t gz_view_attention_dropped(gz_node_t *c, const char *id, uint64_t count, const char *const *lobby,
                                      const uint8_t *const *host_key, size_t n, uint64_t since, gz_action_list_t *out);
gz_status_t gz_view_start(gz_node_t *c, gz_action_list_t *out, int *done);
gz_status_t gz_view_object(gz_node_t *c, uint8_t kind, const char *id, const uint8_t *fields, size_t n,
                           uint64_t *last, int force, gz_action_list_t *out);

/* activity.c: after a bracket's merges, one entry per act its saves record, in that act's own save. */
gz_status_t gz_act_bracket(gz_node_t *c, size_t from, gz_action_list_t *out);
gz_status_t gz_act_load(gz_node_t *c, const gz_record_t *rec);
int gz_view_fit18(const gz_lobby_member_t *m, const gz_lobby_conditions_t *cond, uint8_t f[18]);

/* api.c */
gz_status_t gz_api_load(gz_node_t *c, const gz_record_t *rec);
gz_status_t gz_api_loaded(gz_node_t *c);
const char *gz_api_local_id(gz_node_t *c, const uint8_t scope[32]);
int gz_api_held(const gz_node_t *c, const uint8_t scope[32]);
int gz_api_paused(const gz_node_t *c);
gz_status_t gz_api_slot_opened(gz_node_t *c, int i, gz_action_list_t *out);
gz_status_t gz_api_seen_id(gz_node_t *c, const uint8_t scope[32]);
int gz_api_seen_only(gz_node_t *c, const uint8_t scope[32]);
const gz_lobby_conditions_t *gz_api_conditions(const gz_node_t *c);
void gz_api_slot_ended(gz_node_t *c, const uint8_t scope[32]);
gz_status_t gz_api_resume(gz_node_t *c, gz_action_list_t *out);
gz_status_t gz_api_save_pause(gz_node_t *c, gz_action_list_t *out);
gz_status_t gz_api_release(gz_node_t *c, const uint8_t scope[32], gz_action_list_t *out);
int gz_api_req_kept(gz_node_t *c, const char *rid);
gz_status_t gz_api_precheck(gz_node_t *c, uint16_t code, gz_bytes_t cmd, gz_action_list_t *out, int *done);
gz_status_t gz_api_after(gz_node_t *c, gz_bytes_t cmd, size_t from, gz_action_list_t *out);
gz_status_t gz_api_command(gz_node_t *c, uint16_t code, gz_bytes_t cmd, gz_action_list_t *out);
size_t gz_api_loosens(const gz_lobby_conditions_t *from, const gz_lobby_conditions_t *to, uint8_t *l);
gz_status_t gz_ls_left_out_note(gz_node_t *c, int i, gz_action_list_t *out);
#define GZ_LS_CLOSED_STALE 0x0bd2u          /* slot_closed reason: a seat of an older epoch given up at a rejoin (BD2) */
int gz_ls_stale(const gz_node_t *c, int i);
gz_status_t gz_c_slot_bracket(gz_node_t *c, int eng, gz_status_t (*fn)(gz_node_t *, int, gz_action_list_t *),
                              gz_action_list_t *out);
/* signslot.c */
gz_status_t gz_sg_init(gz_node_t *c);
void gz_sg_started(gz_node_t *c);   /* at a start, after the engine resumed */
/* The proposal's funding transaction, copied into the node: 1, or 0 (nothing set) if it is empty or
 * longer than GZ_SIGN_MAX_FUNDING_TX. */
int gz_sg_set_funding(gz_node_t *c, gz_tree_proposal_t *p, const uint8_t *tx, size_t len, const uint8_t txid[32],
                      uint32_t vout);
void gz_ls_wipe32(uint8_t *p);      /* 32 secret bytes, wiped */
/* The engine's key hook (signing.h `keys`), for the node's tests too. */
int gz_sg_keys(void *ctx, const uint8_t scope[32], const uint8_t *terms_digest, secp256k1_keypair *f, secp256k1_keypair *kc);
int gz_sg_may_ack(void *ctx, const gz_sign_round_t *r, uint32_t *ack_tip, uint8_t *depth);   /* 1 ack, 0 no, -1 not yet */
int gz_sg_may_take(void *ctx, const gz_sign_round_t *r);   /* the watch budget at the proposal: 1 take, 0 refuse (129) */
/* GZ_SIGN_OUT_THIS if the member's round in lobby `scope` has partial signatures out and is not resolved,
 * GZ_SIGN_OUT_UNKNOWN for such a round whose lobby is not known, else GZ_SIGN_OUT_NONE (the signing
 * engine's fact, gz_sign_partials_out): the person's leave is then refused, Slice 1 blocker C1. The pause
 * (local-api.md 11.3, PR 55) and a conditions change (PR 77) must ask the same. */
int gz_ls_partials_out(const gz_node_t *c, const uint8_t scope[32]);
/* The idle lock's holds (local-api.md 4.10 IL-4): H1 and H2 (lobbyslot.c),
 * H3 (a) (chanpart.c), into `h` (gazpacho/idle_lock.h). */
void gz_ls_il_holds(const gz_node_t *c, gz_il_holds_t *h);
void gz_chp_il_holds(const gz_node_t *c, gz_il_holds_t *h);
/* node_read.h's duties: channel slot `ch`'s factory (1 with `scope` filled, 0 when the slot holds no channel),
 * and how many breaches its table names (a member's; 0 otherwise). */
int gz_chp_slot_scope(const gz_node_t *c, uint32_t ch, uint8_t scope[32]);
uint32_t gz_chp_slot_breaches(const gz_node_t *c, uint32_t ch);
/* The watch duty of channel slot `ch` by the exit core's own rule (gz_xd_duty, exit_drain.h), from the member's
 * records and the newest agreed report of what spent the channel output:
 *   GZ_CHP_XD_NONE   no member's channel in the slot;
 *   GZ_CHP_XD_OPEN   its output is not reported spent: gz_xd_duty is not asked (the output may never reach the
 *                    chain; the factory's own records say what is watched);
 *   GZ_CHP_XD_DUTY   spent, and gz_xd_duty holds a duty (or refused its input): a spend not buried, a revoked
 *                    commitment, a spend not explained, a spend recorded and not yet reported this run;
 *   GZ_CHP_XD_ENDED  spent, and gz_xd_duty says every duty has ended. */
#define GZ_CHP_XD_NONE 0
#define GZ_CHP_XD_OPEN 1
#define GZ_CHP_XD_DUTY 2
#define GZ_CHP_XD_ENDED 3
int gz_chp_slot_xd(const gz_node_t *c, uint32_t ch);
/* An item of `kind` appended (zeroed), NULL when full (the lock still
 * holds: n_items > 0). */
gz_il_item_t *gz_il_add(gz_il_holds_t *h, uint8_t kind);
int gz_chp_il_claims_rec(const gz_node_t *c, const gz_record_t *rec, gz_il_holds_t *h);
/* H3 (b): the member's exits started and not ended (fail closed). */
void gz_xs_il_holds(const gz_node_t *c, gz_il_holds_t *h);
void gz_chp_il_freeze(gz_node_t *c, int on);
uint32_t gz_chp_il_unreleased(const gz_node_t *c);
int gz_ls_key_sign(const gz_node_t *c, int host, uint32_t epoch, uint32_t index, const uint8_t msg[32], uint8_t sig[64]);
const gz_engine_ops_t *gz_sg_ops(void);
/* A saved proposal's solo tree and its payouts, for the member's exit (chanterms.c): 1, into *t and c->sg_d2->ps; 0, it
 * is one this build does not load (GZ_CT_SOLO) or not what its records say; NOT_SOLO, another tree; TERMS, its fee rate,
 * fixed levels or funding amount is not the frozen terms' (gz_ct_solo_terms): nothing of it is held or planned. */
#define GZ_CT_HELD_NOT_SOLO (-1)
#define GZ_CT_HELD_TERMS (-2)
int gz_ct_solo_held(gz_node_t *c, const gz_terms_outer_t *o, const gz_tree_proposal_t *p, gz_tree_t *t);
/* The tree a proposal names, from the lobby's terms (signslot.c): 1, or 0. */
int gz_sg_tree(gz_node_t *c, const gz_terms_outer_t *o, const gz_tree_proposal_t *p, gz_tree_t *t);
/* B9-2 (docs/notes/d2-open.md 3.2, zbgate.c reads a design-2 round; safety-rule.md 12): a member's held
 * design-2 round r read for the zero-balance gate: its proposal read again, the rules' inputs from its lobby's
 * terms, the held set c->sg_d2->held over every item (the tree's, then the payouts', G1) with the member's
 * own payout script, and the tree's size by the rules into *n_nodes. 1, or 0 when any of it cannot be had
 * (no lobby, no terms, no script, a proposal not design 2): the gate then answers UNKNOWN, with the reason in *why
 * (GZ_ZBW_*: NOT_HELD no lobby, terms or script; RECORDS a saved proposal that cannot be read, or whose records name
 * no tree or not this round's; REBUILD the rules give no tree for it; COUNT no payout held; TERMS and OWN_KEY, the
 * solo tree's). On 1 *why is NOT_HELD still: the gate's own checks say the rest.
 * P4 (safety-rule.md 3a): which tree comes from the saved proposal's records alone (gz_tree_saved_form): a
 * leaf-pair tree answers GZ_SG_HELD_PAIR as before; a proposal with record 54 answers GZ_SG_HELD_SOLO only when
 * its records are the solo tree's (gz_tree_solo_records), the lobby's frozen terms give its parameters
 * (gz_tree_params_solo) and the proposal's rate, fixed levels and funding amount are those, its end height and
 * participants are the round's and the key at the member's seat is its own; the held set's inputs then name the
 * solo tree. `seat` is the member asked about: at a member its own seat in the round and no other; at a host (a solo
 * tree alone, gz_c_zb_credit_host) the member whose channel it is, whose script is then record 64's. No round of a solo tree can be held yet (the member's check refuses record 54, RULE:SOLO_NOT_YET), so this is reached by tests only. */
#define GZ_SG_HELD_PAIR 1
#define GZ_SG_HELD_SOLO 2
int gz_sg_d2_held(gz_node_t *c, const gz_sign_round_t *r, uint32_t seat, size_t *n_nodes, gz_zb_why_t *why);
gz_status_t gz_sg_after(gz_node_t *c, gz_action_list_t *out);
gz_status_t gz_sg_drain(gz_node_t *c, gz_action_list_t *out);
void gz_sg_keyed_add(gz_node_t *c, const slot_t *s);
void gz_sg_signing(slot_t *s, gz_lobby_signing_t *sg);
/* The funding engine (fundslot.c). */
gz_status_t gz_fd_init(gz_node_t *c);
const gz_engine_ops_t *gz_fd_ops(void);
gz_status_t gz_fd_plan(gz_node_t *c, const gz_fund_plan_in_t *in, gz_action_list_t *out, gz_fund_plan_out_t *res);
int gz_fd_h1(gz_node_t *c, const gz_sign_outcome_t *o);
gz_status_t gz_fd_apply(gz_node_t *c, const uint8_t scope[32], gz_action_list_t *out);
gz_status_t gz_fd_host_drop(gz_node_t *c, const uint8_t scope[32], gz_action_list_t *out);
/* The proposal a round saved, decoded into c->fd_prop: 1 and *p, or 0. */
int gz_fd_proposal(gz_node_t *c, const gz_sign_round_t *r, const gz_tree_proposal_t **p);
gz_status_t gz_fd_member_acked(gz_node_t *c, const gz_sign_outcome_t *o, gz_action_list_t *out);
void gz_fd_acked_arm(gz_node_t *c);
/* The guard's word on one funding output: none held, buried now, buried when last heard of and not asked again since
 * the start, or stopped (reorganised, void, unguarded). */
enum { GZ_FD_W_NONE = 0, GZ_FD_W_LIVE = 1, GZ_FD_W_UNSURE = 2, GZ_FD_W_STOPPED = 3 };
int gz_fd_funding_word(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *op);
int gz_fd_payments_unsure(const gz_node_t *c, const uint8_t scope[32]);   /* a Live guard not yet answered this start */
int gz_fd_funding_void(const gz_node_t *c, const uint8_t scope[32]);      /* the factory's funding is VOID */
int gz_xs_void_pending(const gz_node_t *c, const uint8_t scope[32]);      /* an exit engine of the scope not ended */
/* 1 if lobby `scope` has a creation in progress the funding engine's table does not show: never dropped for room. */
int gz_fd_scope_busy(void *ctx, const uint8_t scope[32]);
int gz_fd_host_funding(const gz_node_t *c, const uint8_t scope[32], const uint8_t txid[32]);
#ifdef GZ_TEST_KINDS
/* 1 if `op` is the lobby's funding planned now and no funding of the lobby was ever signed or sent, all of it shown. */
int gz_fd_host_never_sent(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *op);
/* 1 if every attempt of the lobby is over and none was ever saved as signed, all of it shown. */
int gz_fd_host_over(const gz_node_t *c, const uint8_t scope[32]);
#endif
/* 1 if the signing engine still holds a round or an exposure entry of lobby `scope`: its drop stays in the cache. */
int gz_fd_drop_needed(void *ctx, const uint8_t scope[32]);
/* After a signing or funding call: the signing engine archives the Abandoned attempts of each lobby the call dropped
 * under the watch budget, saved in the drop's batch (safety-rule.md C7 "Watch budget"). */
gz_status_t gz_fd_archive_dropped(gz_node_t *c, gz_action_list_t *out);
/* A watch_dropped record read at a start (lobbyslot.c): its host key and time, for the notice raised again. */
void gz_fd_note_watch_dropped(gz_node_t *c, const uint8_t scope[32], const gz_record_t *rec);
/* At the end of every start: the watch_dropped notice of every lobby dropped, raised again (view.c). */
gz_status_t gz_fd_dropped_view(gz_node_t *c, gz_action_list_t *out);
int gz_sg_own_depth(const gz_node_t *c, const gz_sign_round_t *r, uint8_t *depth);
/* chanterms.c (SL2-B9 B9c), from the round the node holds. The round of reservation x, in any state not ended (as
 * the tree hold at a start takes it), or NULL. */
const gz_sign_round_t *gz_ct_round(const gz_node_t *c, const chp_idx_t *x);
/* The txid of member m's leaf (participant m, from 1) in round r's tree, rebuilt as gz_ct_from_round does: 1, or 0. */
int gz_ct_leaf_id(gz_node_t *c, const gz_sign_round_t *r, uint32_t m, uint8_t id[32]);
typedef struct {
    const uint8_t *leaf, *kick;     /* the member's leaf transaction and the one it spends, in the node's scratch */
    size_t leaf_len, kick_len;
    gz_outpoint_t funding;
    uint8_t payout[34];             /* the member's payout script, record 64 of the signed proposal (P-3) */
} gz_ct_leaf_t;
/* The terms of x's channel into *out, whose constants the caller set: GZ_CT_OK; GZ_CT_NOT_HELD when the node does
 * not hold the round or its lobby (nothing to compare with); GZ_CT_WRONG when it does and they give this channel no
 * terms. *why names the reason of the last two. */
enum { GZ_CT_OK = 0, GZ_CT_NOT_HELD, GZ_CT_WRONG };
int gz_ct_from_round(gz_node_t *c, const chp_idx_t *x, gz_ct_t *out, gz_ct_leaf_t *lf, const char **why);
/* The host's fee for a payment over a channel of round r's factory (terms.md 4.6, types 66 and 68; 0 where the terms
 * name none): from the current terms whose digest the round's signers froze, and from no other. 1; or 0 when this side
 * no longer has those very bytes, and then nobody can say what the fee is. Test builds only: a release takes none. */
#ifdef GZ_TEST_KINDS
int gz_ct_fee(const gz_node_t *c, const gz_sign_round_t *r, uint32_t *base_msat, uint32_t *ppm);
#endif
/* d2-open.md 8: at a design-2 round's ack, 1 only if the member's reservation of the round holds this depth. */
int gz_ct_ack_depth(const gz_node_t *c, const gz_sign_round_t *r, uint8_t depth);
const gz_sign_round_t *gz_fd_round(const gz_node_t *c, const uint8_t *round_id, const uint8_t scope[32]);
/* The member's round whose funding is this outpoint, in this scope (a funding report's round). */
const gz_sign_round_t *gz_fd_round_of_funding(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *op);
const uint8_t *gz_fd_exposed_of_funding(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *op);
/* The member's round a funding report resolves (fd_report's choice): 1 and its identifier, or 0. */
int gz_fd_report_round(const gz_node_t *c, const gz_fund_report_t *rep, uint8_t id[32]);
size_t np_guard_for_round(gz_node_t *c, uint8_t *buf);
/* B9b: the guard record for the batch of a payout_index record (journal.md 8.3): `index` handed out, a new
 * counter. `buf` holds NP_GUARD_MAX bytes. */
size_t np_guard_for_payout(gz_node_t *c, uint32_t index, uint8_t *buf);
/* B9b: payout_high raised to `high`, and the payout floor to one past it. */
void np_payout_high_raise(gz_node_t *c, uint32_t high);
/* The zero-balance gate (zbgate.c; safety-rule.md 12): put every change to what this member is owed in factory
 * `funding` of lobby `scope` (owed_held now, owed_new after) to it first, and make the change only on GZ_ZB_OK.
 * The profile is derived again from the held round's bytes on each call (to *profile when not NULL); a round
 * not held gives UNKNOWN, refused. */
gz_zb_t gz_c_zb_credit(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, uint64_t owed_held,
                       uint64_t owed_new, gz_tree_profile_t *profile);
/* The same answer, and why nothing may be credited (*why, when not NULL; GZ_ZBW_OK when a credit may be made).
 * P4 (safety-rule.md 3a): a solo tree's factory is credited only when the member holds, fully signed and
 * verified again on this call, every tree transaction of its path, the distribution, every tree payout of its
 * path and its channel payout, for the attempt whose round is Live; *profile is SOLO when all but Live hold. */
gz_zb_t gz_c_zb_credit_why(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, uint64_t owed_held,
                           uint64_t owed_new, gz_tree_profile_t *profile, gz_zb_reason_t *why);
#ifdef GZ_TEST_KINDS
/* The host's own answer for the member at `seat` of its solo-tree factory (zbgate.c; D-payon-2). `live`: this host's
 * chain view found that funding buried. Never asked by a release build, whose host credits no member. */
gz_zb_t gz_c_zb_credit_host(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, uint32_t seat,
                            int live, uint64_t owed_held, uint64_t owed_new, gz_tree_profile_t *profile,
                            gz_zb_reason_t *why);
#endif

/* ---- the cooperative close (closeslot.c; spec/close.md) ------------------------ */

/* close_basis (journal.md 9.1, the node's own): what a party holds of a Live factory for its close, saved
 * when the factory goes Live (a member, from its lobby and round) or at the check before funding (the host,
 * beside exit_hold): 0 the scope, 2 the role (u8: 0 member, 1 host), 4 the funding outpoint (txid, u32 vout),
 * 6 its amount (u64), 8 its script (34), 10 the participants (130 bytes each: factory key, contribution key,
 * the binding; host first), 12 this party's index (u32; the host 0), 14 E (u32), 16 the terms' version (u32),
 * 18 their frozen digest (32), 20 the chain (32), 22 the close's rate floor and ceiling (u64 each, sat/kvB);
 * a member's: 24 the host's key (33) with its own contribution key's epoch (u32), 26 the host's address, 28 that
 * key's index (u32). */
#define GZ_CL_REC_BASIS 0x0007002au
#define CL_BASES (2u * GZ_NODE_EXIT_PLANS)   /* factories whose basis is held */
#define CL_ANSWER_MAX 192u                   /* a close_answer's records with 240 */
typedef struct {
    int used, host;
    uint8_t scope[32];
    gz_outpoint_t funding;
    uint64_t amount;
    uint8_t script[34];
    uint32_t n_parts;
    gz_tree_participant_t parts[GZ_SIGN_MAX_PARTICIPANTS];
    uint32_t me;
    uint32_t end_height, terms_version;
    uint8_t terms_digest[32], chain[32];
    uint64_t rate_floor, rate_ceiling;
    gz_node_id_t host_key;          /* member */
    uint32_t key_epoch, key_index;  /* member: its contribution key */
    uint8_t addr[GZ_LOBBY_MAX_ADDRESS];
    uint8_t addr_len;
    uint8_t approval;               /* member: close_approval's value (GZ_CA_*) */
    uint64_t approval_ms;
    uint8_t pinned;                 /* a close record of the factory is in the journal (approval, plan, status): the
                                     * basis is never given up for another while its close has not ended (H1) */
    uint8_t spent;                  /* memory only: the funding output's spend, by anything, is buried: the factory
                                     * has ended for the close (revcl2a M1) */
} cl_basis_t;
/* Fill a member's basis from its open lobby and the round whose funding went Live (signslot.c): 1, or 0. */
int gz_sg_close_basis_member(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, cl_basis_t *b);
/* Fill the host's basis from its round at the check before funding (signslot.c): 1, or 0. */
int gz_sg_close_basis_host(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r, cl_basis_t *b);
/* A call into the signing engine from the close (closeslot.c), as a lobby's: 0 begin (arg a gz_sign_begin_t),
 * 1 cancel the scope's rounds, 2 resolve round `id` with `outcome` (GZ_SIGN_END_*). */
gz_status_t gz_sg_close_enter(gz_node_t *c, int what, const void *arg, const uint8_t *scope, const uint8_t *id,
                              uint8_t outcome, gz_action_list_t *out);
/* The signing engine's builder and may_sign for purpose 4 (closeslot.c). */
uint16_t gz_cl_build(gz_node_t *c, const gz_sign_build_in_t *in, gz_sign_def_t *out);
uint16_t gz_cl_may_sign(void *ctx, const gz_sign_round_t *r);
/* A purpose-4 outcome of the signing engine (in its call); what it appends is the exit area's. */
gz_status_t gz_cl_outcome(gz_node_t *c, const gz_sign_outcome_t *o, const gz_sign_round_t *r, gz_action_list_t *out);
gz_status_t gz_cl_init(gz_node_t *c);
int gz_cl_on(const gz_node_t *c);
/* Records of the close (close_basis, close_plan, close_status in the exit area; close_approval in the API's). */
int gz_cl_owns(uint32_t type);
gz_status_t gz_cl_load(gz_node_t *c, const gz_record_t *rec);
/* In the exit area's bracket: the start (watches, broadcasts, links), a chain event, a message, a command. */
gz_status_t gz_cl_start(gz_node_t *c, gz_action_list_t *out);
gz_status_t gz_cl_chain(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out);
gz_status_t gz_cl_message(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out);
gz_status_t gz_cl_command(gz_node_t *c, uint16_t code, gz_bytes_t cmd, gz_action_list_t *out);
/* At Live (a member, xs_mark_live) and at the check before funding (the host, gz_xs_check): the basis saved. */
gz_status_t gz_cl_basis_save(gz_node_t *c, const cl_basis_t *b, gz_action_list_t *out);
/* A round or close message for `scope` the close is waiting for: routed to the signing engine (route.c). */
int gz_cl_scope_active(const gz_node_t *c, const uint8_t scope[32]);
/* The host: `key` is a member of a close in progress (its connection kept as seated, route.c). */
int gz_cl_key_held(const gz_node_t *c, const gz_node_id_t *key);
/* exitslot.c, for the close: the factory's exit engine (either role) ended with ended_how 6, joining the batch
 * at save_at; the host's destination for `scope` (saved, or taken and saved now: 1 and *index, or 0); the
 * host's recovery state (1 started or ended). */
gz_status_t gz_xs_end_closed(gz_node_t *c, const uint8_t scope[32], gz_action_list_t *out, size_t save_at);
/* The live-funding guard found factory `scope`'s funding void (spec/exit.md C-9): its exit engine ends void_funding
 * (gz_xe_end_void), a line either way. Called nested (fundslot.c), ENG_EXIT busy. */
gz_status_t gz_xs_end_void(gz_node_t *c, const uint8_t scope[32], gz_action_list_t *out);
int gz_xs_host_dest(gz_node_t *c, const uint8_t scope[32], gz_action_list_t *out, uint32_t *index, gz_status_t *st);
int gz_xs_recovering(gz_node_t *c, const uint8_t scope[32]);
/* The close's other hooks (closeslot.c): its outcomes held while it calls the signing engine; its timer; a
 * funding spend by one of its own closes (not the exit engines' to judge); the member's keys of a factory whose
 * lobby has gone; the screen's state. */
int gz_cl_outcome_ours(gz_node_t *c, const gz_sign_outcome_t *o);
cl_basis_t *gz_cl_work(gz_node_t *c);   /* a basis being made (only with gz_cl_on) */
gz_status_t gz_cl_drain(gz_node_t *c, gz_action_list_t *out);
void gz_cl_in_call(gz_node_t *c, int on);
gz_status_t gz_cl_timer(gz_node_t *c, gz_action_list_t *out);
int gz_cl_spend_is_close(const gz_node_t *c, const gz_event_t *ev);
int gz_cl_scope_keys(const gz_node_t *c, const uint8_t scope[32], int *host, uint32_t *epoch, uint32_t *index);
/* The host's design-2 recovery (recslot.c; test builds, node_rec.h): a release node refuses its memory and its records. */
#define GZ_REC_TIMER 2u                   /* its one timer, in the exit area (the close's is 1) */
int gz_rec_owns(uint32_t type);
gz_status_t gz_rec_init(gz_node_t *c);
gz_status_t gz_rec_load(gz_node_t *c, const gz_record_t *rec);
/* The check before funding of a solo tree (gz_xs_check's answer): NULL, the recovery's plan of round r, made from its
 * proposal p and its final signatures, is appended to out as one save; else the refusal's name. In a release: refused. */
const char *gz_rec_check(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r, const gz_tree_proposal_t *p,
                         gz_action_list_t *out, gz_status_t *st);
/* exitslot.c: 1 if round r's own saved proposal names a solo tree; p (may be NULL): that proposal. */
int gz_xs_solo_round(gz_node_t *c, const gz_sign_round_t *r, const gz_tree_proposal_t **p);
#ifdef GZ_TEST_KINDS
int gz_rec_waits(const char *why);       /* gz_rec_check's other answer: the chain view has not answered yet; asked again */
int gz_rec_wait_resume(gz_node_t *c, const uint8_t scope[32], const uint8_t check[32], uint32_t attempt);
int gz_rec_planned(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding);
gz_status_t gz_rec_after(gz_node_t *c, gz_action_list_t *out);
gz_status_t gz_sg_outcome(gz_node_t *c, const gz_sign_outcome_t *o, gz_action_list_t *out);   /* signslot.c: the engine's outcome, again */
int gz_rec_on(const gz_node_t *c);
gz_status_t gz_rec_start(gz_node_t *c, gz_action_list_t *out);
gz_status_t gz_rec_chain(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out);
gz_status_t gz_rec_timer(gz_node_t *c, gz_action_list_t *out);
gz_status_t gz_rec_peer(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out);
gz_status_t gz_rec_message(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out);
gz_status_t gz_rec_command(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out);
#else
#define gz_rec_on(c) 0
#define gz_rec_waits(why) 0
#define gz_rec_wait_resume(c, scope, check, attempt) 0
#define gz_rec_planned(c, scope, funding) 0
#define gz_rec_after(c, out) GZ_OK
#endif
/* A member holds a signed close of the factory, not yet buried or Dead (close.md 8, A-L5): 1, or 0. */
int gz_cl_holds_open(const gz_node_t *c, const uint8_t scope[32]);

#ifdef GZ_TEST_KINDS
gz_status_t gz_ss_load(gz_node_t *c, const gz_record_t *rec);
gz_status_t gz_ss_timer(gz_node_t *c, gz_action_list_t *out);
gz_status_t gz_ss_resume(gz_node_t *c, gz_action_list_t *out, int *more);
#endif

/* The worst list one event fills: the node part's worst step, both test
 * engines (a peer event reaches both), every slot's engine (a message reaches
 * one slot's lobby, R3, a listing at most NP_MAX_LISTED, but a chain report
 * reaches every engine in a watch's set, which can be all the slots), the
 * composite's cancels of a freed slot's timers, and the record array of a
 * bracket's merge. */
#define LIST_ACTIONS_NEEDED (NP_MAX_STEP_ACTIONS + GZ_NODE_N_TEST * TE_MAX_STEP_ACTIONS + \
                             GZ_NODE_MAX_SLOTS * TS_MAX_STEP_ACTIONS + SLOT_MAX_TIMERS + LS_MAX_STEP_ACTIONS + \
                             GZ_NODE_MAX_SLOTS * 4 + SG_MAX_STEP_ACTIONS + \
                             GZ_NODE_FD_STEP_ACTIONS + GZ_NODE_FD_ARCH + XS_ENGINE_STEP_ACTIONS + CHP_PART_STEP_ACTIONS)
/* With the signing engine's worst step: an event reaches it and at most one
 * lobby (a message, a tick, an outcome; or a lobby's start and its begin). */
#define LIST_BYTES_NEEDED (NP_MAX_STEP_BYTES + GZ_NODE_N_TEST * TE_MAX_STEP_BYTES + \
                           GZ_NODE_MAX_SLOTS * TS_MAX_STEP_BYTES + GZ_ACTION_MERGE_BYTES(GZ_NODE_LIST_ACTIONS) + \
                           LS_MAX_STEP_BYTES + GZ_NODE_MAX_SLOTS * 8192u + SG_MAX_STEP_BYTES + \
                           GZ_NODE_FD_STEP_BYTES + GZ_NODE_FD_ARCH * (GZ_SIGN_REC_ARCHIVED_MAX + 64u) + \
                           GZ_ACTION_MERGE_BYTES(GZ_NODE_LIST_ACTIONS) + XS_ENGINE_STEP_BYTES + CHP_PART_STEP_BYTES)
/* The room the node's list keeps free beyond its worst event, asked for by ctest node_sizing (in hundredths
 * of GZ_NODE_LIST_BYTES): a piece that adds to a worst step sees there how much is left before it must raise
 * the constant. */
#define LIST_BYTES_HEADROOM_PCT 5u

#endif

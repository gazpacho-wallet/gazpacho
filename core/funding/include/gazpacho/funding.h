/* The funding engine (docs/notes/composite-node.md 9, 12.1, 14; step P4.5).
 * Journal area 0x0003. One instance per node, node-wide, both roles.
 *
 * HOST. It makes the funding plan of every attempt through the wallet port
 * (14.1), runs H1 before the lobby saves Funding (14.2), signs and
 * broadcasts in AUTO, waits for the person in CONFIRM (12.1), watches the
 * funding to its burial, and abandons a funding not buried by the host's
 * funding deadline with the spend-back at the smallest fee that replaces it
 * (14.3; H16's one exception). It is the only engine that broadcasts.
 *
 * MEMBER. From the ack (the round's Complete outcome) it watches the funding
 * txid to the burial depth and the funding's first inputs, and decides C11
 * (live, abandoned, late live) and C4(d) (dead) from chain facts alone
 * (core/tree's gz_tree_c11 and gz_tree_c4d_dead). `factory_funded` is never
 * acted on.
 *
 * WHAT IT TELLS THE OTHERS. Chain-driven ends come out through one hook,
 * `report`, called from inside the engine's own step after its own save and
 * before its own outward actions, so the composite can bracket the other
 * engines' records with it (composite-node.md 7.4, brackets Live and Dead or
 * abandoned). The hook never re-enters the funding engine.
 *
 * THE ENGINE RULE. Nothing a peer, the chain, the wallet port or a user can
 * do is an error: wallet failures are outcomes (cancel reason 3) with an
 * attention notice, refused commands are command results. An error means a
 * bug or a corrupt journal.
 *
 * Pure core: strict C11, freestanding, no allocation, no I/O, no writable
 * data of its own; the state is the caller's gz_fund_t. */
#ifndef GAZPACHO_FUNDING_H
#define GAZPACHO_FUNDING_H

#include "gazpacho/command.h"
#include "gazpacho/envelope.h"
#include "gazpacho/node.h"
#include "gazpacho/tree.h"

/* ---- limits ------------------------------------------------------------ */

/* The funding transaction without witnesses: what round_propose record 18
 * carries and what the signing engine holds (GZ_SIGN_MAX_FUNDING_TX). A plan
 * the wallet returns larger than this is refused (outcome Failed, reason 3),
 * so the host's own proposal is never refused for its size
 * (notes/p4-3-signing-changes.md, item 13). */
#define GZ_FUND_MAX_TX       8192u
/* Inputs: 197 key-path inputs (41 bytes each without witnesses) and two
 * P2TR outputs fill 8,177 bytes. */
#define GZ_FUND_MAX_INPUTS   197u
/* The signed funding: 8,192 bytes, the segwit marker and every input's
 * witness (a count, a length and a 65-byte signature at most). */
#define GZ_FUND_MAX_SIGNED   (GZ_FUND_MAX_TX + 2u + 67u * GZ_FUND_MAX_INPUTS)
/* The spend-back: one input, one output. */
#define GZ_FUND_MAX_SPEND_BACK 512u
/* Room for a spent output's script (the longest witness program, 42 bytes).
 * plan_ok takes only key-path P2TR, OP_1 <32>, 34 bytes (review of PR 80, L-1). */
#define GZ_FUND_MAX_SCRIPT   42u
/* The change's dust floor: a funding's change, a P2TR output, is at least
 * this, or the wallet takes another coin (wallet/tx's P2TR_DUST, which a
 * build-time check keeps equal). */
#define GZ_FUND_CHANGE_DUST  330u
#if defined(__GNUC__) || defined(__clang__)
#define GZ_FUND_MUST_CHECK __attribute__((warn_unused_result))
#else
#define GZ_FUND_MUST_CHECK
#endif

/* Factories followed at once (plans, signed fundings, acked creations). */
#define GZ_FUND_MAX_FACTORIES 16u
/* Ended factories remembered for the slot end conditions (2.4). */
#define GZ_FUND_MAX_ENDED    64u
/* Inputs of the funding a member watches for C4(d): the first ones. The
 * host's spend-back and H11's reused input are always input 0 when it can
 * pay, so a member sees both; a funding input past these spent elsewhere
 * leaves the creation Abandoned rather than Dead, which blocks nothing (C10). */
#define GZ_FUND_WATCH_INPUTS 2u
/* Exposures a member follows for C4(d) without an ack (gz_fund_member_exposed):
 * attempts it released partial signatures for that never reached Complete. Past
 * these, an exposure is not followed: it stays Abandoned, which blocks nothing
 * (C10); the node counts those waiting. */
#define GZ_FUND_MAX_EXPOSED   8u
/* Exposures dropped after a buried spend (reported Dead, or spent by their own
 * funding), remembered so that the node does not give them again (memory only,
 * the newest kept; review of #128, M1). Past this many, the oldest is forgotten:
 * given again it is followed again, and dropped and settled again once its spend
 * is reported (the watch is new, so the chain view answers it). That costs it a
 * place for a while, never the others their turn: the node's scan starts after
 * the exposure it gave last (fundslot.c). */
#define GZ_FUND_MAX_SETTLED   64u
/* The lobbies a member dropped under the watch budget (safety-rule.md C7), by lobby: a cache of the journal's
 * funding_status "dropped" records, which are the record of truth, rebuilt from them at every start (re-reviews of #137,
 * round 6, ruling 49). Sized to the lobbies a wallet follows at once (24) and a margin. A full cache never stops a drop:
 * the entry let go is the oldest whose lobby the node no longer needs (nothing of it left in the signing engine to
 * follow or alert on: gz_fund_member_set_drop_needed), else the oldest, counted (drops_lost). A dropped lobby's
 * Abandoned attempts are not followed again and its alerts stay ended. */
#define GZ_FUND_MAX_DROPS    32u
typedef struct {
    uint8_t scope[32];
    uint64_t seq;                      /* newer drops higher */
} gz_fund_drop_t;
/* A question the node answers about a lobby, by its scope: 1 or 0. */
typedef int (*gz_fund_busy_fn)(void *ctx, const uint8_t scope[32]);
/* What the node adds to the engine's own step in its pass after a start (re-reviews of #137, round 6, B-N3): a factory
 * given (its first status, its funding watch and input watches, the exposure it replaces let go: its input watches),
 * and a lobby dropped whole (each factory's status and its funding and input watches given up). */
#define GZ_FUND_GIVE_ACTIONS (2u + 2u * GZ_FUND_WATCH_INPUTS)
#define GZ_FUND_DROP_LOBBY_ACTIONS (GZ_FUND_MAX_FACTORIES * (2u + GZ_FUND_WATCH_INPUTS))
/* THE WATCH BUDGET (composite-node.md 7.2, task T-P45-1): distinct watches
 * the engine holds at once. A host factory holds 2 (the funding txid and its
 * input 0, which also shows the spend-back), a member factory at most
 * 1 + GZ_FUND_WATCH_INPUTS, a followed exposure at most GZ_FUND_WATCH_INPUTS.
 * The engine keeps its own count and gives back a watch it no longer needs
 * with an UNWATCH action (action.h). */
#define GZ_FUND_FACTORY_WATCHES (GZ_FUND_MAX_FACTORIES * (1u + GZ_FUND_WATCH_INPUTS))   /* every factory's */
/* THE LIVE-FUNDING GUARD (spec/exit.md C-8 and C-9; register row 232): a factory that went Live (or live late)
 * is not forgotten at once. Its funding txid and its watched inputs stay watched, each at the factory's burial
 * depth, so that a reorganisation is told however deep it reaches (docs/notes/chain-port.md, "Burial"):
 *   - the funding below its burial again (reorganised out, or into a block that leaves it short of B):
 *     REORGANISED, payments stop (not live, C11), the person told (funding_reorganised);
 *   - buried again: LIVE again, payments resume, the notice gone (C-9 step 1, "if the funding returns");
 *   - a watched input spent by another transaction buried at B while the funding is unconfirmed: VOID
 *     (C-9 step 2: ended_how void_funding, funding_double_spent, the amount lost recorded). Terminal;
 *   - the funding GZ_FUND_GUARD_FINAL blocks deep: no longer guarded (FINAL), its watches given back.
 * One entry per Live factory, at most GZ_FUND_MAX_GUARDED at once (as many as the factories the engine follows
 * and the exit area's plans). Saved as funding_guard (GZ_FUND_REC_GUARD); its chain facts are memory only and
 * come back through its watches after a start, before which nothing is decided. */
#define GZ_FUND_MAX_GUARDED  16u
/* Confirmations past which a funding is taken as final (no longer guarded): coinbase maturity, the depth past
 * which Bitcoin itself treats a block as settled. A deeper reorganisation is outside the threat model (B-27). */
#define GZ_FUND_GUARD_FINAL  100u
/* The factories the guard stopped for good and no longer watches: VOID (its entry's place freed) and UNGUARDED
 * (Live when every entry was stopped). Their payments stay stopped (fail closed); saved as funding_guard. */
#define GZ_FUND_MAX_STOPPED  32u
#define GZ_FUND_GUARD_WATCHES (GZ_FUND_MAX_GUARDED * (1u + GZ_FUND_WATCH_INPUTS))
#define GZ_FUND_MAX_WATCHES  (GZ_FUND_FACTORY_WATCHES + GZ_FUND_MAX_EXPOSED * GZ_FUND_WATCH_INPUTS + GZ_FUND_GUARD_WATCHES)
_Static_assert(GZ_FUND_MAX_WATCHES <= GZ_NODE_FUNDING_WATCHES, "the funding engine's watches fit its budget in the registry (T-P45-1)");

/* Its one timer (7.1): the tick, low 32 bits of the id. */
#define GZ_FUND_TIMER_TICK   0x46540001u
#define GZ_FUND_MAX_TIMERS   1u

/* Its worst step (8.3): a save, a broadcast, its watches, a notice, the
 * tick; the save holds at most a status with the funding transaction, or
 * the signed funding and its status. */
#define GZ_FUND_MAX_STEP_ACTIONS 12u
#define GZ_FUND_MAX_STEP_BYTES   (2u * GZ_FUND_MAX_SIGNED + 16u * 1024u)

/* ---- records (journal.md 9, Funding area) ------------------------------ */

#define GZ_FUND_REC_PLAN    0x00030002u   /* funding_plan, host */
#define GZ_FUND_REC_SIGNED  0x00030004u   /* funding_signed, host */
#define GZ_FUND_REC_STATUS  0x00030006u   /* funding_status, both */
/* tree_profile (journal.md 9; safety-rule.md 12; DESIGN-2-BUILD.md 4.1 piece
 * C4), member: the profile the zero-balance gate derived from the held set,
 * saved in the batch that makes the factory live. Fields: 2 scope, 4 the
 * funding outpoint (36), 6 the profile (u8: 1 INTERIM, 2 design 2), 8 the
 * builder pin (the import's commit, 20 bytes), 10 the builder's version
 * (u32), 12 the tip (u32). One per live factory, never replaced. */
#define GZ_FUND_REC_PROFILE 0x00030008u
#define GZ_FUND_BUILDER_VERSION 1u         /* INTERIM's, and design 2's before spare rule 1 (core/tree/payout.c) */
/* Whether a saved profile, pin or version fits the factory is not this
 * engine's to say: it cannot see the proposal. The node compares the two
 * before it loads either and locks the factory down to its exit where they do
 * not agree (journal.md 9.4; core/node/verstart.c): never damage here. */
/* The pin field 8 is written with (20 bytes). */
const uint8_t *gz_fund_builder_pin(void);
/* funding_guard (journal.md 9; spec/exit.md C-9; register row 232), both roles: the live-funding guard's entry
 * for one Live factory, saved at each change. Fields: 2 scope (32), 4 the funding outpoint (36), 6 state (u8,
 * GZ_FUND_G_*), 8 the watched inputs (36 each, 1 or 2), 10 the burial depth (u32), 12 the tip (u32), 14 the
 * amount lost (u64; VOID only). The first, state LIVE, is saved in the batch that makes the factory live. */
#define GZ_FUND_REC_GUARD   0x0003000au
#define GZ_FUND_G_LIVE      1   /* buried: payments may run */
#define GZ_FUND_G_REORGED   2   /* below its burial again: payments stopped until buried again */
#define GZ_FUND_G_VOID      3   /* a watched input spent elsewhere and buried: void_funding (terminal) */
#define GZ_FUND_G_FINAL     4   /* GZ_FUND_GUARD_FINAL deep: no longer guarded (terminal; the entry freed) */
#define GZ_FUND_G_UNGUARDED 5   /* Live with every guard entry stopped: payments stopped for good (fail closed) */

/* funding_status states. */
#define GZ_FUND_ST_ACKED      1   /* member: acked, waiting for the funding */
#define GZ_FUND_ST_AWAITING   2   /* host, CONFIRM: waiting for the person */
#define GZ_FUND_ST_BROADCAST  3   /* host: signed and broadcast */
#define GZ_FUND_ST_LIVE       4   /* buried (C11 live) */
#define GZ_FUND_ST_ABANDONED  5   /* member: deadline passed; host: abandoned, spend-back made */
#define GZ_FUND_ST_DEAD       6   /* a funding input spent elsewhere and buried (C4(d)) */
#define GZ_FUND_ST_FAILED     7   /* host: the plan released, never funded */
#define GZ_FUND_ST_LIVE_LATE  8   /* abandoned, then the funding was buried after all: host, funded late; member,
                                     live late (safety-rule.md C11's late branch: seat open, the whole tree
                                     held, the time checks passing again at the burial) */
#define GZ_FUND_ST_DROPPED    9   /* member: an Abandoned factory no longer followed, to make room for another
                                     (safety-rule.md C7, the watch budget; gz_fund_member_drop) */
#define GZ_FUND_ST_NOT_LIVE  10   /* member: funded, not live (safety-rule.md section 2, C11): its own funding
                                     buried, but not live for this member. Terminal; nothing is ever credited
                                     in it; C10 and the watch budget count it as Dead, C7 never does: its output
                                     exists, and nothing on it is ever Live (hooks.output_closed). Saved with
                                     field 42, why (GZ_FUND_NL_*) */

/* Why a creation is funded, not live (local-api.md 11.4 `funded_not_live`, `why`). Checked in this order. */
#define GZ_FUND_NL_NOT_HELD   1   /* `not_held`: the whole signed tree (and payouts) not held */
#define GZ_FUND_NL_LEFT       2   /* `left`: the member's seat in the lobby was closed first (C7) */
#define GZ_FUND_NL_LATE       3   /* `late`: C11's time checks failed again at the late burial */

/* Command (0x03xx): the person confirms a funding in CONFIRM.
 *   12 scope (32). Results 200; 400 bad_request; 404 no_such_funding;
 *   409 refused_now (not awaiting confirmation); 503 wallet_failed. */
#define GZ_CMD_FUNDING_CONFIRM 0x0301u

/* Cancel reasons the lobby sends for the funding engine's ends
 * (messages.md 6.10). */
#define GZ_FUND_CANCEL_SIGNING 3   /* H1 failed, the wallet failed */
#define GZ_FUND_CANCEL_FUNDING 4   /* the funding did not confirm, or is dead */

/* ---- the wallet port (composite-node.md 14.1) -------------------------- */

typedef struct {
    uint64_t amount;
    uint8_t script_len;
    uint8_t script[GZ_FUND_MAX_SCRIPT];
} gz_fund_prevout_t;

/* Program-supplied, over wallet/ (gzt_funding_build, gzt_funding_unsigned,
 * gzt_funding_prevout, gzt_funding_release, gzt_funding_spend_back). Every
 * failure returns 0 and is an outcome, never an error. Byte buffers are the
 * engine's; `cap` is their size.
 *   plan        a new funding paying exactly `amount` to `script` (34 bytes,
 *               OP_1 <32>) at `feerate` sat/kvB, spending only key-path
 *               P2TR coins (OP_1 <32>), with exactly one other output, the
 *               wallet's own P2TR change (what gz_fund_funding_fee_bound
 *               counts; the engine refuses anything else) (H16 bumps a funding only by
 *               a child on it); with `must_spend` set, input 0 spends that
 *               outpoint (H11). The wallet offers only confirmed coins, never
 *               the change of a funding not yet buried. Fills the unsigned
 *               transaction and every input's spent output, in input order.
 *               The wallet holds the plan, and its coins, from then on.
 *   sign_plan   the signed bytes of the plan the wallet holds under `txid`:
 *               never bytes handed in (docs/notes/signer.md). 0 if it holds
 *               no such plan.
 *               The factory's output is output 0 (the engine checks it).
 *   adopt       after a restart (the wallet's holds are in its memory
 *               only): hold again a plan from the engine's journal, only if
 *               the wallet finds it its own: every input one of its coins,
 *               output 0 exactly `amount` to `script` (the factory's), the
 *               other its own change. 0 if refused; such a plan is then
 *               never signed.
 *   release     free the coins of a plan that will never be funded.
 *   spend_back  a transaction spending input `index` of the plan the wallet
 *               holds under `txid` (never bytes handed in) to the wallet's
 *               own script, paying exactly `fee`, signed. The engine never
 *               asks more than the top of its ladder (funding.md 2): the
 *               funding's fee plus `incremental_high` on the spend-back's
 *               size, or the ordinary rate when nothing is replaced.
 *   can_plan    optional, for the host's funds check (local-api 15.2,
 *               `funds_short`; gz_fund_funds_short): would `plan` of
 *               `amount` at `feerate` succeed now? A dry run of the same coin
 *               selection over the same coins (confirmed, held by no plan,
 *               never the change of a funding not yet buried), with change
 *               required, no must-spend and nothing held or signed: the
 *               change's dust floor, the wallet's input limit and its real
 *               fee all count (wallet/tx: gzt_funding_can_plan). 1 yes, 0 no;
 *               `*have_sat` and `*n_coins`: the sum and count of the coins a
 *               plan could use (the largest, up to the wallet's input
 *               limit). -1 only when it cannot tell (its coin list not known
 *               yet); a wallet with no coins answers 0 with zeros. */
typedef struct {
    int (*plan)(void *ctx, uint64_t amount, const uint8_t script[34], uint64_t feerate,
                const gz_outpoint_t *must_spend, uint8_t *tx, size_t cap, size_t *tx_len,
                gz_fund_prevout_t *prev, size_t max_prev, size_t *n_prev);
    int (*sign_plan)(void *ctx, const uint8_t txid[32], uint8_t *out, size_t cap, size_t *out_len);
    int (*adopt)(void *ctx, const uint8_t *tx, size_t tx_len, const uint8_t script[34], uint64_t amount);
    void (*release)(void *ctx, const uint8_t *tx, size_t tx_len);
    int (*spend_back)(void *ctx, const uint8_t txid[32], uint32_t index, uint64_t fee,
                      uint8_t *out, size_t cap, size_t *out_len);
    int (*can_plan)(void *ctx, uint64_t amount, uint64_t feerate, uint64_t *have_sat, size_t *n_coins);
    /* Optional (may be NULL), at a resume: a transaction from the journal
     * the wallet made and the engine will send again, a spend-back, without
     * witnesses. The wallet notes the change it pays (its change mark). */
    void (*note_tx)(void *ctx, const uint8_t *tx, size_t tx_len);
    /* Optional (may be NULL: adopt is used then), at a resume: adopt, with the
     * outputs the plan's inputs spend as the journal keeps them, so the
     * wallet can hold the plan again and sign it or spend back from it
     * after a restart (P97-3, review B of PR 97), and the engine's own fee
     * rate (sat/kvb, cfg.feerate, never the journal's: the same fee ceiling
     * as for plan). The same answer as adopt. */
    int (*adopt_plan)(void *ctx, const uint8_t *tx, size_t tx_len, const gz_fund_prevout_t *prev, size_t n_prev,
                      const uint8_t script[34], uint64_t amount, uint64_t feerate);
    /* Optional (may be NULL): the factory of this plan has ended (live,
     * dead or failed); the wallet frees what it holds for it (M-1, review B
     * of PR 101). spent[i], for each of the plan's n_in inputs, is a
     * GZ_FUND_SPENT_*: any but NOT and its coin leaves the wallet's list
     * (F-1, review B of PR 101, round 2); which one says what the wallet may
     * own instead. A plan the wallet was given back and does not hold yet
     * is dropped with it; one it does not know is ignored. */
    void (*forget)(void *ctx, const uint8_t *tx, size_t tx_len, const uint8_t *spent, size_t n_in);
    void *ctx;
} gz_wallet_port_t;

/* forget's word on an input. */
enum {
    GZ_FUND_SPENT_NOT = 0,       /* still the wallet's */
    GZ_FUND_SPENT_FUNDED = 1,    /* spent by this plan's own transaction, live */
    GZ_FUND_SPENT_BACK = 2,      /* spent by the last spend-back the wallet made for this plan */
    GZ_FUND_SPENT_ELSEWHERE = 3, /* spent by another transaction, which the engine does not know */
    GZ_FUND_SPENT_UNSEEN = 4     /* a dead funding's input that was not watched: taken as spent until the coins are read again */
};

/* ---- what the engine tells the composite ------------------------------- */

typedef enum {
    GZ_FUND_R_LIVE = 1,      /* buried: Active, the slot closed; member: gz_sign_resolve live */
    GZ_FUND_R_DEAD,          /* an input spent elsewhere and buried: Failed reason 4 (if not
                                ended); member: resolve dead */
    GZ_FUND_R_ABANDONED,     /* member: its funding deadline passed: resolve abandoned, Failed
                                reason 4. Host: its deadline passed: Failed reason 4, cancel
                                reason 4 to every seat, the spend-back follows */
    GZ_FUND_R_FUNDED_LATE,   /* abandoned, then buried after all: the factory is live; the
                                lobby's history stays Failed, with a "funded late" notice. Member:
                                C11's late branch passed (live late): gz_sign_resolve live */
    GZ_FUND_R_NOT_LIVE,      /* member: its own funding buried, not live for it (funded, not live,
                                safety-rule.md section 2): `why` says which C11 condition failed;
                                gz_sign_resolve funded-not-live, the person told (funded_not_live) */
    /* The live-funding guard's (spec/exit.md C-9), both roles: */
    GZ_FUND_R_REORGED,       /* a Live funding below its burial again: payments stop, the person told
                                (funding_reorganised) */
    GZ_FUND_R_REBURIED,      /* buried again: payments may resume, the notice gone */
    GZ_FUND_R_VOID           /* a funding input spent elsewhere and buried: the tree and every payout void
                                (ended_how void_funding, funding_double_spent, `lost`) */
} gz_fund_report_kind_t;

typedef struct {
    gz_fund_report_kind_t kind;
    int host;
    uint8_t scope[32];
    gz_outpoint_t funding;   /* the funding outpoint */
    uint16_t cancel_reason;  /* DEAD and ABANDONED: 4 */
    uint32_t height;         /* the tip at the decision */
    uint8_t why;             /* NOT_LIVE: GZ_FUND_NL_*; else 0 */
    uint64_t lost;           /* VOID: what the node said it held in the factory (hooks.lost), sat; else 0 */
} gz_fund_report_t;

typedef struct {
    void *ctx;
    /* Called inside a step, after the engine's save and before its outward
     * actions; the composite brackets what the others append. */
    gz_status_t (*report)(void *ctx, const gz_fund_report_t *r, gz_action_list_t *out);
    /* Member: 1 while its seat in lobby `scope` is still open (safety-rule.md C7 "Closed seat": not left, not
     * removed, the lobby not ended, not stale). Asked only at C11's late branch, when an Abandoned creation's
     * funding is buried: a closed seat's creation is never live (C11). NULL, or any answer but 1: closed (fail
     * closed: funded, not live). */
    int (*seat_open)(void *ctx, const uint8_t scope[32]);
    /* Member: 0 while no creation on this funding output ended funded, not live (safety-rule.md C7, "One tree per
     * funding output, ever": the signing engine's exposure records, gz_sign_output_closed). Asked at an ack, which is
     * refused, and once the funding is buried: no factory on such an output is ever Live, whichever tree it has.
     * GZ_FUND_OUTPUT_UNKNOWN: the records were lost, so nobody can say. An ack is refused, and a buried creation is
     * neither Live nor ended: it stays as it is, followed and never credited, until an answer comes (an honest one
     * is not ended for a record it did not lose). NULL, or any other answer but 0: closed (fail closed: funded, not
     * live). */
#define GZ_FUND_OUTPUT_UNKNOWN 2
    int (*output_closed)(void *ctx, const gz_outpoint_t *funding);
    /* Optional (NULL: 0): what this side stands to lose in factory `scope` if its tree is void, sat (a member: its
     * channel balances there). Asked once, when the guard finds the funding void, and saved with it. */
    uint64_t (*lost)(void *ctx, const uint8_t scope[32]);
    /* Member, optional (NULL: GZ_FUND_BUILDER_VERSION): the builder version tree_profile saves for the factory going
     * live, as its signed proposal's records give it (journal.md 9.4). 0: not known, and no tree_profile is saved. */
    uint32_t (*builder_version)(void *ctx, const uint8_t scope[32], const gz_outpoint_t *funding, uint8_t profile);
    /* (UNWATCH is an action now: the engine appends it, step P4.5.) */

} gz_fund_hooks_t;

typedef struct {
    int host;
    gz_host_funding_t mode;            /* copied into each plan: AUTO by default (12.1) */
    uint64_t feerate;                  /* sat/kvB of the funding and of an ordinary spend-back:
                                          100, 0.1 sat/vB (owner) */
    /* The replacement increment the spend-back pays on its own size, sat/kvB:
     * 100 on Bitcoin Core 29.1 and later; a refused spend-back is made again
     * once with `incremental_high` (1,000: Core 28.x and 29.0). */
    uint64_t incremental, incremental_high;
    uint32_t burial;                   /* B: 3 in Slice 1 */
    uint32_t funding_deadline_blocks;  /* 36 in Slice 1 (terms.md; safety-rule.md 12) */
    uint32_t tick_ms;                  /* delay of a tick with work still due: 0 */
    gz_wallet_port_t wallet;           /* host only; all NULL on a member */
    gz_fund_hooks_t hooks;
} gz_fund_config_t;

/* The defaults above, for `host`. */
void gz_fund_config_default(gz_fund_config_t *cfg, int host);

/* ---- the engine's state ------------------------------------------------- */

typedef struct {
    int used;
    int state;                          /* GZ_FUND_ST_*, 0: planned, not yet at its outcome */
    uint64_t seq;                       /* age: the order it was opened in */
    uint8_t scope[32], check[32];
    uint16_t attempt;
    int mode;                           /* host: AUTO or CONFIRM, as planned */
    uint64_t feerate;
    gz_outpoint_t funding;              /* txid and the output to the factory */
    uint64_t amount;
    uint8_t script[34];
    uint8_t tx[GZ_FUND_MAX_TX];         /* unsigned */
    size_t tx_len;
    size_t n_in;
    gz_fund_prevout_t prev[GZ_FUND_MAX_INPUTS];   /* host: the spent outputs */
    uint8_t in0[36];                    /* the outpoints of the watched inputs (36 bytes each) */
    uint8_t ins[GZ_FUND_WATCH_INPUTS][36];
    uint8_t signed_tx[GZ_FUND_MAX_SIGNED];
    size_t signed_len;
    int h1_ok;                          /* H1 passed at the outcome (memory: the step between
                                           gz_fund_host_h1 and gz_fund_host_apply) */
    uint32_t deadline;                  /* host: abandon at this tip; member: ack tip + deadline */
    int deadline_pending;               /* host: no tip known yet when it was set */
    uint32_t plan_tip;                  /* host: the tip when the plan was made, the deadline's basis */
    int plan_tip_known;
    int released;                       /* host: a partial signature of this plan's attempt was
                                           released (H11) and no plan spending its input 0 was
                                           accepted yet: never reused, and the next plan spends
                                           its input 0 */
    /* member: C11's inputs */
    uint32_t ack_tip, end_height;
    uint8_t own_depth, whole_tree;
    gz_exit_consts_t exit;
    uint32_t deadline_blocks;
    uint8_t nl_why;                     /* member: why it is funded, not live (GZ_FUND_NL_*), at that verdict */
    /* member: the tree digest of the round acked (safety-rule.md C7), with which the node tells this factory
     * from another ack of the same outpoint (re-review B of #137, round 4, M1) */
    uint8_t tree_digest[32];
    uint8_t has_tree;
    /* member: the profile derived at the ack (gz_tree_profile_t; 0 none), written as tree_profile at Live */
    uint8_t profile;
    /* host: the spend-back */
    uint8_t sb[GZ_FUND_MAX_SPEND_BACK];
    size_t sb_len;
    uint8_t sb_txid[32];
    uint64_t sb_fee;
    int sb_escalated;
    uint32_t sb_index;
    /* chain facts (memory: watches report them again at start) */
    uint32_t conf, conf_height;         /* the funding txid's confirmations, its block */
    uint8_t spender[GZ_FUND_WATCH_INPUTS][32];
    uint32_t spender_conf[GZ_FUND_WATCH_INPUTS];
    int spender_known[GZ_FUND_WATCH_INPUTS];
    int seen;                           /* host: the funding was ever seen spending input 0 */
    int due, rebroadcast, escalate;
    int watching;                       /* watches set this incarnation */
    /* After a start (review B of PR 56, H-1): the chain facts are memory only
     * and come back through the watches. Until the chain view has answered
     * every watch of the factory set at this start (GZ_CHAIN_WATCH_SYNCED,
     * event.h), no deadline decision is taken (abandon, a spend-back's level
     * or one not yet made, member Abandoned). No tip count ends it. Rebuilt at
     * every start, never saved. */
    int resyncing;
    unsigned reported;                  /* synced: bit 0 the txid, bit 1 + k watched input k */
    /* Watches the chain view can never answer (GZ_CHAIN_WATCH_FAILED; review B
     * of PR 56, second confirmation, G-1), the same bits. Each is that watch's
     * answer; the factory then fails closed: a member's Abandoned, a host's
     * abandoned with no spend-back. Memory only: the watch fails again after
     * a start. */
    unsigned failed;
    /* Watches whose answer is put off (GZ_CHAIN_WATCH_PENDING; review B of PR
     * 56, third confirmation), the same bits, until their WATCH_SYNCED (or
     * WATCH_FAILED). This factory alone waits meanwhile: no deadline
     * decision, for at most GZ_FUND_PENDING_GRACE blocks past its deadline,
     * after which it fails closed as for a failed watch. Memory only. */
    unsigned pending;
    uint32_t pending_tip;               /* the tip when `pending` last became non-empty: the
                                           grace counts from it, or from the deadline if later
                                           (review of PR 72, P-1) */
} gz_fund_factory_t;

typedef struct {
    uint8_t scope[32];
    uint8_t state;
    uint8_t sent;                       /* 0 only at a host: the funding was never saved as signed, so it never went out */
    uint32_t height;
} gz_fund_ended_t;

/* An exposure a member follows for C4(d) only (gz_fund_member_exposed). Memory
 * only: the node gives the signing engine's exposures again after a start. */
typedef struct {
    int used, watching, due;
    uint8_t scope[32];                  /* the lobby, zero if not known */
    gz_outpoint_t funding;
    uint32_t depth;                     /* the burial a spend needs: the member's B, at least cfg.burial */
    size_t n_in;                        /* the watched inputs, at most GZ_FUND_WATCH_INPUTS */
    uint8_t ins[GZ_FUND_WATCH_INPUTS][36];
    uint8_t spender[GZ_FUND_WATCH_INPUTS][32];
    uint32_t spender_conf[GZ_FUND_WATCH_INPUTS];
    int spender_known[GZ_FUND_WATCH_INPUTS];
} gz_fund_exposed_t;

/* One Live factory under the guard. */
typedef struct {
    int used;
    uint8_t state;                      /* GZ_FUND_G_LIVE, REORGED or VOID (FINAL frees it) */
    uint64_t seq;                       /* age: the order it was armed in */
    uint8_t scope[32];
    gz_outpoint_t funding;
    size_t n_in;                        /* the watched inputs: 1 or 2 */
    uint8_t ins[GZ_FUND_WATCH_INPUTS][36];
    uint32_t depth;                     /* the burial depth the factory went Live at */
    uint64_t lost;                      /* VOID: the amount lost */
    /* chain facts, memory only (the watches report them again at every start) */
    int watching;
    int conf_known;                     /* the funding txid reported this incarnation (confirmed or not) */
    uint32_t conf, conf_height;
    uint8_t spender[GZ_FUND_WATCH_INPUTS][32];
    uint32_t spender_conf[GZ_FUND_WATCH_INPUTS];
    int spender_known[GZ_FUND_WATCH_INPUTS];
    unsigned synced;                    /* bit 0 the txid, bit 1 + k input k: answered this incarnation */
    int due;
} gz_fund_guard_t;

/* A factory the guard stopped for good (VOID or UNGUARDED): no watches, its word kept. */
typedef struct {
    int used;
    uint8_t state;                      /* GZ_FUND_G_VOID or GZ_FUND_G_UNGUARDED */
    uint8_t scope[32];
    gz_outpoint_t funding;
    uint64_t lost;                      /* VOID: the amount lost */
} gz_fund_stopped_t;

typedef struct {
    gz_fund_config_t cfg;
    gz_ports_t ports;
    uint32_t tip;
    int tip_known;
    int tip_synced;                     /* GZ_CHAIN_TIP_SYNCED for `tip` came (integration B12) */
    uint8_t tip_hash[32];               /* the tip block's hash, as NEW_TIP gave it (G-2) */
    uint64_t seq;
    size_t cursor;                      /* round-robin over factories (8.3) */
    size_t resume_at;                   /* the stepped resume: next factory */
    int tick_armed;
    size_t n_watches;                   /* distinct watches held (the budget) */
    gz_fund_factory_t fac[GZ_FUND_MAX_FACTORIES];
    gz_fund_ended_t ended[GZ_FUND_MAX_ENDED];
    size_t n_ended, ended_next;
    gz_fund_exposed_t exposed[GZ_FUND_MAX_EXPOSED];   /* member: exposures followed for C4(d) */
    uint64_t exposed_full;              /* counted: exposures given while the table was full (the
                                           node asks only while there is room, gz_fund_exposed_room) */
    gz_outpoint_t settled[GZ_FUND_MAX_SETTLED];   /* exposures settled by a buried spend (M1) */
    size_t n_settled, settled_next;
    /* Member creations past the table: only their deadline is followed, and
     * they are reported Abandoned at it (never live: the safe side). */
    struct { int used; uint8_t scope[32]; gz_outpoint_t funding; uint32_t deadline; } pending[GZ_FUND_MAX_ENDED];
    uint64_t dropped;                   /* counted: events and records nobody needs */
    uint64_t refused;                   /* counted: plans refused (wallet, size, table) */
    uint64_t untracked;                 /* counted: member creations only followed to their deadline */
    uint64_t other_ack;                 /* counted: a member's ack of an outpoint a factory already holds with another
                                           tree or ack tip (refused: never judged by the other ack's deadline) */
    gz_fund_drop_t drops[GZ_FUND_MAX_DROPS];   /* member: the newest lobbies dropped, a cache (RULE:DROP_REMEMBERED) */
    size_t n_drops;
    uint64_t drop_seq;
    uint64_t drop_count;                /* the lobby drops the journal holds: the notice's count */
    uint8_t drop_last[32];              /* the lobby of the last "dropped" status (a lobby's statuses count once) */
    uint64_t drops_lost;                /* counted: cache entries let go while the node still needed them */
    gz_fund_busy_fn drop_needed;        /* the node's: 1 for a lobby still needed in the cache */
    void *drop_needed_ctx;
    uint64_t same_tx;                   /* counted: a member's acked creation on another output of a funding
                                           transaction a factory of its lobby already has (not followed:
                                           a factory's records name its funding by txid; the member's
                                           signing engine refuses such an attempt, H11) */
    gz_fund_guard_t guard[GZ_FUND_MAX_GUARDED];   /* the live-funding guard (spec/exit.md C-9) */
    uint64_t guard_seq;
    uint64_t guard_lost;                /* counted: Live factories neither guarded nor kept stopped (both tables full) */
    gz_fund_stopped_t stopped[GZ_FUND_MAX_STOPPED];   /* VOID and UNGUARDED factories (spec/exit.md C-9) */
    gz_fund_guard_t guard_tmp;          /* an UNGUARDED factory's record being written */
    gz_action_list_t *cur_out;          /* the list of the call under way (UNWATCH) */
    gz_status_t cur_st;
    uint8_t scratch[2u * GZ_FUND_MAX_SIGNED + 32u * 1024u]; /* the records of one save */
    uint8_t work[GZ_FUND_MAX_SIGNED];   /* a signed transaction being checked */
    gz_fund_factory_t tmp;              /* a factory being decoded: off the stack (review B, L-8) */
    uint64_t closed_ack;                /* counted: acks refused for an output funded, not live */
} gz_fund_t;

gz_status_t gz_fund_init(gz_fund_t *f, const gz_fund_config_t *cfg, const gz_ports_t *ports);

/* The live-funding guard's word on factory `scope` (spec/exit.md C-9): GZ_FUND_G_REORGED or GZ_FUND_G_VOID while
 * its funding is reorganised out or void (payments stop), GZ_FUND_G_LIVE while guarded and buried, 0 when no
 * entry holds it (never guarded, or FINAL). `funding`, when not NULL, gets the entry's outpoint. */
int gz_fund_guard_state(const gz_fund_t *f, const uint8_t scope[32], gz_outpoint_t *funding);
/* GZ_FUND_G_UNGUARDED too: a factory that went Live when every guard entry was stopped (payments stop for good).
 * Of several words for one scope the worst stands: VOID, UNGUARDED, REORGANISED, LIVE. */

/* 0 while a LIVE entry of `scope` has had no answer from its funding's watch since this start (the journal's LIVE
 * not yet checked against the chain: payments wait, spec/exit.md C-9); 1 otherwise. */
int gz_fund_guard_answered(const gz_fund_t *f, const uint8_t scope[32]);

/* The VOID factories' scopes, for the node's start (the exit engine ended again, idempotent): the i-th VOID
 * entry's scope in *scope; 0 when there is no i-th. */
int gz_fund_guard_void_at(const gz_fund_t *f, size_t i, uint8_t scope[32]);

/* The composite's engine interface (core/node/engine.h): load, resume and
 * handle, with these signatures. reads: its own area only (the first
 * funding_status of a member carries what C11 and C4(d) need). */
gz_status_t gz_fund_load(void *e, const gz_record_t *rec, gz_batch_id_t at);
gz_status_t gz_fund_resume(void *e, gz_action_list_t *out, int *more);
gz_status_t gz_fund_handle(void *e, const gz_event_t *ev, gz_action_list_t *out);

/* ---- hand-offs (each called inside a bracket by core/node/handoff.c) --- */

/* Host, lobby to signing: the plan of an attempt (9.2 step 1). With
 * `released` (a partial signature of the scope's previous attempt was
 * released, H11) the new plan spends input 0 of the previous plan; without
 * it, the scope's unfunded plan is used again. Appends funding_plan when a
 * plan is new. On success *ok is 1 and the plan's unsigned bytes and outpoint
 * are returned (pointers into the engine, valid until its next call); on a
 * wallet failure, a plan over the limits or a full table, *ok is 0: outcome
 * Failed, cancel reason 3, with an attention notice appended. */
typedef struct {
    uint8_t scope[32], check[32];
    uint16_t attempt;
    uint64_t amount;
    uint8_t script[34];
    int released;
} gz_fund_plan_in_t;
typedef struct {
    int ok;
    const uint8_t *tx;
    size_t tx_len;
    gz_outpoint_t funding;
} gz_fund_plan_out_t;
gz_status_t gz_fund_host_plan(gz_fund_t *f, const gz_fund_plan_in_t *in, gz_action_list_t *out,
                              gz_fund_plan_out_t *res);

/* Host, the Funding outcome, BEFORE the lobby's save (14.2): H1. Appends
 * nothing. In AUTO it also signs through the wallet and checks the signed
 * transaction, without witnesses, equals the plan. Returns GZ_H1_OK (0) or
 * the failing check (a gz_h1_t, or GZ_FUND_H1_* below). */
#define GZ_FUND_H1_NO_PLAN   100   /* no plan for the scope */
#define GZ_FUND_H1_SIGN      101   /* the wallet did not sign */
#define GZ_FUND_H1_SIGNED    102   /* the signed bytes are not the plan */
/* Blocks past a factory's deadline that it waits for a watch told pending
 * before it fails closed (a day of blocks: linking the deepest confirmation
 * the chain view follows takes far less). */
#define GZ_FUND_PENDING_GRACE 144u
#define GZ_FUND_H1_TOO_LATE  103   /* tip + B - 1 past the deadline: a burial by it is no longer
                                      possible; the lobby's outcome Failed with cancel reason 4
                                      (review B of PR 56, N-1) */
typedef struct {
    uint8_t scope[32];
    size_t n_members;
    const uint8_t *acked;
    size_t n_nodes;
    const uint8_t *signed_ok;
    const uint8_t *proposed_tx;        /* round_proposal record 18 */
    size_t proposed_len;
} gz_fund_h1_in_t;
int gz_fund_host_h1(gz_fund_t *f, const gz_fund_h1_in_t *in);

/* Host, after the lobby's save: with H1 passed, AUTO saves funding_signed
 * and a status, broadcasts and watches; CONFIRM saves the status "awaiting
 * confirmation" and notifies. With H1 failed, the plan is released, a status
 * saved and an attention notice appended. */
gz_status_t gz_fund_host_apply(gz_fund_t *f, const uint8_t scope[32], gz_action_list_t *out);

/* Host: the scope's lobby ended without a Funding outcome (Failed,
 * Cancelled): its unfunded plan is released. Nothing if none. */
gz_status_t gz_fund_host_drop(gz_fund_t *f, const uint8_t scope[32], gz_action_list_t *out);

/* Member, the round's Complete outcome (its own ack sent): the first
 * funding_status, in the outcome bracket, and the watches. This record is
 * the anchored-batch write of journal.md (it changes the watch bundle). */
typedef struct {
    uint8_t scope[32];
    const uint8_t *funding_tx;         /* without witnesses */
    size_t funding_tx_len;
    gz_outpoint_t funding;
    uint64_t amount;
    uint8_t script[34];
    uint32_t ack_tip, end_height;
    uint8_t own_depth, whole_tree;
    gz_exit_consts_t exit;
    uint32_t deadline_blocks;
    uint8_t tree_digest[32];           /* the round's tree digest (C7), saved with the first status */
    int has_tree;
    /* The zero-balance gate's profile of the held set (gz_tree_profile_t: 1
     * INTERIM, 2 design 2; 0 neither), derived by the node from the round's
     * held bytes; saved with the first status, and as tree_profile in the
     * batch that makes the factory live (C4). */
    uint8_t profile;
} gz_fund_acked_in_t;
gz_status_t gz_fund_member_acked(gz_fund_t *f, const gz_fund_acked_in_t *in, gz_action_list_t *out);

/* Member: an exposure to follow for C4(d) (safety-rule.md C4(d); #123's S9): a
 * creation attempt this party released partial signatures for and never acked,
 * Unfinished or Abandoned. Its funding's first inputs (at most
 * GZ_FUND_WATCH_INPUTS are watched) are watched; once one is spent by a
 * transaction other than the funding itself, buried to the burial depth, it is
 * reported GZ_FUND_R_DEAD with this funding outpoint and dropped, its watches
 * with it. Spent by its own funding, buried, it can never be Dead and is
 * dropped. Either way it is then settled: given again, it is not followed (a Dead
 * report the signing engine could not act on must not loop; review of #128, M1).
 * The burial needed is the larger of the member's B (`depth`) and cfg.burial, as
 * for its acked factory, so a watch both hold is asked at one depth. What the
 * engine already knows of a watched input (an acked factory's, another
 * exposure's) is taken at once: a repeated WATCH asks the chain view nothing.
 * Like input_dead, this trusts the chain view: one that forges a buried spend
 * makes the signing engine drop that C7 record. Nothing is saved: memory only.
 * *added is 1 if it is now followed, 0 if it already was (or an acked factory of
 * this funding follows it), it is settled, or the table is full (counted).
 * GZ_ERR_ARGUMENT on a host or without inputs. */
typedef struct {
    uint8_t scope[32];                 /* the lobby, zero if not known */
    gz_outpoint_t funding;
    const uint8_t (*ins)[36];          /* its funding's inputs, first first (36 bytes each) */
    size_t n_in;
    uint32_t depth;                    /* the member's B; 0: cfg.burial */
} gz_fund_exposed_in_t;
gz_status_t gz_fund_member_exposed(gz_fund_t *f, const gz_fund_exposed_in_t *in, gz_action_list_t *out, int *added);
/* Member: 1 if an acked factory given now would be followed as a watched one (a free place in the table);
 * else it would wait past the table, followed to its deadline only, unless the node first drops an Abandoned
 * factory (gz_fund_member_drop). */
int gz_fund_member_room(const gz_fund_t *f);
/* Member, the watch budget (safety-rule.md C7; re-reviews of #137, round 4): the places an acked factory of
 * lobby `scope` could have: those free, and each Abandoned factory of another lobby every one of whose
 * factories in the table is Abandoned (no creation of it in progress), which the node may drop for it. */
size_t gz_fund_member_places(const gz_fund_t *f, const uint8_t scope[32]);
/* Member: the factory dropped next to make room for one of lobby `keep`: the oldest Abandoned factory of the
 * oldest lobby (by its oldest factory) every one of whose factories is Abandoned, never one of `keep`. 1 with
 * its lobby and funding outpoint, or 0 if none. */
int gz_fund_member_victim(const gz_fund_t *f, const uint8_t keep[32], uint8_t scope[32], gz_outpoint_t *funding);
/* The same, with what only the node knows (re-reviews of #137, round 5, ruling 1): `busy` (may be NULL) answers 1 for a
 * lobby with a creation in progress that the table does not show (a round held Active, or one with partial signatures
 * out, in the signing engine). Such a lobby, and one with a creation waiting past the table, is never dropped, and
 * its Abandoned factories are no place for another lobby's (gz_fund_busy_fn: above). */
size_t gz_fund_member_places_if(const gz_fund_t *f, const uint8_t scope[32], gz_fund_busy_fn busy, void *ctx);
int gz_fund_member_victim_if(const gz_fund_t *f, const uint8_t keep[32], gz_fund_busy_fn busy, void *ctx, uint8_t scope[32],
                             gz_outpoint_t *funding);
/* Member: 1 if gz_fund_member_acked would take this factory into a place of the table, were one free: a new one (not
 * held, not another output of a funding transaction held, its transaction as named), or one waiting past the table
 * (given again: it takes the place). 0 if it is followed already, or would be refused or not followed. The node drops
 * a lobby for room only then (re-reviews of #137, round 5, ruling 47). Uses the engine's work factory. */
int gz_fund_member_would_take(gz_fund_t *f, const gz_fund_acked_in_t *in);
/* Member: stop following that Abandoned factory: a funding_status "dropped" saved (a start does not follow it
 * again), its watches given up, its end remembered. Never silent: the node, in the same batch, leaves its
 * lobby (watch_dropped) and tells the person. GZ_ERR_ARGUMENT if it is not an Abandoned factory held. */
gz_status_t gz_fund_member_drop(gz_fund_t *f, const uint8_t scope[32], const gz_outpoint_t *funding, gz_action_list_t *out);
/* Member: stop following a lobby whole (safety-rule.md C7; re-reviews of #137, round 6, ruling 49): every factory of it in
 * the table, all Abandoned and none waiting past the table, gets a funding_status "dropped" and its watches given up,
 * in this step; the lobby is remembered dropped. *n: the factories dropped. GZ_ERR_ARGUMENT for a lobby not so. */
gz_status_t gz_fund_member_drop_lobby(gz_fund_t *f, const uint8_t scope[32], gz_action_list_t *out, size_t *n);
/* Member: the node's question for the drops cache (above); NULL: none. Set after gz_fund_init, before the load. */
void gz_fund_member_set_drop_needed(gz_fund_t *f, gz_fund_busy_fn fn, void *ctx);
/* Member: 1 if this lobby was dropped (the drops cache). Only the watch_dropped notice reads the cache (and the
 * tests ask this): what is followed no longer depends on it (#141, round 3: archived attempts, per attempt). */
int gz_fund_scope_dropped(const gz_fund_t *f, const uint8_t scope[32]);
/* Member: places free for exposures to follow. */
size_t gz_fund_exposed_room(const gz_fund_t *f);
/* Member: 1 if this funding outpoint is followed (as an exposure or by an acked
 * factory) or settled, so giving it again would add nothing. */
int gz_fund_exposed_known(const gz_fund_t *f, const gz_outpoint_t *funding);
/* Member: stop following an exposure whose round has left the states followed
 * (resolved some other way, or taken up again): its watches go; it is not
 * settled, so it can be given again. Nothing if not followed. */
gz_status_t gz_fund_member_unexpose(gz_fund_t *f, const gz_outpoint_t *funding, gz_action_list_t *out);

/* ---- the slot end conditions (composite-node.md 2.4) ------------------- */

typedef enum {
    GZ_FUND_SCOPE_NONE = 0,   /* nothing funded or followed under this scope */
    GZ_FUND_SCOPE_OPEN,       /* still followed: news may come */
    GZ_FUND_SCOPE_LIVE,       /* Live: the slot's Closing ends */
    GZ_FUND_SCOPE_DEAD,       /* Dead: the slot's Closing ends */
    GZ_FUND_SCOPE_ABANDONED,  /* abandoned, still watched for a late burial */
    GZ_FUND_SCOPE_FAILED      /* host: released, never funded */
} gz_fund_scope_t;
/* The newest factory of the scope. `*until`, when not NULL, is the height
 * after which no deadline of it can still pass (its funding deadline plus
 * the burial depth), 0 if none. */
gz_fund_scope_t gz_fund_scope_state(const gz_fund_t *f, const uint8_t scope[32], uint32_t *until);

/* ---- the set-aside amount (local-api.md 15.2) ---------------------------- */

/* What a hosted lobby sets aside at opening and an early start echoes
 * (`confirm_funding_max_sat`): the most its funding can pay to the factory,
 * the funding amount R(root) of terms.md 4.2 at the member count, from the
 * terms' minimum to their target, that needs the most (the target for every
 * shape so far). 0 if some count in that range has no tree (terms a reader
 * refuses on receipt, terms.md 7 step 5): nothing can be confirmed then.
 * Pure, from the outer terms alone; the node reads it for the host's view
 * and checks the start's echo against it (setaside.c). */
uint64_t gz_fund_set_aside_sat(const gz_terms_outer_t *t);
#ifdef GZ_SOLO_TEST_BUILD
/* The test builds' own copy of this library alone: its mark, which the library people install does not have. */
uint32_t gz_fund_solo_copy(void);
#endif

/* ---- fees (14.3) -------------------------------------------------------- */

/* The smallest fee that replaces a package paying `package_fee` with a
 * transaction of `vsize`: the package's fee plus `incremental` sat/kvB on
 * the new size (Core's rules 3 and 4), and above the package's own rate
 * (`package_fee` over `package_vsize`, rule 6). UINT64_MAX on overflow. */
uint64_t gz_fund_replace_fee(uint64_t package_fee, uint64_t package_vsize, uint64_t vsize,
                             uint64_t incremental);
/* The most a funding plan can pay in fee when it spends at most `n_coins`
 * coins (at most GZ_FUND_MAX_INPUTS), at the host's funding rate
 * (cfg->feerate, the only rate a funding pays: H16 never bumps a funding
 * itself): the size of n key-path inputs, each with the largest witness
 * (GZ_FUND_MAX_SIGNED's 67 bytes), the factory's output and the change, at
 * that rate. At least one input. UINT64_MAX on overflow. */
uint64_t gz_fund_funding_fee_bound(const gz_fund_config_t *cfg, size_t n_coins);

/* Local-api 15.2's `funds_short` for a host opening or starting a lobby. */
typedef enum {
    GZ_FUND_FUNDS_OK = 1,      /* the wallet can plan the set-aside, with change, now */
    GZ_FUND_FUNDS_SHORT,       /* it cannot: refuse with `funds_short` */
    GZ_FUND_FUNDS_UNKNOWN      /* it cannot tell (no can_plan, or it answers -1): refuse with
                                  `coins_unknown` (local-api 8.1). Never treat it as enough */
} gz_fund_funds_t;
/* Asks the wallet port's dry run (can_plan) whether a funding of
 * `set_aside_sat` (gz_fund_set_aside_sat of the lobby's terms, plus what
 * other hosted lobbies hold set aside but whose plans hold no coins yet:
 * the caller's sum) at the host's rate (cfg->feerate) can be planned now.
 * `*need_sat` and `*have_sat`, when not NULL, are set for the error's
 * `params` and `host_funds_short`: need is the set-aside, the fee bound for
 * the coins a plan could use and the change's dust floor (UINT64_MAX on
 * overflow); have is what those coins hold. The answer is the dry run's,
 * not a comparison of the two. */
gz_fund_funds_t gz_fund_funds_short(const gz_fund_config_t *cfg, uint64_t set_aside_sat,
                                    uint64_t *need_sat, uint64_t *have_sat) GZ_FUND_MUST_CHECK;

/* ceil(rate x vsize / 1000), UINT64_MAX on overflow. */
uint64_t gz_fund_fee(uint64_t rate, uint64_t vsize);

/* A transaction's sizes, with or without witnesses: 1 and *vsize (weight
 * over 4, rounded up), *base (bytes without witnesses), or 0 if it does not
 * parse. */
int gz_fund_tx_vsize(const uint8_t *tx, size_t len, uint64_t *vsize, size_t *base);
/* The bytes without witnesses of a transaction, into out (cap): 1, or 0. */
int gz_fund_tx_strip(const uint8_t *tx, size_t len, uint8_t *out, size_t cap, size_t *out_len);

/* ---- stuck fundings (owner decision 17c; safety-rule.md H16; Slice 1.5
 * plan, P9). Host only: none of this is in the lobby terms, sent to
 * members, or read by a member's checks (C1 reads only the factory's
 * output). Pure; speedup.c. ------------------------------------------------ */

/* The host's setting "Speed-up output on fundings". The speed-up handle is
 * a host-keyed P2TR output of the funding, spendable by the host's wallet
 * alone, which a child (CPFP) spends to speed a stuck funding up: the
 * funding's change, at least GZ_FUND_CHANGE_DUST (on a version-2 funding a
 * separate host-keyed output could be no smaller, so it is the change;
 * docs/notes/stuck-funding.md). */
typedef enum {
    GZ_FUND_SPEEDUP_AUTO = 0,     /* the default: a handle near the relay floor */
    GZ_FUND_SPEEDUP_ALWAYS = 1,   /* a handle at every rate */
    GZ_FUND_SPEEDUP_NEVER = 2     /* none required: change only when the coins leave it */
} gz_fund_speedup_t;

/* Auto requires a handle at rates up to this, sat/kvB (1 sat/vB; the relay
 * floor is 0.1 to 1 sat/vB). */
#define GZ_FUND_SPEEDUP_AUTO_MAX 1000u
/* The static relay floor the warning starts from, sat/kvB (0.1 sat/vB, the
 * terms' least funding rate). */
#define GZ_FUND_RELAY_FLOOR 100u
/* The warning's margin: a rate at most this many times the higher of the
 * floor and the servers' mempool minimum. */
#define GZ_FUND_WARN_MARGIN 2u
/* The waiting status: amber once the funding has waited more than this many
 * blocks since the acknowledgement; red when this many or fewer are left to
 * the funding deadline. */
#define GZ_FUND_WAIT_NORMAL 6u
#define GZ_FUND_WAIT_RED_LEFT 6u

/* 1 when a funding planned at `feerate` (sat/kvB) is to carry a speed-up
 * handle under setting `s`, else 0: the wallet then looks for change that
 * can pay a child (gzt_funding_handle_min), and the preview warns when none
 * can be left. It never refuses a plan (owner decision 17c: warn, never
 * block). An unknown setting answers 1 (fail closed: the more cautious). */
int gz_fund_handle_wanted(gz_fund_speedup_t s, uint64_t feerate);
/* The setting from its name ("auto", "always", "never"), or -1. */
gz_fund_speedup_t gz_fund_speedup_parse(const char *name);
/* The name of a setting, or "unknown". */
const char *gz_fund_speedup_name(gz_fund_speedup_t s);

/* 1 when the funding preview warns: the funding has no speed-up handle and
 * either one was wanted (`wanted`, gz_fund_handle_wanted) or its rate is at
 * most GZ_FUND_WARN_MARGIN times the higher of `floor` and `mempool_min`
 * (the higher of the chain servers' answers; 0 when none answered), all in
 * sat/kvB. Never a refusal. */
int gz_fund_stuck_warning(int wanted, int has_handle, uint64_t feerate, uint64_t floor, uint64_t mempool_min);

typedef enum { GZ_FUND_WAIT_OK = 0, GZ_FUND_WAIT_AMBER = 1, GZ_FUND_WAIT_RED = 2 } gz_fund_wait_t;
/* The waiting status of an unconfirmed funding, for the host and members:
 * *waited (N) the blocks since the acknowledgement's tip, *left (M) the
 * blocks to the funding deadline (0 once passed), and its colour: red when M
 * is GZ_FUND_WAIT_RED_LEFT or fewer, else amber when N is more than
 * GZ_FUND_WAIT_NORMAL. Either pointer may be NULL. */
gz_fund_wait_t gz_fund_wait_level(uint32_t tip, uint32_t ack_tip, uint32_t deadline, uint32_t *waited,
                                  uint32_t *left);

#endif

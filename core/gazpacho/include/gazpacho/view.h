/* The composite node's view objects and its local-API engine (step P6a;
 * contract-v2.md section 11; composite-node.md section 10, step 9).
 *
 * The node offers no reads. It emits a NOTIFY GZ_NOTIFY_VIEW(kind) for each
 * object whenever the object changes, after the saves of the state it shows
 * (node.h rule 8), and every object again at each start (rule 7). The
 * program keeps the newest bytes per (kind, id); the API server answers
 * spec/local-api.md's calls from them. docs/notes/view-objects.md maps every
 * field of the API's answers to a record below, or says where it comes from
 * when the core does not hold it.
 *
 * Every object is a TLV stream (envelope.h): 0 id, 2 gone, 4 version
 * (command.h), then the fields below. Integers are big-endian; "ms" is Unix
 * milliseconds; a field is absent when its value is unknown or null. */
#ifndef GAZPACHO_VIEW_H
#define GAZPACHO_VIEW_H

#include "gazpacho/command.h"

/* ---- kind 1, status: one object, id "status" (local-api.md 11.1) --------- */
#define GZ_VIEW_STATUS_ID          "status"
#define GZ_VST_ROLE                6   /* u8: 0 member, 1 host (the data folder's) */
#define GZ_VST_PAUSE               8   /* u8 state (GZ_PAUSE_*), u64 since ms (0: none), u32 version */
#define GZ_VST_PAUSE_LOBBIES       10  /* the held lobbies' local ids, ASCII, comma-separated */
#define GZ_VST_SIGNING             12  /* u8 member_signing in force, u8 pending (0xff: none),
                                          u32 version of the saved setting (0: never saved),
                                          u8 host_funding in force */
#define GZ_VST_NODE_GATE           14  /* u8: 1 open, 0 closed (meaningful under when_unlocked) */
#define GZ_VST_DOING               16  /* u8 code (GZ_DOING_*), u8 role (GZ_ROLE_*), u64 since ms,
                                          then the lobby's local id (ASCII, may be empty) */
#define GZ_VST_LOBBIES             18  /* entries, each: u8 role, u8 stage, u8 doing, u64 since ms,
                                          u8 id length, the local id */
#define GZ_VST_LEFT_OUT            20  /* u16: lobbies left out at this start (no keys) */
#define GZ_VST_CONDITIONS          22  /* u32 version of the saved conditions (0: never saved), then
                                          the conditions as GZ_CMD_API_SET_CONDITIONS carries them */
#define GZ_VST_PRESET              24  /* ASCII: the saved preset; absent: custom or never saved */

#define GZ_PAUSE_OFF               0
#define GZ_PAUSE_ON                1
#define GZ_PAUSE_HELD              2   /* held_for_signing: a round with partial signatures out */

#define GZ_ROLE_NONE               0
#define GZ_ROLE_JOINED             1
#define GZ_ROLE_HOSTED             2

/* ---- kind 2, lobby: a member's lobby, id its local id (14.1) -------------- */
#define GZ_VLB_FINGERPRINT         6   /* 32: the outer digest (the scope) */
#define GZ_VLB_HOST_KEY            8   /* 33 */
#define GZ_VLB_HOST_ADDRESS        10  /* ASCII "host:port" */
#define GZ_VLB_STAGE               12  /* u8: messages.md lobby state 0..7 as the member knows it */
#define GZ_VLB_SEAT                14  /* u8: GZ_VSEAT_* */
#define GZ_VLB_READY_VERSION       16  /* u32: the values version readied for */
#define GZ_VLB_GATE                18  /* u8 kind (GZ_GATE_*), u8 state (1 open), u64 since ms,
                                          then 32 opened_for_digest when per-lobby and open */
#define GZ_VLB_LOCKED_SINCE        20  /* u64 ms: the seat is out of the count (unready reason 3) */
#define GZ_VLB_OUTER               22  /* the outer rules record, as signed (terms.md) */
#define GZ_VLB_OUTER_SIG           24  /* 64 */
#define GZ_VLB_CURRENT             26  /* the newest current values record */
#define GZ_VLB_CURRENT_SIG         28  /* 64 */
#define GZ_VLB_FROZEN              30  /* u32 version, 32 digest: the values frozen by the check */
#define GZ_VLB_FIT                 32  /* u8 class (GZ_FIT_*), u8 term (terms.md type; 0: none),
                                          u64 yours, u64 offered (the failing term's two values) */
#define GZ_VLB_OUTCOME             34  /* u8 code (GZ_OUTCOME_*), u16 reason */
#define GZ_VLB_ROUND               36  /* u8: the saved round outcome, 0, 4 Funding or 5 Active */
#define GZ_VLB_DOING               38  /* u8: GZ_DOING_* */
#define GZ_VLB_SINCE               40  /* u64 ms: when stage, seat or doing last changed */
#define GZ_VLB_PAUSED              42  /* u8 1: left or held by the pause */

/* Seat values of local-api.md 14.1 (messages.md seat states 0..7, then
 * joining). */
#define GZ_VSEAT_NONE              0
#define GZ_VSEAT_JOINED            1   /* joined_not_ready */
#define GZ_VSEAT_READY             2
#define GZ_VSEAT_CHOSEN            3
#define GZ_VSEAT_NOT_CHOSEN        4
#define GZ_VSEAT_LEFT              5
#define GZ_VSEAT_REMOVED           6
#define GZ_VSEAT_REFUSED_BY_HOST   7
#define GZ_VSEAT_JOINING           8
#define GZ_VSEAT_LOCKED            9   /* host view only (15.3) */
#define GZ_VSEAT_REFUSED           10  /* host view only: the member refused (15.3) */

#define GZ_GATE_NONE               0   /* auto */
#define GZ_GATE_NODE               1   /* when_unlocked */
#define GZ_GATE_PER_LOBBY          2   /* at_join */

#define GZ_VFIT_FITS               0
#define GZ_VFIT_FITS_NOW_ONLY      1
#define GZ_VFIT_DOES_NOT_FIT       2

/* you.outcome codes the core decides in P6a (14.1); the round outcomes
 * (signing_unfinished, abandoned, dead, started, aborted_before_signatures)
 * come with the signing engine (P4.3) and keep their numbers here. */
#define GZ_OUTCOME_NONE                 0
#define GZ_OUTCOME_REFUSED_AT_CHECK     1
#define GZ_OUTCOME_ABORTED_BEFORE_SIGS  2
#define GZ_OUTCOME_REFUSED_BY_HOST      3
#define GZ_OUTCOME_REMOVED              4
#define GZ_OUTCOME_LEFT                 5
#define GZ_OUTCOME_CANCELLED            6
#define GZ_OUTCOME_NOT_UNLOCKED_IN_TIME 7
#define GZ_OUTCOME_NOT_CHOSEN           8
#define GZ_OUTCOME_SIGNING_UNFINISHED   9
#define GZ_OUTCOME_ABANDONED            10
#define GZ_OUTCOME_DEAD                 11
#define GZ_OUTCOME_STARTED              12

/* doing.code values of local-api.md 11.2 that a lobby gives. */
#define GZ_DOING_NONE                   0
#define GZ_DOING_IN_LOBBY_NOT_READY     1
#define GZ_DOING_IN_LOBBY_NOT_COUNTED   2   /* ready, but the seat is locked */
#define GZ_DOING_IN_LOBBY_WAITING       3
#define GZ_DOING_READY_CHECK            4
#define GZ_DOING_SIGNING                5
#define GZ_DOING_AWAITING_FUNDING       6
#define GZ_DOING_JOINING                7
#define GZ_DOING_HOSTING_OPEN           8   /* host: open, gathering seats */
#define GZ_DOING_LOBBY_CANCELLED        9
#define GZ_DOING_PAUSED                 10

/* ---- kind 3, host_lobby: a hosted lobby, id its local id (15.3) ----------- */
#define GZ_VHL_FINGERPRINT         6   /* 32 */
#define GZ_VHL_STAGE               8   /* u8: messages.md lobby state */
#define GZ_VHL_OUTER               10
#define GZ_VHL_OUTER_SIG           12
#define GZ_VHL_CURRENT             14
#define GZ_VHL_CURRENT_SIG         16
#define GZ_VHL_COUNTS              18  /* u16 joined, u16 ready, u16 locked, u16 refused */
#define GZ_VHL_SEATS               20  /* entries of GZ_VHL_SEAT_LEN bytes, in order of joining:
                                          33 contribution key, u8 state (GZ_VSEAT_*), u8 flags
                                          (GZ_VHL_F_*), u16 refusal reason, u8 refusal stage
                                          (GZ_STAGE_*), u64 join order, u32 ready version,
                                          u16 min_members */
#define GZ_VHL_LISTED              22  /* u8 */
#define GZ_VHL_STANDBYS            24  /* u16 */
#define GZ_VHL_END_REASON          26  /* u16: the cancel reason, once ended */
#define GZ_VHL_ROUND               28  /* u8 started (a start was sent), u64 budget start ms */
#define GZ_VHL_DOING               30  /* u8: GZ_DOING_* */
#define GZ_VHL_SINCE               32  /* u64 ms */
#define GZ_VHL_PAUSED              34  /* u8 1: the pause holds the start rule */
#define GZ_VHL_FROZEN              36  /* u32 version, 32 digest */
#define GZ_VHL_SET_ASIDE           38  /* u64: set_aside_sat, what an early start echoes
                                          (gz_fund_set_aside_sat; absent: none can be confirmed) */

#define GZ_VHL_SEAT_LEN            52
#define GZ_VHL_F_LOCKED            0x01
#define GZ_VHL_F_REFUSED           0x02
#define GZ_VHL_F_CHOSEN            0x04
#define GZ_VHL_F_ANSWERED          0x08
#define GZ_VHL_F_CONNECTED         0x10

#define GZ_STAGE_OPEN              1   /* refusal.at_stage */
#define GZ_STAGE_READY_CHECK       2
#define GZ_STAGE_SIGNING           3

/* ---- kind 10, discovery: a query to a host, id "q_N" (local-api.md 14.2) ----
 * The lobbies it found are kind 2 objects with no seat (GZ_VSEAT_NONE), each
 * with a local id for the run (7.3) that its slot keeps if the person joins. */
#define GZ_VDQ_STATE               6   /* u8: 1 asking, 2 answered, 3 failed */
#define GZ_VDQ_HOST_KEY            8   /* 33 */
#define GZ_VDQ_ADDRESS             10  /* ASCII */
#define GZ_VDQ_ASKED               12  /* u64 ms */
#define GZ_VDQ_ENDED               14  /* u64 ms: answered or failed */
#define GZ_VDQ_FAILED              16  /* ASCII: no_answer, unreachable */
#define GZ_VDQ_LOBBIES             18  /* the lobbies' local ids, ASCII, comma-separated */
#define GZ_VLB_HOST_RESERVE        46  /* u64 sat: the host reserve the seat's join declared (messages.md 6.3 record
                                          10), or, not joined yet, the one it would; absent: none */
#define GZ_VLB_SEEN                44  /* u64 ms: a lobby seen in a query (no slot), the query's last answer */

/* ---- kind 4, factory: a member's factory, id its local id (16.1, 16.3) ---
 * P4 (core half) gives the exit's part only: the object exists for a factory
 * whose exit the node holds (a plan saved at Live), and carries what 16.3's
 * `exit_progress` needs. The funding engine's fields (state, funding, tree,
 * dates) join it at integration, with codes of their own.
 * Emitted after the save of the state it shows (node.h rule 8) and at every
 * start (rule 7). Its id is its lobby's local id; a factory whose lobby's id
 * is no longer kept takes "fac_" and 16 hex digits for the run (P4 review
 * point: the factory's own lasting id comes with the funding engine). */
#define GZ_VFA_FINGERPRINT         6   /* 32 */
#define GZ_VFA_EXIT                30  /* u8: GZ_VFA_EXIT_* */
#define GZ_VFA_EXIT_STARTED        32  /* u32: the tip at the start (started_height); absent before */
#define GZ_VFA_EXIT_STEPS          34  /* the path, root first: per step u8 kind (GZ_VFA_KIND_*), u8
                                          state (16.3's list from pending = 1: GZ_XE_ST_*), 32 txid
                                          (internal order) */
#define GZ_VFA_EXIT_BLOCKS_LEFT    36  /* u32: steps not yet confirmed, the fewest blocks left (one level
                                          a block, TRUC); absent once ended */
#define GZ_VFA_EXIT_FEE_SO_FAR     38  /* u64: 0 in Slice 1.5 (anchor-only children pay no fee) */
#define GZ_VFA_EXIT_ENDED_HOW      40  /* u8: exit_ended's ended_how; present once ended (`done`) */
#define GZ_VFA_EXIT_AT_RISK        42  /* u8 1: an unexplained spend of the path seen this run (S8,
                                          spec/exit.md 6.8); absent otherwise */

#define GZ_VFA_EXIT_READY          1   /* the plan held; not started (exit_progress null) */
#define GZ_VFA_EXIT_EXITING        2
#define GZ_VFA_EXIT_ENDED          3
#define GZ_VFA_EXIT_MISSING        4   /* Live, and no plan held (exit_plan_missing): leave-alone answers 409 no_exit_plan */

#define GZ_VFA_KIND_TREE           1   /* 16.3 kind: tree */
#define GZ_VFA_KIND_LEAF_KICKOFF   2   /* leaf_kickoff */
#define GZ_VFA_KIND_LEAF           3   /* leaf */
#define GZ_VFA_KIND_CHANNEL        4   /* channel (not in Slice 1.5) */
#define GZ_VFA_KIND_SWEEP          5   /* sweep (not in Slice 1.5) */
#define GZ_VFA_KIND_LAST           5   /* the highest kind: a new one moves it (as GZ_XE_ST_LAST, exit_engine.h) */

/* ---- kind 7, attention: one item, id "att_" ... (11.4) -------------------- */
#define GZ_VAT_CODE                6   /* u8: GZ_ATT_* */
#define GZ_VAT_LOBBY               8   /* the lobby's local id */
#define GZ_VAT_SINCE               10  /* u64 ms */
/* 12 is not used: an item never carries the fingerprint, which 7.3 keeps
 * out of every event (review A of PR 55, M5); every lobby slot has a local id. */
#define GZ_VAT_COUNT               14  /* u16: member_refused, the refused seats */

#define GZ_ATT_UNLOCK_TO_TAKE_PART 1
#define GZ_ATT_LOBBY_LEFT_OUT      2
#define GZ_ATT_MEMBER_REFUSED      3
#define GZ_ATT_HOST_FUNDS_SHORT    4   /* 11.4: the automatic start waits for the host's funds */
#define GZ_VAT_NEED                16  /* u64: host_funds_short, what the funding needs */
#define GZ_VAT_HAVE                18  /* u64: ... what the wallet holds for it */
#define GZ_VAT_ROLE                20  /* u8: GZ_ROLE_JOINED or GZ_ROLE_HOSTED (11.4: every lobby item names its role) */
/* The funding engine's and the watch budget's items (re-reviews of #137, round 4, ruling 3). funding_unwatched
 * and watch_dropped are the node's own items (fundslot.c), "att_fu_" or "att_wd_" and 16 hex digits of the round
 * identifier or of the dropped funding's txid (never the fingerprint): they name their lobby while its slot is
 * open, and none once it is gone (a round acked whose lobby has ended), which these codes allow. watch_budget_full
 * is the slot's own item ("att_" and the local id). */
#define GZ_ATT_FUNDING_UNWATCHED   5   /* an acked factory the funding engine does not follow as a watched one */
#define GZ_ATT_WATCH_DROPPED       6   /* an Abandoned factory no longer followed, to make room; its lobby left */
#define GZ_ATT_WATCH_BUDGET_FULL   7   /* a proposal refused with reason 129 (safety-rule.md C7) */
#define GZ_VAT_HOST_KEY            22  /* 33: watch_dropped, watch_budget_full, funding_unwatched: the lobby's host key */
#define GZ_VAT_WHICH               24  /* u8: watch_budget_full, GZ_WHICH_* */
#define GZ_VAT_DROPS               26  /* u32: watch_dropped, the lobbies dropped (re-reviews of #137, round 6) */
#define GZ_VAT_RECENT              28  /* watch_dropped: the newest lobbies dropped, each u8 n, n bytes of its local id (0:
                                          none), then u8 1 and its host key (33), or u8 0 */
/* funded_not_live (local-api.md 11.4; safety-rule.md section 2, C11): the node's own item ("att_nl_" and 16 hex
 * digits of the funding txid), naming its lobby while its slot is open. */
#define GZ_ATT_FUNDED_NOT_LIVE     8   /* an attempt funded, but not live for this member; nothing credited in it */
#define GZ_VAT_FUNDING_TXID        30  /* 32: funded_not_live, the funding txid (the byte order the chain hashes) */
#define GZ_VAT_WHY                 32  /* u8: funded_not_live, why: 1 not_held, 2 left, 3 late (GZ_FUND_NL_*) */
/* gate_failed (local-api.md 11.4, at_risk; channel.md CN-18, safety-rule.md 12): the node's own item ("att_gf_" and
 * 16 hex digits of the channel's id, its leaf transaction's txid; never the fingerprint), naming the factory by its
 * view id (its lobby's local id) when one is kept. */
#define GZ_ATT_GATE_FAILED         9   /* a factory holding a balance failed the zero-balance gate: frozen, leaving alone */
#define GZ_VAT_FACTORY_ID          34  /* ASCII: gate_failed, the factory's view id */

/* The live-funding guard's items (local-api.md 11.4; spec/exit.md C-9), both the node's own, naming the lobby
 * while its slot is open, and always the funding txid (GZ_VAT_FUNDING_TXID). Numbers 10 and 11, 36: 9 and 34 are
 * taken by gate_failed on its branch (cn18). */
#define GZ_ATT_FUNDING_REORGANISED 10  /* "att_fr_" and 16 hex digits of the funding txid: a live factory's funding
                                          below its burial again; payments stopped until it is buried again */
#define GZ_ATT_FUNDING_DOUBLE_SPENT 11 /* "att_ds_" ...: a funding input spent by another buried transaction; the
                                          tree is void (ended_how void_funding); with the amount lost */
#define GZ_ATT_FUNDING_UNGUARDED   12  /* "att_fu_" ...: a live factory the guard has no room to follow; payments in
                                          it stopped (fail closed) */
/* exit_not_started (local-api.md 11.4, at_risk; docs/notes/d2-open.md 6.5): the node's own item ("att_xn_" and 16
 * hex digits of a funding txid of the lobby's), with the factory's view id (GZ_VAT_FACTORY_ID) when one is kept. */
#define GZ_ATT_EXIT_NOT_STARTED    14  /* a member's factory past its end date whose exit has not started: the wallet
                                          cannot tell yet which completed attempt was funded, or holds no plan for
                                          it. 13 is taken on the branch host-recovery-program */
/* A channel over a Live factory that carries no payment (local-api.md 11.4), the node's own items, each with 16 hex
 * digits of the channel's name and the factory's view id (GZ_VAT_FACTORY_ID) when one is kept. */
#define GZ_ATT_RESTORED_CHANNEL_AT_RISK 15 /* "att_rc_": a member's channel that came back from a backup (exit.md 6.7):
                                          stopped, its close asked of the host */
#define GZ_ATT_CHANNEL_NOT_USABLE  16  /* "att_cu_": no payment runs over it; GZ_VAT_WHY says why: */
#define GZ_UNUSABLE_RESTORED       1   /*   this host came back from a backup: stopped (channel.md 12.3) */
#define GZ_UNUSABLE_OTHER_SIDE     2   /*   the other side stopped it (close_request) */
#define GZ_UNUSABLE_UNGUARDED      3   /*   the wallet had no room to follow its funding */
#define GZ_UNUSABLE_NO_ADDRESS     4   /*   the host found it no payment address */
#define GZ_UNUSABLE_NOT_BOUND      5   /*   the signer did not take it; tried again at every new block */
#define GZ_VAT_AMOUNT_LOST         36  /* u64: funding_double_spent, amount_lost_sat */
/* host_recovery_unswept (local-api.md 11.4; docs/design-2026-12/HOST-RECOVERY.md part 2): the host's node's own item
 * ("att_hr_" and 16 hex digits of the funding txid): what its recovery brought to outputs that only the host can spend
 * and nothing moves to its wallet yet. */
#define GZ_ATT_HOST_RECOVERY_UNSWEPT 13
#define GZ_VAT_AMOUNT              38  /* u64: host_recovery_unswept, amount_sat */
#define GZ_WHICH_ALL               1   /* no place to follow another factory (local-api.md 11.4 `all`) */
#define GZ_WHICH_ABANDONED         2   /* an earlier attempt of the lobby is Abandoned (`abandoned`) */

/* ---- kinds 11 to 13: payments (local-api.md 17; SL2-E2b) -------------------
 * Built on tentative owner decisions (2026-12-07). Each from the payment
 * engine's records and the tip alone (payment.md 10, gz_pay_view_*), emitted
 * after the save of what it shows.
 *
 * kind 11, payment: a payment sent, id "pay_" and 16 hex digits of SHA256 of
 * the API request id. */
#define GZ_VPY_STATE               6   /* u8: GZ_PAY_ST_* (1 pending, 2 done, 3 failed, 4 stuck) */
#define GZ_VPY_AMOUNT              8   /* u64 sat: what the payee receives */
#define GZ_VPY_TAKEN               10  /* u64 sat: what it takes from the channel, the fee with it */
#define GZ_VPY_BACK_BY             12  /* u32: the block by which it is back or done; absent: none shown */
#define GZ_VPY_MAY_NEED_CHAIN      14  /* u8 1: stuck, and the chain may be needed */
#define GZ_VPY_WHY                 16  /* u8: failed, GZ_PAY_WHY_* */
#define GZ_VPY_FAIL_CODE           18  /* u16: failed, the BOLT 4 code */
#define GZ_VPY_HASH                20  /* 32: the payment hash */
#define GZ_VPY_CHANNEL             22  /* ASCII: the channel's view id */
#define GZ_VPY_AS_SAVED            24  /* u8 1: nothing follows it in this run (its channel, or the payment engine, is
                                        * not running): the state is the last one saved, and how a pending one ends is
                                        * not known */
/* kind 12, invoice: an invoice and its payment, id "inv_" and 16 hex digits
 * of the payment hash. */
#define GZ_VIN_STATE               6   /* u8: 0 open, else the payment's GZ_PAY_ST_* */
#define GZ_VIN_AMOUNT              8   /* u64 sat */
#define GZ_VIN_EXPIRES             10  /* u64 s: the wall time it expires */
#define GZ_VIN_INVOICE             12  /* ASCII: the invoice string (signed again at each emission) */
#define GZ_VIN_BACK_BY             14  /* u32, as GZ_VPY_BACK_BY */
#define GZ_VIN_MAY_NEED_CHAIN      16  /* u8 */
#define GZ_VIN_FAIL_CODE           18  /* u16 */
#define GZ_VIN_HASH                20  /* 32 */
#define GZ_VIN_CHANNEL             22  /* ASCII */
#define GZ_VIN_AS_SAVED            24  /* u8 1, as GZ_VPY_AS_SAVED */
/* kind 13, channel: one channel, id "ch_" and 16 hex digits of its id. Row
 * 234: GZ_VCH_CAN_SEND and GZ_VCH_CAN_RECEIVE are absent until every
 * automatic spend of the channel is recorded, and once it is on chain. */
#define GZ_VCH_ROLE                6   /* u8: 0 member, 1 host */
#define GZ_VCH_ACTIVE              8   /* u8 1: bound, its engine running */
#define GZ_VCH_CAN_SEND            10  /* u64 sat (row 234) */
#define GZ_VCH_CAN_RECEIVE         12  /* u64 sat (row 234) */
#define GZ_VCH_PEER_ONLINE         14  /* u8 1: the peer is connected */
#define GZ_VCH_ON_CHAIN            16  /* u8 1: its funding output is spent */
#define GZ_VCH_SPENDS              18  /* u32: its automatic spends recorded */
#define GZ_VCH_LIVE                20  /* u8 1: past L1 (a design-2 factory past the gate): it can pay */
#define GZ_VCH_HOST_RESTORE        22  /* u8 1: H22, the host's records not proved current */
/* S3-4 (docs/SLICE-3-PLAN.md S3-R3, S3-R6, S3-R7; 7.2, 7.3): a member's channel, from its own records, its
 * exit plan and its chain view; never from a host message. Heights are block heights; a date absent is "none". */
#define GZ_VCH_CLOSE_MAY_ASK       24  /* u8 1: "ask the host to close this channel" is offered */
#define GZ_VCH_CLOSE_ASK_WHY       26  /* u8, when not offered: 3 too late, 4 nothing to close, 5 a close is being
                                        * signed, 6 the channel output is spent, 7 no exit plan, 8 no tip, 2 asked */
#define GZ_VCH_CLOSE_ASK_BY        28  /* u32: close_ask_by, the last tip a request is accepted at */
#define GZ_VCH_CLOSE_REQUEST       30  /* u8: 0 none, 1 waiting for payments in flight, 2 saved, 3 sent, 4 ended */
#define GZ_VCH_CLOSE_T_REQ         32  /* u32: the tip the request was saved at */
#define GZ_VCH_CLOSE_T_SENT        34  /* u32: the tip of its first send */
#define GZ_VCH_CLOSE_DUE           36  /* u32: close_answer_due */
#define GZ_VCH_CLOSE_ENDED_HOW     38  /* u8: exit_request.h's gz_xq_end_t */
#define GZ_VCH_CLOSE_UNANSWERED    40  /* u8 1: close_unanswered is raised */
#define GZ_VCH_CLOSE_LEAVE_NOW_SAT 42  /* u64: leaving now is offered, with this amount before the fees */
#define GZ_VCH_CLOSE_WAIT_SAT      44  /* u64: waiting for E is offered, with the payout that applies */
#define GZ_VCH_CLOSE_MAY_ANSWER    46  /* u8 1: the host may still be answering */
#define GZ_VCH_END_HEIGHT          48  /* u32: E */
#define GZ_VCH_DRAINED             50  /* u8 1: nothing of the member's is on the channel */
#define GZ_VCH_WATCH_BY            52  /* u32: the wallet or a watcher must run by this height; absent: none */
#define GZ_VCH_NOT_OWED            54  /* u8 1: the payout at E is shown as not owed */
#define GZ_VCH_PAYOUT_AT_E         56  /* u64 sat: the payout that applies now */
#define GZ_VCH_BREACH              58  /* u8 1: a revoked host commitment spent the channel output, not resolved */
#define GZ_VCH_ESCALATE            60  /* u8 1: tell the person (an output the host took, a spend not explained) */
#define GZ_VCH_MISSING             62  /* u32: outputs of the breach not found in the chain view */
#define GZ_VCH_STATE               64  /* u8: GZ_CST_*, a member's channel: what it is, and so whether it can pay. The
                                        * payment calls' own gate answers from the same place (core/node/chanpart.c,
                                        * chan_shut) */
#define GZ_VCH_FACTORY_ID          66  /* ASCII: its factory's view id, when one is kept */
#define GZ_VCH_BALANCE             68  /* u64 sat: what the member holds in the channel, whether or not it can send it
                                        * (GZ_VCH_CAN_SEND is 0 once the gate failed). Absent as CAN_SEND is (row 234),
                                        * and of a restored channel: the backup's number may be an old one */
/* GZ_VCH_STATE. Each has its words on the page (spec/local-api.md 17.2; web/js/words.js channelStates): a new one goes
 * before GZ_CST_END, and the tests of that table then ask for its words. */
enum {
    GZ_CST_LIVE = 1,                   /* it can pay and receive */
    GZ_CST_HOST_AWAY,                  /* it could: its host is not connected, or not caught up with yet */
    GZ_CST_OPENING,                    /* not set up to pay yet: its factory not Live, no address yet, the gate not passed */
    GZ_CST_CHECKING,                   /* after a start: the chain has not answered for its factory's funding yet */
    GZ_CST_NOT_BOUND,                  /* not running: the signer did not take it at this start */
    GZ_CST_HELD,                       /* the payment engine did not start: its saved record was refused */
    GZ_CST_FUNDING,                    /* its factory's funding is not under its burial, void, or not followed */
    GZ_CST_CLOSING,                    /* the person asked the host to close it */
    GZ_CST_STOPPED,                    /* stopped by a side */
    GZ_CST_RESTORED,                   /* it came back from a backup: stopped */
    GZ_CST_FROZEN,                     /* CN-18: its factory failed the gate with a balance in it */
    GZ_CST_FAILED,                     /* the other side broke a rule (channel.md 13.3) */
    GZ_CST_ON_CHAIN,                   /* its output is spent */
    GZ_CST_OVER,                       /* its factory never came to be, and nothing was ever in it: not shown */
    GZ_CST_END
};

/* The payment commands (range 0x06, the channel part; arguments from type
 * 12). A refusal is 409 "refused" with params {"reason": local-api.md 17's}. */
#define GZ_CMD_PAY_INVOICE         0x0601  /* POST /invoices: 12 amount_sat (u64), 14 expires_in_s (u64: 3600,
                                            * 86400 or 604800). 201, object the invoice's view id */
#define GZ_CMD_PAY_SEND            0x0602  /* POST /payments, after the passphrase: 20 the invoice string as
                                            * its payee signed it, 14 routing_limit_msat (u64), 16 the
                                            * amount confirmed (u64 sat), 18 the total confirmed (u64 sat).
                                            * 202, object the payment's view id */
#define GZ_CMD_PAY_CHECK           0x0603  /* POST /payments/decode's can_pay: 20, 14 as above. 200 with
                                            * params {"can_pay":true,"total_sat":N}, or a refusal; nothing saved */
#define GZ_CMD_CHAN_CLOSE_REQUEST   0x0604  /* POST /channels/{id}/close-request (S3-R2; SLICE-3-PLAN 7.2): 12 the
                                            * channel id. 200 the request is saved (again: nothing changes); 202
                                            * waiting for the payments in flight (at most PREFREEZE_S; the wallet
                                            * saves it then by itself, see GZ_VCH_CLOSE_REQUEST); 409 with the
                                            * reason, nothing saved, nothing sent, the channel works again; 503
                                            * no tip or no exit plan yet */
/* The node reads the string and checks its signature itself (chan_port.h, read_invoice), so no caller can leave
 * that out (payment.md PM-4). Test builds alone also take the invoice decoded, unsigned, as field 12: hash 32,
 * secret 32, has_secret 1, amount_msat 8, c 4, expires_at 8, payee 33, host 33, scid 8, fee_base_msat 4, fee_ppm 4,
 * cltv_expiry_delta 4; integers big-endian. */
#define GZ_PAY_CMD_INVOICE_LEN     171

/* ---- the local-API engine (area 0x000d) --------------------------------- */
/* Commands (command.h; arguments from type 10). */
#define GZ_CMD_API_PAUSE           0x0d01  /* 12 on (u8 1 on, 0 off), 14 based_on_version (u32; required
                                              to resume: another answers 409 changed_elsewhere) */
#define GZ_CMD_API_SET_SIGNING     0x0d02  /* 12 member_signing (u8), 14 based_on_version (u32),
                                              16 confirm_member_signing (u8; required, equal to 12, for auto).
                                              The one command that sets the signing mode (W11) */
#define GZ_CMD_API_SET_CONDITIONS  0x0d03  /* 12 the conditions (LOBBY_JOIN's encoding, node.h; empty: no
                                              limits), 14 based_on_version (u32), 16 confirm_loosens (the
                                              GZ_COND_L_* codes the change loosens, u8 each, increasing;
                                              required, exactly, when it loosens any), 18 preset (ASCII,
                                              1 to 16 of a-z and _; absent: custom). PUT /api/v1/conditions */
/* The idle lock (local-api.md 4.10; B0-4): the program's own, never a call's
 * (the program checks the setting's rules, IL-2, before it sends one). */
#define GZ_CMD_API_SET_LOCK_AFTER  0x0d04  /* 12 wallet_lock_after_idle_s (u32; 0 null, never). Saved in the
                                              settings record before the answer (7.5) */
#define GZ_CMD_API_LOCK_NOTE       0x0d05  /* 12 who_decided (u8, GZ_WHO_YOU or GZ_WHO_THE_APP), 14 rule (u8,
                                              GZ_RULE_IDLE_LOCK or 0): the activity entry wallet_locked, saved
                                              (with the settings record) before the keys drop (4.10 IL-1) */
/* The backup check of the 24 words (local-api.md 12.3, 7.5): the program's own, sent when a check of the
 * words passed and before its answer says so. 0x0d06 is diag-build's GZ_CMD_API_DIAG_MODE (numbers rule). */
#define GZ_CMD_API_WORDS_CHECKED   0x0d07  /* 12 checked_at (u64, seconds since 1970, UTC). Saved in the
                                              words_checked record before the answer (7.5) */

/* What a conditions change loosens (local-api.md 13.2 `loosens`): the
 * terms.md type of the term it compares, or one of these two. */
#define GZ_COND_L_COMPARE          1   /* compare_with: whole_range to current_value */
#define GZ_COND_L_HINT             2   /* the ready hint (min_members of `ready`) lowered */
#define GZ_COND_L_CHANNEL_FEE      3   /* the channel's update_fee ceiling (max_channel_feerate, else
                                          max_tree_feerate) raised or removed (C463) */
/* and GZ_TT_PROFILE (8), GZ_TT_MINIMUM (12), GZ_TT_LIFETIME (26, either bound),
 * GZ_TT_CHANNEL (30), GZ_TT_FEERATE (32), an adjustable type (64 and up),
 * GZ_TT_FIT_EXIT_COST (the limit, or the planning rate under it or under a
 * required host reserve) and GZ_TT_FIT_HOST_RESERVE (the reserve no longer
 * required). */

/* Records (journal.md 9.1; local-api.md 7.5). */
#define GZ_RECORD_PAUSE            0x000d000cu /* 2 state (u8), 4 since ms (u64), 6 held scopes (n x 32),
                                                  8 version (u32) */
#define GZ_RECORD_LOCAL_IDS        0x000d000eu /* 2 scope (32), 4 local id (ASCII) */
#define GZ_RECORD_REQUEST_ID       0x000d0014u /* 2 request_id, 4 method, 6 path, 8 digest (32),
                                                  10 status (u16), 12 the acted-on lobby's local id,
                                                  14 created ms (u64), 15 the answer's error code */
#define GZ_RECORD_SETTINGS         0x000d001au /* settings (journal.md 9.1): 2 wallet_lock_after_idle_s (u32; 0
                                                  null; the record or the field absent: 900; local-api.md 4.10 IL-2,
                                                  field 2 taken 2026-12-12 by the numbers rule) */
#define GZ_RECORD_WORDS_CHECKED    0x000d0004u /* words_checked (journal.md 9.1, local-api.md 7.5): 2 checked_at
                                                  (u64, seconds since 1970, UTC); the newest record is in force */
#define GZ_RECORD_SIGNING_SETTING  0x000d0024u /* 2 member_signing (u8), 4 host_funding (u8), 6 version (u32) */
#define GZ_RECORD_CONDITIONS       0x000d0008u /* 2 the conditions (GZ_CMD_API_SET_CONDITIONS's 12; may be
                                                  empty), 4 version (u32), 6 preset (ASCII; absent: custom),
                                                  8 the version of the last save that tightened anything
                                                  (u32, at most 4; absent: 4) */

/* ---- the activity ledger (local-api.md 19; journal.md 9.1, record 0x000d0012) ----
 * One entry per act, saved in the SAME batch as the record of the act it
 * describes (core/node/activity.c attaches it to that very SAVE): a crash
 * keeps both or neither. The program lists them from the journal (its walk at
 * a start, and each batch once durable); the node offers no reads of them.
 * A saved copy is the entry's own bytes: never rebuilt from today's state.
 * Fields, in this order: */
#define GZ_RECORD_ACTIVITY         0x000d0012u
#define GZ_ACTF_NUMBER             2   /* u64: the entry's number, from 1; its id is "act_" and the number */
#define GZ_ACTF_AT                 4   /* u64 ms (wall clock) */
#define GZ_ACTF_KIND               6   /* u8: GZ_ACT_* */
#define GZ_ACTF_WHO                8   /* u8: GZ_WHO_* */
#define GZ_ACTF_RULE               10  /* u8: GZ_RULE_*; absent: none */
#define GZ_ACTF_LOBBY              12  /* the lobby's local id (ASCII); absent: none */
#define GZ_ACTF_KEY                14  /* 8: what makes the act one act (the node writes one entry per key) */
#define GZ_ACTF_FACTS              16  /* a TLV stream of GZ_ACTX_* (each at most once, increasing) */
#define GZ_ACTF_OUTER              18  /* saved copy: the terms' outer rules record, as signed */
#define GZ_ACTF_CURRENT            20  /* saved copy: the current values record the act was for */
#define GZ_ACTF_CONDITIONS         22  /* saved copy: the person's conditions then (LOBBY_JOIN's encoding) */
/* Facts (GZ_ACTF_FACTS). Amounts in sat, rates in sat/kvB. */
#define GZ_ACTX_TXID               2   /* 32: the transaction made (hashing order) */
#define GZ_ACTX_AMOUNT             4   /* u64: what it pays (the factory's output; a spend-back's output) */
#define GZ_ACTX_FEE                6   /* u64 */
#define GZ_ACTX_FEERATE            8   /* u64 sat/kvB */
#define GZ_ACTX_SPENDS             10  /* 36: the outpoint it spends (txid, u32 vout) */
#define GZ_ACTX_REPLACES           12  /* 32: the transaction this one replaces or gives up */
#define GZ_ACTX_LEVEL              14  /* u8: a spend-back's level (0 ordinary, 1 replacing) */
#define GZ_ACTX_FIT                16  /* u8 class (GZ_VFIT_*), u8 term (terms.md type; 0 none), u64 yours, u64 offered */
#define GZ_ACTX_REASON             18  /* u16: a cancel or unready reason as the record gives it */
#define GZ_ACTX_COND_VERSION       20  /* u32: the conditions version in force */
#define GZ_ACTX_SIGNING            22  /* u8: member_signing in force (GZ_MEMBER_SIGNING_*) */
#define GZ_ACTX_HEIGHT             24  /* u32: the tip at the decision */
#define GZ_ACTX_FAULT              26  /* u8: a host fault's code */
#define GZ_ACTX_HOW                28  /* u8: a lobby end's `how` (lobby_ended 10) */
#define GZ_ACTX_SIGNED_ANY         30  /* u8, a member's refusal: 1 if a partial signature was ever sent in this lobby
                                        * (local-api.md 14.1), 0 if never; absent: not known (nothing_signed null) */
/* B0-10 (rows 234, 239; local-api.md 19.2): an automatic spend judged by the absolute fee cap (gazpacho/feecap.h) */
#define GZ_ACTX_FEE_CAP            32  /* u64 sat: the cap it was judged by */
#define GZ_ACTX_VERDICT            34  /* u8 GZ_FC_*: within the cap, over it to save more (FC-2), or asked (FC-3) */
#define GZ_ACTX_AT_RISK            36  /* u64 sat: what refusing would have left to another party */
#define GZ_ACTX_CARRIES            38  /* 32: a fee bump's payout (hashing order) */
#define GZ_ACTX_SPEND_KIND         40  /* u8 GZ_ACT_*: what a spend_asked entry's spend would have been */

/* kind (local-api.md 19). 1 to 18 S1; 21 and 22 are this ledger's additions
 * (local-api.md 19, marked). */
#define GZ_ACT_JOINED              1
#define GZ_ACT_READIED             2
#define GZ_ACT_UNREADIED           3
#define GZ_ACT_LEFT                4
#define GZ_ACT_REMOVED_BY_HOST     5
#define GZ_ACT_REFUSED             6
#define GZ_ACT_LOBBY_CANCELLED     7
#define GZ_ACT_SIGNED              8
#define GZ_ACT_CREATION_ABANDONED  9
#define GZ_ACT_CREATION_DEAD       10
#define GZ_ACT_FACTORY_LIVE        11
#define GZ_ACT_HOST_FAULT_EVIDENCE 12
#define GZ_ACT_PAUSED              13
#define GZ_ACT_RESUMED             14
#define GZ_ACT_LOBBY_OPENED        15
#define GZ_ACT_VALUES_MOVED        16
#define GZ_ACT_READY_CHECK_RUN     17
#define GZ_ACT_FUNDED              18
#define GZ_ACT_FUNDING_SPENT_BACK  21  /* host: the funding-deadline spend-back (exit.md C-5) */
#define GZ_ACT_DROPPED_FOR_ROOM    22  /* member: a lobby left to free watch room (safety-rule.md C7) */
#define GZ_ACT_WALLET_LOCKED       23  /* the wallet locked (local-api.md 19, 4.10 IL-1; 2026-12-11) */
/* 24 to 29: B0-10's automatic spends (local-api.md 19.2), each with its txid, amount, fee, the cap and the
 * verdict. 23 is the idle lock's (wallet_locked, B0-4). */
#define GZ_ACT_OLD_STATE_ANSWERED  24  /* member: a penalty against a revoked commitment (channel.md 10.3) */
#define GZ_ACT_EXIT_STEP_SENT      25  /* a tree transaction of an exit (exit.md 5.2) */
#define GZ_ACT_PAYOUT_SENT         26  /* member, design 2: a payout at E (exit.md 6.4) */
#define GZ_ACT_FEE_BUMPED          27  /* member, design 2: a payout's fee bump (W2) */
#define GZ_ACT_HOST_RECOVERY_SWEPT 28  /* host: a sweep of outputs past their timeouts (exit.md 6.8) */
#define GZ_ACT_SPEND_ASKED         29  /* an automatic spend over the fee cap, refused: the person is asked (FC-3) */
#define GZ_ACT_MAX                 29
/* who_decided */
#define GZ_WHO_YOU                 1
#define GZ_WHO_THE_APP             2
#define GZ_WHO_THE_HOST            3
#define GZ_WHO_THE_CHAIN           4
/* rule.code; 7 to 9 are this ledger's additions (local-api.md 19, marked) */
#define GZ_RULE_MY_CONDITIONS      1
#define GZ_RULE_JOINING_WAS_CONSENT 2
#define GZ_RULE_FIXED_SAFETY_CHECK 3
#define GZ_RULE_CONFIRMATIONS      4   /* confirmations_required */
#define GZ_RULE_START_RULE         5
#define GZ_RULE_PAUSE              6
#define GZ_RULE_HOST_FUNDING_AUTO  7
#define GZ_RULE_FUNDING_DEADLINE   8
#define GZ_RULE_WATCH_BUDGET       9
#define GZ_RULE_IDLE_LOCK          10  /* the wallet locked itself after N minutes without use (4.10) */
/* 11 to 13: B0-10's (local-api.md 19.2); 10 is the idle lock's (B0-4) */
#define GZ_RULE_BREACH_PENALTY     11  /* a revoked commitment on chain is answered (channel.md 10.3) */
#define GZ_RULE_EXIT_PROCEDURE     12  /* the exit's own procedure: its steps, payouts, bumps, sweeps (exit.md 5, 6) */
#define GZ_RULE_FEE_CAP            13  /* the absolute fee cap decided: sent over it (FC-2) or refused (FC-3) */
#define GZ_RULE_MAX                13

#define GZ_LOCAL_ID_MAX            64
/* Request ids kept (7.4: until the object ended and 30 days passed).
 * - A lobby's: each lobby keeps at most GZ_API_LOBBY_SHARE, and a call that
 *   protects funds (leave) has GZ_API_LOBBY_RESERVE more. A call over its
 *   lobby's share answers 503 node_busy and does nothing; no other lobby's
 *   calls are touched. The table holds every slot's share and reserve, so a
 *   live lobby's id is never dropped; an ended lobby's go oldest first when
 *   room is needed, after those past their 30 days.
 * - With no object (pause, the signing setting): the newest GZ_API_RING, in
 *   a ring. A replay of an older one acts again, and is answered by the
 *   current state: the pause already in that state, or based_on_version. */
#define GZ_API_LOBBY_SHARE         64
#define GZ_API_LOBBY_RESERVE       4
#define GZ_API_MAX_REQUESTS        544 /* GZ_NODE_MAX_SLOTS x (share + reserve) */
#define GZ_API_RING                32

#endif

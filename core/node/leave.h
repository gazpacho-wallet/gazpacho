/* The member's leaving, wired (docs/SLICE-3-PLAN.md 7.2 and 7.3, piece S3-4;
 * spec/exit.md CH-21, 4.4, 6.1, 6.4, U-4). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers.
 *
 * The two pure cores of core/exit (the member's close request,
 * exit_request.h, and the drained state with its watch duty, exit_drain.h)
 * decide; this file is what the node asks them, for one channel, from the
 * member's OWN records and chain view, never from a host message. The
 * channel part (chanpart.c) gathers the facts, calls here, and carries the
 * answer out: the save before the answer or the send, the message, the view.
 *
 * 7.2, the request:
 *   1. saved before answering or sending: gz_lv_ask answers ACCEPT only with
 *      the request in q for the caller to save FIRST; gz_lv_send answers
 *      SAVE_FIRST the same way. A refusal after the pre-freeze began gives
 *      the channel back (gz_xq_abandon): it works again.
 *   2. live means established and authenticated: the caller's `live`.
 *   3. frozen from the first call: gz_lv_frozen. The wait is counted on the
 *      node's monotonic clock from the first call, never on a number the
 *      caller gives, and never passes PREFREEZE_S in all: a clock that went
 *      back, or a wait already past it, ends the wait.
 *   4. every date from the saved entries, the member's own exit plan (E and
 *      its path's length) and the chain view. No plan, no date: a person's
 *      request is refused (fail closed).
 *   5. every spend of the channel output classified through the core, by
 *      the txid of what the member co-signed (a txid commits to every output
 *      and to the fee, so the amounts are the co-signed ones).
 *
 * 7.3, the drained state and the watch duty:
 *   1. derived from the member's own records (both commitments, the
 *      payments on each, an update under way, a restore);
 *   2. only the date is dropped: the view shows no watch_by and the payout
 *      at E as not owed; nothing else is switched off here;
 *   3. no credit before the watch is back: gz_lv_hold is what the channel
 *      engine is told before every step; while gz_lv_credit is not YES (a
 *      spent channel output, a revoked close being BREACH for good; an
 *      unarmed watch; towers set up and none working; a date not ahead of
 *      the tip) no incoming payment's secret is released and none is taken
 *      in: it fails back. The payment being offered is counted as an update
 *      under way. It gates the off-chain credit only, never the exit
 *      engine's on-chain claims (rev399d 3);
 *   4. a spend ends a duty only by what spent it and how deep: every depth
 *      is the chain view's at this call, so a reorg below B brings the duty
 *      back; an output not in the view is missing, never spent.
 *
 * Strict C11, no allocation, no I/O, no writable data. */
#ifndef GZ_NODE_LEAVE_H
#define GZ_NODE_LEAVE_H

#include <stddef.h>
#include <stdint.h>
#include "gazpacho/exit_drain.h"
#include "gazpacho/exit_request.h"

/* What the member's chain view says spent the channel output, as its own
 * records name the spender. */
typedef enum {
    GZ_LV_SP_NONE = 0,         /* unspent (or the spender left the chain and the mempools) */
    GZ_LV_SP_HOST_CURRENT,     /* the host commitment the member last co-signed */
    GZ_LV_SP_HOST_PREVIOUS,    /* the one before it, its revocation still owed to the member */
    GZ_LV_SP_HOST_REVOKED,     /* a host commitment whose revocation secret the member holds */
    GZ_LV_SP_OWN,              /* the member's own latest commitment */
    GZ_LV_SP_PAYOUT,           /* a payout the member holds (the channel payout) */
    GZ_LV_SP_OTHER             /* anything else */
} gz_lv_spender_t;

/* One channel's leaving state. q's saved fields come from the journal
 * (channel_status, the closing entries); everything else is this run's. */
typedef struct {
    gz_xq_t q;
    uint8_t freeze_on;         /* a person's request is in its pre-freeze */
    uint64_t freeze_ms;        /* the monotonic clock when it began */
    uint8_t sent_on_link;      /* the request went out on the present connection */
    /* What spent the channel output. sp, sp_txid, sp_height and breach_seen are DURABLE: the caller saves them
     * (gz_lv_saved_t) in the step that first learns each change, before anything that step sends, and gives
     * them back at a start (gz_lv_restore) before any payment can be offered or taken. */
    uint8_t sp;                /* gz_lv_spender_t */
    uint32_t sp_conf;          /* its confirmations at the chain view's last report, 0 in a mempool (after a start:
                                * 1 for a confirmed spender until the view reports again: never buried by a record) */
    uint32_t sp_height;        /* the height of its block: the tip at the report less its confirmations plus 1;
                                * 0 unconfirmed or unknown. The depth NOW is tip - sp_height + 1 (rev421a H-2) */
    uint8_t sp_txid[32];
    uint8_t breach_seen;       /* a revoked host commitment was once reported as the spender, at any depth: no
                                * credit on this channel again, whatever the chain view says later */
} gz_lv_t;

/* The durable part of gz_lv_t, as the journal holds it (chan_spend field 10). */
#define GZ_LV_SAVED_LEN 38u
typedef struct {
    uint8_t sp;                /* gz_lv_spender_t */
    uint8_t breach_seen;
    uint32_t sp_height;
    uint8_t sp_txid[32];
} gz_lv_saved_t;

/* The member's own facts about the channel, now. */
typedef struct {
    uint32_t tip;              /* 0: no tip yet */
    uint64_t now_ms;           /* the monotonic clock */
    /* its exit plan of the factory (exit_plan) and the chain view of its path */
    uint8_t have_plan;
    uint32_t end_height;       /* E */
    uint8_t n_tree;            /* the tree steps of its path, d + 2 */
    uint32_t n_missing;        /* what it must still get confirmed to leave alone: its unconfirmed tree steps and
                                * its own commitment */
    uint64_t wait_value;       /* the payout that applies to the path's current state (payouts_held); 0 none held */
    /* the channel's records */
    uint64_t own_sat, host_sat;        /* B_m on its own commitment and on the host's it last co-signed */
    uint32_t own_htlcs, host_htlcs;    /* payments on each, trimmed or not */
    uint8_t pending;           /* an update under way, either side */
    uint8_t restored;          /* the channel comes from a restore */
    uint8_t failed;            /* the channel failed (13.3) */
    uint8_t factory_ended;     /* the member's exit from the factory has ended, or a close or move of it is confirmed */
    uint8_t close_held;        /* a cooperative close holds its partial signature */
    uint8_t live;              /* the connection to the host is established and authenticated */
    /* the watch */
    uint8_t armed;             /* the penalty file durably holds the latest revocation, the watcher watches the
                                * channel output, AND the chain view has answered that watch in this run: a watch
                                * asked for and not yet answered is not armed (rev421a H-1, rev421b H-1) */
    uint8_t on_chain;          /* the journal's mark (chan_spend): the channel output was once reported spent by a
                                * commitment of the channel. Never credited again (CLOSED) */
    uint8_t breach_held;       /* the spender held is a revoked commitment the channel part is still answering
                                * (channel.md 10.3b: given up only when another spender of the channel output is
                                * buried). While set, nothing but a report of that same spender changes it */
    uint32_t interval, bury;   /* watch_interval and B */
    uint32_t A;                /* the plan's confirmation allowance */
    uint32_t B, M_host;        /* and what host_force_by needs besides */
    const gz_xd_tower_t *towers;
    size_t n_towers;
    const gz_xd_out_t *outs;   /* on a breach: the revoked commitment's outputs, anchors left out */
    size_t n_outs;
    uint32_t n_pay;            /* from the penalty record's target-1 ladders */
} gz_lv_facts_t;

/* ---- the request ---- */

typedef enum {
    GZ_LV_ASK_ACCEPT = 0,      /* q holds the request: SAVE it, then answer "accepted" (and send) */
    GZ_LV_ASK_WAIT,            /* the pre-freeze: payments in flight; asked again at the next event */
    GZ_LV_ASK_HELD,            /* already saved: accepted, nothing changes */
    GZ_LV_ASK_LATE,            /* after close_ask_by: nothing saved, nothing sent */
    GZ_LV_ASK_NO_STAKE,
    GZ_LV_ASK_CLOSE_HELD,
    GZ_LV_ASK_ENDED,           /* the channel output is spent */
    GZ_LV_ASK_NO_PLAN,         /* no exit plan of its own: no date, no request */
    GZ_LV_ASK_NO_TIP,          /* no tip yet */
    GZ_LV_ASK_BAD
} gz_lv_ask_t;

/* The person (origin GZ_XQ_PERSON), a restore or a failed channel asks. On
 * every answer but ACCEPT, WAIT and HELD the channel is given back. The
 * origin saved is never the person's for a restored wallet (GZ_XQ_RESTORED,
 * whoever asks: CN-9, a stale commitment must not be offered as "leave
 * now") nor for a failed channel (GZ_XQ_FAILED). */
gz_lv_ask_t gz_lv_ask(gz_lv_t *lv, const gz_lv_facts_t *f, uint8_t origin);

/* The pre-freeze is on and its request not yet saved: ask again
 * (gz_lv_ask with GZ_XQ_PERSON) at every event. */
int gz_lv_waiting(const gz_lv_t *lv);

/* The save of an ACCEPT or SAVE_FIRST failed: back to what the journal
 * holds (saved: q as loaded, or NULL for none). */
void gz_lv_reload(gz_lv_t *lv, const gz_xq_t *saved);

/* 1 while the channel adds and accepts no payment and signs nothing. */
int gz_lv_frozen(const gz_lv_t *lv);

typedef enum {
    GZ_LV_SEND_NONE = 0,       /* nothing to send (no request, ended, not live, or sent on this connection) */
    GZ_LV_SEND_SAVE_FIRST,     /* q holds T_sent: SAVE it, then send */
    GZ_LV_SEND_NOW             /* a resend */
} gz_lv_send_t;

/* Once per connection (resend 0), and again whenever the caller insists
 * (resend 1: a new connection). */
gz_lv_send_t gz_lv_send(gz_lv_t *lv, const gz_lv_facts_t *f);
void gz_lv_link_down(gz_lv_t *lv);

/* The chain view's word on the channel output: who spent it and how deep
 * (GZ_LV_SP_NONE: unspent again). The request ends by the first CONFIRMED
 * spend, classified; a spend that leaves the chain (a reorg) opens it
 * again, and the next one is classified afresh. A revoked spender the
 * channel part is still answering (f->breach_held) stands against every
 * word but a report of itself: "unspent", and any other spender at any
 * depth, change nothing (channel.md 10.3b). */
gz_xq_end_t gz_lv_spent(gz_lv_t *lv, const gz_lv_facts_t *f, gz_lv_spender_t by, uint32_t conf,
                        const uint8_t txid[32]);

/* The channel part answers a breach by `txid` (channel.md 10.3b) and the
 * spender held is not one it answers (a journal written before the spender
 * was kept; a revoked commitment named while an earlier, confirmed spender
 * stood): the breach is the spender held from now on, its depth and block
 * not known until the chain view reports it again, and a revoked commitment
 * was seen. The request's state is not touched: the view's next report of
 * the spender classifies it. */
void gz_lv_breach(gz_lv_t *lv, const uint8_t txid[32]);

/* The durable part, for the journal: out (GZ_LV_SAVED_LEN bytes) as it
 * stands now. The caller saves it whenever it differs from what the journal
 * holds (gz_lv_saved_differs), in the same step, ahead of every send. */
void gz_lv_saved(const gz_lv_t *lv, gz_lv_saved_t *s);
int gz_lv_saved_differs(const gz_lv_t *lv, const gz_lv_saved_t *s);
size_t gz_lv_saved_encode(const gz_lv_saved_t *s, uint8_t out[GZ_LV_SAVED_LEN]);
int gz_lv_saved_decode(const uint8_t *b, size_t len, gz_lv_saved_t *s);

/* At a start, from the journal, before the channel takes any message: what
 * spent the channel output when the wallet last ran. A confirmed spender
 * comes back as confirmed once (never buried by a record alone); the chain
 * view's reports of this run then stand. The request's end is this run's and
 * is classified again at the view's next report. */
void gz_lv_restore(gz_lv_t *lv, const gz_lv_saved_t *s);

/* ---- the watch duty and the credit ---- */

/* May the member be credited on this channel now? gz_xd_credit's answer,
 * with the payment being offered counted as an update under way;
 * GZ_XD_CREDIT_BREACH for good once a revoked commitment was seen spending
 * the channel output (breach_seen), GZ_XD_CREDIT_CLOSED once a close or
 * move of the factory is confirmed or the journal's on-chain mark is set,
 * GZ_XD_CREDIT_RESTORED for a restored wallet and GZ_XD_CREDIT_CLOSING with
 * the request saved. */
gz_xd_credit_t gz_lv_credit(const gz_lv_t *lv, const gz_lv_facts_t *f);

/* What the channel engine is told to hold back now (its environment's
 * hold, channel_engine.h): GZ_LV_HOLD_NEW while the request is in its
 * pre-freeze or saved (no payment is added or accepted; those in flight
 * still settle); both while gz_lv_credit is not GZ_XD_CREDIT_YES (no
 * incoming payment's secret is released and none is taken in: it fails
 * back). *why (may be NULL): gz_lv_credit's answer. */
#define GZ_LV_HOLD_NEW     1u
#define GZ_LV_HOLD_RELEASE 2u
unsigned gz_lv_hold(const gz_lv_t *lv, const gz_lv_facts_t *f, gz_xd_credit_t *why);

/* ---- what the screen is given ---- */

enum { GZ_LV_REQ_NONE = 0, GZ_LV_REQ_FREEZING, GZ_LV_REQ_SAVED, GZ_LV_REQ_SENT, GZ_LV_REQ_ENDED };

typedef struct {
    /* S3-R3: the offer */
    uint8_t may_ask;           /* "ask the host to close this channel" is offered */
    uint8_t ask_why;           /* else why not: a gz_lv_ask_t */
    uint32_t ask_by;           /* close_ask_by(m); 0 without a plan */
    /* the request */
    uint8_t request;           /* GZ_LV_REQ_* */
    uint8_t ended_how;         /* a gz_xq_end_t once ended */
    uint8_t origin;            /* the saved request's gz_xq_origin_t (a restored wallet's is never the person's) */
    uint32_t t_req, t_sent;
    uint32_t answer_due;       /* close_answer_due; 0 before the first send */
    gz_xq_offer_t offer;       /* close_unanswered: raised, leave_now, wait, the two amounts */
    /* S3-R6, S3-R7 */
    uint32_t end_height;       /* E; 0 without a plan */
    gz_xd_duty_t duty;         /* drained, watch_by (0: none), not_owed, payout_at_e, breach, escalate, missing */
    uint8_t duty_known;        /* 0: the duty's core refused its input: the caller keeps what it last showed */
} gz_lv_view_t;

void gz_lv_view(const gz_lv_t *lv, const gz_lv_facts_t *f, gz_lv_view_t *v);

/* host_force_by(m) and close_ask_by(m) from the member's own plan: 1, or 0
 * (no plan, or a date would wrap). */
int gz_lv_dates(const gz_lv_facts_t *f, uint32_t *force_by, uint32_t *ask_by);

#endif

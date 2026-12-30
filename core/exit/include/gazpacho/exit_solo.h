/* The solo tree's end-date payout procedure (solo-4; spec/exit.md 6.4a;
 * docs/design-2026-12/SOLO-TREE.md 6 "solo-4").
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. EVERY NUMBER AND CHOICE HERE IS [TENTATIVE, owner to
 * confirm] (owner direction 2026-12-20: "these numbers and decisions are not
 * final"). Every number is a field of gz_xso_params_t, set in ONE place,
 * gz_xso_params_default() (exit_solo.c); the program may hand the engine
 * other values without a code change (a settings file, the person's advanced
 * limits), with three exceptions that no parameter can loosen (fix round 1,
 * reviews A and B of #350): GZ_XSO_ABS_MAX_SHARE_BP, the 25% absolute
 * maximum (rule (iv), owner 2026-12-17; abs_max_share_bp and every preset
 * share may only be lower); GZ_XSO_MIN_HOLD_SERVERS, the two servers a hold's
 * start and end need; and GZ_XSO_MAX_MONEY, the most any server's figure is
 * believed. The structural sizes (GZ_XSO_MAX_SERVERS, GZ_XSO_MAX_OWN,
 * GZ_XSO_MAX_EVENTS) are not choices.
 *
 * What it decides, per factory, at every tip from E on:
 *   1. THE WALK (6.4a steps 1 and 2): which payout of the member's path is
 *      due: the distribution while the funding output is unspent, else the
 *      payout of the first output on the path not spent by a confirmed path
 *      transaction. No pre-signed tree transaction is ever published here.
 *   2. FEE HELP (6.4a step 3 as amended 2026-12-20): a wallet setting with
 *      presets Off / Low / Normal (the default) / High and advanced limits.
 *      Every child the wallet signs by itself takes from the member's output
 *      in the payout at most
 *          L = min(o(min(r, ceiling)), floor(share x output), max_sat)
 *      with share never above abs_max_share_bp (25%); o the ordinary fee at
 *      the estimate r with nobody attacking; r the second highest answer of
 *      the wallet's own fee servers (fewer than two answers: the anchor
 *      alone, no automatic child, H unchanged). The first try goes at once
 *      at L at the first tip the payout is due; any later child (a raise, or
 *      the first child after an anchor-only start) only after `stuck_blocks`
 *      blocks unconfirmed since the last signing or the first send; Off makes
 *      one try at the ordinary fee and then asks. H, the highest automatic
 *      fee ever signed on the payout, is never undercut: when L falls the
 *      highest child is pushed again. The absolute fee cap judges every
 *      automatic child (over it: asked, never sent).
 *   3. HOLDS: a competitor (a conflicting spend of the output in a mempool)
 *      or an occupant (a child on the payout whose package does not get it
 *      mined at r; or any conflict left unmined `stuck_conflict_blocks`),
 *      counted only when `hold_servers` (2) of the wallet's servers report
 *      the same competitor's txid, or an occupant on the payout's anchor
 *      (any txid: the output, not the child, is tracked, so an occupant
 *      replaced every block is one continuing conflict and the stuck clock
 *      never restarts for it). An occupant the signed held child replaces
 *      (package and own rate) as EVERY agreeing server reports it is not a
 *      hold at once (D-350-10, narrowed in fix round 4), but no agreed
 *      conflict ever lets the wallet raise by itself. A live hold ends only on a chain fact (the
 *      payout or a conflicting spend confirmed) or when `hold_servers` of the
 *      answering servers report the output clear, with no conflict agreed, at
 *      every tip for `stuck_conflict_blocks` blocks: one server can neither
 *      start nor end a hold. Z and the occupant test use the second highest
 *      agreeing package rate. A hold is ALWAYS detected and gives exactly one
 *      log entry and one alert event; its end gives one resolved event, and
 *      both survive a restart (payout_hold field 18). While a hold is live the wallet signs no new automatic child;
 *      more only by the person's action (gz_xso_preview, gz_xso_confirm). A
 *      conflict one server alone reports is logged once and never alerted
 *      (alerts only on confirmed chain events, #333; D-solo4-3), and changes
 *      nothing the wallet spends.
 *   4. The host's commitment at the channel output that pays the member b,
 *      once b is told, is not bid against when b >= output - o(r).
 *   No raise is pre-signed: a child exists only once a tip was handled with
 *   the wallet running; the payout and its child are rebroadcast every tip
 *   until buried (the caller's runner, 6.4a steps 4 and 5).
 *
 * Saved leaf-pair factories (spare rule 0 or 1, MT-78) never come here:
 * gz_xso_applies() is 1 only for a factory whose saved proposal carries
 * record 54 (GZ_TREE_LEAF_FORM_SOLO).
 *
 * Pure core: strict C11, freestanding, no allocation, no I/O, no writable
 * data of its own. */
#ifndef GAZPACHO_EXIT_SOLO_H
#define GAZPACHO_EXIT_SOLO_H

#include <stddef.h>
#include <stdint.h>

/* ---- the tentative parameters (ONE place: gz_xso_params_default) -------- */

/* Presets of the fee-help setting [TENTATIVE, owner to confirm]. */
#define GZ_XSO_OFF       0
#define GZ_XSO_LOW       1
#define GZ_XSO_NORMAL    2
#define GZ_XSO_HIGH      3
#define GZ_XSO_ADVANCED  4   /* the person's own limits, clamped to abs_max_share_bp */
#define GZ_XSO_N_PRESETS 4   /* Off, Low, Normal, High */

/* Rule (iv)'s absolute maximum: no child, automatic or the person's, takes
 * more than 25% of the member's output in the payout. A compile-time
 * ceiling: abs_max_share_bp, every preset and the advanced limits may only
 * be lower (fix round 1, review B M4). */
#define GZ_XSO_ABS_MAX_SHARE_BP 2500u
/* A hold starts, and ends, only when at least this many of the wallet's own
 * servers agree (or on a chain fact); hold_servers may only be higher. */
#define GZ_XSO_MIN_HOLD_SERVERS 2u
/* 21,000,000 BTC in sat: a server's package fee above it is no report. */
#define GZ_XSO_MAX_MONEY 2100000000000000ull

typedef struct {
    uint32_t share_bp;         /* of the member's output in the payout, basis points */
    uint64_t max_sat;          /* the sat limit; 0: none */
    uint32_t ceiling_sat_kvb;  /* the rate ceiling; 0: none */
    uint32_t stuck_blocks;     /* blocks unconfirmed before a raise (Off: before asking) */
    uint32_t max_tries;        /* automatic children per payout; 0: no limit (Off: 1) */
} gz_xso_limits_t;

typedef struct {
    gz_xso_limits_t preset[GZ_XSO_N_PRESETS];
    uint8_t default_preset;           /* GZ_XSO_NORMAL */
    uint32_t abs_max_share_bp;        /* 2,500; never above GZ_XSO_ABS_MAX_SHARE_BP */
    /* R, the factory's prepaid rate (a factory term, owner item 2): its default and range, sat/kvB. */
    uint32_t r_default_sat_kvb, r_min_sat_kvb, r_max_sat_kvb;
    uint8_t hold_servers;             /* servers that must agree to start or end a hold: 2 (never below GZ_XSO_MIN_HOLD_SERVERS) */
    uint32_t stuck_conflict_blocks;   /* CLIMB: a conflict unmined this long is a hold: 2 */
    uint32_t incr_relay_sat_kvb;      /* the incremental relay fee a replacement is sized for: 1,000 */
    uint32_t child_vsize;             /* the own-output child: 111 vB */
    uint32_t anchor_child_vsize;      /* the anchor-only child: 65 vB */
    uint64_t anchor_sat;              /* the P2A anchor: 240 */
    uint8_t alert_unconfirmed;        /* 1: one server's conflict also alerts "unconfirmed"; 0 (D-solo4-3) */
} gz_xso_params_t;

/* Fill `p` with the defaults below. The ONLY place the numbers are written.
 *   Off    : one try at o(r) within 25%, then ask after 3 blocks
 *   Low    : 5% / 5,000 sat / 20 sat/vB / raise after 6 blocks
 *   Normal : 10% / 10,000 sat / 50 sat/vB / 3 blocks  (the default; owner 2026-12-21)
 *   High   : 25% / 50,000 sat / 200 sat/vB / 2 blocks
 *   R      : default 2 sat/vB, a term in 2 to 5 sat/vB
 * all [TENTATIVE, owner to confirm]. */
void gz_xso_params_default(gz_xso_params_t *p);

/* The person's setting (the wallet's Settings, Wallet; local-api.md 16.3a). */
typedef struct {
    uint8_t preset;            /* GZ_XSO_OFF .. GZ_XSO_ADVANCED */
    gz_xso_limits_t advanced;  /* used when preset is GZ_XSO_ADVANCED */
} gz_xso_setting_t;

/* The limits in force: the preset's, or the advanced limits with their share
 * clamped to abs_max_share_bp and GZ_XSO_ABS_MAX_SHARE_BP (and a
 * max_tries/stuck of 0 left as given).
 * An unknown preset gives the default preset's. Every share is clamped. */
void gz_xso_limits_of(const gz_xso_params_t *p, const gz_xso_setting_t *s, gz_xso_limits_t *out);

/* 1 when a saved factory's leaf form (record 54) puts it under this
 * procedure: GZ_TREE_LEAF_FORM_SOLO only. Rule-0/1 factories: 0. */
int gz_xso_applies(uint8_t leaf_form);

/* R for new terms: `asked` if within [r_min, r_max], 0 (none given) the
 * default, anything else 0 (refused). sat/kvB. */
uint32_t gz_xso_r_term(const gz_xso_params_t *p, uint32_t asked);

/* ---- fees ----------------------------------------------------------------- */

/* One held payout as the procedure sees it. */
typedef struct {
    uint8_t kind;              /* GZ_PAYOUT_DISTRIBUTION, _TREE or _CHANNEL */
    uint8_t txid[32];
    uint64_t own_amount;       /* the member's output in it */
    uint32_t vsize;            /* the signed payout's */
    uint64_t fee;              /* its own prepaid fee, f_p */
} gz_xso_payout_t;

/* r: the second highest of the answers (sat/kvB, 0 = no answer). 1 and *r
 * with at least two answers; 0 with fewer (the anchor alone). */
int gz_xso_estimate(const uint32_t *answers, size_t n, uint32_t *r);

/* o(r): the least fee from the member's output that gets the payout mined
 * at r with nobody attacking: 0 while the anchor-only package reaches r,
 * else ceil(r x (vsize + child) / 1000) - f_p. */
uint64_t gz_xso_ordinary_fee(const gz_xso_params_t *p, const gz_xso_payout_t *po, uint32_t r);

/* L under `lim` at the estimate r (see the top). */
uint64_t gz_xso_auto_limit(const gz_xso_params_t *p, const gz_xso_limits_t *lim, const gz_xso_payout_t *po, uint32_t r);

/* floor(min(abs_max_share_bp, GZ_XSO_ABS_MAX_SHARE_BP) x output): the most
 * the person may choose. */
uint64_t gz_xso_person_limit(const gz_xso_params_t *p, const gz_xso_payout_t *po);

/* ---- the walk (6.4a steps 1 and 2) ----------------------------------------- */

/* Each output on the member's payout path, top first: the funding output
 * (its payout the distribution), each tree output into the next path
 * transaction (a tree payout), the channel output (the channel payout). */
#define GZ_XSO_OUT_UNSPENT      0   /* unspent, or spent only in a mempool (a contest, step 3) */
#define GZ_XSO_OUT_PATH         1   /* spent by the confirmed path transaction below it */
#define GZ_XSO_OUT_PAID         2   /* spent by its own payout, confirmed */
#define GZ_XSO_OUT_ELSEWHERE    3   /* spent by another confirmed transaction (the host's commitment...) */

#define GZ_XSO_WALK_DUE   1         /* *at: the output whose payout is due */
#define GZ_XSO_WALK_PAID  2         /* *at: the payout that paid the member */
#define GZ_XSO_WALK_ENDED 3         /* *at: the output another transaction took (record the result) */
#define GZ_XSO_WALK_BAD   0         /* no outputs, a path state past the last output, or an unknown state */

int gz_xso_walk(const uint8_t *state, size_t n, size_t *at);

/* ---- one payout's procedure ------------------------------------------------- */

#define GZ_XSO_MAX_SERVERS 8
/* The wallet's own children on one payout, remembered and saved in
 * payout_hold field 16 (fix round 1, reviews A M2 and B M2), in the order
 * signed. Fix round 3 (D-350-9): the wallet never makes a second child at the
 * same fee (a push at the same fee sends the held child's bytes again), and
 * each new child takes at least the relay increment more than the one before
 * (gz_xso_child_signed), so the order signed is the order of fees and each
 * child's package replaces every earlier one's. The list is never full for a
 * new child: past this many levels the first, the cheapest, goes; the held
 * child, pushed every tip, replaces it, so reported it is not a hold at once
 * (D-350-10 as narrowed in fix round 4), and a hold by the stuck rule only if
 * it stays. No child is ever refused for room. */
#define GZ_XSO_MAX_OWN 256

#define GZ_XSO_CONTEST_NONE       0
#define GZ_XSO_CONTEST_COMPETITOR 1   /* journal.md payout_hold field 4 */
#define GZ_XSO_CONTEST_OCCUPANT   2

/* What one of the wallet's own servers says at this tip. Only a server that
 * answered and reports no conflict (or only one of the wallet's own
 * children) counts towards the output being clear: a server that did not
 * answer may simply have failed. A conflict it reports counts either way. */
typedef struct {
    uint8_t answered;          /* answered at this tip with a fee estimate */
    uint32_t estimate;         /* sat/kvB */
    uint8_t conflict;          /* GZ_XSO_CONTEST_*: what it sees on the output or the payout */
    uint8_t txid[32];          /* the conflicting transaction (a competitor's spend, an occupant child) */
    uint64_t pkg_fee;          /* the conflicting package's whole fee, as this server reports it (above GZ_XSO_MAX_MONEY: no report) */
    uint32_t pkg_vsize;        /* and its vsize (0: no report) */
    uint8_t host_commitment;   /* the competitor is the host's commitment on the channel output */
    uint8_t own_step;          /* the engine's to set, never a server's: the competitor is a tree step this wallet sent, in a
                                * package no dearer than one it sent it in (exit.md 6.3; D-solo4c-5) */
} gz_xso_server_t;

typedef struct {
    uint32_t tip;
    uint8_t n_servers;
    gz_xso_server_t srv[GZ_XSO_MAX_SERVERS];
    uint8_t confirmed;         /* the payout, or a conflicting spend, is confirmed: the procedure ends */
    uint8_t can_sign;          /* the wallet runs unlocked with its bump port: a child may be signed */
    uint8_t owed_known;        /* b told (gz_xe_set_owed) */
    uint64_t owed_sat;         /* b */
    uint64_t fee_cap;          /* the absolute fee cap in sat (0: GZ_FC_DEFAULT_SAT) */
} gz_xso_obs_t;

/* The state of one payout. The first block is journal.md's payout_hold
 * (0x0007002e) and survives a restart; the rest is memory. */
typedef struct {
    gz_xso_payout_t po;
    /* payout_hold */
    uint8_t recorded;          /* a payout_hold record exists */
    uint8_t first_contest;     /* field 4 */
    uint32_t first_tip;        /* field 6 */
    uint64_t z;                /* field 8: the holder's highest package rate seen, sat/kvB */
    uint64_t h;                /* field 10: H */
    uint64_t chosen;           /* field 12 */
    uint8_t request_id[16];    /* field 14 */
    uint8_t own[GZ_XSO_MAX_OWN][32];   /* field 16: the txid of every child the wallet signed on it */
    uint32_t n_own;
    uint8_t live;              /* field 18 (present while live): a hold is live */
    uint8_t live_contest;      /*   its contest (a competitor once seen stays one) */
    uint32_t live_since;       /*   the tip it started at */
    uint8_t live_raised;       /*   the pin rose above the person's amount: alerted once */
    /* memory */
    uint32_t sent_tip;         /* first sent this incarnation (0: not yet) */
    uint32_t sign_tip;         /* the tip of the last automatic signing, or of the first send */
    uint32_t tries;            /* automatic children signed (a start counts H > 0 as one) */
    uint64_t child_fee;        /* the fee of the child the wallet pushes now; 0: the anchor-only child */
    uint8_t asked;             /* the person was asked (Off spent, or the fee cap); once */
    uint64_t asked_fee;        /* the fee the cap refused */
    uint8_t live_txid[32];     /* the conflict last agreed on while live */
    uint8_t live_servers;      /* bitmap of the servers that agreed */
    uint32_t cand_since;       /* an agreed conflict on the output not (yet) a hold, since when, whatever
                                * its txid (fix round 4); reset only when hold_servers servers report the
                                * output clear for stuck_conflict_blocks blocks */
    uint8_t cand_set;
    uint32_t clear_since;      /* the output clear (hold_servers say so, none agree on a conflict) since */
    uint8_t clear_set;
    uint8_t unconf_txid[32];   /* the last one-server conflict logged */
    uint8_t unconf_set;
    uint8_t yielded;           /* the host's commitment paying b let through (logged once) */
    uint8_t done;              /* confirmed: nothing more */
} gz_xso_state_t;

/* GZ_XSO_OK, or GZ_XSO_ARGUMENT for a NULL, a payout kind other than the
 * three, no output, or a leaf form that is not the solo tree's. */
#define GZ_XSO_OK            0
#define GZ_XSO_ARGUMENT      1
#define GZ_XSO_NOT_HELD      2   /* local-api.md 16.3a `not_held` */
#define GZ_XSO_EXPIRED       3   /* `preview_expired` */
#define GZ_XSO_MISMATCH      4   /* `confirm_mismatch` */
#define GZ_XSO_NOT_POSSIBLE  5   /* `not_possible` */
#define GZ_XSO_NO_SIGN       6   /* the wallet cannot sign now (locked) */
#define GZ_XSO_OVER_CAP      7   /* `over_fee_cap`: the payout's fee and the amount above the absolute fee cap */
#define GZ_XSO_BELOW_HELD    8   /* `below_held`: below `least`, the held child (H, its last, the choice) plus the relay increment */

int gz_xso_init(gz_xso_state_t *st, uint8_t leaf_form, const gz_xso_payout_t *po);

/* What to do now. */
#define GZ_XSO_ACT_NONE    0   /* send nothing new (the caller still rebroadcasts what it sent) */
#define GZ_XSO_ACT_SEND    1   /* send the payout with its anchor-only child */
#define GZ_XSO_ACT_CHILD   2   /* sign and send a child on the member's own output paying `fee` */
#define GZ_XSO_ACT_RESEND  3   /* send the payout with the child the wallet already holds (child_fee) */

/* Events: a log entry (the journal's diagnostics trace) and/or an alert
 * (an attention item and event on the local API). */
#define GZ_XSO_EV_HOLD         1   /* log + alert: exit_payout_held */
#define GZ_XSO_EV_RESOLVED     2   /* log + alert: exit_payout_hold_resolved */
#define GZ_XSO_EV_UNCONFIRMED  3   /* log only (D-solo4-3): one server reports a conflict */
#define GZ_XSO_EV_ASK          4   /* log + alert: exit_payout_ask (Off spent, or the fee cap) */
#define GZ_XSO_EV_YIELD        5   /* log only: the host's commitment pays b, not bid against */
#define GZ_XSO_EV_RAISED       6   /* log + alert: a live hold's pin rose above the person's amount */

typedef struct {
    uint8_t kind;              /* GZ_XSO_EV_* */
    uint8_t log, alert;        /* where it goes */
    uint32_t tip;              /* the time: the tip it was seen at */
    uint8_t payout_txid[32];
    uint8_t contest;           /* GZ_XSO_CONTEST_* */
    uint64_t z;                /* the holder's package rate, sat/kvB */
    uint8_t servers;           /* bitmap of the servers that agreed */
    uint8_t action;            /* GZ_XSO_ACT_* taken at that tip */
    uint64_t fee;              /* the fee of that action (or the one refused, for an ask) */
} gz_xso_event_t;

#define GZ_XSO_MAX_EVENTS 4

typedef struct {
    uint8_t action;            /* GZ_XSO_ACT_* */
    uint64_t fee;              /* for CHILD: what the child takes from the member's output */
    uint8_t automatic;         /* 1: an automatic child (H rose to `fee`); 0: the person's */
    uint8_t save;              /* payout_hold changed: save it before the broadcast */
    uint8_t verdict;           /* the fee cap's (GZ_FC_*), for a CHILD or an ask */
    uint32_t estimate;         /* r used (0: none) */
    uint8_t n_ev;
    gz_xso_event_t ev[GZ_XSO_MAX_EVENTS];
} gz_xso_decision_t;

/* The tip's decision for one payout (the walk's due payout). */
int gz_xso_tip(const gz_xso_params_t *p, const gz_xso_limits_t *lim, gz_xso_state_t *st, const gz_xso_obs_t *obs,
               gz_xso_decision_t *d);

/* The caller signed a child on this payout (a CHILD decision's): its txid,
 * remembered so that a server reporting it is never taken for a conflict,
 * and the fee it takes. 1: remembered as the newest (a txid already known:
 * nothing changes; a full list: the first, cheapest, dropped, see
 * GZ_XSO_MAX_OWN); payout_hold (field 16) must be saved with it, in the
 * child's exit_spend batch, before its first broadcast. 0: a NULL, or a new
 * txid whose fee is below the child already signed plus the relay increment
 * (incr_relay x (payout + child vsize)), such as a fresh txid at the same fee:
 * it is not recorded and must never be broadcast; the wallet pushes the held
 * child's bytes again instead (fix round 3, D-350-9; Bitcoin Core forgets its
 * rejections at every block, so the same bytes are judged again each tip). */
int gz_xso_child_signed(const gz_xso_params_t *p, gz_xso_state_t *st, const uint8_t txid[32], uint64_t fee);

/* ---- the person's choice (local-api.md 16.3a) ------------------------------- */

typedef struct {
    uint32_t tip;              /* the tip it was made at: it expires at the next */
    uint8_t has_y;             /* Y known (two servers answered and agree on the conflict) */
    uint64_t y;                /* end_now_sat: the amount a confirm must name, max(Y, least) (fix round 3) */
    uint64_t held;             /* the child the wallet already holds (max of H, its child, the choice); 0 none */
    uint64_t least;            /* the least a new child may take: held + the relay increment (1 with none) */
    uint8_t covered;           /* Y <= held: the held child, pushed every tip, already pays enough; no payment needed */
    uint64_t ordinary;         /* o(r) */
    uint64_t limit;            /* limit_sat: the person's 25% */
    uint8_t possible;          /* a confirm of y (no Y: of least) passes the same judgement the
                                * confirm makes (gz_xso_confirm's MISMATCH, NOT_POSSIBLE, BELOW_HELD) */
    uint64_t z;                /* held_until (sat/kvB) */
    uint32_t estimate;         /* r, 0 none */
    uint8_t servers;           /* the agreeing servers */
    uint8_t contest;
    uint8_t over_cap;          /* f_p + Y above the absolute fee cap: a confirm answers OVER_CAP */
} gz_xso_preview_t;

/* GZ_XSO_OK and *pv; GZ_XSO_NOT_HELD with no live hold at this tip (fewer
 * than hold_servers report the same conflict; the history alone is not one). */
int gz_xso_preview(const gz_xso_params_t *p, const gz_xso_state_t *st, const gz_xso_obs_t *obs, gz_xso_preview_t *pv);

/* The person's confirm at obs->tip of `amount` against preview `pv`. The
 * core never trusts `pv` for an amount (fix round 1, review A M1, review B
 * H1): it recomputes the preview from `st` and `obs` and checks the amount
 * against its own figures. OK: *d is a CHILD of exactly `amount` (automatic
 * 0, verdict GZ_FC_WITHIN), field 12 raised and saved; else EXPIRED (another
 * tip), NOT_HELD (no live conflict now), MISMATCH (the preview's Y is not the
 * live y, or the amount is not the live y; with no live Y, a preview that had
 * one, or an amount outside 1..limit), NOT_POSSIBLE (the live y above the
 * core's own limit, floor(min(abs_max_share_bp, 25%) x output); never for
 * room, fix round 2), BELOW_HELD (with no Y, an amount below `least`),
 * OVER_CAP (f_p + amount above the absolute fee cap), NO_SIGN (the wallet
 * cannot sign). Nothing changes on a refusal. The preview's `possible` is
 * the same judgement of the same amount (fix round 3, review A RM3), and
 * `over_cap` the same cap test, so a confirm of the preview's own y never
 * meets a refusal the preview did not show. */
int gz_xso_confirm(const gz_xso_params_t *p, gz_xso_state_t *st, const gz_xso_obs_t *obs, const gz_xso_preview_t *pv,
                   uint64_t amount, const uint8_t request_id[16], gz_xso_decision_t *d);

/* ---- payout_hold (journal.md 9.1, 0x0007002e) ------------------------------- */

#define GZ_XSO_REC_HOLD 0x0007002eu

/* The record's bytes for `st` under `scope`: its length, or 0 if `cap` is short. */
size_t gz_xso_hold_encode(const uint8_t scope[32], const gz_xso_state_t *st, uint8_t *buf, size_t cap);
/* Read a record back into `st` (initialised for the same payout): 1, or 0
 * for a corrupt record, another payout, or an H or a choice above 25% of the
 * member's output (GZ_XSO_ABS_MAX_SHARE_BP). Z, H and the choice are never
 * lowered by it; a recorded H counts as one try; every own child (field 16)
 * is remembered again; a live hold (field 18) stays live, so it is neither
 * alerted again nor ends without its resolved event. */
int gz_xso_hold_decode(const uint8_t *bytes, size_t len, uint8_t scope[32], gz_xso_state_t *st);

/* The log entry's text: printable ASCII, never a secret (txids, heights,
 * rates, the servers' bitmap and the action). The length written, 0 if
 * `cap` is short. */
size_t gz_xso_log_text(const gz_xso_event_t *ev, char *buf, size_t cap);

#endif

/* The host's recovery in a design-2 solo tree, first part (docs/design-2026-12/
 * HOST-RECOVERY.md; spec/exit.md 4.4a, 7.2 to 7.4, H6, H19, H20;
 * safety-rule.md H22). Built on tentative owner decisions (2026-12-07); to be
 * compared with the owner's final answers.
 *
 * From the end date E every shared output still unspent pays the members
 * their whole capacity. So for every member the host publishes, before E, the
 * tree path and then its own latest commitment of that member's channel. Its
 * coins are then in an output only the host can spend, with no end date.
 * Every one of those transactions is already signed; this file signs nothing,
 * and it builds no spend of the outputs it lists (that needs signer purpose
 * 0x0615, which does not exist: D-hostrec-1).
 *
 * One action at a time. The caller builds the plan once, sets the state up
 * (gz_xhr_init, or gz_xhr_restore from the saved record), and for every new
 * tip, and after every start:
 *     gz_xhr_round(x);
 *     while (gz_xhr_next(x, &view, &act) != GZ_XHR_NONE) do act;
 * A GZ_XHR_SAVE is done by writing gz_xhr_encode's bytes durably and then
 * calling gz_xhr_saved; until then nothing else is ever returned, so nothing
 * is sent that is not saved. A failed write: leave it, call again.
 *
 * What the chain or a source says is never an error, and it never makes a
 * wrong spend possible: a step reported confirmed is still sent again, until
 * the recovery of that channel is GZ_XHR_FINAL_DEPTH deep.
 *
 * [MILESTONE-ONLY] MT-86: test builds alone call this file
 * (core/node/recslot.c). Real 1.0: HOST-RECOVERY.md section 5, parts 3 to 6
 * (the sweeps, the payments in flight), and the solo switch.
 *
 * Pure core: strict C11, no allocation, no I/O, no writable data. */
#ifndef GAZPACHO_EXIT_HOSTREC_H
#define GAZPACHO_EXIT_HOSTREC_H

#include "gazpacho/exit_engine.h"
#include "gazpacho/exit_force.h"

#define GZ_XHR_FINAL_DEPTH 144u      /* D-hostrec-6: settled, and no longer sent, at this depth */
#define GZ_XHR_NOTICE_EARLY 1008u    /* D-hostrec-3: the notice goes this many blocks before H6's date */
#define GZ_XHR_MAX_COMMIT 4096u      /* a signed host commitment: at most 30 payments on it */
/* the member's commitments the host may see: latest, previous, and every version of the one it took back
 * (channel_hostpub.h's GZ_CHHP_MAX_THEIRS; the node asserts they are equal) */
#define GZ_XHR_MAX_THEIRS 10u

/* ---- the plan: the held solo tree, signed ------------------------------- */

typedef struct {
    int16_t parent;                  /* -1: the root */
    uint8_t txid[32];
    uint32_t in_vout, anchor_vout;
    uint64_t in_amount, fee;         /* the output it spends; the fee fixed at signing */
    uint32_t vsize;
    uint16_t len;
    uint8_t tx[GZ_XE_MAX_SIGNED];    /* signed */
    uint8_t payout[32];              /* the payout from E of the output it spends (the root: the distribution) */
} gz_xhr_node_t;

typedef struct {
    uint16_t node;                   /* the tree transaction that pays its channel */
    uint32_t vout;
    uint64_t capacity;
    uint8_t depth;                   /* tree transactions from the root to `node`, both counted */
    uint8_t payout[32];              /* its channel payout from E */
} gz_xhr_seat_t;

/* Large: allocate it. */
typedef struct {
    uint8_t scope[32];
    uint32_t end_height, wind_down;  /* E, E_wd */
    gz_xf_consts_t k;                /* S_spare 0: a solo tree has no spare output */
    uint32_t n;
    uint16_t n_nodes;
    gz_xhr_seat_t seat[GZ_TREE_MAX_MEMBERS];
    gz_xhr_node_t node[GZ_TREE_MAX_NODES];
} gz_xhr_plan_t;

typedef enum {
    GZ_XHR_OK = 0,
    GZ_XHR_E_ARGUMENT,
    GZ_XHR_E_FORM,                   /* not a solo tree (D-hostrec-10) */
    GZ_XHR_E_TREE,                   /* a tree transaction or a channel output is not what a solo tree has */
    GZ_XHR_E_SIGNATURE,              /* a signature does not verify: this factory must not be funded */
    GZ_XHR_E_PAYOUTS,                /* the payouts are not this tree's, one per shared output, at one E */
    GZ_XHR_E_DATES,                  /* E_wd past a member's last start, or E too close to zero */
    GZ_XHR_E_RECORD                  /* a corrupt record, or another factory's */
} gz_xhr_err_t;

/* The plan from the tree the host holds and sigs[i], node i's signature, and
 * its payouts to `scripts` (the members'), whose lock time is E: the host
 * tells a payout on chain from any other spend by its txid. `buf`: work space
 * of GZ_PAYOUT_TX_MAX bytes. `verify` is the program's BIP 340 check, as
 * gz_xe_tree_in_t's; required. On any error `out` is zeroed. */
gz_xhr_err_t gz_xhr_plan(const uint8_t scope[32], const gz_tree_t *t, const uint8_t (*sigs)[64], const gz_payouts_t *ps,
                         const uint8_t (*scripts)[34], uint8_t *buf, size_t cap, uint32_t wind_down, const gz_xf_consts_t *k,
                         int (*verify)(void *ctx, const uint8_t *signed_tx, size_t len, uint64_t amount,
                                       const uint8_t script[34]),
                         void *verify_ctx, gz_xhr_plan_t *out);

/* ---- what the host knows now --------------------------------------------- */

/* The confirmed spend of one output, as the source reports it. */
typedef struct {
    uint32_t height;                 /* 0: none confirmed */
    uint32_t conf;                   /* its confirmations as the source counts them now, its own block one, told again
                                      * as the count changes up to GZ_XHR_FINAL_DEPTH. Depth is this count, never the tip
                                      * less a height told earlier (exit.md, Watches; rev443g L-1): a source late with a
                                      * reorganisation still names the old height while the tip goes on */
    uint8_t txid[32];
} gz_xhr_spend_t;

/* A commitment of the member's that the host knows (HOST-RECOVERY.md R7, R8). */
typedef struct {
    uint8_t txid[32];
    uint8_t revoked;
    uint32_t vout;                   /* the host's to_remote on it */
    uint64_t value;
    uint32_t n_payments;             /* payment outputs on it (R7a, R7b; R8) */
} gz_xhr_theirs_t;

/* Member m's channel, read from the journal again for every call: the
 * channel library's gz_chhp_read fills the same facts. */
typedef struct {
    uint8_t present;                 /* a completed commitment is in the journal */
    uint8_t stopped;                 /* the channel's stop is saved: nothing more is signed */
    uint8_t behind;                  /* proven behind (channel.md 12.2) */
    uint8_t may_publish;             /* H22: gz_pay_may_force's answer */
    uint8_t now;                     /* its channel failed, or its close request is saved: no waiting (H6) */
    uint64_t own_n;                  /* the latest completed commitment */
    uint64_t secrets_below;          /* every number below this has given its revocation secret away */
    uint8_t own_txid[32];
    const uint8_t *tx;               /* it, signed */
    size_t len;
    uint32_t local_vout, local_delay;   /* the host's delayed output on it */
    uint64_t local_value;
    uint64_t balance;                /* the member's balance b on it */
    uint32_t n_payments;             /* payment outputs on it (R5, R6) */
    uint32_t n_theirs;
    gz_xhr_theirs_t theirs[GZ_XHR_MAX_THEIRS];
} gz_xhr_chan_t;

typedef struct {
    uint8_t synced;                  /* the source says it is at the tip: only then is a loss, or a depth, decided. A
                                      * date waits for no source (exit.md 4.6: silent servers never make it late) */
    uint32_t tip;                    /* the counted tip, T_view: for the order of sends alone; never for a date, and
                                      * no depth is counted from it (gz_xhr_spend_t.conf) */
    /* T_dl (exit.md 4.6): the height every date is judged by. 0: not known. Then no notice, no start and no loss is
     * decided, and an alert says so for every member not yet started; what has started goes on.
     * THE CALLER'S CONTRACT (exit_tdl.h; HOST-RECOVERY.md 4.1): gz_tdl_now's answer, held by gz_tdl_cap at the earliest
     * last start of a member not started. The engine repairs one wrong height (D-hostrec-13), not these: one too low at
     * the notice, or two too low running, make the true lead shorter than 144; one too high in every second round holds
     * the start back. So the caller saves the highest counted tip and never goes back below it over a restart, gives 0
     * until its view has reached it again (or the clock may speak), and follows no tip that comes and goes. */
    uint32_t t_dl;
    uint32_t funding_height;         /* 0: not confirmed */
    uint64_t estimate;               /* sat per 1,000 vbytes; 0: unknown */
    uint64_t fee_cap;                /* the setting; 0: the default (feecap.h) */
    const gz_xhr_spend_t *in;        /* [n_nodes]: the spend of the output node i spends */
    const gz_xhr_spend_t *out;       /* [n]: the spend of member m's channel output */
    const gz_xhr_chan_t *chan;       /* [n] */
} gz_xhr_view_t;

/* ---- the state ------------------------------------------------------------ */

/* The saved half, per member. The heights are T_dl's; 0 means not yet. */
typedef struct {
    uint32_t noticed_at;             /* the notice: saved before it is sent */
    uint32_t noticed_low;            /* a T_dl below it, until the next one tells which was wrong; 0 none (D-hostrec-13) */
    uint32_t started_at;
    uint32_t loss_at;                /* the loss on record now; 0 again if it proves false (D-hostrec-12) */
    uint8_t told;                    /* the notice was sent: no start at the end of life without it */
    uint8_t loss_void;               /* a loss was recorded and is not true: LOSS_VOID is due */
    uint8_t chosen;                  /* the commitment to publish is chosen: */
    uint64_t chosen_n;
    uint8_t chosen_txid[32];
} gz_xhr_member_t;

typedef struct {
    const gz_xhr_plan_t *p;
    gz_xhr_member_t m[GZ_TREE_MAX_MEMBERS];
    uint8_t dirty;                   /* the saved half has changed and is not saved */
    /* not saved: what this run, or this round, has done */
    uint8_t told[GZ_TREE_MAX_MEMBERS], loss_told[GZ_TREE_MAX_MEMBERS], void_told[GZ_TREE_MAX_MEMBERS],
        deep_told[GZ_TREE_MAX_MEMBERS];
    uint8_t node_sent[GZ_TREE_MAX_NODES], chan_sent[GZ_TREE_MAX_MEMBERS], stop_asked[GZ_TREE_MAX_MEMBERS],
        alerted[GZ_TREE_MAX_MEMBERS];
} gz_xhr_t;

gz_xhr_err_t gz_xhr_init(gz_xhr_t *x, const gz_xhr_plan_t *p);
void gz_xhr_round(gz_xhr_t *x);

/* Why a member's commitment is not published, or what the chain shows. */
typedef enum {
    GZ_XHR_WHY_NONE = 0,
    GZ_XHR_WHY_NO_COMMIT,            /* the journal holds none, or not one the tree's channel output funds */
    GZ_XHR_WHY_BEHIND,               /* proven behind, or a restore that cannot show it is the latest (H22) */
    GZ_XHR_WHY_REVOKED,              /* its secret has left: never sent */
    GZ_XHR_WHY_ROLLED_BACK,          /* older than, or another than, the one already chosen */
    GZ_XHR_WHY_OLD_STATE,            /* the member published a revoked commitment: the penalty is due (part 6) */
    GZ_XHR_WHY_UNKNOWN_SPEND,        /* a shared output was spent by a transaction the host does not know */
    GZ_XHR_WHY_NO_DATE               /* the caller gave no T_dl: nothing starts */
} gz_xhr_why_t;

typedef enum {
    GZ_XHR_NONE = 0,                 /* nothing more this round */
    GZ_XHR_SAVE,                     /* write gz_xhr_encode's bytes, then gz_xhr_saved */
    GZ_XHR_NOTICE,                   /* tell the member (force_notice): force_from, force_by, why_notice */
    GZ_XHR_STOP,                     /* stop the member's channel, durably; the view then says `stopped` */
    GZ_XHR_SEND,                     /* broadcast tx, with child if child_len */
    GZ_XHR_LOSS,                     /* write end_loss (gz_xf_end_loss_encode): capacity, balance, height */
    GZ_XHR_ALERT,                    /* tell the operator: why */
    GZ_XHR_LOSS_VOID                 /* the member's end_loss was not true: record that it is withdrawn */
} gz_xhr_kind_t;

typedef struct {
    gz_xhr_kind_t kind;
    uint32_t member;                 /* a SEND of a tree step: the first member it is for */
    int32_t node;                    /* SEND: the tree step, or -1 for the member's commitment */
    const uint8_t *tx;               /* SEND: into the plan or the view */
    size_t len;
    uint8_t txid[32];
    uint8_t child[GZ_XE_CHILD_LEN];  /* SEND: the anchor-only child */
    uint8_t child_len;               /* 0: sent alone */
    uint64_t fee, vsize;             /* SEND: of what is sent, child and all */
    uint8_t over_cap;                /* SEND: the fee, fixed at signing, is above the cap (FC-0: sent all the same) */
    uint64_t short_sat;              /* SEND: how much more the estimate asks than this pays (D-hostrec-8) */
    uint32_t force_from, force_by;   /* NOTICE */
    uint8_t why_notice;              /* NOTICE: GZ_XF_WHY_* */
    uint64_t capacity, balance;      /* LOSS */
    uint32_t height;                 /* LOSS */
    gz_xhr_why_t why;                /* ALERT */
} gz_xhr_act_t;

gz_xhr_kind_t gz_xhr_next(gz_xhr_t *x, const gz_xhr_view_t *v, gz_xhr_act_t *act);
void gz_xhr_saved(gz_xhr_t *x);

/* The last T_dl at which member m's recovery may start (exit.md 4.4a's
 * host_force_by, for the tree steps the view shows missing). 0: bad arguments. */
uint32_t gz_xhr_force_by(const gz_xhr_t *x, const gz_xhr_view_t *v, uint32_t m);

/* ---- where the host's coins are ------------------------------------------ */

typedef enum {
    GZ_XHR_AT_TREE = 0,              /* still under a shared output: E takes it */
    GZ_XHR_AT_LOCAL,                 /* the host's commitment confirmed: its delayed output */
    GZ_XHR_AT_REMOTE,                /* the member's latest commitment confirmed: the host's to_remote */
    GZ_XHR_AT_OLD,                   /* a revoked commitment confirmed: to_remote, and the penalty (part 6) */
    GZ_XHR_AT_CLOSED,                /* the funding was spent by another transaction all signed: the close */
    GZ_XHR_AT_PAYOUT,                /* a payout from E: the members have it */
    GZ_XHR_AT_UNKNOWN
} gz_xhr_place_t;

typedef struct {
    gz_xhr_place_t place;
    uint8_t final;                   /* GZ_XHR_FINAL_DEPTH deep */
    uint32_t height;                 /* it confirmed at */
    uint8_t txid[32];                /* AT_LOCAL, AT_REMOTE, AT_OLD: the output only the host can spend */
    uint32_t vout;
    uint64_t value;                  /* 0: not known (the journal no longer has that commitment) */
    uint32_t spend_from;             /* the first block that may hold its spend */
    uint32_t payments;               /* payment outputs on it, each with its own deadline: the host's part of them is
                                      * not in `value` and not safe yet (R5 to R7b, part 4). `value` 0: not known */
} gz_xhr_where_t;

/* 1, or 0 for bad arguments (`out` zeroed). */
int gz_xhr_where(const gz_xhr_t *x, const gz_xhr_view_t *v, uint32_t m, gz_xhr_where_t *out);

/* ---- the record: host_recovery (D-hostrec-9) ------------------------------ */

/* Fields (TLV, big-endian): 0 scope (32); 2 E (u32); 4 E_wd (u32); 6 B, A,
 * M_host, the notice lead (4 x u32); 8 the members in order, each: noticed_at,
 * noticed_low, started_at, loss_at (u32 each), told, loss_void, chosen (u8
 * each), chosen_n (u64), chosen_txid (32). Journal type GZ_REC_STATE
 * (gazpacho/node_rec.h). */
#define GZ_XHR_MEMBER_LEN 59u
#define GZ_XHR_RECORD_MAX (128u + GZ_XHR_MEMBER_LEN * GZ_TREE_MAX_MEMBERS)
size_t gz_xhr_encode(const gz_xhr_t *x, uint8_t *buf, size_t cap);
/* The state after a start. GZ_XHR_E_RECORD, with `x` zeroed, for a record
 * that is corrupt, not this plan's, or impossible (a commitment chosen before
 * the start, a start before the notice). */
gz_xhr_err_t gz_xhr_restore(gz_xhr_t *x, const gz_xhr_plan_t *p, const uint8_t *bytes, size_t len);

#endif

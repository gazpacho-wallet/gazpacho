/* The host's forcing scheduler, design 2 (spec/exit.md 4.4 and 9, H6 and
 * H20; journal.md 9.1 force_plan and end_loss; DESIGN-2-BUILD.md 4.1 piece
 * H2). Built on tentative owner decisions (2026-12-07); to be compared with
 * the owner's final answers.
 *
 * For every member m the host computes, from its own constants and m's
 * missing tree steps (exit.md 4.4):
 *
 *   host_spare_by(m)    = E - (B - 1) - S_spare - (n_tree(m) + 1)*A - M_host
 *   host_force_by(m)    = E - (B - 1) - n_host(m)*A - M_host,  n_host = n_tree + 1
 *   host_stop_credit(m) = host_force_by(m) - PAY_STOP
 *   notice_at(m)        = host_spare_by(m) - FORCE_NOTICE_LEAD
 *
 * and then, block by block:
 *   - from notice_at(m) (at once if its channel failed), m still in and not
 *     asking to leave: tell m once (force_notice, kind 257, below) that it will be forced out unless it
 *     moves, leaves or closes first (the advance notice, owner row 240).
 *     The notice's height is saved in force_plan before the notice is sent;
 *   - forcing m out (its path, then the host's latest co-signed commitment,
 *     H6/H19) starts only at a tip no later than host_force_by(m);
 *     - end of life: the notice saved at a block before this one,
 *       FORCE_NOTICE_LEAD blocks since it (never shortened), and
 *       host_spare_by(m) and E_wd reached; so a member is never told and
 *       forced out at end of life in the same block;
 *     - m asked to leave (CH-21): at once, no notice, once the request is
 *       saved in force_plan (gz_xf_request, below; H-4);
 *     - its channel failed (13.3): at once, the notice in the same block,
 *       before host_spare_by and E_wd too: the lead is for end-of-life
 *       forcing only, since the host's HTLC deltas toward m (H18,
 *       (n + 1)A + (B - 1) + M_host) leave no room for it (decision review
 *       row 250, 2026-12-10). A start
 *     after host_force_by(m) could not bury the commitment before the
 *     member's channel payout is valid at E and would race it (H6 MUST
 *     start by host_force_by; H20): it never happens, whatever the reason
 *     (a late notice, a host that was off, a late request to leave). The
 *     member then keeps its own exit and its payouts;
 *   - at host_force_by(m), m not yet forced out: record end_loss, the
 *     capacity, m's balance and the spare (the host stands to lose capacity
 *     minus balance and the spare to m at E, H20); from host_force_by(m) + 1
 *     end_loss is the only act;
 *   - no new credit toward m from host_stop_credit(m) on.
 *
 * A member's close request (CH-21, H-4; Slice 3, docs/SLICE-3-PLAN.md S3-R1,
 * piece S3-2): received at tip T_recv <= host_force_by(m), m and T_recv are
 * saved in force_plan before the host's first broadcast for m, and only a
 * saved request makes forcing start at once; the host must start no later
 * than min(T_recv + CLOSE_ANSWER_BLOCKS - M_host - n_host(m)*A,
 * host_force_by(m)), so that a commitment m has not revoked confirms by
 * T_recv + CLOSE_ANSWER_BLOCKS. A request received after host_force_by(m)
 * starts nothing and is not saved; one for a member already being forced
 * changes nothing; one from a member with nothing at stake (balance 0,
 * nothing in flight) is deferred to host_spare_by(m), H6's normal forcing.
 * [MILESTONE-ONLY] MT-60: a close request is answered only by forcing m's
 * path and the host's commitment. Real 1.0: early leave's cooperative
 * answer (c1), the departing output at rotation (c2) and the stateless leaf
 * release (b'), docs/full-scope/01-early-leave.md 4.3, 4.4.
 * [MILESTONE-ONLY] MT-72: this core is run only by the regtest driver; the
 * host program does not yet route close_request into gz_xf_request. Real
 * 1.0: the wiring of docs/SLICE-3-PLAN.md 7.1 (the request bound to the
 * sender's own channel, the save checked before gz_xf_due, prev passed to
 * every rebuild, zero_stake from the host's own records), with S3-4.
 *
 * A solo tree (terms.md 4.2b; exit.md 4.4a; SOLO-TREE.md 6, solo-4 part 2c;
 * gz_xf_plan_solo): m's path is its d tree transactions, with no leaf kickoff
 * and no leaf transaction, so n_host = n_tree + 1 is at most d + 1, and there
 * is no spare, so no host_spare_by (0 here) and S_spare must be 0:
 *
 *   host_force_by(m)    = E - (B - 1) - n_host(m)*A - M_host
 *   host_stop_credit(m) = host_force_by(m) - PAY_STOP
 *   notice_at(m)        = min(E_wd, host_force_by(m)) - FORCE_NOTICE_LEAD
 *
 * and end-of-life forcing starts at any tip from E_wd to host_force_by(m),
 * the notice's full lead behind it. exit.md 4.4a names host_force_by both as
 * the first block and as the last, which leaves a host one block; from E_wd
 * on the member has had its whole wind-down, so an earlier start takes
 * nothing from it (D-solo4c-9). All else is as above. No program makes a
 * solo plan yet: no release program loads a solo factory.
 *
 * Pure core: strict C11, no allocation, no I/O, no writable data. The host
 * cannot be checked by a member; a member's safety never depends on this. */
#ifndef GZ_EXIT_FORCE_H
#define GZ_EXIT_FORCE_H

#include <stddef.h>
#include <stdint.h>
#include "gazpacho/tree.h"

/* exit.md 4.3: the constants H6 uses. Every value but S_spare is proposed. */
typedef struct {
    uint32_t B;            /* burial depth, signet 3 */
    uint32_t A;            /* confirmation allowance per transaction, signet 6 */
    uint32_t M_host;       /* M_safe + M_lag, signet 8 */
    uint32_t S_spare;      /* the proposal's spare-liquidity delay (l_stock_csv) */
    uint32_t pay_stop;     /* PAY_STOP, signet 6 (= A) */
    uint32_t notice_lead;  /* FORCE_NOTICE_LEAD: blocks from the notice to forcing, at least 1; a lobby
                            * term, default 144 (about a day; coordinator 2026-12-09, owner row 240) */
} gz_xf_consts_t;

#define GZ_XF_FORCE_NOTICE_LEAD 144u

/* The signet values of exit.md 4.3 with the proposal's S_spare, and the
 * default FORCE_NOTICE_LEAD. */
void gz_xf_consts_signet(gz_xf_consts_t *k, uint32_t s_spare);

typedef enum {
    GZ_XF_OK = 0,
    GZ_XF_ARGUMENT,        /* NULL, no member, too many, a depth of 0 or past the tree's limit, a notice lead of 0 */
    GZ_XF_STEPS,           /* n_tree above d + 2 */
    GZ_XF_TOO_EARLY,       /* E too close to zero for the dates: no date may wrap */
    GZ_XF_CARRY            /* a rebuild's prev is another factory's plan (scope, E, E_wd or member count), or a
                            * saved request would fall after its member's new host_force_by */
} gz_xf_err_t;

/* H6's four dates for one member at end height E with n_tree missing tree steps. */
gz_xf_err_t gz_xf_dates(uint32_t end_height, uint8_t n_tree, const gz_xf_consts_t *k, uint32_t *notice_at,
                        uint32_t *spare_by, uint32_t *force_by, uint32_t *stop_credit);

/* 4.4a's three dates for one member of a solo tree. GZ_XF_ARGUMENT also for an S_spare other than 0. */
gz_xf_err_t gz_xf_dates_solo(uint32_t end_height, uint32_t wind_down, uint8_t n_tree, const gz_xf_consts_t *k,
                             uint32_t *notice_at, uint32_t *force_by, uint32_t *stop_credit);

typedef struct {
    uint32_t member;       /* position, from 0 */
    uint8_t depth;         /* d */
    uint8_t n_tree;        /* its missing tree steps, at most d + 2; d in a solo tree */
    uint32_t notice_at, spare_by, force_by, stop_credit;
    uint8_t notified;      /* the notice was saved (gz_xf_noticed), at notified_at */
    uint32_t notified_at;
    uint8_t requested;     /* m's close request was saved (gz_xf_request), received at requested_at (T_recv) */
    uint32_t requested_at;
} gz_xf_member_t;

/* force_plan (journal.md 9.1, 0x0007001c). Large: allocate it. */
typedef struct {
    uint8_t scope[32];
    uint32_t end_height;   /* E */
    uint32_t wind_down;    /* E_wd: the height the wind-down ends at (no forcing before, H6) */
    gz_xf_consts_t k;
    uint8_t solo;          /* a solo tree's plan (gz_xf_plan_solo; field 14) */
    uint32_t n;
    gz_xf_member_t m[GZ_TREE_MAX_MEMBERS];
} gz_xf_plan_t;

/* The plan for n members of depths depth[i], with n_tree[i] tree steps of
 * each still unconfirmed (NULL: the whole path, d + 2). prev: NULL for the
 * factory's first plan; for a rebuild (n_tree changed), the plan it
 * replaces, whose notices (field 10) and saved close requests (field 12)
 * are carried over member by member, so no rebuild ever drops one (rev266a
 * M-1). prev may be out itself. GZ_XF_CARRY if prev is another factory's
 * plan or a saved request would fall after its member's new host_force_by
 * (the record could not be read back). On every error out is not written
 * at all, so a refused rebuild in place keeps the old plan whole (rev266b
 * M-1); the caller keeps using it. */
gz_xf_err_t gz_xf_plan(const uint8_t scope[32], uint32_t end_height, uint32_t wind_down, const gz_xf_consts_t *k,
                       uint32_t n, const uint8_t *depth, const uint8_t *n_tree, const gz_xf_plan_t *prev,
                       gz_xf_plan_t *out);

/* The same for a solo tree: depth[i] tree steps at most (NULL: all of them), k->S_spare 0. A leaf-pair plan is
 * never carried into it, nor the other way (GZ_XF_CARRY). */
gz_xf_err_t gz_xf_plan_solo(const uint8_t scope[32], uint32_t end_height, uint32_t wind_down, const gz_xf_consts_t *k,
                            uint32_t n, const uint8_t *depth, const uint8_t *n_tree, const gz_xf_plan_t *prev,
                            gz_xf_plan_t *out);

/* Fields (TLV, big-endian): 0 scope (32); 2 E (u32); 4 E_wd (u32); 6 the
 * constants B, A, M_host, S_spare, PAY_STOP, notice lead (6 x u32); 8 the
 * members, each: member (u32), d (u8), n_tree (u8), notice_at, spare_by,
 * force_by, stop_credit (u32 each); 10, only once a notice went out: the
 * notices, each: member (u32), the height it was saved at (u32); 12
 * (appended, Slice 3), only once a close request was saved: the requests,
 * each: member (u32), T_recv (u32); 14 (appended), only in a solo tree's
 * plan: 1 (u8). A leaf pair's record is byte for byte what it was. The length, or 0 if cap is short. */
#define GZ_XF_NOTICE_LEN 8u
#define GZ_XF_REQUEST_LEN 8u
#define GZ_XF_MEMBER_LEN 22u
size_t gz_xf_plan_encode(const gz_xf_plan_t *p, uint8_t *buf, size_t cap);
/* 1, or 0 for a corrupt record: a field missing, short or unknown, no
 * member, members out of order or repeated, an n_tree above d + 2 (d in a
 * solo tree), a field 14 other than 1, a date other than gz_xf_dates (gz_xf_dates_solo) gives from the record's own constants, a notice
 * for no member of the plan, out of order or repeated, or a request for no
 * member of the plan, out of order, repeated, or received after that
 * member's host_force_by (such a request is never saved). */
int gz_xf_plan_decode(const uint8_t *bytes, size_t len, gz_xf_plan_t *out);

/* What the host knows of member m now (from its other engines). */
enum {
    GZ_XF_IN = 0,          /* still in the factory, owed its balance */
    GZ_XF_MOVED,           /* moved to another factory */
    GZ_XF_LEFT,            /* left alone (its own path and commitment) */
    GZ_XF_CLOSED           /* a close it co-signed */
};
typedef struct {
    uint8_t status;        /* GZ_XF_IN, ... */
    uint8_t zero_stake;    /* on the host's own records m's balance is 0 and nothing is in flight: a saved close
                            * request is deferred to host_spare_by(m), H6's normal forcing (CH-21; D-s3spec-12) */
    uint8_t chan_failed;   /* its channel failed (13.3): likewise, and its notice is due at once */
    uint8_t forcing;       /* forcing started */
    uint8_t forced_out;    /* its path and the host's commitment are buried */
    uint8_t loss_recorded; /* end_loss saved */
    uint64_t capacity;     /* its channel capacity (channel_sat) */
    uint64_t balance;      /* its balance on the host's latest co-signed commitment */
    uint64_t spare;        /* its leaf's spare liquidity */
} gz_xf_state_t;

enum {
    GZ_XF_ACT_NOTICE = 1,  /* tell m: forced out at spare_by unless it moves, leaves or closes */
    GZ_XF_ACT_FORCE,       /* start forcing m out (path, then the latest co-signed commitment) */
    GZ_XF_ACT_END_LOSS     /* save end_loss for m */
};
typedef struct {
    uint8_t kind;
    uint32_t member;
} gz_xf_act_t;

/* The actions due at tip for every member of the plan, given st[i] for
 * member p->m[i]; in member order, each member's NOTICE before its FORCE
 * before its END_LOSS (never a NOTICE and a FORCE for one member at once).
 * cap must be at least 3 * p->n. Returns how many (0 for bad arguments).
 * The caller marks a NOTICE done with gz_xf_noticed and saves force_plan
 * before it sends the notice; it marks the others done in st once saved. */
size_t gz_xf_due(const gz_xf_plan_t *p, const gz_xf_state_t *st, uint32_t tip, gz_xf_act_t *out, size_t cap);

/* Mark the notice to p->m[i] saved at tip. A first plan has no notice; a
 * rebuild given its prev carries every notice over (gz_xf_plan).
 * GZ_XF_ARGUMENT if i is past the plan or m was already told (the
 * first notice's height stands). */
gz_xf_err_t gz_xf_noticed(gz_xf_plan_t *p, uint32_t i, uint32_t tip);

/* A close request (CH-21, H-4) for member p->m[i], received at tip t_recv,
 * given st[i] (the caller's state for p->m[i]). The caller maps the request
 * to i only from the authenticated connection's own channel (docs/
 * SLICE-3-PLAN.md 7.1). On GZ_XF_REQ_SAVE the request is in p and
 * gz_xf_due will force on it, so the caller MUST encode and durably save
 * force_plan before it calls gz_xf_due on p again, and if the save fails it
 * MUST reload p from the last saved record (which holds no request) before
 * any gz_xf_due (rev266a L-1): a request is answered only once saved. */
typedef enum {
    GZ_XF_REQ_SAVE = 0,    /* recorded in p: save force_plan before the first broadcast for m (only then does
                            * gz_xf_due start forcing) */
    GZ_XF_REQ_HELD,        /* already saved: nothing changes, the first T_recv stands (a resend) */
    GZ_XF_REQ_LATE,        /* t_recv after host_force_by(m): nothing recorded, nothing starts (H6) */
    GZ_XF_REQ_NOTHING,     /* m is not in, or already being forced or forced out: nothing recorded */
    GZ_XF_REQ_BAD          /* NULL, or i past the plan */
} gz_xf_req_t;
gz_xf_req_t gz_xf_request(gz_xf_plan_t *p, uint32_t i, const gz_xf_state_t *st, uint32_t t_recv);

/* H-4's two dates for the saved request of p->m[i] (exit.md 4.4): start_by,
 * the last tip at which the host may start answering, min(T_recv +
 * CLOSE_ANSWER_BLOCKS - M_host - n_host(m)*A, host_force_by(m)); due, the
 * tip by which a commitment m has not revoked is confirmed, T_recv +
 * CLOSE_ANSWER_BLOCKS. GZ_XF_ARGUMENT if i is past the plan or no request
 * is saved for m; GZ_XF_STEPS if m's path does not fit the deadline (the
 * floor check, gz_exit_close_answer_ok, would have refused the factory). */
gz_xf_err_t gz_xf_answer_dates(const gz_xf_plan_t *p, uint32_t i, uint32_t *start_by, uint32_t *due);

/* May the host offer member p->m[i] new credit at tip? 0 from
 * host_stop_credit on (H6), and for any member not GZ_XF_IN or being forced. */
int gz_xf_may_credit(const gz_xf_plan_t *p, const gz_xf_state_t *st, size_t i, uint32_t tip);

/* end_loss (journal.md 9.1, 0x0007001e; H20). Fields: 0 scope (32); 2
 * member (u32); 4 capacity (u64); 6 balance (u64), m's on the host's latest
 * commitment, at most the capacity; 8 spare (u64); 10 height (u32). The
 * host stands to lose capacity - balance + spare (exit.md 7.2 item 1). */
#define GZ_XF_END_LOSS_LEN 76u
size_t gz_xf_end_loss_encode(const uint8_t scope[32], uint32_t member, uint64_t capacity, uint64_t balance,
                             uint64_t spare, uint32_t height, uint8_t *buf, size_t cap);
/* 1, or 0 for a corrupt record (also a balance above the capacity). */
int gz_xf_end_loss_decode(const uint8_t *bytes, size_t len, uint8_t scope[32], uint32_t *member, uint64_t *capacity,
                          uint64_t *balance, uint64_t *spare, uint32_t *height);

/* The notice on the wire (messages.md 15.1; PROTOCOL.md 10.1's range 256 to
 * 319): force_notice, kind 257, host to member, scope the factory's lobby
 * identifier. Odd: a hint the member may ignore and never relies on (the
 * lead is the host's courtesy; a member's safety never depends on it).
 * Records (TLV): 2 force_from (u32), the first height the host may start
 * forcing (the notice's height + FORCE_NOTICE_LEAD, or the notice's own for
 * a failed channel); 4 force_by (u32), host_force_by(m); 6 why (u8). */
#define GZ_XF_NOTICE_KIND 257u
enum { GZ_XF_WHY_END_OF_LIFE = 0, GZ_XF_WHY_CHANNEL_FAILED = 1 };
#define GZ_XF_NOTICE_MSG_LEN 15u
/* The length, or 0 for a reason not above, force_from after force_by, or a short cap. */
size_t gz_xf_notice_msg_encode(uint32_t force_from, uint32_t force_by, uint8_t why, uint8_t *buf, size_t cap);
/* 1, or 0 for a field missing or of another size, an unknown even record, a
 * reason not above, or force_from after force_by (unknown odd records are
 * ignored, messages.md 4.2). */
int gz_xf_notice_msg_decode(const uint8_t *bytes, size_t len, uint32_t *force_from, uint32_t *force_by, uint8_t *why);

#endif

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
 *   notice_at(m)        = host_spare_by(m) - notice_lead
 *
 * and then, block by block:
 *   - from notice_at(m), m still in: tell m once that it will be forced out
 *     at host_spare_by(m) unless it moves, leaves or closes first (the
 *     advance notice; see the PR's decisions);
 *   - from host_spare_by(m), never before E_wd unless m asked to leave or
 *     its channel failed: force m out (its path, then the host's latest
 *     co-signed commitment, H6/H19);
 *   - at host_force_by(m), m not yet forced out: record end_loss, the
 *     capacity and the spare the host stands to lose to m at E (H20); a
 *     forcing that has not started is still started (late);
 *   - no new credit toward m from host_stop_credit(m) on.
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
    uint32_t notice_lead;  /* blocks of notice before host_spare_by (WARN_LEAD, signet 36) */
} gz_xf_consts_t;

/* The signet values of exit.md 4.3 with the proposal's S_spare. */
void gz_xf_consts_signet(gz_xf_consts_t *k, uint32_t s_spare);

typedef enum {
    GZ_XF_OK = 0,
    GZ_XF_ARGUMENT,        /* NULL, no member, too many, a depth of 0 or past the tree's limit */
    GZ_XF_STEPS,           /* n_tree above d + 2 */
    GZ_XF_TOO_EARLY        /* E too close to zero for the dates: no date may wrap */
} gz_xf_err_t;

/* H6's four dates for one member at end height E with n_tree missing tree steps. */
gz_xf_err_t gz_xf_dates(uint32_t end_height, uint8_t n_tree, const gz_xf_consts_t *k, uint32_t *notice_at,
                        uint32_t *spare_by, uint32_t *force_by, uint32_t *stop_credit);

typedef struct {
    uint32_t member;       /* position, from 0 */
    uint8_t depth;         /* d */
    uint8_t n_tree;        /* its missing tree steps, at most d + 2 */
    uint32_t notice_at, spare_by, force_by, stop_credit;
} gz_xf_member_t;

/* force_plan (journal.md 9.1, 0x0007001c). Large: allocate it. */
typedef struct {
    uint8_t scope[32];
    uint32_t end_height;   /* E */
    uint32_t wind_down;    /* E_wd: the height the wind-down ends at (no forcing before, H6) */
    gz_xf_consts_t k;
    uint32_t n;
    gz_xf_member_t m[GZ_TREE_MAX_MEMBERS];
} gz_xf_plan_t;

/* The plan for n members of depths depth[i], with n_tree[i] tree steps of
 * each still unconfirmed (NULL: the whole path, d + 2). */
gz_xf_err_t gz_xf_plan(const uint8_t scope[32], uint32_t end_height, uint32_t wind_down, const gz_xf_consts_t *k,
                       uint32_t n, const uint8_t *depth, const uint8_t *n_tree, gz_xf_plan_t *out);

/* Fields (TLV, big-endian): 0 scope (32); 2 E (u32); 4 E_wd (u32); 6 the
 * constants B, A, M_host, S_spare, PAY_STOP, notice lead (6 x u32); 8 the
 * members, each: member (u32), d (u8), n_tree (u8), notice_at, spare_by,
 * force_by, stop_credit (u32 each). The length, or 0 if cap is short. */
#define GZ_XF_MEMBER_LEN 22u
size_t gz_xf_plan_encode(const gz_xf_plan_t *p, uint8_t *buf, size_t cap);
/* 1, or 0 for a corrupt record: a field missing, short or unknown, no
 * member, members out of order or repeated, an n_tree above d + 2, or a date
 * other than gz_xf_dates gives from the record's own constants. */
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
    uint8_t asked_leave;   /* m asked to be closed (CH-21): forcing may start before E_wd */
    uint8_t chan_failed;   /* its channel failed (13.3): likewise */
    uint8_t notified;      /* the notice went out */
    uint8_t forcing;       /* forcing started */
    uint8_t forced_out;    /* its path and the host's commitment are buried */
    uint8_t loss_recorded; /* end_loss saved */
    uint64_t capacity;     /* its channel capacity (channel_sat) */
    uint64_t spare;        /* its leaf's spare liquidity */
} gz_xf_state_t;

enum {
    GZ_XF_ACT_NOTICE = 1,  /* tell m: forced out at spare_by unless it moves, leaves or closes */
    GZ_XF_ACT_FORCE,       /* start forcing m out (path, then the latest co-signed commitment) */
    GZ_XF_ACT_END_LOSS     /* save end_loss for m */
};
typedef struct {
    uint8_t kind;
    uint8_t late;          /* FORCE: started after host_force_by (the spare is lost to m at E) */
    uint32_t member;
} gz_xf_act_t;

/* The actions due at tip for every member of the plan, given st[i] for
 * member p->m[i]; at most cap, in member order, each member's NOTICE before
 * its FORCE before its END_LOSS. Returns how many (0 for bad arguments).
 * The caller marks each act done in st once it is saved. */
size_t gz_xf_due(const gz_xf_plan_t *p, const gz_xf_state_t *st, uint32_t tip, gz_xf_act_t *out, size_t cap);

/* May the host offer member p->m[i] new credit at tip? 0 from
 * host_stop_credit on (H6), and for any member not GZ_XF_IN or being forced. */
int gz_xf_may_credit(const gz_xf_plan_t *p, const gz_xf_state_t *st, size_t i, uint32_t tip);

/* end_loss (journal.md 9.1, 0x0007001e; H20). Fields: 0 scope (32); 2
 * member (u32); 4 capacity (u64); 6 spare (u64); 8 height (u32). */
#define GZ_XF_END_LOSS_LEN 66u
size_t gz_xf_end_loss_encode(const uint8_t scope[32], uint32_t member, uint64_t capacity, uint64_t spare, uint32_t height,
                             uint8_t *buf, size_t cap);
int gz_xf_end_loss_decode(const uint8_t *bytes, size_t len, uint8_t scope[32], uint32_t *member, uint64_t *capacity,
                          uint64_t *spare, uint32_t *height);

#endif

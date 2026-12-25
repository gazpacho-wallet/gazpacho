/* The member's watch on its channel's outputs (spec/channel.md 10, 13.1;
 * spec/exit.md P-1; docs/SLICE-2-PLAN.md SL2-E1b). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 *
 * The penalty file (S3's entries, channel.md 10.1, 10.3a) held in memory, and
 * the one decision the chain port's reports feed: what a spend of a watched
 * output asks for.
 *
 *   - The funding output (the leaf's output 0, CN-1) spent by a revoked host
 *     commitment: every rung of that commitment's ladders on its to_local
 *     and its payment outputs is broadcast, lowest first (a rung is refused
 *     by the chain until its BIP 68 lock, 10.3), and each payment output is
 *     watched, so that the host's HTLC transaction, if it wins the race,
 *     meets its second-stage penalty.
 *   - A watched payment output of a revoked commitment spent by its HTLC
 *     transaction (the fixed txid the member journaled in S1): every rung of
 *     that output's second-stage ladder is broadcast, lowest first.
 *   - The funding output spent by a commitment that is not revoked (the
 *     host's latest or the one before it while its revocation is still owed,
 *     or the member's own): a payment claim per payment output, for the
 *     claim engine (SL2-D3b builds the claims; here they are reported).
 *   - Anything else: reported, nothing broadcast.
 *
 * Pure core: strict C11, no allocation, no I/O. A report may come again (a
 * restart sets every watch again, and the chain view answers each watch
 * anew): every answer is a pure function of the file and the report, so the
 * same report gives the same broadcasts, which the chain treats as one. */
#ifndef GAZPACHO_CHANNEL_WATCH_H
#define GAZPACHO_CHANNEL_WATCH_H

#include "gazpacho/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The penalty file's bounds (rev2nd200 M-2), raised for the ladder
 * profile (10.3a, SL2-B6c): a revocation with no payment takes 4 rungs
 * (about 1,190 bytes), one with two payments above 44,400 sat 14 (about
 * 2,850). At these bounds a channel takes at least 1,000 revocations either
 * way before gz_chw_room refuses (the member then fails closed: no step
 * that may sign); tests/channel/test_rev2nd200.c asserts both. With 4
 * payments in flight each way at every revocation (44 rungs an entry) the
 * rung bound binds after exactly 324 (asserted there too; rev306a L4,
 * D-penladder-11): the channel is then frozen, its money safe and watched,
 * until the member leaves or the factory ends (channel.md 10.3a). The
 * composite node holds its four files apart from the channel part
 * (core/node/internal.h sg_mem_t.files), each below the isolation check's
 * 0x900000 bytes. The penalty file's own storage (SL2-B7) replaces the
 * bound with a disk one. A penalty keeps its fixed fields here and its
 * signed bytes in an arena, at their own length. */
#define GZ_CHW_MAX_ENTRIES 4096u          /* revoked host commitments held */
#define GZ_CHW_MAX_PEN 14336u             /* their penalties (rungs), together: 1,024 x 14 */
#define GZ_CHW_RAW_BYTES (3u * 1024u * 1024u)  /* their signed bytes, together */

typedef enum {
    GZ_CHW_OK = 0,
    GZ_CHW_E_ARG,     /* an entry that is not one commitment's penalties, target 0 first */
    GZ_CHW_E_FULL,    /* no room: the caller fails closed before it can happen (gz_chw_room) */
    GZ_CHW_E_CONFLICT, /* number n held already, with other penalties */
    GZ_CHW_E_FAMILY    /* spec/safety-rule.md 3b (AX-R1): the entry's automatic family is not the penalty
                          family AX-1, or the register compiled in does not admit it; nothing held */
} gz_chw_err_t;

typedef struct {
    uint64_t n;                      /* the host's revoked commitment number */
    uint8_t txid[32];                /* that commitment's txid */
    uint32_t first;                  /* its penalties in pen[] */
    uint16_t count;
} gz_chw_entry_t;

/* A held penalty: gz_ch_penalty_signed_t's fields, its bytes in raw[]. */
typedef struct {
    uint8_t target, htlc;
    uint16_t len;
    uint32_t prev_vout;
    uint32_t off;                    /* its signed bytes: raw[off .. off + len) */
    uint8_t txid[32];
    uint8_t prev_txid[32];           /* the revoked commitment, or (target 2) its HTLC transaction */
    uint64_t in_value, out_value, fee, vsize;
} gz_chw_pen_t;

typedef struct {
    uint8_t funding_txid[32];        /* the channel output: the leaf transaction's ... */
    uint32_t funding_vout;           /* ... output 0 */
    uint32_t n_entries, n_pen, n_raw;
    gz_chw_entry_t e[GZ_CHW_MAX_ENTRIES];
    gz_chw_pen_t pen[GZ_CHW_MAX_PEN];
    uint8_t raw[GZ_CHW_RAW_BYTES];
} gz_chw_file_t;

void gz_chw_init(gz_chw_file_t *f, const uint8_t funding_txid[32], uint32_t funding_vout);
/* 1 when `entries` more revocations, each with the most penalties a
 * commitment can have (GZ_CH_MAX_PENALTY), fit. */
int gz_chw_room(const gz_chw_file_t *f, uint32_t entries);
/* S3's entry: every penalty of the host's revoked commitment n, as the
 * engine's batch carries them (target 0 first; every target 0 and 1 spends
 * one commitment, whose txid the entry takes). The same n again with the
 * same penalties is a no-op (a batch loaded twice); with others, refused. */
gz_chw_err_t gz_chw_add(gz_chw_file_t *f, uint64_t n, const gz_ch_penalty_signed_t *pen, uint32_t count);
/* gz_chw_add with the entry's automatic family as its label says it
 * (gazpacho/autospend.h; spec/safety-rule.md 3b): the watch engine holds,
 * and so broadcasts, only penalties, family AX-1 (GZ_AX_PENALTY), and only
 * while the register compiled in admits it. Any other label, unknown, 0 or a
 * planned family, is refused before anything is read or held
 * (GZ_CHW_E_FAMILY). gz_chw_add is this call with GZ_AX_PENALTY. */
gz_chw_err_t gz_chw_add_family(gz_chw_file_t *f, uint32_t label, uint64_t n, const gz_ch_penalty_signed_t *pen,
                               uint32_t count);
/* The entry for the commitment `txid`, or NULL. */
const gz_chw_entry_t *gz_chw_find(const gz_chw_file_t *f, const uint8_t txid[32]);
/* Penalty i's signed bytes (f->pen[i].len of them), or NULL. */
const uint8_t *gz_chw_raw(const gz_chw_file_t *f, uint32_t i);

/* A commitment that may still be published and is not revoked. */
typedef struct {
    uint8_t txid[32];
    gz_ch_side_t side;               /* whose commitment it is */
    uint64_t n;
    const gz_ch_commit_t *commit;    /* built by the caller; its payment outputs give the claims */
    const gz_ch_state_t *state;
} gz_chw_live_t;

enum {
    GZ_CHW_NONE = 0,       /* not an output this file watches */
    GZ_CHW_BREACH,         /* the funding output spent by a revoked host commitment */
    GZ_CHW_SECOND_STAGE,   /* a revoked commitment's payment output spent by its HTLC transaction */
    GZ_CHW_PENALTY_SPENT,  /* a revoked commitment's output spent by our own penalty */
    GZ_CHW_CLOSE_HOST,     /* the funding output spent by a host commitment not revoked */
    GZ_CHW_CLOSE_OWN,      /* ... by the member's own */
    GZ_CHW_UNKNOWN         /* a watched output spent by a transaction this file does not know */
};

enum { GZ_CHW_ACT_BROADCAST = 1, GZ_CHW_ACT_WATCH, GZ_CHW_ACT_CLAIM };

typedef struct {
    uint8_t kind;                    /* GZ_CHW_ACT_* */
    uint32_t pen;                    /* BROADCAST: the penalty's index in f->pen */
    uint8_t txid[32];                /* WATCH: the outpoint; CLAIM: the commitment */
    uint32_t vout;                   /* WATCH, CLAIM: the output */
    uint8_t htlc;                    /* CLAIM: the payment's index in the state */
    uint8_t offered_by_host;         /* CLAIM */
    uint64_t amount;                 /* CLAIM: the output's value */
    uint32_t cltv;                   /* CLAIM */
    uint8_t hash[32];                /* CLAIM: payment_hash */
} gz_chw_act_t;

#define GZ_CHW_MAX_ACT (GZ_CH_LADDER_RUNGS + 2u * GZ_CH_MAX_HTLC)

typedef struct {
    uint8_t what;                    /* GZ_CHW_* */
    uint64_t n;                      /* BREACH, SECOND_STAGE, CLOSE_*: the commitment's number */
    uint32_t n_act;
    gz_chw_act_t act[GZ_CHW_MAX_ACT];
} gz_chw_out_t;

/* The outpoint (op_txid, op_vout) spent by `spender`. `live` lists the
 * commitments not revoked (at most a few). */
void gz_chw_on_spend(const gz_chw_file_t *f, const gz_chw_live_t *live, uint32_t n_live, const uint8_t op_txid[32],
                     uint32_t op_vout, const uint8_t spender[32], gz_chw_out_t *out);

#ifdef __cplusplus
}
#endif

#endif

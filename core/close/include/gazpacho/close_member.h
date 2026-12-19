/* The member's side of the cooperative close after its checks (spec/close.md
 * draft 3, sections 4, 6.1, 6.6, 7 and 8): the answer to a close_check and
 * the pause it starts, the person's approval, and the close it holds fully
 * signed: its broadcast, its watches and its end at burial (Closed) or by
 * another spend of the funding output buried (Dead).
 *
 * Sans-I/O, one value per factory: the node gives it its view, messages it
 * has verified and chain events; it appends actions (saves, broadcasts,
 * watches) to the node's list. It signs nothing: the node signs the answer
 * (its contribution key, through the signing engine's boundary), and the
 * close's own signature is the signing engine's round (purpose 4).
 *
 * R2 (6.6, 7): a member never unpauses while one of its partial signatures
 * is out on an unresolved attempt. That fact is the signing engine's
 * (gz_sign_partials_out); every call that may unpause is given it.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#ifndef GAZPACHO_CLOSE_MEMBER_H
#define GAZPACHO_CLOSE_MEMBER_H

#include "gazpacho/close.h"
#include "gazpacho/action.h"
#include "gazpacho/event.h"

#include <stddef.h>
#include <stdint.h>

/* Records (journal.md 9.1). */
#define GZ_CLOSE_REC_PLAN      0x00070026u   /* host */
#define GZ_CLOSE_REC_STATUS    0x00070028u   /* both */
#define GZ_CLOSE_REC_APPROVAL  0x000d0028u   /* member */

/* close_status fields. */
#define GZ_CS_F_SCOPE    2u    /* 32 */
#define GZ_CS_F_FUNDING  4u    /* 36: txid (internal order), vout big-endian */
#define GZ_CS_F_TXID     6u    /* 32: the close's txid, internal order */
#define GZ_CS_F_ROUND    8u    /* 32: the round (attempt) that signed it */
#define GZ_CS_F_AMOUNT  10u    /* u64: this member's amount, 0 if no output */
#define GZ_CS_F_STATE   12u    /* u8: GZ_CS_* */
#define GZ_CS_F_HEIGHT  14u    /* u32: confirmed, buried, dead: the height; else 0 */
#define GZ_CS_F_BLOCK   16u    /* 32: the block's hash when known */
#define GZ_CS_F_TX      19u    /* the signed close (odd: an addition to journal.md's fields, so that a
                                * restart broadcasts it without rebuilding it from the round records) */

/* close_status states (journal.md). */
#define GZ_CS_HELD       1u
#define GZ_CS_SENT       2u
#define GZ_CS_SEEN       3u
#define GZ_CS_CONFIRMED  4u
#define GZ_CS_BURIED     5u
#define GZ_CS_DEAD       6u

/* close_approval fields and values (local-api.md 16.5). */
#define GZ_CA_F_SCOPE    2u    /* 32 */
#define GZ_CA_F_VALUE    4u    /* u8 */
#define GZ_CA_F_TIME     6u    /* u64, Unix ms */
#define GZ_CA_WITHDRAWN  0u
#define GZ_CA_APPROVED   1u
#define GZ_CA_DECLINED   2u

#define GZ_CM_MAX_ATTEMPTS 4u  /* closes held (signed attempts of one factory) */
#define GZ_CM_MAX_SIGNED (GZ_CLOSE_MAX_TX + 2u + 1u + 1u + 64u)   /* with the witness: marker, flag, one item of 64 */

typedef struct {
    uint8_t txid[32], round_id[32];
    uint64_t amount;
    uint8_t state;             /* GZ_CS_* */
    uint32_t height;
    uint8_t block[32];
    size_t len;
    uint8_t tx[GZ_CM_MAX_SIGNED];
} gz_cm_close_t;

/* At burial (or Dead), in the batch at `save_at` of `out` that holds the
 * close_status: the node adds its own records (exit_ended with ended_how 6,
 * the bundle's removal) with gz_action_list_save_append. GZ_OK or an error,
 * which fails the step. */
typedef gz_status_t (*gz_cm_end_fn)(void *ctx, const uint8_t scope[32], uint8_t state, uint64_t amount,
                                    gz_action_list_t *out, size_t save_at);

typedef struct {
    uint8_t scope[32];
    uint8_t funding_txid[32];
    uint32_t funding_vout;
    uint32_t B;                /* burial depth (exit.md 4.6) */
    gz_cm_end_fn on_end;       /* may be NULL */
    void *ctx;
    /* the pause (memory only) */
    int paused;
    uint8_t check_id[32];
    uint64_t pause_until_ms;
    int proposed;              /* a proposal under the paused check was taken */
    /* the person's word */
    uint8_t approval;
    uint64_t approval_ms;
    /* what it holds */
    size_t n;
    gz_cm_close_t c[GZ_CM_MAX_ATTEMPTS];
    uint8_t ended;             /* 0, GZ_CS_BURIED or GZ_CS_DEAD */
    int watching;              /* the funding outpoint and the closes' txids are watched */
    uint8_t work[GZ_CM_MAX_SIGNED + 256];   /* a record being built */
} gz_cm_t;

void gz_cm_init(gz_cm_t *cm, const uint8_t scope[32], const uint8_t funding_txid[32], uint32_t funding_vout,
                uint32_t B, gz_cm_end_fn ended, void *ctx);

/* The answer to a verified close_check (6.1). `view` is the member's own
 * (approved, declined, tip, gate, ...); its answered_check is ignored (CCL-4
 * is for the proposal). Ready: paused under the check, `ans` states its b.
 * Not ready: nothing changes, `ans` gives the first failing reason. A check
 * for another funding outpoint: not ready, reason 5. A new check_id while a
 * partial signature is out under another: not ready, reason 7 (6.5 rules). */
void gz_cm_answer(gz_cm_t *cm, const gz_close_member_t *view, const gz_close_check_t *chk, uint64_t now_ms,
                  int partials_out, gz_close_answer_t *ans);

/* The check this member last answered ready to and is paused under in this
 * incarnation (CCL-4), or NULL. */
const uint8_t *gz_cm_answered(const gz_cm_t *cm);

/* A proposal under the paused check was taken (the pause then lasts until the
 * round ends, not pause_ms). */
void gz_cm_proposed(gz_cm_t *cm, const uint8_t check_id[32]);

/* close_cancel (6.6), a round ended Aborted, or a tick past pause_ms with no
 * proposal: unpaused unless a partial signature is out. Returns 1 if still
 * paused. */
int gz_cm_cancel(gz_cm_t *cm, const uint8_t check_id[32], int partials_out);
int gz_cm_round_ended(gz_cm_t *cm, int partials_out);
int gz_cm_tick(gz_cm_t *cm, uint64_t now_ms, int partials_out);

/* Paused: in memory, or durably (a partial signature out, or a close held and
 * not yet ended). Channel updates stop while this holds (C13). */
int gz_cm_paused(const gz_cm_t *cm, int partials_out);

/* The person's approval (1), decline (2) or withdrawal (0): saved. */
gz_status_t gz_cm_approve(gz_cm_t *cm, uint8_t value, uint64_t now_ms, gz_action_list_t *out);

/* The close fully signed (the signing engine's CLOSE_HELD; `txid` the close's, from its unsigned
 * bytes): close_status 1
 * joins the batch at `join_at` of `out` (the round_signed one; SIZE_MAX: a
 * batch of its own), then close_status 2 is saved, the close broadcast, its
 * txid and the funding outpoint watched to depth B. A second call for the
 * same txid does nothing. */
gz_status_t gz_cm_held(gz_cm_t *cm, const uint8_t round_id[32], const uint8_t *signed_tx, size_t len,
                       const uint8_t txid[32], uint64_t amount, gz_action_list_t *out, size_t join_at);

/* A chain event: broadcast results, confirmations, leaving the chain, the
 * funding outpoint's spender, new tips (rebroadcast). Burial of a held close
 * at depth B ends it Closed, once; the funding spent otherwise and buried
 * ends it Dead. Every watch stays until then (R3). */
gz_status_t gz_cm_chain(gz_cm_t *cm, const gz_chain_event_t *ev, gz_action_list_t *out);

/* Replay. GZ_OK, or GZ_ERR_CORRUPT for a record that does not parse or is
 * for another factory. */
gz_status_t gz_cm_load(gz_cm_t *cm, const gz_record_t *rec);

/* After the replay: the watches again and, for every close not yet confirmed,
 * a broadcast (7.2, MJ3 to MJ5). */
gz_status_t gz_cm_start(gz_cm_t *cm, gz_action_list_t *out);

#endif

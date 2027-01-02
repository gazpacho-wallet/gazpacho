/* The payment engine's internals, shared by its pieces: pay_engine.c (the
 * node, the actions, the channel calls), pay_payee.c (SL2-C1), pay_payer.c
 * (SL2-C2), pay_forward.c (SL2-C3a) and pay_back.c (SL2-C3b). */
#ifndef GZ_PAY_INTERNAL_H
#define GZ_PAY_INTERNAL_H

#include "gazpacho/payment.h"
#include "gazpacho/payment_rules.h"

#include <string.h>

/* ---- pay_engine.c ---- */

/* The secret scan's note (gz_pay_note_t), test builds only */
static inline void pay_note(const gz_pay_t *p, const char *what, const uint8_t *v, size_t n)
{
    if (p->cfg.note.told) p->cfg.note.told(p->cfg.note.ctx, what, v, n);
}

void pay_save(gz_pay_t *p, gz_pay_out_t *out, uint32_t ch, uint32_t records);
/* Append the channel call's actions (p->scratch) to `out`; a SEND of
 * update_add_htlc gets its onion (pay_attach), one of update_fail_htlc its
 * failure code `fail_code`. */
void pay_take(gz_pay_t *p, uint32_t ch, uint16_t fail_code, gz_pay_out_t *out);
int pay_ct_eq(const uint8_t *a, const uint8_t *b, size_t n);
gz_pay_in_t *pay_in_find(gz_pay_t *p, uint32_t ch, uint64_t id);
/* A channel engine that may take an update now */
int pay_ch_live(const gz_pay_t *p, uint32_t ch);
int pay_ch_known(const gz_pay_t *p, uint32_t ch);
/* A member's record on a channel this run does not have, over by gz_pay_ended (D-heldpay-7) */
int pay_in_ended(const gz_pay_t *p, const gz_pay_in_t *r);
/* update_fail_htlc of the other side's payment `id` on `ch` with `code` */
int pay_fail_back(gz_pay_t *p, uint32_t ch, uint64_t id, uint16_t code, gz_pay_out_t *out);

/* ---- the pieces ---- */

/* SL2-C1, the payee */
void pay_payee_step(gz_pay_t *p, gz_pay_out_t *out);

/* SL2-C2, the payer */
void pay_payer_step(gz_pay_t *p, gz_pay_out_t *out);
void pay_payer_on_fulfill(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w);
void pay_payer_on_fail(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w);
int pay_payer_onion(gz_pay_t *p, uint32_t ch, uint64_t id, uint8_t onion[GZ_PAY_ONION_LEN]);

/* SL2-C3a, the host forwarding out */
void pay_forward_step(gz_pay_t *p, gz_pay_out_t *out);
int pay_forward_onion(gz_pay_t *p, uint32_t ch, uint64_t id, uint8_t onion[GZ_PAY_ONION_LEN]);
gz_pay_fwd_t *pay_fwd_out(gz_pay_t *p, uint32_t ch, uint64_t id);

/* SL2-C3b, the host forwarding back */
void pay_back_on_fulfill(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w, gz_pay_out_t *out);
void pay_back_on_fail(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w);
void pay_back_on_refused(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w);
void pay_back_late(gz_pay_t *p, gz_pay_out_t *out);
void pay_back_step(gz_pay_t *p, gz_pay_out_t *out);

/* The host pays a member's invoice (pay_hostpay.c; payment.md 15a) */
void pay_host_step(gz_pay_t *p, gz_pay_out_t *out);
int pay_host_on_fulfill(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w);
int pay_host_on_fail(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w);
int pay_host_on_refused(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w);
int pay_host_onion(gz_pay_t *p, uint32_t ch, uint64_t id, uint8_t onion[GZ_PAY_ONION_LEN]);
/* Whether the host is paying `hash` itself toward `ch` (HP-9) */
int pay_host_pays(const gz_pay_t *p, uint32_t ch, const uint8_t hash[32]);
/* The pending value of the host's own payments toward `ch`, sat */
uint64_t pay_host_offered(const gz_pay_t *p, uint32_t ch);
/* The pending value the host offers on `ch`, forwards and its own payments, sat (PM-10 step 5) */
uint64_t pay_offered(const gz_pay_t *p, uint32_t ch);

/* One invoice is paid once (PM-4a, HP-7; pay_hostpay.c): the memory of the
 * payments of either payer, a member or the host. pay_once_why: the reason an
 * invoice expiring at `expires_at` is not paid, or GZ_PAY_WHY_NONE.
 * pay_once_place: the record a new payment may take, -1 when there is none.
 * pay_once_note: the new record `o` (its `ext` set) keeps its invoice's expiry
 * and the mark of `was`, what the place held before. */
uint8_t pay_once_why(const gz_pay_t *p, uint64_t expires_at);
int pay_once_place(const gz_pay_t *p);
void pay_once_note(gz_pay_outp_t *o, uint64_t expires_at, const gz_pay_outp_t *was);

/* Slice 5 piece 3, Part 2 (pay_extpay.c) */
void pay_ext_begin(gz_pay_t *p);
void pay_ext_host_step(gz_pay_t *p, gz_pay_out_t *out);
int pay_ext_hold_onion(gz_pay_t *p, uint32_t ch, uint64_t id, uint8_t onion[GZ_PAY_ONION_LEN]);
int pay_ext_on_fulfill(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w, gz_pay_out_t *out);
int pay_ext_member_onion(gz_pay_t *p, const gz_pay_outp_t *o, uint8_t onion[GZ_PAY_ONION_LEN]);
uint8_t pay_ext_reason(const gz_pay_t *p, const gz_pay_outp_t *o);

/* What the member can send (its balance net of the payments it offered),
 * and still receive (PM-3's room): gz_pay_amounts (SL2-E2b). */
uint64_t pay_can_send(const gz_che_t *e);
uint64_t pay_can_receive(const gz_pay_chan_t *c);

/* SL2-C3b fix round (second review of #201) */
void pay_fwd_lost(gz_pay_fwd_t *f);
void pay_back_deadlines(gz_pay_t *p, gz_pay_out_t *out);
/* PM-OP-5: the margin of the host's incoming delta, the larger of M and
 * M_host until channel.md 7.3 is aligned (fail closed); the payer uses
 * the same, so that it computes the h_in the host asks for */
static inline uint32_t pay_m_in(const gz_pay_chan_t *c) { return c->M > c->M_host ? c->M : c->M_host; }

#endif

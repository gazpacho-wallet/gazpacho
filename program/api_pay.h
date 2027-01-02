/* SPDX-License-Identifier: MIT */
/* The payment calls of the local API (spec/local-api.md 17), TEST BUILDS ONLY: this file is compiled into no release
 * program, whose server answers every one of them 501 (gz_api_config.payment_calls).
 *
 *   POST /payments/decode   what an invoice asks, whether this wallet can pay it, and the review id for paying it
 *   POST /payments          kind A: the reviewed invoice, both amounts repeated, the passphrase
 *   GET  /payments          the channel's amounts, the payments both ways, the open invoices
 *   GET  /payments/{id}     one payment, sent or received
 *   POST /invoices          an invoice
 *   GET  /invoices/{id}     one invoice
 *
 * The node decides and saves (GZ_CMD_PAY_*, gazpacho/view.h); what is shown is its view objects (kinds 11 to 13).
 * Nothing here counts money: the amounts are the channel's own.
 *
 * A review (7.4) is what a decode showed: it lives in memory only, 10 minutes, for one payment, and is spent when the
 * payment is given to the node, whatever the node answers. WITHOUT A LIVE REVIEW, both its amounts repeated and the
 * passphrase, no GZ_CMD_PAY_SEND is ever made. A request that lacks one of them may still be a retry of a payment
 * made (7.4), which only the node's own table of request ids can say: it is asked with GZ_CMD_PAY_CHECK, a command
 * that pays nothing, carrying the client's request id. */
#ifndef GZP_API_PAY_H
#define GZP_API_PAY_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/api.h"
#include "gazpacho/ports.h"

struct gzp_api;
typedef struct gzp_pay gzp_pay_t;

gzp_pay_t *gzp_pay_new(uint64_t review_ms);   /* how long a review lives; 0: 10 minutes */
void gzp_pay_free(gzp_pay_t *p);

/* -1: not a payment call; else as the backend's `call`. */
int gzp_pay_call(struct gzp_api *a, const gz_api_call *c, gz_jw *w, gz_api_error *err);
/* The node's result for a held payment call, before it is answered: the status, the error code (cap 64) and the params
 * (cap 700) are rewritten into the API's. Any other call is left as it is. */
void gzp_pay_result(struct gzp_api *a, int call, const char *request_id, int *status, char *code, char *params);
/* The body of a held payment call's 2xx answer; 0: not a payment call. */
int gzp_pay_answer(struct gzp_api *a, int call, const char *request_id, const char *object, int replayed, gz_jw *w);
/* The API answered a held payment call itself (node_busy, view_pending): what was kept for the node's answer ends. */
void gzp_pay_give_up(struct gzp_api *a, int call, const char *request_id);
/* A journal record, in the start's walk or just saved: the request ids say when a payment or an invoice was made. */
void gzp_pay_record(struct gzp_api *a, const gz_record_t *r);
void gzp_pay_reset(struct gzp_api *a);
/* GET /status: can_send_sat and can_receive_sat. */
void gzp_pay_facts(struct gzp_api *a, gz_api_status_facts *f);

#endif

/* SPDX-License-Identifier: MIT */
/* The host's recovery through the local API (spec/local-api.md 15.6; P5 build
 * step 6, TENTATIVE 2026-12-08; INTERIM):
 *
 *   POST /host/factories/{id}/recover/preview   the schedule, bound to a preview id
 *   POST /host/factories/{id}/recover           kind A: preview_id, confirm, confirm_back_sat
 *   GET  /host/factories/{id}/recover           recover_progress
 *
 * {id} is "fac_" and the hosted lobby's local id after its "lob_", while the
 * factory has no id of its own (factories are 1.0.0). The preview reads the node's exit engine
 * (gz_node_exit_engine, gz_xe_preview_host) on the executor's thread, and each
 * sweep's txid and size from the signer (gz_sg_host_sweep_preview), so a sweep
 * signed later at the same index and rate has the txid shown. A preview takes
 * nothing: the destination is the index the take would use now
 * (gzp_wport_peek_receive). Previews live in memory only, single-use, for
 * 10 minutes; a restart forgets them (the next confirm answers
 * preview_expired). */
#ifndef GZP_API_RECOVER_H
#define GZP_API_RECOVER_H

#include <stdint.h>

#include "gazpacho/api.h"
#include "gazpacho/exit_engine.h"
#include "gazpacho/node.h"
#include "exitport.h"
#include "wport.h"

#define GZP_RECOVER_PREVIEWS 8
#define GZP_RECOVER_PREVIEW_MS 600000u   /* 10 minutes (local-api.md 7.4) */

typedef struct {
    int used, spent;
    char id[40];                    /* "pv_" and 32 hex */
    uint8_t scope[32];
    uint64_t made_ms;
    uint32_t tip, rate, dest, mark;
    int reserved, start_now;
    uint8_t first_txid[32];         /* the schedule's first transaction */
    uint64_t back_sat;
} gzp_recover_preview_t;

typedef struct gzp_recover {
    gz_node_t **node;               /* the executor's node (made once per process) */
    gzp_exitport_t *ep;
    gzp_wport_t *wport;
    gz_xe_schedule_t *sched;        /* about 300 KB, made once */
    gzp_recover_preview_t pv[GZP_RECOVER_PREVIEWS];
    struct { int used; char rid[GZ_CMD_MAX_REQUEST_ID + 1]; uint8_t scope[32]; } sent[GZP_RECOVER_PREVIEWS];
} gzp_recover_t;

struct gzp_api;
/* -1: not a recover call; else the HTTP status, with `w` or `err` filled (GZ_API_HELD for a confirm sent). */
int gzp_recover_call(struct gzp_api *a, const gz_api_call *c, gz_jw *w, gz_api_error *err);
/* The answer of a held confirm: recover_progress of the scope its request named. */
void gzp_recover_answer(struct gzp_api *a, const char *request_id, gz_jw *w);

#endif

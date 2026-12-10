/* SPDX-License-Identifier: MIT */
/* The cooperative close through the local API (spec/local-api.md 16.5; spec/close.md):
 *
 *   GET  /factories/{id}/close            the factory's close (16.1), or null
 *   POST /factories/{id}/close/approve    member, kind A: confirm "close"; records close_approval 1
 *   POST /factories/{id}/close/decline    member: records close_approval 2
 *   POST /factories/{id}/close/preview    host: the close it would propose now, bound to a preview id
 *   POST /factories/{id}/close            host, kind B: preview_id, confirm "close"; sends the close check
 *
 * {id} is a member's lobby or factory id, or for the host "fac_" and the hosted lobby's local id after its
 * "lob_" (as the recover calls). The reads are the node's (gz_node_close_view, gz_node_close_preview) on the
 * executor's thread. Previews live in memory only, single-use, for 10 minutes. */
#ifndef GZP_API_CLOSE_H
#define GZP_API_CLOSE_H

#include <stdint.h>

#include "gazpacho/api.h"
#include "gazpacho/command.h"
#include "gazpacho/node.h"

#define GZP_CLOSE_PREVIEWS 8
#define GZP_CLOSE_PREVIEW_MS 600000u   /* 10 minutes (local-api.md 7.4) */

typedef struct {
    int used, spent;
    char id[40];                       /* "pv_" and 32 hex */
    uint8_t scope[32];
    uint64_t made_ms, rate, host_sat, fee_sat;
} gzp_close_preview_t;

typedef struct gzp_close {
    gzp_close_preview_t pv[GZP_CLOSE_PREVIEWS];
    struct { int used; char rid[GZ_CMD_MAX_REQUEST_ID + 1]; uint8_t scope[32]; } sent[GZP_CLOSE_PREVIEWS];
    unsigned sent_next;
} gzp_close_t;

struct gzp_api;
/* -1: not a close call; else the HTTP status, with `w` or `err` filled (GZ_API_HELD for a command sent). */
int gzp_close_call(struct gzp_api *a, const gz_api_call *c, gz_jw *w, gz_api_error *err);
/* The answer of a held close call: the factory's close as GET answers it. */
void gzp_close_answer(struct gzp_api *a, const char *request_id, gz_jw *w);

#endif

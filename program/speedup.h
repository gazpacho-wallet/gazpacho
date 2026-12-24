/* SPDX-License-Identifier: MIT */
/* A stuck funding through the local API: the waiting status and "Speed up"
 * (spec/local-api.md 15.7 and its D-speedup additions; spec/safety-rule.md
 * H16; docs/notes/stuck-funding.md). SAFE lane.
 *
 * THE RULE. A factory's tree is signed against one funding outpoint, so the
 * funding's txid never changes once a member signed. The only speed-up is a
 * CHILD (CPFP) that spends the host's own change of the funding (the speed-up
 * handle) whole, to the same change script; a second speed-up replaces the
 * child, never the funding. Every child passes the core's gate
 * (gz_fund_speedup_check) before it is kept or sent: anything that spends an
 * input of the funding is refused there, in the core, not only in the screen.
 *
 *   POST /host/lobbies/{id}/speed-up/preview   { fee_rate_sat_per_kvb }: what the child costs
 *   POST /host/lobbies/{id}/speed-up           kind B: request_id, preview_id, confirm_fee_sat
 *
 * Reads the funding engine (gz_node_fund_factory) on the executor's thread.
 * Previews live in memory, single-use, 10 minutes. A child is written to the
 * data folder (fundchild.gzc, its bytes only: public once sent) and synced
 * BEFORE it is sent, so a crash between building and sending loses nothing:
 * the next start sends the same child again (same txid), with its funding,
 * as one package. While the funding waits, the child goes out again at each
 * new block.
 *
 * Signing (D-speedup-1, [CRITICAL], put to the owner): the signer's purposes
 * for the host's wallet are the funding plan and its spend-backs; a child of
 * the funding's change is neither, and signing it in the release program
 * would grow the signer allow list. So the release program answers both
 * calls 501 not_in_this_release ({"release":"owner","needs":"signer_cpfp_purpose"})
 * and shows the waiting status only; the test build signs the child through
 * its existing test-only spend path (sweep.c, gzp_spend_make), which is not
 * in the release program. */
#ifndef GZP_SPEEDUP_H
#define GZP_SPEEDUP_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/api.h"
#include "gazpacho/api_backend.h"
#include "gazpacho/command.h"
#include "gazpacho/node.h"
#include "gzp.h"
#include "pchain.h"
#include "wport.h"

#define GZP_SU_PREVIEWS 8
#define GZP_SU_CHILDREN 8
#define GZP_SU_PREVIEW_MS 600000u      /* 10 minutes (local-api.md 7.4) */
#define GZP_SU_CHILD_MAX 400           /* a one-input, one-output key-path spend is 153 bytes */
#define GZP_SU_FILE "fundchild.gzc"
/* The relay's incremental rate a replacement of the child pays on its own size,
 * sat/kvB: Bitcoin Core's default before 29.1 (1 sat/vB), so a replacement is
 * relayed by older servers too (D-speedup-6). */
#define GZP_SU_INCREMENTAL 1000u
/* The funding's hard ceiling: ten times its own rate (local-api.md 15.7). */
#define GZP_SU_CEILING_TIMES 10u
/* "Stuck" (D-speedup-4): unconfirmed after at least this many blocks while
 * paying less than the servers' estimate, or after more than GZ_FUND_WAIT_NORMAL. */
#define GZP_SU_STUCK_BLOCKS 1u
#define GZP_SU_ESTIMATE_TARGET 6u      /* the servers' estimate for this many blocks */

typedef struct {
    int used;
    uint8_t scope[32];
    uint8_t funding_txid[32];          /* internal order */
    uint8_t txid[32];                  /* the child's, internal order */
    int sent;                          /* 0: kept, not yet sent; 1: sent at least once */
    uint64_t fee, package_rate;        /* sat; sat/kvB */
    uint64_t change_sat;
    uint32_t sent_tip;                 /* the tip it last went out at */
    char rid[GZ_CMD_MAX_REQUEST_ID + 1];
    uint8_t tx[GZP_SU_CHILD_MAX];
    size_t len;
} gzp_su_child_t;

typedef struct {
    int used, spent;
    char id[40];                       /* "pv_" and 32 hex */
    uint8_t scope[32], funding_txid[32];
    uint64_t made_ms;
    uint64_t rate, fee, package_rate, change_sat;
    uint8_t replaces[32];              /* the child it replaces, or zeros */
} gzp_su_preview_t;

typedef struct gzp_speedup {
    gz_node_t **node;
    gzp_wport_t *wport;                /* host: the wallet port; NULL on a member */
    gzp_chain_t *chain;
    const gzp_options_t *opt;
    char path[4200];                   /* the child file in the data folder */
    gzp_su_preview_t pv[GZP_SU_PREVIEWS];
    gzp_su_child_t ch[GZP_SU_CHILDREN];
    uint32_t last_tip;
    int resume_due;                    /* a child loaded at the start: sent again at the first turn with a tip */
    uint64_t est_kvb;                  /* the servers' estimate, cached by tip; 0: none */
    uint32_t est_tip;
    uint64_t est_ms;
} gzp_speedup_t;

struct gzp_api;
/* Load the child file (a missing file is none). 0, or -1 when it is damaged
 * (it is then kept as fundchild.gzc.bad and none is loaded). */
int gzp_speedup_open(gzp_speedup_t *s, const char *datadir);
/* -1: not a speed-up call; else the HTTP status, `w` or `err` filled. */
int gzp_speedup_call(struct gzp_api *a, const gz_api_call *c, gz_jw *w, gz_api_error *err);
/* Inside a lobby object: "waiting" (host and member) and, for the host,
 * "speed_up" (15.7). "waiting" is null when the funding is not waiting. */
void gzp_speedup_lobby_json(struct gzp_api *a, gz_jw *w, const uint8_t scope[32], int host);
/* The factory object's separate part, "funding_wait" (16.1, D-speedup-5):
 * { "waiting", "speed_up" } as above, or null. For the factory detail. */
void gzp_speedup_factory_json(struct gzp_api *a, gz_jw *w, const uint8_t scope[32], int host);
/* Each turn of the loop: at a new tip (or the first after a start), every
 * kept child whose funding still waits goes out again, with its funding. */
void gzp_speedup_turn(struct gzp_api *a);

#endif

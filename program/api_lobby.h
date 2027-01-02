/* SPDX-License-Identifier: MIT */
/* The lobby, hosting and discovery objects of the local API, from the core's
 * view (W12; api_lobby.c). */
#ifndef GZP_API_LOBBY_H
#define GZP_API_LOBBY_H

#include "gazpacho/api_json.h"
#include "gazpacho/terms.h"
#include "api.h"

void gzp_api_lobby_json(gzp_api_t *a, gz_jw *w, const gzp_view_obj_t *o, int row);
void gzp_api_host_lobby_json(gzp_api_t *a, gz_jw *w, const gzp_view_obj_t *o, int row);
const gzp_view_obj_t *gzp_api_find(gzp_api_t *a, uint32_t kind, const char *id);
int gzp_api_scope_of(gzp_api_t *a, const char *id, int host, uint8_t scope[32], const gzp_view_obj_t **obj);
/* A factory object's (view.h kind 4) fingerprint by its id: 1, or 0. */
int gzp_api_factory_scope(gzp_api_t *a, const char *id, uint8_t scope[32]);
/* GET /factories/{id}/leave-alone (16.3): { "exit_progress": ... } from the factory object;
 * 200, or 404 with no such factory. */
int gzp_api_exit_progress_json(gzp_api_t *a, gz_jw *w, const char *id);
int gzp_api_parse_host(const char *s, uint8_t key[33], char *addr, size_t cap);
int gzp_api_unhex32(const char *s, uint8_t out[32]);
/* A draft's terms as members will see them (15.1's as_members_see_it): a
 * terms object with fingerprint null and signatures_checked false. */
void gzp_api_draft_json(gz_jw *w, const gz_terms_outer_t *o, const gz_terms_current_t *c);
/* The member's planning rate r for exit_cost (terms.md 9; api_calls.c). */
uint32_t gzp_api_planning_feerate(gzp_api_t *a);
/* exit_cost (14.1; exit.md 5.10): the worst-case exit cost of terms `o` at r,
 * or null when none can be computed. With `full` (a lobby's own object, not a
 * list row) also OD-16 (b)'s display: the member's own figures at r and at 1,
 * 10 and 50 sat/vB, C_factory over the tree at `members` (0: the terms'
 * target), and plain sentences (terms.md 4.2a "The display"). Display only.
 * `form` is the factory's leaf form: GZ_TREE_LEAF_FORM_PAIR (exit.md 5.10)
 * or GZ_TREE_LEAF_FORM_SOLO (5.10a); any other, null.
 * `reserve`: the member's opt-in host reserve in this lobby or factory
 * (terms.md 4.2a), the seat's declared one or, before a join, the one it
 * would declare: sat, GZP_RESERVE_NONE, GZP_RESERVE_UNKNOWN (not said),
 * or GZP_RESERVE_AFTER_JOIN: a seat joined without one, and the setting
 * turned on since; GZP_RESERVE_AFTER_JOIN_SHUT: the same once its lobby is
 * no longer open, so it cannot leave and join again. */
#define GZP_RESERVE_NONE    (-1)
#define GZP_RESERVE_UNKNOWN (-2)
#define GZP_RESERVE_AFTER_JOIN (-3)
#define GZP_RESERVE_AFTER_JOIN_SHUT (-4)
void gzp_api_exit_cost_json(gz_jw *w, const gz_terms_outer_t *o, uint32_t r, uint32_t members, uint8_t form, int full,
                            int64_t reserve);
/* A joined lobby's declared host reserve, by its scope: as `reserve` above. */
int64_t gzp_api_lobby_reserve(gzp_api_t *a, const uint8_t scope[32]);
/* The saved conditions' require_host_reserve (api_calls.c). */
int gzp_api_require_host_reserve(gzp_api_t *a);
/* you.outcome (14.1) from the view's 3 bytes: code, then the u16 reason. */
void gzp_api_outcome_json(gz_jw *w, const uint8_t *o);

#endif

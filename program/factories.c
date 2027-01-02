// SPDX-License-Identifier: MIT
/* The factories as the program serves them (factories.h; local-api.md 16.1). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/sha.h>

#include "gazpacho/api_exit.h"
#include "gazpacho/exit_engine.h"

#include "gazpacho/funding.h"
#include "gazpacho/lobby.h"
#include "gazpacho/node_read.h"
#include "gazpacho/terms.h"
#include "gazpacho/tree.h"
#include "gazpacho/view.h"
#include "api_lobby.h"
#include "activity.h"
#include "factories.h"

/* ---- the ledger ---------------------------------------------------------------------------------------------- */

static void fac_free(gzp_fac_t *f)
{
    free(f->outer);
    free(f->current);
    memset(f, 0, sizeof *f);
}

void gzp_facs_clear(gzp_facs_t *l)
{
    for (size_t i = 0; i < l->n; i++) fac_free(&l->f[i]);
    free(l->f);
    free(l->order);
    free(l->wl);
    free(l->bucket);
    memset(l, 0, sizeof *l);
}

/* ---- the index by scope ------------------------------------------------------------------------------------
 * A start reads every record of the wallet's life, so finding a record's scope must not walk the past: with
 * a walk, 100,000 past scopes took two minutes to rebuild (the second review of #426). A host chooses its
 * lobbies' scopes (a digest of terms it writes), so the bucket is taken from the scope under a salt of this
 * run's own: it cannot aim many scopes at one bucket. */

static uint64_t mix(uint64_t x)
{
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdull;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ull;
    return x ^ (x >> 33);
}

static uint64_t scope_hash(const gzp_facs_t *l, const uint8_t scope[32])
{
    uint64_t h = l->salt[0];
    for (int k = 0; k < 4; k++) h = mix(h ^ gz_get_u64(scope + 8 * k)) + l->salt[1];
    return mix(h);
}

/* The salt is the program's own draw, made where the program makes every draw (gzp_os_random, B20 of
 * spec/diagnostics.md): this file reads no system randomness and no clock itself (6.3). */
static void salt(gzp_facs_t *l)
{
    if (l->salt[0] || l->salt[1]) return;
    gzp_os_random((uint8_t *)l->salt, sizeof l->salt);
    l->salt[0] |= 1;
}

static void index_add(gzp_facs_t *l, gzp_fac_t *f)
{
    uint32_t *b = &l->bucket[scope_hash(l, f->scope) & (l->n_bucket - 1)];
    f->hnext = *b;
    *b = (uint32_t)(f - l->f) + 1;
}

/* The index made again from the places themselves. Never needed while the index is whole (the test reads
 * `reindexed` as 0); it is what ends a walk that would not end by itself. */
static void reindex(gzp_facs_t *l)
{
    memset(l->bucket, 0, l->n_bucket * sizeof *l->bucket);
    for (size_t i = 0; i < l->n; i++)
        if (l->f[i].used) index_add(l, &l->f[i]);   /* it sets the place's link anew */
    l->reindexed++;
}

/* EVERY WALK OF A CHAIN ENDS (the fourth review of #426): a chain holds each place at most once, so a walk
 * that has taken as many steps as there are places and still has a link is in a chain that does not end (a
 * place left in a chain it no longer belongs to and then linked again). It stops there, whatever led to it. */
static void index_del(gzp_facs_t *l, gzp_fac_t *f)
{
    uint32_t *b = &l->bucket[scope_hash(l, f->scope) & (l->n_bucket - 1)], me = (uint32_t)(f - l->f) + 1;
    size_t steps = 0;
    while (*b && *b != me && steps < l->n) {
        b = &l->f[*b - 1].hnext;
        steps++;
    }
    if (*b == me) {
        *b = f->hnext;
        f->hnext = 0;
        return;
    }
    f->hnext = 0;
    if (*b) {                      /* the chain did not end: the index again, without this place */
        f->used = 0;
        reindex(l);
    }
}

/* The place of a scope in its chain, or NULL; *open 1 when the chain did not end within the places there are. */
static const gzp_fac_t *chain_find(const gzp_facs_t *l, const uint8_t scope[32], uint64_t *probes, int *open)
{
    uint32_t i = l->bucket[scope_hash(l, scope) & (l->n_bucket - 1)];
    *open = 0;
    for (size_t steps = 0; i && steps < l->n; i = l->f[i - 1].hnext, steps++) {
        (*probes)++;
        if (memcmp(l->f[i - 1].scope, scope, 32) == 0) return &l->f[i - 1];
    }
    *open = i != 0;
    return NULL;
}

static gzp_fac_t *find(gzp_facs_t *l, const uint8_t scope[32])
{
    const gzp_fac_t *f;
    int open;
    if (!l->n_bucket) return NULL;
    f = chain_find(l, scope, &l->probes, &open);
    if (open) {                    /* a chain that does not end: made again, and then every chain ends */
        reindex(l);
        f = chain_find(l, scope, &l->probes, &open);
    }
    return f ? &l->f[f - l->f] : NULL;
}

int gzp_facs_index_ok(const gzp_facs_t *l)
{
    size_t used = 0, linked = 0;
    for (size_t i = 0; i < l->n; i++) used += l->f[i].used != 0;
    for (size_t b = 0; b < l->n_bucket; b++) {
        size_t steps = 0;
        for (uint32_t i = l->bucket[b]; i; i = l->f[i - 1].hnext, linked++) {
            if (++steps > l->n || i > l->n || !l->f[i - 1].used) return 0;
            if ((scope_hash(l, l->f[i - 1].scope) & (l->n_bucket - 1)) != b) return 0;
        }
    }
    return linked == used;
}

/* Room for one more place, with its line in the order, among the watched and in the index. 0 when memory
 * gives none (what is held stays whole). */
static int grow(gzp_facs_t *l)
{
    size_t cap = l->cap ? l->cap * 2 : 16;
    gzp_fac_t *f;
    uint32_t *o;
    if (l->n < l->cap) return 1;
    if (cap > UINT32_MAX / 2 || cap > SIZE_MAX / sizeof *f) return 0;
    if (!(o = realloc(l->order, cap * sizeof *o))) return 0;
    l->order = o;
    if (!(o = realloc(l->wl, cap * sizeof *o))) return 0;
    l->wl = o;
    if (!(o = calloc(2 * cap, sizeof *o))) return 0;
    if (!(f = realloc(l->f, cap * sizeof *f))) {
        free(o);
        return 0;
    }
    l->f = f;
    memset(l->f + l->cap, 0, (cap - l->cap) * sizeof *f);
    l->cap = cap;
    /* the index again, twice as wide as the places */
    free(l->bucket);
    l->bucket = o;
    l->n_bucket = 2 * cap;
    salt(l);
    for (size_t i = 0; i < l->n; i++)
        if (l->f[i].used) index_add(l, &l->f[i]);
    return 1;
}

/* ---- the lobbies that are no factory yet, least recently touched first --------------------------------------- */

static void lru_del(gzp_facs_t *l, gzp_fac_t *f)
{
    if (f->lprev) l->f[f->lprev - 1].lnext = f->lnext;
    else l->lru_first = f->lnext;
    if (f->lnext) l->f[f->lnext - 1].lprev = f->lprev;
    else l->lru_last = f->lprev;
    f->lprev = f->lnext = 0;
    l->lobbies--;
}

static void lru_add(gzp_facs_t *l, gzp_fac_t *f)
{
    uint32_t me = (uint32_t)(f - l->f) + 1;
    f->lprev = l->lru_last;
    f->lnext = 0;
    if (l->lru_last) l->f[l->lru_last - 1].lnext = me;
    else l->lru_first = me;
    l->lru_last = me;
    l->lobbies++;
}

/* The scope's entry, made when there is none. While the lobbies that are no factory yet are under their bound,
 * a new place; at the bound, the least recently touched of them gives its place (its terms alone). A factory
 * is never let go. NULL when memory gives no place. */
static gzp_fac_t *take(gzp_facs_t *l, const uint8_t scope[32])
{
    gzp_fac_t *f = find(l, scope);
    if (f) return f;
    if (l->lobbies >= GZP_FAC_LOBBIES_MAX && l->lru_first) {
        f = &l->f[l->lru_first - 1];
        lru_del(l, f);
        index_del(l, f);
        fac_free(f);
    } else {
        if (!grow(l)) return NULL;
        f = &l->f[l->n++];
    }
    f->used = 1;
    f->role = -1;
    memcpy(f->scope, scope, 32);
    index_add(l, f);
    lru_add(l, f);
    return f;
}

static int fld(gz_bytes_t b, uint64_t t, size_t len, gz_bytes_t *v)
{
    return gz_rec_find(b, t, v) == 1 && (len == 0 || v->len == len);
}

static int keep(uint8_t **p, size_t *n, gz_bytes_t v)
{
    uint8_t *c;
    if (!v.len || v.len > 65536 || !(c = malloc(v.len))) return 0;
    memcpy(c, v.data, v.len);
    free(*p);
    *p = c;
    *n = v.len;
    return 1;
}

/* The scope is a factory from now (it was signed): its place in the list. */
static void listed(gzp_facs_t *l, gzp_fac_t *f)
{
    if (f->seq) return;
    f->seq = ++l->seq;
    l->order[l->n_order++] = (uint32_t)(f - l->f);   /* grow() gave the room with the place */
    lru_del(l, f);
}

/* What an exit_ended says of the watch, by its ended_how (factories.h):
 *   ENDS_BY_RECORD: written when nothing of the factory is left that a channel's duty could be about;
 *   ENDS_BY_CHANNEL: the channel output was taken (9 forced_by_host, 12 host_commitment_after_end, 15 mixed:
 *     the exit engine writes them for ANY transaction that spent it and is B deep, a revoked commitment too;
 *     13 penalty_taken, 7 moved, 8 left_alone: no engine writes them yet). The watch then ends only by the
 *     channel's own duty: when the node says gz_xd_duty (core/exit/exit_drain.c) has ended it for every channel
 *     of the factory (gzp_facs_chan_ended);
 *   0: the spend that is not explained, and a value this build does not know: the factory stays watched. */
#define ENDS_BY_RECORD 1
#define ENDS_BY_CHANNEL 2
static int ends_watch(unsigned how)
{
    switch (how) {
    case GZ_XE_END_TREE_PATH_DONE:
    case GZ_XE_END_HOST_TIMEOUT:
    case GZ_XE_END_HOST_RECOVERED:
    case GZ_XE_END_FUNDING_SPENT:
    case GZ_XE_END_ALL_SIGNED_CLOSE:
    case GZ_XE_END_PAID_AT_END_DATE:
    case GZ_XE_END_DISTRIBUTION:
    case GZ_XE_END_VOID_FUNDING:
        return ENDS_BY_RECORD;
    case GZ_XE_END_MOVED:
    case GZ_XE_END_LEFT_ALONE:
    case GZ_XE_END_FORCED_BY_HOST:
    case GZ_XE_END_HOST_AFTER_END:
    case GZ_XE_END_PENALTY_TAKEN:
    case GZ_XE_END_MIXED:
        return ENDS_BY_CHANNEL;
    default:
        return 0;
    }
}

/* The factory's watch has ended: the node holds no duty for it, its exit_ended is saved, and where that
 * record says the channel output was taken, gz_xd_duty has ended the duty of every channel (the node's word). */
static int over(const gzp_fac_t *f)
{
    if (f->duty || !f->ended) return 0;
    return ends_watch(f->ended) == ENDS_BY_RECORD || f->chan_ended;
}

static void recount(gzp_facs_t *l, gzp_fac_t *f);

int gzp_fac_watched(const gzp_fac_t *f)
{
    if (f->duty) return 1;         /* the node holds a duty for it (gzp_facs_duties): whatever its records say */
    if (over(f)) return 0;         /* ended by its record, or by the channels' own duty (gz_xd_duty) */
    switch (f->fs_state) {
    case GZ_FUND_ST_DEAD:
    case GZ_FUND_ST_FAILED:
    case GZ_FUND_ST_DROPPED:
    case GZ_FUND_ST_NOT_LIVE:
        return 0;
    case GZ_FUND_ST_ABANDONED:
        return f->role == 0;       /* a member's, still followed (gzp_fac_still_watched) */
    default:
        return 1;                  /* awaiting its funding, or live */
    }
}

size_t gzp_facs_watched(const gzp_facs_t *l) { return l->watched; }

size_t gzp_facs_left_out(const gzp_facs_t *l)
{
    return l->watched > GZP_FAC_WATCHED_MAX ? l->watched - GZP_FAC_WATCHED_MAX : 0;
}

int gzp_facs_incomplete(const gzp_facs_t *l)
{
    if (l->missed) return GZP_FAC_NO_MEMORY;
    if (l->unread) return GZP_FAC_UNREAD_RECORD;
    if (gzp_facs_left_out(l)) return GZP_FAC_WATCHED_BOUND;
    return GZP_FAC_COMPLETE;
}

const char *gzp_fac_why_name(int why)
{
    return why == GZP_FAC_NO_MEMORY ? "no_memory" : why == GZP_FAC_UNREAD_RECORD ? "unread_record" : "watched_bound";
}

/* Counted as the records came, so thousands of past factories cost the status call nothing. A ledger that
 * may lack a factory says so and is never "nothing_to_watch": the one it lacks may be live (HH-23). */
void gzp_facs_status(const gzp_facs_t *l, gz_api_status_facts *f)
{
    size_t n = gzp_facs_watched(l);
    f->factories_watched = n > INT32_MAX ? INT32_MAX : (int)n;
    f->factories_incomplete = gzp_facs_incomplete(l) != GZP_FAC_COMPLETE;
    /* a duty the node holds for a scope this list has no factory of, or one it could not name, is still a
     * duty: never "nothing_to_watch" */
    if (n || f->factories_incomplete || l->duty_unlisted || l->duty_unknown) f->has_something_to_watch = 1;
}

/* ---- the node's duties (factories.h) ---------------------------------------------------------------------------- */

/* One factory's duty (which 0) or its channels' "ended" word (which 1) set or lifted; counted (and its place
 * given) when that changed whether it is watched. */
static void duty_set(gzp_facs_t *l, uint32_t place, int which, uint8_t on, int *changed, size_t *n_changed, size_t cap)
{
    gzp_fac_t *f = &l->f[place];
    int was = gzp_fac_watched(f);
    if (which) f->chan_ended = on;
    else f->duty = on;
    recount(l, f);
    if (gzp_fac_watched(f) == was) return;
    if (changed && *n_changed < cap) changed[*n_changed] = (int)place;
    (*n_changed)++;
}

/* The factories named now take the mark, those named at the call before and no longer lose it. First the new
 * ones, then the old ones: a factory named both times never changes in between. Returns the ones not listed. */
static size_t named(gzp_facs_t *l, int which, const uint8_t (*scopes)[32], size_t n, uint32_t *at, size_t *n_at,
                    int *changed, size_t *n_changed, size_t cap)
{
    uint32_t now[GZP_FAC_DUTIES_MAX];
    size_t n_now = 0, unlisted = 0;
    for (size_t i = 0; i < n; i++) {
        const gzp_fac_t *f = find(l, scopes[i]);
        if (f && f->seq) now[n_now++] = (uint32_t)(f - l->f);
        else unlisted++;
    }
    for (size_t i = 0; i < n_now; i++) duty_set(l, now[i], which, 1, changed, n_changed, cap);
    for (size_t i = 0; i < *n_at; i++) {
        size_t k = 0;
        while (k < n_now && now[k] != at[i]) k++;
        if (k == n_now) duty_set(l, at[i], which, 0, changed, n_changed, cap);
    }
    memcpy(at, now, n_now * sizeof now[0]);
    *n_at = n_now;
    return unlisted;
}

size_t gzp_facs_duties(gzp_facs_t *l, const uint8_t (*scopes)[32], size_t n, int unknown, int *changed, size_t cap)
{
    size_t n_changed = 0;
    if (n > GZP_FAC_DUTIES_MAX) {  /* more than this list follows: none is dropped, the rest is "not named" */
        n = GZP_FAC_DUTIES_MAX;
        unknown = 1;
    }
    l->duty_unlisted = named(l, 0, scopes, n, l->duty_at, &l->n_duty, changed, &n_changed, cap);
    l->duty_unknown = unknown != 0;
    return n_changed;
}

size_t gzp_facs_chan_ended(gzp_facs_t *l, const uint8_t (*scopes)[32], size_t n, int *changed, size_t cap)
{
    size_t n_changed = 0;
    if (n > GZP_FAC_DUTIES_MAX) n = GZP_FAC_DUTIES_MAX;   /* the rest go without the word: watched, the safe side */
    (void)named(l, 1, scopes, n, l->ended_at, &l->n_ended, changed, &n_changed, cap);
    return n_changed;
}

/* ---- the urgency rule at the bound (factories.h) --------------------------------------------------------------- */

static int awaiting(const gzp_fac_t *f)
{
    return !over(f) && f->fs_state != GZ_FUND_ST_LIVE && f->fs_state != GZ_FUND_ST_LIVE_LATE &&
           f->fs_state != GZ_FUND_ST_ABANDONED && gzp_fac_watched(f);
}

uint32_t gzp_fac_due(const gzp_fac_t *f)
{
    return awaiting(f) && f->fs_deadline ? f->fs_deadline : f->end_height;
}

typedef struct { uint32_t due; uint64_t seq; } ukey_t;

/* The more urgent first: the earlier date; of two with one date, the newer factory. */
static int ukey_cmp(const void *pa, const void *pb)
{
    const ukey_t *a = pa, *b = pb;
    if (a->due != b->due) return a->due < b->due ? -1 : 1;
    return a->seq > b->seq ? -1 : a->seq < b->seq ? 1 : 0;
}

void gzp_facs_cut(const gzp_facs_t *l, gzp_fac_cut_t *c)
{
    ukey_t *k;
    memset(c, 0, sizeof *c);
    if (!gzp_facs_left_out(l) || !(k = calloc(l->watched, sizeof *k))) return;
    for (size_t i = 0; i < l->watched; i++) {
        const gzp_fac_t *f = &l->f[l->wl[i]];
        k[i].due = gzp_fac_due(f);
        k[i].seq = f->seq;
    }
    qsort(k, l->watched, sizeof *k, ukey_cmp);
    c->on = 1;
    c->due = k[GZP_FAC_WATCHED_MAX - 1].due;      /* the last one listed */
    c->seq = k[GZP_FAC_WATCHED_MAX - 1].seq;
    free(k);
}

int gzp_fac_listed(const gzp_fac_t *f, const gzp_fac_cut_t *c)
{
    ukey_t a, b;
    if (!f->seq || !gzp_fac_watched(f)) return 0;
    if (!c || !c->on) return 1;
    a.due = gzp_fac_due(f);
    a.seq = f->seq;
    b.due = c->due;
    b.seq = c->seq;
    return ukey_cmp(&a, &b) <= 0;
}

/* ---- the records ------------------------------------------------------------------------------------------------ */

/* A funding record names a funding txid: another one than the ended factory's is a new attempt of the scope,
 * watched again. */
static void set_txid(gzp_fac_t *f, const uint8_t *txid)
{
    if (f->ended && (!f->have_txid || memcmp(f->txid, txid, 32) != 0)) f->ended = 0;
    memcpy(f->txid, txid, 32);
    f->have_txid = 1;
}

/* What one record changes of its scope's entry. 1 when the entry is a factory after it and the record read. */
static int apply(gzp_facs_t *l, gzp_fac_t *f, uint32_t t, gz_bytes_t b)
{
    gz_bytes_t v;
    if (t == GZ_REC_LOBBY_OPENED || t == GZ_REC_TERMS_VERSION || t == GZ_REC_TERMS_RECEIVED) {
        /* the outer record and the newest current values the journal holds (terms.md 7: one outer record) */
        if (t != GZ_REC_TERMS_VERSION && fld(b, 4, 0, &v)) keep(&f->outer, &f->outer_len, v);
        if (fld(b, t == GZ_REC_TERMS_VERSION ? 4 : 8, 0, &v)) keep(&f->current, &f->current_len, v);
        if (f->role < 0) f->role = t == GZ_REC_TERMS_RECEIVED ? 0 : 1;
        return f->seq != 0;
    }
    if (t == GZ_FUND_REC_PLAN) {
        /* the host's plan: the factory output's index; the plan alone is not signed yet */
        f->role = 1;
        if (fld(b, 16, 4, &v)) {
            f->vout = gz_get_u32(v.data);
            f->have_vout = 1;
        }
        return f->seq != 0;
    }
    if (t == GZ_FUND_REC_SIGNED) {
        f->role = 1;
        if (fld(b, 4, 32, &v)) set_txid(f, v.data);
    } else if (t == GZ_FUND_REC_STATUS) {
        if (!fld(b, 4, 32, &v)) {
            l->unread++;           /* a factory's status that does not read: said, never dropped in silence */
            return 0;
        }
        set_txid(f, v.data);
        if (fld(b, 6, 1, &v)) f->fs_state = v.data[0];
        if (fld(b, 8, 4, &v)) f->fs_tip = gz_get_u32(v.data);
        if (fld(b, 10, 4, &v)) f->fs_deadline = gz_get_u32(v.data);
        /* the member's first status (docs/notes/funding.md 3): 14 vout, 16 amount, 20 ack tip, 22 E, 24 own
         * depth, 30 the funding deadline in blocks */
        if (fld(b, 20, 4, &v)) {
            f->role = 0;
            f->ack_tip = gz_get_u32(v.data);
        }
        if (fld(b, 14, 4, &v)) {
            f->vout = gz_get_u32(v.data);
            f->have_vout = 1;
        }
        if (fld(b, 16, 8, &v)) f->amount = gz_get_u64(v.data);
        if (fld(b, 22, 4, &v)) f->end_height = gz_get_u32(v.data);
        if (fld(b, 24, 1, &v)) f->own_depth = v.data[0];
        if (fld(b, 30, 4, &v)) f->deadline_blocks = gz_get_u32(v.data);
    } else {
        /* close_basis: 2 role, 4 outpoint, 6 amount, 10 participants (130 each), 12 index, 14 E */
        if (!fld(b, 2, 1, &v) || v.data[0] > 1) {
            l->unread++;
            return 0;
        }
        f->role = v.data[0];
        if (fld(b, 4, 36, &v)) {
            set_txid(f, v.data);
            f->vout = gz_get_u32(v.data + 32);
            f->have_vout = 1;
        }
        if (fld(b, 6, 8, &v)) f->amount = gz_get_u64(v.data);
        if (fld(b, 10, 0, &v) && v.len % 130 == 0 && v.len >= 260) f->n_parts = (uint32_t)(v.len / 130);
        if (fld(b, 12, 4, &v)) f->me = gz_get_u32(v.data);
        if (fld(b, 14, 4, &v)) f->end_height = gz_get_u32(v.data);
        f->have_basis = f->n_parts > 0 && f->me < f->n_parts && (f->role == 1) == (f->me == 0);
    }
    listed(l, f);
    return 1;
}

/* The count and the watched lines follow the factory's state before and after a record. */
static void recount(gzp_facs_t *l, gzp_fac_t *f)
{
    int is = f->seq && gzp_fac_watched(f);
    if (is && !f->wpos) {
        l->wl[l->watched++] = (uint32_t)(f - l->f);   /* grow() gave the room with the place */
        f->wpos = (uint32_t)l->watched;
    } else if (!is && f->wpos) {
        uint32_t last = l->wl[--l->watched];
        l->wl[f->wpos - 1] = last;
        l->f[last].wpos = f->wpos;
        f->wpos = 0;
    }
}

/* exit_ended (0 scope, 2 ended_how): kept when the value is one a watch can end by (ends_watch; factories.h):
 * by the record itself, or, where it says the channel output was taken, once the channels' own duty has ended
 * (gzp_facs_chan_ended). With a duty the node holds the factory stays watched all the same (gzp_fac_watched). */
static int note_ended(gzp_facs_t *l, gz_bytes_t b)
{
    gz_bytes_t s, h;
    gzp_fac_t *f;
    if (!gz_rec_valid(b) || !fld(b, 0, 32, &s) || !fld(b, 2, 1, &h) || !ends_watch(h.data[0])) {
        l->dropped++;              /* it ends nothing: the factory stays watched */
        return -1;
    }
    if (!(f = find(l, s.data)) || !f->seq) return -1;   /* no factory of this list */
    f->ended = h.data[0];
    recount(l, f);
    return (int)(f - l->f);
}

int gzp_facs_note(gzp_facs_t *l, const gz_record_t *r)
{
    gz_bytes_t b = r->bytes, s;
    gzp_fac_t *f;
    uint32_t t = r->type;
    int is_terms = t == GZ_REC_LOBBY_OPENED || t == GZ_REC_TERMS_VERSION || t == GZ_REC_TERMS_RECEIVED;
    int is_fund = t == GZ_FUND_REC_PLAN || t == GZ_FUND_REC_SIGNED || t == GZ_FUND_REC_STATUS;
    int makes = !is_terms && t != GZ_FUND_REC_PLAN;   /* a record that makes its scope a factory */
    int changed;
    if (t == GZ_XE_REC_ENDED) return note_ended(l, b);
    if (!is_terms && !is_fund && t != GZP_FAC_REC_CLOSE_BASIS) return -1;
    /* close_basis names its scope in field 0, every other record here in field 2 */
    if (!gz_rec_valid(b) || !fld(b, t == GZP_FAC_REC_CLOSE_BASIS ? 0 : 2, 32, &s)) {
        if (makes) l->unread++;
        else l->dropped++;
        return -1;
    }
    if (!(f = take(l, s.data))) {
        /* no memory: a lobby's terms alone are no factory, anything else may be one */
        if (makes) l->missed++;
        else l->dropped++;
        return -1;
    }
    if (!f->seq && l->lru_last != (uint32_t)(f - l->f) + 1) {   /* a lobby touched: the last to give its place */
        lru_del(l, f);
        lru_add(l, f);
    }
    changed = apply(l, f, t, b);
    recount(l, f);
    return changed ? (int)(f - l->f) : -1;
}

const gzp_fac_t *gzp_facs_find(const gzp_facs_t *l, const uint8_t scope[32])
{
    const gzp_fac_t *f;
    uint64_t probes = 0;
    int open;
    if (!l->n_bucket) return NULL;
    f = chain_find(l, scope, &probes, &open);
    if (open) {                    /* a chain that does not end, in a list this call may not change: every place */
        f = NULL;
        for (size_t i = 0; i < l->n && !f; i++)
            if (l->f[i].used && memcmp(l->f[i].scope, scope, 32) == 0) f = &l->f[i];
    }
    return f && f->seq ? f : NULL;
}

size_t gzp_facs_count(const gzp_facs_t *l) { return l->n_order; }

/* ---- ids ----------------------------------------------------------------------------------------------------- */

static const char HX[] = "0123456789abcdef";

static void hexs(const uint8_t *b, size_t n, char *out)
{
    for (size_t i = 0; i < n; i++) {
        out[2 * i] = HX[b[i] >> 4];
        out[2 * i + 1] = HX[b[i] & 15];
    }
    out[2 * n] = 0;
}

static void txid_hex(const uint8_t t[32], char out[65])
{
    uint8_t d[32];
    for (int k = 0; k < 32; k++) d[k] = t[31 - k];   /* display order (reversed) */
    hexs(d, 32, out);
}

void gzp_fac_id(const gzp_fac_ctx_t *x, const gzp_fac_t *f, char *out, size_t cap)
{
    const char *lid = x && x->lobby_id ? x->lobby_id(x->lobby_ctx, f->scope) : NULL;
    if (lid && !strncmp(lid, "lob_", 4) && strlen(lid) <= GZ_LOCAL_ID_MAX) {
        snprintf(out, cap, "fac_%s", lid + 4);
        return;
    }
    /* No saved lobby id: a name of the scope that does not encode it (7.3, review F16) */
    {
        static const char label[] = "gazpacho local factory id";
        uint8_t in[sizeof label + 32], d[32];
        char h[33];
        memcpy(in, label, sizeof label);
        memcpy(in + sizeof label, f->scope, 32);
        SHA256(in, sizeof in, d);
        hexs(d, 8, h);
        snprintf(out, cap, "fac_%s", h);
    }
}

const gzp_fac_t *gzp_facs_by_id(const gzp_facs_t *l, const gzp_fac_ctx_t *x, const char *id)
{
    char mine[GZ_LOCAL_ID_MAX + 8];
    if (!id) return NULL;
    for (size_t i = 0; i < l->n_order; i++) {
        const gzp_fac_t *f = &l->f[l->order[i]];
        gzp_fac_id(x, f, mine, sizeof mine);
        if (!strcmp(mine, id)) return f;
        if (!strncmp(id, "lob_", 4) && x && x->lobby_id) {
            const char *lid = x->lobby_id(x->lobby_ctx, f->scope);
            if (lid && !strcmp(lid, id)) return f;
        }
    }
    return NULL;
}

/* ---- what a call shows ----------------------------------------------------------------------------------------- */

typedef struct {
    int have_terms;
    gz_terms_outer_t o;
    gz_node_funding_t fund;
    int fund_known;
    uint32_t tip;                  /* the funding engine's, else the chain view's; 0 unknown */
    uint32_t members;              /* 0 unknown */
    uint32_t E;
#ifdef GZ_SOLO_TEST_BUILD
    uint8_t form;                  /* gazpacho-test-solo alone: the saved tree's own form (GZ_TREE_FORM_*), 0 unknown */
#endif
} facts_t;

static void facts(const gzp_fac_ctx_t *x, const gzp_fac_t *f, facts_t *a)
{
    memset(a, 0, sizeof *a);
    if (f->outer_len && gz_terms_decode_outer(f->outer, f->outer_len, gz_lobby_policy(), &a->o) == GZ_TERMS_OK)
        a->have_terms = 1;
    if (x && x->node && f->have_txid) a->fund_known = gz_node_funding_read(x->node, f->scope, f->txid, &a->fund);
    a->tip = a->fund_known && a->fund.tip ? a->fund.tip : x ? x->tip : 0;
    a->members = f->have_basis ? f->n_parts - 1 : 0;
    a->E = f->end_height;
#ifdef GZ_SOLO_TEST_BUILD
    if (x && x->form && f->have_txid) a->form = x->form(x->lobby_ctx, f->scope, f->txid);
#endif
}

static int is_live(int s) { return s == GZ_FUND_ST_LIVE || s == GZ_FUND_ST_LIVE_LATE; }

static const char *state_of(const gzp_fac_t *f, const facts_t *a)
{
    /* its exit_ended is saved, the node holds no duty for it, and the channels' duty has ended where the record
     * needs that (16.1) */
    if (over(f) && f->fs_state != GZ_FUND_ST_DEAD) return "ended";
    if (is_live(f->fs_state)) return a->fund_known && a->fund.guard == GZ_FUND_G_REORGED ? "funding_reorganised" : "live";
    if (f->fs_state == GZ_FUND_ST_DEAD) return "dead";
    if (f->fs_state == GZ_FUND_ST_ABANDONED || f->fs_state == GZ_FUND_ST_FAILED || f->fs_state == GZ_FUND_ST_DROPPED ||
        f->fs_state == GZ_FUND_ST_NOT_LIVE)
        return "abandoned";
    return "awaiting_funding";   /* signed; acked, awaiting the person, broadcast, or the host's plan signed */
}

int gzp_fac_still_watched(const gzp_fac_t *f)
{
    return !over(f) && f->role == 0 && f->fs_state == GZ_FUND_ST_ABANDONED;
}

const char *gzp_fac_state(const gzp_fac_ctx_t *x, const gzp_fac_t *f)
{
    facts_t a;
    facts(x, f, &a);
    return state_of(f, &a);
}

static int64_t confirmations(const facts_t *a);

uint64_t gzp_fac_chain_sig(const gzp_fac_ctx_t *x, const gzp_fac_t *f)
{
    facts_t a;
    const char *st;
    uint64_t h = 1469598103934665603ull;
    facts(x, f, &a);
    st = state_of(f, &a);
    for (const char *p = st; *p; p++) h = (h ^ (uint8_t)*p) * 1099511628211ull;
    h = (h ^ (uint64_t)(confirmations(&a) + 2)) * 1099511628211ull;
    h = (h ^ a.tip) * 1099511628211ull;
    return h | 1u;   /* never 0, the value of "nothing shown yet" */
}

static int64_t confirmations(const facts_t *a)
{
    if (!a->fund_known || !a->fund.seen) return -1;            /* not reported yet this run */
    if (!a->fund.conf_height || !a->tip || a->tip < a->fund.conf_height) return 0;
    return (int64_t)a->tip - a->fund.conf_height + 1;
}

static const char *funding_state(const gzp_fac_t *f, const facts_t *a, int64_t conf)
{
    if (is_live(f->fs_state))
        return a->fund_known && a->fund.guard == GZ_FUND_G_REORGED ? "reorganised_away" : "buried";
    if (f->fs_state == GZ_FUND_ST_DEAD) return "input_spent_elsewhere";
    if (conf > 0) return "confirming";
    if (f->role == 1 && f->fs_state == GZ_FUND_ST_BROADCAST) return "broadcast";
    return "not_broadcast";   /* the host's not sent yet, or nothing a member has seen of it */
}

static void funding_json(gz_jw *w, const gzp_fac_t *f, const facts_t *a)
{
    char hx[65];
    int64_t conf = confirmations(a);
    gz_jw_key(w, "funding");
    gz_jw_obj(w);
    if (f->have_txid) {
        txid_hex(f->txid, hx);
        gz_jw_kstr(w, "txid", hx);
    } else {
        gz_jw_knull(w, "txid");
    }
    if (f->have_vout) gz_jw_kint(w, "vout", f->vout);
    else gz_jw_knull(w, "vout");
    if (f->amount) gz_jw_kint(w, "amount_sat", (int64_t)f->amount);
    else gz_jw_knull(w, "amount_sat");
    gz_jw_kstr(w, "state", funding_state(f, a, conf));
    if (conf >= 0) gz_jw_kint(w, "confirmations", conf);
    else gz_jw_knull(w, "confirmations");
    if (a->fund_known && a->fund.needed) gz_jw_kint(w, "needed", a->fund.needed);
    else gz_jw_knull(w, "needed");
    if (a->fund_known && a->fund.conf_height) gz_jw_kint(w, "height", a->fund.conf_height);
    else gz_jw_knull(w, "height");
    gz_jw_end_obj(w);
}

/* The tree's shape (16.1 `tree`): the terms' entry for the factory's member count. 0 when it is not known (no
 * terms, no close basis yet, or a count the terms cannot build). */
static int shape(const facts_t *a, gz_tree_params_t *p)
{
    if (!a->have_terms || a->members < 3) return 0;
#ifdef GZ_SOLO_TEST_BUILD
    /* SOLO-SWITCHES.md row 45, gazpacho-test-solo alone: a design-2 factory's shape by its saved tree's own form;
     * a form the node does not tell gives no shape, never the other tree's */
    if (gz_tree_member_profile(&a->o) == GZ_TREE_PROFILE_D2) {
        if (a->form == GZ_TREE_FORM_SOLO) return gz_tree_params_solo(&a->o, a->members, p) == GZ_TREE_P_OK;
        if (a->form != GZ_TREE_FORM_D2_RULE0 && a->form != GZ_TREE_FORM_D2_RULE1) return 0;
    }
#endif
    return gz_tree_params(&a->o, a->members, p) == GZ_TREE_P_OK;
}

static void levels_json(gz_jw *w, const gz_tree_params_t *p)
{
    gz_jw_key(w, "levels");
    gz_jw_arr(w);
    for (uint32_t d = 0; d < p->D; d++) {
        uint8_t lv = d < p->n_levels ? p->levels[d] : p->levels[p->n_levels - 1];
        gz_jw_obj(w);
        gz_jw_kstr(w, "kind", "fixed");   /* 1.0.0: advanceless (decision 9) */
        gz_jw_kint(w, "width", lv == GZ_TERMS_LEAF_PS ? 2 : lv);
        gz_jw_end_obj(w);
    }
    gz_jw_end_arr(w);
}

/* A member's tree, with its own path (its index is its place after the host's in the close basis). */
static void tree_json(gz_jw *w, const gzp_fac_t *f, const facts_t *a)
{
    gz_tree_params_t p;
    uint8_t idx[GZ_TREE_MAX_DEPTH], of[GZ_TREE_MAX_DEPTH];
    uint32_t below[GZ_TREE_MAX_DEPTH];
    size_t d;
    if (f->role != 0 || !shape(a, &p)) {
        gz_jw_knull(w, "tree");
        return;
    }
    gz_jw_key(w, "tree");
    gz_jw_obj(w);
    gz_jw_kint(w, "depth", p.D);
    levels_json(w, &p);
    d = gz_tree_member_place(p.levels, p.n_levels, a->members, f->me - 1, idx, of, below);
    /* the path as acked (funding_status 24) must be the same depth: otherwise none is shown */
    if (!d || (f->own_depth && d != f->own_depth)) {
        gz_jw_knull(w, "path");
    } else {
        gz_jw_key(w, "path");
        gz_jw_arr(w);
        for (size_t k = 0; k < d; k++) {
            gz_jw_obj(w);
            gz_jw_kint(w, "level", (int64_t)k + 1);
            gz_jw_kint(w, "index", idx[k]);
            gz_jw_kint(w, "of", of[k]);
            gz_jw_kint(w, "members_below", below[k]);
            gz_jw_end_obj(w);
        }
        gz_jw_end_arr(w);
    }
    gz_jw_kstr(w, "leaf", "one_member");
    gz_jw_end_obj(w);
}

/* 7.2 dates: factory_ends from the signed E; funding_deadline while awaiting the funding. */
static const char *date_state(uint32_t due, uint32_t tip)
{
    if (!tip) return "not_yet";
    return tip >= due ? "passed" : "ok";
}

static void date_json(gz_jw *w, const facts_t *a, const gzp_fac_ctx_t *x, const char *kind, uint32_t due,
                      const char *at_zero, const char *source, const char *prov, const char *k1, uint32_t v1,
                      const char *k2, uint32_t v2)
{
    gz_jw_obj(w);
    gz_jw_kstr(w, "kind", kind);
    gz_jw_kint(w, "due_height", due);
    if (a->tip) {
        int64_t left = (int64_t)due - a->tip;
        gz_jw_kint(w, "blocks_left", left > 0 ? left : 0);
        gz_jw_kint(w, "due_at_estimate", (x ? x->now_s : 0) + (left > 0 ? left : 0) * 600);
    } else {
        gz_jw_knull(w, "blocks_left");
        gz_jw_knull(w, "due_at_estimate");
    }
    gz_jw_key(w, "at_zero");
    gz_jw_obj(w);
    gz_jw_kstr(w, "code", at_zero);
    gz_jw_kraw(w, "needs", "[]");
    gz_jw_end_obj(w);
    gz_jw_kstr(w, "source", source);
    gz_jw_key(w, "provenance");
    gz_jw_obj(w);
    gz_jw_kstr(w, "code", prov);
    gz_jw_key(w, "inputs");
    gz_jw_obj(w);
    if (k1) gz_jw_kint(w, k1, v1);
    if (k2) gz_jw_kint(w, k2, v2);
    gz_jw_end_obj(w);
    gz_jw_end_obj(w);
    gz_jw_kstr(w, "state", date_state(due, a->tip));
    gz_jw_end_obj(w);
}

static size_t dates_json(gz_jw *w, const gzp_fac_t *f, const facts_t *a, const gzp_fac_ctx_t *x, const char *st)
{
    size_t n = 0;
    gz_jw_arr(w);
    if (a->E) {
        date_json(w, a, x, "factory_ends", a->E, "factory_end_rule_applies", "signed_term", "term_start_plus_life",
                  "end_height", a->E, NULL, 0);
        n++;
    }
    if (!strcmp(st, "awaiting_funding") && f->fs_deadline) {
        if (f->role == 0)
            date_json(w, a, x, "funding_deadline", f->fs_deadline, "round_abandoned", "worked_out",
                      "ack_height_plus_deadline", "ack_height", f->ack_tip, "deadline_blocks", f->deadline_blocks);
        else
            date_json(w, a, x, "funding_deadline", f->fs_deadline, "round_abandoned", "worked_out",
                      "ack_height_plus_deadline", "planned_height", f->fs_tip, NULL, 0);
        n++;
    }
    gz_jw_end_arr(w);
    return n;
}

static void name_json(gz_jw *w, const facts_t *a)
{
    char d[300];
    size_t n = a->have_terms ? a->o.description_len : 0;
    if (n >= sizeof d) n = sizeof d - 1;
    if (n) memcpy(d, a->o.description, n);
    d[n] = 0;
    for (size_t i = 0; i < n; i++)
        if (d[i] == '\n') { d[i] = 0; break; }   /* the host's name for it: its description's first line */
    gz_jw_text(w, "name", n ? d : "A factory", "host", 120);
}

static void host_json(gz_jw *w, const facts_t *a)
{
    char hk[67], al[40];
    gz_jw_key(w, "host");
    gz_jw_obj(w);
    if (a->have_terms) {
        hexs(a->o.host_key, 33, hk);
        gz_jw_kstr(w, "key", hk);
    } else {
        gz_jw_knull(w, "key");
    }
    if (a->have_terms && a->o.alias_len && a->o.alias_len < sizeof al) {
        memcpy(al, a->o.alias, a->o.alias_len);
        al[a->o.alias_len] = 0;
        gz_jw_text(w, "alias", al, "host", 64);
    } else {
        gz_jw_knull(w, "alias");
    }
    gz_jw_knull(w, "link");            /* D-factview-3: not followed per factory yet */
    gz_jw_knull(w, "last_heard_at");
    gz_jw_end_obj(w);
}

static void host_view_json(gz_jw *w, const gzp_fac_t *f, const facts_t *a)
{
    gz_tree_params_t p;
    gz_jw_key(w, "host_view");
    gz_jw_obj(w);
    if (f->amount) gz_jw_kint(w, "funded_sat", (int64_t)f->amount);
    else gz_jw_knull(w, "funded_sat");
    gz_jw_knull(w, "members_online");
    gz_jw_kint(w, "members_moved", 0);
    gz_jw_knull(w, "fee_funds_ready_sat");
    gz_jw_kraw(w, "deadlines", "[]");
    if (shape(a, &p)) {
        gz_jw_key(w, "tree");
        gz_jw_obj(w);
        gz_jw_kint(w, "depth", p.D);
        levels_json(w, &p);
        gz_jw_kint(w, "leaves", a->members);   /* one member at each leaf */
        gz_jw_kstr(w, "leaf", "one_member");
        gz_jw_kint(w, "members", a->members);
        gz_jw_end_obj(w);
    } else {
        gz_jw_knull(w, "tree");
    }
    gz_jw_knull(w, "recovery");
    gz_jw_end_obj(w);
}

static void the_dates_first(gz_jw *w, const gzp_fac_t *f, const facts_t *a, const gzp_fac_ctx_t *x, const char *st)
{
    /* the list's next date (the web's row): the most urgent of the dates, here the nearest not passed */
    uint32_t due = 0;
    const char *kind = NULL;
    if (!strcmp(st, "awaiting_funding") && f->fs_deadline) due = f->fs_deadline, kind = "funding_deadline";
    else if (a->E) due = a->E, kind = "factory_ends";
    if (!kind) {
        gz_jw_knull(w, "next_date");
        return;
    }
    gz_jw_key(w, "next_date");
    if (!strcmp(kind, "factory_ends"))
        date_json(w, a, x, kind, due, "factory_end_rule_applies", "signed_term", "term_start_plus_life", "end_height",
                  due, NULL, 0);
    else
        date_json(w, a, x, kind, due, "round_abandoned", "worked_out", "ack_height_plus_deadline",
                  f->role == 0 ? "ack_height" : "planned_height", f->role == 0 ? f->ack_tip : f->fs_tip,
                  f->role == 0 ? "deadline_blocks" : NULL, f->deadline_blocks);
}

static void fac_json(const gzp_fac_t *f, const gzp_fac_ctx_t *x, gz_jw *w, int row)
{
    facts_t a;
    char id[GZ_LOCAL_ID_MAX + 8], fp[65];
    const char *st, *lid;
    facts(x, f, &a);
    st = state_of(f, &a);
    gzp_fac_id(x, f, id, sizeof id);
    hexs(f->scope, 32, fp);
    lid = x && x->lobby_id ? x->lobby_id(x->lobby_ctx, f->scope) : NULL;
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", id);
    gz_jw_kstr(w, "fingerprint", fp);
    gz_jw_kstr(w, "lobby_id", lid);
    name_json(w, &a);
    gz_jw_kstr(w, "role", f->role == 1 ? "host" : "member");
    gz_jw_kstr(w, "state", st);
    if (!strcmp(st, "abandoned")) gz_jw_kbool(w, "still_watched", gzp_fac_still_watched(f));
    if (!strcmp(st, "ended")) gz_jw_kstr(w, "ended_how", gz_api_exit_name(gz_api_exit_ended, GZ_API_XE_N, f->ended, "unknown"));
    host_json(w, &a);
    if (a.members) gz_jw_kint(w, "members", a.members);
    else gz_jw_knull(w, "members");
    if (row) {
        funding_json(w, f, &a);
        the_dates_first(w, f, &a, x, st);
        gz_jw_end_obj(w);
        return;
    }
    if (a.have_terms && f->current_len) {
        gz_jw_key(w, "terms");
        gzp_api_terms_bytes_json(w, f->outer, f->outer_len, f->current, f->current_len);
    } else {
        gz_jw_knull(w, "terms");
    }
    gz_jw_knull(w, "saved_copy_activity_id");
    funding_json(w, f, &a);
    tree_json(w, f, &a);
    gz_jw_knull(w, "channel");          /* Slice 1: no channels (16.1, review gap G5) */
    gz_jw_knull(w, "channels");
    gz_jw_key(w, "dates");
    dates_json(w, f, &a, x, st);
    gz_jw_knull(w, "exit");
#ifdef GZ_SOLO_TEST_BUILD
    /* SOLO-SWITCHES.md row 45, gazpacho-test-solo alone: the exit cost of the saved tree's own form; none for a
     * design-2 factory whose form the node does not tell (gzp_api_exit_cost_json writes null for no terms) */
    if (f->role == 0 && !strcmp(st, "live") && a.have_terms)
        gzp_api_exit_cost_json(w, gz_tree_member_profile(&a.o) == GZ_TREE_PROFILE_D2 && a.form >= GZ_TREE_FORM_D2_RULE0 ? &a.o : NULL,
                               x ? x->planning_feerate : 0, a.members,
                               a.form == GZ_TREE_FORM_SOLO ? GZ_TREE_LEAF_FORM_SOLO : GZ_TREE_LEAF_FORM_PAIR, 1,
                               x && x->reserve ? x->reserve(x->lobby_ctx, f->scope) : GZP_RESERVE_UNKNOWN);
#else
    if (f->role == 0 && !strcmp(st, "live") && a.have_terms)
        gzp_api_exit_cost_json(w, gz_tree_member_profile(&a.o) == GZ_TREE_PROFILE_D2 ? &a.o : NULL,
                               x ? x->planning_feerate : 0, a.members, GZ_TREE_LEAF_FORM_PAIR, 1,
                               x && x->reserve ? x->reserve(x->lobby_ctx, f->scope) : GZP_RESERVE_UNKNOWN);
#endif
    else
        gz_jw_knull(w, "exit_cost");
    gz_jw_knull(w, "exit_progress");
    gz_jw_knull(w, "move");
    gz_jw_knull(w, "unfinished_round");
    gz_jw_kraw(w, "trouble", "[]");
    if (f->role == 1) host_view_json(w, f, &a);
    else gz_jw_knull(w, "host_view");
    gz_jw_end_obj(w);
}

/* The next factory of the page's kind before place `i` of the order (older), or -1: the walk is newest first. */
static long older(const gzp_facs_t *l, long i, int watched_only, const gzp_fac_cut_t *cut)
{
    for (i--; i >= 0; i--)
        if (!watched_only || gzp_fac_listed(&l->f[l->order[i]], cut)) return i;
    return -1;
}

int gzp_facs_page(const gzp_facs_t *l, const gzp_fac_ctx_t *x, gz_jw *w, const char *cursor, int64_t limit,
                  const char *show, const char **bad)
{
    long i = (long)l->n_order;
    size_t shown = 0;
    int watched_only = show && !strcmp(show, "watched"), why = gzp_facs_incomplete(l);
    gzp_fac_cut_t cut = {0};
    char id[GZ_LOCAL_ID_MAX + 8];
    if (limit < 0 || limit > GZP_FAC_PAGE_MAX) {
        *bad = "limit";
        return 400;
    }
    if (show && !watched_only && strcmp(show, "all")) {
        *bad = "show";
        return 400;
    }
    if (!limit) limit = GZP_FAC_PAGE;
    /* newest first (9): the order each became a factory, which the journal's walk gives again at a start. The
     * order is kept as they come (listed()), so a page costs its own rows, not the whole past. */
    if (cursor && *cursor) {
        for (i--; i >= 0; i--) {
            gzp_fac_id(x, &l->f[l->order[i]], id, sizeof id);
            if (!strcmp(id, cursor)) break;
        }
        if (i < 0) {
            *bad = "cursor";
            return 400;
        }
    }
    /* above the bound the watched listing holds the most urgent (factories.h); the line is worked out once */
    if (watched_only) gzp_facs_cut(l, &cut);
    gz_jw_obj(w);
    gz_jw_key(w, "items");
    gz_jw_arr(w);
    while (shown < (size_t)limit && (i = older(l, i, watched_only, &cut)) >= 0) {
        fac_json(&l->f[l->order[i]], x, w, 1);
        shown++;
    }
    gz_jw_end_arr(w);
    if (i >= 0 && older(l, i, watched_only, &cut) >= 0) {
        gzp_fac_id(x, &l->f[l->order[i]], id, sizeof id);
        gz_jw_kstr(w, "next_cursor", id);
    } else {
        gz_jw_knull(w, "next_cursor");
    }
    /* said only when it is so (16.1), with the cause; the watched ones a full listing leaves out are counted */
    if (why) {
        gz_jw_kbool(w, "incomplete", 1);
        gz_jw_kstr(w, "incomplete_cause", gzp_fac_why_name(why));
    }
    if (gzp_facs_left_out(l)) {
        gz_jw_kint(w, "left_out", (int64_t)gzp_facs_left_out(l));
        gz_jw_kint(w, "watched", (int64_t)gzp_facs_watched(l));
    }
    gz_jw_key(w, "as_of");
    gz_jw_obj(w);
    gz_jw_kint(w, "height", x ? x->tip : 0);
    gz_jw_kint(w, "at", x ? x->now_s : 0);
    gz_jw_end_obj(w);
    gz_jw_end_obj(w);
    return 200;
}

int gzp_facs_one(const gzp_facs_t *l, const gzp_fac_ctx_t *x, gz_jw *w, const char *id)
{
    const gzp_fac_t *f = gzp_facs_by_id(l, x, id);
    if (!f) return 0;
    fac_json(f, x, w, 0);
    return 1;
}

int gzp_facs_dates(const gzp_facs_t *l, const gzp_fac_ctx_t *x, gz_jw *w, const char *id)
{
    const gzp_fac_t *f = gzp_facs_by_id(l, x, id);
    facts_t a;
    if (!f) return 0;
    facts(x, f, &a);
    gz_jw_obj(w);
    gz_jw_key(w, "dates");
    dates_json(w, f, &a, x, state_of(f, &a));
    gz_jw_end_obj(w);
    return 1;
}

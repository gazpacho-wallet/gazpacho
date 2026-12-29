/* The bundle's entries from the journal's records (bunset.h). */
#define _POSIX_C_SOURCE 200809L
#include "bunset.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "gazpacho/envelope.h"
#include "gzp.h"

/* The records of each ATTEMPT (gz_xb_note: a scope and its funding), as the journal holds them, while its exit has not
 * ended. The member's exit_plan is saved in its ack's batch (signslot.c, rev207b M-1), so the plan is in the bundle
 * before round_ack; payouts_held joins it in the round-outcome batch once G2 is wired (exit.md 3.3, 6.6).
 *
 * Only a live member's design-2 factory goes in: one with both records whose entry loads (a host plan and a design-1
 * plan never have payouts held; an ended exit's attempt is dropped at its exit_ended). The set has no bound of its own:
 * a wallet holds many factories over its life (quick read of #207, H1). Past GZ_XB_MAX_FACTORIES entries the funded
 * ones are kept first, then each lobby's newest attempt, then the earlier ones (gz_xb_rank), the earliest E first in
 * each, and the rest said; a bundle never stops a start, a penalty or an exit. */
typedef struct {
    uint8_t *plan, *held;
    size_t plan_len, held_len;
} bun_bytes_t;
static gz_xb_set_t *SET;      /* the same places in both */
static bun_bytes_t *BUN;
static size_t N, CAP;
static uint8_t (*OVER)[32];   /* the attempts whose end the journal holds, by local number */
static size_t N_OVER;
static struct {
    uint8_t local[32], *bytes;
    size_t len;
} KEEP[GZ_XB_MAX_FACTORIES];   /* the file's entries at this start (gzp_bun_keep) */
static size_t N_KEEP;
static gz_xe_t *CHECK_X;      /* the load check's engine (large), made once */
static gz_xe_solo_t *CHECK_WALK;

gz_xb_err_t gzp_bun_load(gz_xe_t *x, gz_xe_solo_t **walk, const gz_xe_port_t *port, gz_bytes_t entry)
{
    gz_xb_err_t r = gz_xb_load(x, port, entry);
    (void)walk;
#ifdef GZP_TEST_BUILD
    if (r == GZ_XB_VERSION) {   /* a solo tree's: the walk, in a test build only */
        if (!*walk && !(*walk = malloc(sizeof **walk))) abort();
        r = gz_xb_load_solo(x, *walk, port, entry);
    }
#endif
    return r;
}

static int put(uint8_t **dst, size_t *len, gz_bytes_t b)
{
    if (*dst && *len == b.len && memcmp(*dst, b.data, b.len) == 0) return 0;
    free(*dst);
    if (!(*dst = malloc(b.len ? b.len : 1))) abort();
    memcpy(*dst, b.data, b.len);
    *len = b.len;
    return 1;
}

int gzp_bun_note(const gz_record_t *r)
{
    size_t at = 0;
    gz_xb_note_t what;
    while ((what = gz_xb_note(SET, &N, CAP, r, &at)) == GZ_XB_NOTE_FULL || (!SET && CAP == 0)) {
        size_t cap = CAP ? 2 * CAP : 16;
        if (!(SET = realloc(SET, cap * sizeof *SET)) || !(BUN = realloc(BUN, cap * sizeof *BUN))) abort();
        memset(BUN + CAP, 0, (cap - CAP) * sizeof *BUN);
        CAP = cap;
    }
    switch (what) {
    case GZ_XB_NOTE_PUT: {
        int changed = r->type == GZ_XE_REC_PLAN ? put(&BUN[at].plan, &BUN[at].plan_len, r->bytes)
                                                : put(&BUN[at].held, &BUN[at].held_len, r->bytes);
        return changed || N > GZ_XB_MAX_FACTORIES;
    }
    case GZ_XB_NOTE_DROP:       /* the exit is over: out of the bundle, and an entry of it in the file is not kept */
        if (!(OVER = realloc(OVER, (N_OVER + 1) * sizeof *OVER))) abort();
        if (gz_xb_local_id((gz_bytes_t){ BUN[at].plan, BUN[at].plan_len }, OVER[N_OVER])) N_OVER++;
        free(BUN[at].plan);
        free(BUN[at].held);
        BUN[at] = BUN[N];
        memset(&BUN[N], 0, sizeof BUN[N]);
        return 1;
    case GZ_XB_NOTE_MARK:       /* the ranks matter only when not all fit */
        return N > GZ_XB_MAX_FACTORIES;
    default:
        return 0;
    }
}

void gzp_bun_keep(gz_bytes_t contents)
{
    gz_bytes_t e, plan;
    for (size_t i = 0; N_KEEP < GZ_XB_MAX_FACTORIES && gz_xb_contents_get(contents, i, &e) == 1; i++) {
        if (gz_rec_find(e, 2, &plan) != 1 || !gz_xb_local_id(plan, KEEP[N_KEEP].local)) continue;
        if (!(KEEP[N_KEEP].bytes = malloc(e.len))) abort();
        memcpy(KEEP[N_KEEP].bytes, e.data, e.len);
        KEEP[N_KEEP++].len = e.len;
    }
}

/* 1 when the journal holds the plan and the payouts of the attempt, or its end. */
static int accounted(const uint8_t local[32])
{
    for (size_t i = 0; i < N; i++)
        if (memcmp(SET[i].local, local, 32) == 0 && SET[i].has_plan && SET[i].has_held) return 1;
    for (size_t i = 0; i < N_OVER; i++)
        if (memcmp(OVER[i], local, 32) == 0) return 1;
    return 0;
}

void gzp_bun_clear(void)
{
    for (size_t i = 0; i < N_KEEP; i++) free(KEEP[i].bytes);
    memset(KEEP, 0, sizeof KEEP);
    N_KEEP = 0;
    free(OVER);
    OVER = NULL;
    N_OVER = 0;
    for (size_t i = 0; i < N; i++) {
        free(BUN[i].plan);
        free(BUN[i].held);
        memset(&BUN[i], 0, sizeof BUN[i]);
    }
    N = 0;
}

typedef struct {
    uint8_t *bytes;
    size_t len;
    int rank;
    uint32_t end_height;
} pick_t;

static int by_need(const void *a, const void *b)
{
    const pick_t *x = a, *y = b;
    if (x->rank != y->rank) return x->rank - y->rank;
    return (x->end_height > y->end_height) - (x->end_height < y->end_height);
}

/* p's entry as the watcher will load it: 1 and its end date, or 0 when the watcher would refuse it (said, the others
 * still go in; p's bytes freed). An entry of a solo tree's factory that this program does not run is carried all the
 * same: written over without it, the file would hold nothing for the version that does. */
static int admit(pick_t *p)
{
    gz_bytes_t e = { p->bytes, p->len };
    gz_xb_err_t r;
    if (!CHECK_X && !(CHECK_X = malloc(sizeof *CHECK_X))) abort();
    r = gzp_bun_load(CHECK_X, &CHECK_WALK, NULL, e);
    if (r == GZ_XB_OK) {
        p->end_height = CHECK_X->plan.end_height;
        return 1;
    }
    if (r == GZ_XB_VERSION && gz_xb_entry_end(e, &p->end_height)) {
        gzp_log("bundle-entry-carried end_height=%u", (unsigned)p->end_height);
        return 1;
    }
    /* what the journal's engine took, the watcher refuses */
    gzp_log("bundle-entry-refused why=%u", (unsigned)r);
    free(p->bytes);
    return 0;
}

/* Set i's entry into *p: 1, or 0 when it has none. */
static int pick(size_t i, pick_t *p)
{
    size_t cap;
    if (!SET[i].has_plan || !SET[i].has_held) return 0;   /* a host or design-1 plan: no payouts held */
    cap = BUN[i].plan_len + BUN[i].held_len + 64;
    if (!(p->bytes = malloc(cap))) abort();
    p->rank = gz_xb_rank(&SET[i]);
    if (gz_xb_entry(SET[i].scope, (gz_bytes_t){ BUN[i].plan, BUN[i].plan_len },
                    (gz_bytes_t){ BUN[i].held, BUN[i].held_len }, p->bytes, cap, &p->len) != GZ_XB_OK) {
        gzp_log("bundle-entry-refused why=entry");
        free(p->bytes);
        return 0;
    }
    return admit(p);
}

/* Entry i of the file, which the journal does not account for. */
static int pick_kept(size_t i, pick_t *p)
{
    if (accounted(KEEP[i].local)) return 0;
    if (!(p->bytes = malloc(KEEP[i].len))) abort();
    memcpy(p->bytes, KEEP[i].bytes, KEEP[i].len);
    p->len = KEEP[i].len;
    p->rank = 1;                /* as a lobby's newest: it may be funded, and nothing here says so */
    if (!admit(p)) return 0;
    gzp_log("bundle-entry-file-only end_height=%u", (unsigned)p->end_height);
    return 1;
}

int gzp_bun_write(gzp_pfile_t *pf, const gz_xb_deadline_t *dl, size_t ndl)
{
    pick_t *pk = NULL;
    gz_bytes_t e[GZ_XB_MAX_FACTORIES];
    uint8_t *c = NULL;
    size_t n = 0, live = 0, total = 64, cl = 0;
    int r = -1;
    if (N + N_KEEP && !(pk = calloc(N + N_KEEP, sizeof *pk))) abort();
    for (size_t i = 0; i < N; i++) live += (size_t)pick(i, &pk[live]);
    for (size_t i = 0; i < N_KEEP; i++) live += (size_t)pick_kept(i, &pk[live]);
    if (live > GZ_XB_MAX_FACTORIES) {
        qsort(pk, live, sizeof *pk, by_need);
        gzp_log("bundle-over-cap live=%zu kept=%u dropped=%zu", live, GZ_XB_MAX_FACTORIES,
                live - GZ_XB_MAX_FACTORIES);
    }
    n = live < GZ_XB_MAX_FACTORIES ? live : GZ_XB_MAX_FACTORIES;
    for (size_t k = 0; k < n; k++) {
        e[k].data = pk[k].bytes;
        e[k].len = pk[k].len;
        total += pk[k].len + 16;
    }
    if (n == 0 && ndl == 0 && access(pf->bundle_path, F_OK) != 0) {
        r = 0;   /* nothing to hold, and no bundle to empty */
        goto out;
    }
    total += ndl * GZ_XB_DL_LEN + 16;
    if (!(c = malloc(total))) abort();
    if (gz_xb_contents_dl(e, n, dl, ndl, c, total, &cl) == GZ_XB_OK && gzp_bundle_write(pf, c, cl) == 0) {
        gzp_log("bundle-written factories=%zu counter=%llu bytes=%zu deadlines=%zu", n,
                (unsigned long long)pf->bundle_counter, cl, ndl);
        r = 0;
    }
out:
    for (size_t k = 0; k < live; k++) free(pk[k].bytes);
    free(pk);
    free(c);
    if (r != 0) gzp_log("bundle-write-failed");
    return r;
}

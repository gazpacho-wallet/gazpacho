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
 * each, and the person is told of the rest (say_left_out); a bundle never stops a start, a penalty or an exit. */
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
static int COPIED;              /* since this start a copy (watch.gzw.newer...) holds every entry of KEEP */
#define REC_CHANNEL_INDEX 0x0005001cu   /* channel_index (journal.md 9.2): 2 the channel's id, 18 the state */
#define INDEX_RETIRED 3u                /* the attempt's funding can never exist */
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

typedef struct {
    uint8_t *bytes, local[32];
    size_t len;
    int rank, file_only;
    uint32_t end_height;
} pick_t;

/* Set i's entry into *p: 1, or 0 when it has none. */
static int entry_of(size_t i, pick_t *p)
{
    size_t cap;
    if (!SET[i].has_plan || !SET[i].has_held) return 0;   /* a host or design-1 plan: no payouts held */
    cap = BUN[i].plan_len + BUN[i].held_len + 64;
    memset(p, 0, sizeof *p);
    if (!(p->bytes = malloc(cap))) abort();
    memcpy(p->local, SET[i].local, 32);
    p->rank = gz_xb_rank(&SET[i]);
    if (gz_xb_entry(SET[i].scope, (gz_bytes_t){ BUN[i].plan, BUN[i].plan_len },
                    (gz_bytes_t){ BUN[i].held, BUN[i].held_len }, p->bytes, cap, &p->len) == GZ_XB_OK)
        return 1;
    gzp_log("bundle-entry-refused why=entry");
    free(p->bytes);
    return 0;
}

/* More attempts than places, those only the file knows with them: a change of rank alone can bring one in. */
static int crowded(void) { return N + N_KEEP > GZ_XB_MAX_FACTORIES; }

static void over_add(const uint8_t local[32])
{
    if (!(OVER = realloc(OVER, (N_OVER + 1) * sizeof *OVER))) abort();
    memcpy(OVER[N_OVER++], local, 32);
}

/* Set `at` is out of SET, the last in its place: its bytes too, and an entry of it in the file is not kept. */
static void dropped(size_t at)
{
    uint8_t local[32];
    if (gz_xb_local_id((gz_bytes_t){ BUN[at].plan, BUN[at].plan_len }, local)) over_add(local);
    free(BUN[at].plan);
    free(BUN[at].held);
    BUN[at] = BUN[N];
    memset(&BUN[N], 0, sizeof BUN[N]);
}

/* 1 when the entry's member channel has this id (BOLT 2: the last tree transaction's txid, the output's index XORed
 * into its last two bytes; a leaf transaction's index is 0). An entry this program does not run is no channel's. */
static int is_channel(gz_bytes_t entry, const uint8_t id[32])
{
    uint8_t own[32];
    if (!CHECK_X && !(CHECK_X = malloc(sizeof *CHECK_X))) abort();
    if (gzp_bun_load(CHECK_X, &CHECK_WALK, NULL, entry) != GZ_XB_OK) return 0;
    memcpy(own, CHECK_X->plan.node[CHECK_X->plan.n_nodes - 1u].txid, 32);
    own[31] ^= CHECK_X->plan.chan_vout;
    return memcmp(own, id, 32) == 0;
}

/* channel_index at state 3: that attempt's funding can never exist, so its entry goes, and no other. */
static int note_retired(gz_bytes_t rec)
{
    gz_bytes_t id, st;
    int gone = 0;
    if (gz_rec_find(rec, 2, &id) != 1 || id.len != 32 || gz_rec_find(rec, 18, &st) != 1 || st.len != 1 ||
        st.data[0] != INDEX_RETIRED)
        return 0;
    for (size_t i = N; i-- > 0;) {
        pick_t p;
        int is;
        if (!entry_of(i, &p)) continue;
        is = is_channel((gz_bytes_t){ p.bytes, p.len }, id.data);
        free(p.bytes);
        if (!is) continue;
        SET[i] = SET[--N];
        dropped(i);
        gone = 1;
    }
    for (size_t i = 0; i < N_KEEP; i++)
        if (is_channel((gz_bytes_t){ KEEP[i].bytes, KEEP[i].len }, id.data)) {
            over_add(KEEP[i].local);
            gone = 1;
        }
    return gone;
}

int gzp_bun_note(const gz_record_t *r)
{
    size_t at = 0;
    gz_xb_note_t what;
    if (r->type == REC_CHANNEL_INDEX) return note_retired(r->bytes);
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
        return changed || crowded();
    }
    case GZ_XB_NOTE_DROP:       /* the exit is over: out of the bundle, and an entry of it in the file is not kept */
        dropped(at);
        return 1;
    case GZ_XB_NOTE_MARK:       /* the ranks matter only when not all fit */
        return crowded();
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
    COPIED = 0;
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

static int pick(size_t i, pick_t *p) { return entry_of(i, p) && admit(p); }

/* Entry i of the file, which the journal does not account for. */
static int pick_kept(size_t i, pick_t *p)
{
    if (accounted(KEEP[i].local)) return 0;
    if (!(p->bytes = malloc(KEEP[i].len))) abort();
    memcpy(p->bytes, KEEP[i].bytes, KEEP[i].len);
    memcpy(p->local, KEEP[i].local, 32);
    p->len = KEEP[i].len;
    p->rank = 1;                /* as a lobby's newest: it may be funded, and nothing here says so */
    p->file_only = 1;
    if (!admit(p)) return 0;
    gzp_log("bundle-entry-file-only end_height=%u", (unsigned)p->end_height);
    return 1;
}

/* The n entries that found no place, and who is told. The bundle's deadline list gets the earliest E among them, as a
 * step that needs the key: nobody pays them while the wallet is locked, so the locked status asks for an unlock before
 * that block, after a restart too; in a full list it takes the place of the latest payment, when that is later still.
 * Returns the list's length. */
static size_t say_left_out(const pick_t *out, size_t n, gz_xb_deadline_t *dl, size_t ndl)
{
    const pick_t *first = out;
    size_t file_only = 0, late = 0;
    for (size_t k = 0; k < n; k++) {
        if (out[k].end_height < first->end_height) first = &out[k];
        file_only += (size_t)out[k].file_only;
    }
    gzp_log("bundle-over-cap kept=%u dropped=%zu file_only=%zu unlock_by=%u", GZ_XB_MAX_FACTORIES, n, file_only,
            (unsigned)first->end_height);
    if (!first->end_height) return ndl;
    if (ndl == GZ_XB_MAX_DEADLINES) {
        for (size_t k = 1; k < ndl; k++)
            if (dl[k].deadline > dl[late].deadline) late = k;
        if (dl[late].deadline <= first->end_height) return ndl;   /* the list asks for an earlier unlock already */
        dl[late] = dl[--ndl];
    }
    memset(&dl[ndl], 0, sizeof dl[ndl]);
    dl[ndl].kind = GZ_XB_DL_EXIT_STEP;
    dl[ndl].a = gz_get_u32(first->local);
    dl[ndl].deadline = first->end_height;
    return ndl + 1;
}

/* The picks in the order of need. Of an entry that only the file knows an unlock knows nothing: before one loses its
 * place the file as it stands, which holds them all, is kept beside the new one (storage-encryption.md 8.7.4 rule 4),
 * and the status says so. If no copy can be made, those entries go first: they always fit, and what is left out is then
 * in the journal, where an unlock finds it. */
static void in_order(gzp_pfile_t *pf, pick_t *pk, size_t live)
{
    size_t file_only = 0;
    qsort(pk, live, sizeof *pk, by_need);
    for (size_t k = GZ_XB_MAX_FACTORIES; k < live; k++) file_only += (size_t)pk[k].file_only;
    if (!file_only || COPIED) return;
    if (gzp_bundle_keep_newer(pf) == 0) {
        COPIED = 1;
        return;
    }
    gzp_log("bundle-copy-failed");
    for (size_t k = 0; k < live; k++)
        if (pk[k].file_only) pk[k].rank = -1;
    qsort(pk, live, sizeof *pk, by_need);
}

int gzp_bun_write(gzp_pfile_t *pf, const gz_xb_deadline_t *deadlines, size_t n_deadlines)
{
    pick_t *pk = NULL;
    gz_bytes_t e[GZ_XB_MAX_FACTORIES];
    gz_xb_deadline_t dl[GZ_XB_MAX_DEADLINES];
    uint8_t *c = NULL;
    size_t n = 0, live = 0, total = 64, cl = 0, ndl = 0;
    int r = -1;
    if (n_deadlines > GZ_XB_MAX_DEADLINES) return -1;
    for (size_t k = 0; k < n_deadlines; k++)
        if (deadlines[k].kind != GZ_XB_DL_EXIT_STEP) dl[ndl++] = deadlines[k];   /* the last file's own: made afresh */
    if (N + N_KEEP && !(pk = calloc(N + N_KEEP, sizeof *pk))) abort();
    for (size_t i = 0; i < N; i++) live += (size_t)pick(i, &pk[live]);
    for (size_t i = 0; i < N_KEEP; i++) live += (size_t)pick_kept(i, &pk[live]);
    if (live > GZ_XB_MAX_FACTORIES) {
        in_order(pf, pk, live);
        ndl = say_left_out(pk + GZ_XB_MAX_FACTORIES, live - GZ_XB_MAX_FACTORIES, dl, ndl);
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

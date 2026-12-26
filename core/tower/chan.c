/* A channel's blobs for the tower and the folder copy. See tower_chan.h
 * (SL2-B7). Built on tentative owner decisions (2026-12-07); to be compared
 * with the owner's final answers. */
#include "gazpacho/tower_chan.h"
#include "gazpacho/autospend.h"

#include <stdlib.h>
#include <string.h>

#include <sodium.h>

#include "gazpacho/exit_engine.h"

static void put(uint8_t *p, uint64_t v, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8 * (n - 1 - i)));
}

static uint64_t get(const uint8_t *p, size_t n)
{
    uint64_t v = 0;
    size_t i;
    for (i = 0; i < n; i++) v = v << 8 | p[i];
    return v;
}

static int is_point(const uint8_t k[33]) { return k[0] == 2 || k[0] == 3; }

/* ------------------------------------------------- CH-19's fixed fields */

static int fixed_ok(const gz_che_record_t *r)
{
    return r->use_revocation_leaf == 1 && r->payout_len >= 1 && r->payout_len <= 34 && is_point(r->host_delayed) &&
           is_point(r->host_payment);
}

int gz_twc_fixed_encode(const gz_che_record_t *r, uint8_t out[GZ_TWC_FIXED_LEN])
{
    size_t o = 0;
    if (!r || !out || !fixed_ok(r)) return -1;
    put(out + o, r->chan_index, 4), o += 4;
    put(out + o, r->epoch, 4), o += 4;
    memcpy(out + o, r->host_delayed, 33), o += 33;
    memcpy(out + o, r->host_payment, 33), o += 33;
    out[o++] = r->use_revocation_leaf;
    put(out + o, r->to_self_delay, 4), o += 4;
    memcpy(out + o, r->funding_txid, 32), o += 32;
    put(out + o, r->funding_vout, 4), o += 4;
    out[o++] = r->payout_len;
    memset(out + o, 0, 34);
    memcpy(out + o, r->payout_script, r->payout_len);
    return 0;
}

int gz_twc_fixed_decode(const uint8_t *b, size_t len, gz_che_record_t *r)
{
    size_t o = 0, i;
    if (!r) return -1;
    memset(r, 0, sizeof *r);
    r->revoked_high = GZ_CHE_NONE;
    if (!b || len != GZ_TWC_FIXED_LEN) return -1;
    r->chan_index = (uint32_t)get(b + o, 4), o += 4;
    r->epoch = (uint32_t)get(b + o, 4), o += 4;
    memcpy(r->host_delayed, b + o, 33), o += 33;
    memcpy(r->host_payment, b + o, 33), o += 33;
    r->use_revocation_leaf = b[o++];
    r->to_self_delay = (uint32_t)get(b + o, 4), o += 4;
    memcpy(r->funding_txid, b + o, 32), o += 32;
    r->funding_vout = (uint32_t)get(b + o, 4), o += 4;
    r->payout_len = b[o++];
    if (!fixed_ok(r)) goto bad;
    memcpy(r->payout_script, b + o, r->payout_len);
    for (i = r->payout_len; i < 34; i++)
        if (b[o + i]) goto bad;
    return 0;
bad:
    memset(r, 0, sizeof *r);
    r->revoked_high = GZ_CHE_NONE;
    return -1;
}

void gz_twc_ref(const gz_che_record_t *r, uint8_t ref[8])
{
    put(ref, r->epoch, 4);
    put(ref + 4, r->chan_index, 4);
}

/* ------------------------------------------------------------ state blobs */

int gz_twc_header(uint32_t W, gz_tw_header *h)
{
    if (!h) return -1;
    memset(h, 0, sizeof *h);
    if (gz_ch_ladder_L(W) == 0) return -1;
    h->version = 1;
    h->send_by_delta = W - GZ_CH_LADDER_BAM;
    h->rush = (uint16_t)GZ_CH_LADDER_RUSH;
    return 0;
}

/* Every rung's lock is the header's for its place (2.2, E5). */
static int locks_ok(const gz_tw_ladder *l, const gz_tw_header *h)
{
    unsigned k;
    for (k = 0; k < l->n_rungs; k++) {
        gz_tw_tx tx;
        long lock;
        if (gz_tw_tx_parse_rung(l->rung[k], l->rung_len[k], &tx) != 0) return 0;
        lock = tx.n_in == 1 ? gz_tw_seq_blocks(tx.in[0].sequence, tx.version) : -1;
        gz_tw_tx_free(&tx);
        if (lock < 0 || (uint32_t)lock != gz_tw_lock(k, l->n_rungs, h->send_by_delta, h->rush)) return 0;
    }
    return 1;
}

int gz_twc_state_build(const gz_chpf_entry_t *e, uint32_t W, uint8_t *pt)
{
    static const size_t max_recs = GZ_TW_MAX_LADDERS;
    gz_tw_record_in *recs;
    gz_tw_header h;
    size_t nr = 0;
    uint32_t i = 0;
    int rc = -1;
    GZ_AX_LABEL(PENALTY);   /* spec/safety-rule.md 3b (AX-R1; review a M2): AX-1 handed to a tower, sealed here */
    if (gz_ax_admit(GZ_AX_PENALTY) != GZ_AX_OK) return -2;   /* first: no blob is built */
    /* the profile's shape (gz_ch_ladders_ok refuses none, or more than GZ_CH_MAX_PENALTY) */
    if (!e || !pt || gz_twc_header(W, &h) != 0 || !gz_ch_ladders_ok(e->pen, e->n_pen)) return -1;
    if (!(recs = calloc(max_recs, sizeof *recs))) return -1;
    while (i < e->n_pen) {
        const gz_ch_penalty_signed_t *a = &e->pen[i];
        gz_tw_record_in *r;
        if (nr == max_recs) goto out;
        r = &recs[nr++];
        r->kind = GZ_TW_KIND_LADDER;
        r->ladder.target = a->target;
        memcpy(r->ladder.spent_txid, a->prev_txid, 32);
        r->ladder.spent_vout = a->prev_vout;
        while (i < e->n_pen && e->pen[i].target == a->target && e->pen[i].htlc == a->htlc) {
            if (r->ladder.n_rungs == GZ_TW_MAX_RUNGS) goto out;
            r->ladder.rung[r->ladder.n_rungs] = e->pen[i].raw;
            r->ladder.rung_len[r->ladder.n_rungs] = e->pen[i].len;
            r->ladder.n_rungs++;
            i++;
        }
        /* the tower's own first pass: one input and one output, the named
         * outpoint, targets 0 and 1 spending the trigger */
        if (!locks_ok(&r->ladder, &h) || gz_tw_check_structure(&r->ladder, e->trigger) != GZ_TW_CHECK_OK) goto out;
    }
    rc = gz_tw_blob_build(&h, recs, nr, gz_ch_state_blob_size(), pt) == 0 ? 0 : -1;
out:
    free(recs);
    return rc;
}

int gz_twc_state_seal(const gz_chpf_entry_t *e, uint32_t W, uint8_t loc[GZ_TW_LOCATOR_LEN], uint8_t *blob,
                      size_t *len)
{
    size_t size = gz_ch_state_blob_size();
    uint8_t *pt;
    if (len) *len = 0;
    if (!e || !loc || !blob || !len || !(pt = malloc(size))) return -1;
    if (gz_twc_state_build(e, W, pt) != 0) {
        free(pt);
        return -1;
    }
    gz_tw_state_locator(e->trigger, loc);
    gz_tw_state_seal(e->trigger, pt, size, blob);
    *len = size + GZ_TW_TAG_LEN;
    sodium_memzero(pt, size);
    free(pt);
    return 0;
}

int gz_twc_state_same(const gz_chpf_entry_t *e, uint32_t W, const uint8_t *blob, size_t len)
{
    size_t size = gz_ch_state_blob_size() + GZ_TW_TAG_LEN, n = 0;
    uint8_t loc[GZ_TW_LOCATOR_LEN], *mine;
    int same;
    if (!e || !blob || !(mine = malloc(size))) return 0;
    same = gz_twc_state_seal(e, W, loc, mine, &n) == 0 && n == len && memcmp(mine, blob, len) == 0;
    free(mine);
    return same;
}

/* ----------------------------------------------------------- backup blobs */

size_t gz_twc_unacked(const gz_twm_secret_entry *all, size_t n, uint64_t acked_through, size_t *first)
{
    size_t i = 0;
    if (acked_through != GZ_CHE_NONE)
        while (i < n && all[i].number <= acked_through) i++;
    if (first) *first = i;
    return n - i;
}

/* Strictly ascending, none above highest, the last one highest when any. */
static int entries_ok(const gz_twm_secret_entry *e, size_t n, uint64_t highest, int last_is_highest)
{
    size_t i;
    if (n && !e) return 0;
    for (i = 0; i < n; i++) {
        if (e[i].number > highest) return 0;
        if (i && e[i].number <= e[i - 1].number) return 0;
    }
    return !last_is_highest || n == 0 || e[n - 1].number == highest;
}

int gz_twc_backup(const gz_che_record_t *r, const uint8_t factory_id[32], const gz_twm_secret_entry *e, size_t n,
                  uint8_t fixed[GZ_TWC_FIXED_LEN], gz_twm_bk *b)
{
    if (!b) return -1;
    memset(b, 0, sizeof *b);
    if (!r || !factory_id || !fixed || r->revoked_high == GZ_CHE_NONE || n > GZ_TWM_MAX_ENTRIES ||
        !entries_ok(e, n, r->revoked_high, 1) || gz_twc_fixed_encode(r, fixed) != 0)
        return -1;
    gz_twc_ref(r, b->ref);
    memcpy(b->factory_id, factory_id, 32);
    put(b->channel, r->chan_index, 4);
    b->fixed = fixed;
    b->fixed_len = GZ_TWC_FIXED_LEN;
    b->n = n;
    b->e = e;
    b->highest = r->revoked_high;
    return 0;
}

/* -------------------------------------------------------- the folder copy */

int gz_twc_folder_id(const uint8_t root[32], uint32_t k, uint8_t folder_id[32])
{
    uint8_t pre[36];
    if (!root || !folder_id || k >= GZ_TWC_FOLDERS_MAX) return -1;
    memcpy(pre, root, 32);
    put(pre + 32, k, 4);
    gz_tw_tagged("gazpacho/folder-id", pre, sizeof pre, folder_id);
    sodium_memzero(pre, sizeof pre);
    return 0;
}

void gz_twc_folder_key(const uint8_t folder_id[32], uint8_t key[GZ_TW_TOWER_KEY_LEN])
{
    key[0] = 0;
    memcpy(key + 1, folder_id, 32);
}

/* D-sl2b7-6: an entry is lost from a folder only when the next
 * GZ_TWC_COPY_ENTRIES items are all missing, past which a restore's scan
 * has already stopped; that holds only while the cap is at least the scan's
 * stopping point (watchtower.md 2.4.2, rev327a R1-N1). */
_Static_assert(GZ_TWC_COPY_ENTRIES >= GZ_TWC_ITEM_GAP, "an item carries at least the restore's stopping point of entries");

#define COPY_HEAD (1u + 8u + 32u + 4u + 2u)   /* version, ref, factory_id, channel, fixed_len */

size_t gz_twc_copy_size(void)
{
    /* the penalty-file entry: its 128-byte head, 112 bytes per rung beside
     * the rung's own bytes, and the rungs' bytes, which the state blob's
     * size already bounds (gz_ch_state_blob_size: each at its largest) */
    size_t blob = gz_ch_state_blob_size(), pen, used;
    if (blob == 0) return 0;
    pen = 128u + (size_t)GZ_CH_MAX_PENALTY * 112u + blob;
    used = COPY_HEAD + GZ_TWC_FIXED_LEN + 4u + GZ_TWC_COPY_ENTRIES * 40u + 8u + 4u + pen;
    return (used + 1023u) / 1024u * 1024u;
}

static size_t copy_used(const gz_twc_copy *c)
{
    return COPY_HEAD + c->bk.fixed_len + 4 + c->bk.n * 40 + 8 + 4 + c->pen_len;
}

/* The checks the decoder makes, on the fields: fixed fields that decode, a
 * ref and channel that are theirs, entries, and a penalty-file entry for
 * `highest` on the record's channel output. */
static int copy_ok(const gz_twc_copy *c, gz_che_record_t *rec, gz_chpf_entry_t *pe)
{
    uint8_t ref[8], ch[4];
    if (gz_twc_fixed_decode(c->bk.fixed, c->bk.fixed_len, rec) != 0) return 0;
    gz_twc_ref(rec, ref);
    put(ch, rec->chan_index, 4);
    if (memcmp(ref, c->bk.ref, 8) != 0 || memcmp(ch, c->bk.channel, 4) != 0) return 0;
    if (c->bk.n > GZ_TWC_COPY_ENTRIES || !entries_ok(c->bk.e, c->bk.n, c->bk.highest, 0)) return 0;
    if (!c->pen || gz_chpf_decode(c->pen, c->pen_len, pe) != GZ_CHPF_OK) return 0;
    return pe->n == c->bk.highest && memcmp(pe->funding_txid, rec->funding_txid, 32) == 0 &&
           pe->funding_vout == rec->funding_vout;
}

int gz_twc_copy_encode(const gz_twc_copy *c, uint8_t *out, size_t cap, size_t *len)
{
    gz_che_record_t rec;
    gz_chpf_entry_t *pe;
    size_t o = 0, i, used, size;
    int ok;
    if (len) *len = 0;
    if (!c || !out || !len) return -1;
    if (!(pe = malloc(sizeof *pe))) return -1;
    ok = copy_ok(c, &rec, pe);
    free(pe);
    if (!ok) return -1;
    used = copy_used(c);
    size = gz_twc_copy_size();
    if (!size || used > size || cap < size) return -1;
    out[o++] = GZ_TWM_VERSION;
    memcpy(out + o, c->bk.ref, 8), o += 8;
    memcpy(out + o, c->bk.factory_id, 32), o += 32;
    memcpy(out + o, c->bk.channel, 4), o += 4;
    put(out + o, c->bk.fixed_len, 2), o += 2;
    memcpy(out + o, c->bk.fixed, c->bk.fixed_len), o += c->bk.fixed_len;
    put(out + o, c->bk.n, 4), o += 4;
    for (i = 0; i < c->bk.n; i++) {
        put(out + o, c->bk.e[i].number, 8);
        memcpy(out + o + 8, c->bk.e[i].secret, 32);
        o += 40;
    }
    put(out + o, c->bk.highest, 8), o += 8;
    put(out + o, c->pen_len, 4), o += 4;
    memcpy(out + o, c->pen, c->pen_len), o += c->pen_len;
    memset(out + o, 0, size - o);
    *len = size;
    return 0;
}

int gz_twc_copy_decode(const uint8_t *pt, size_t len, gz_twc_copy *out, gz_twm_secret_entry *entries, size_t cap,
                       gz_che_record_t *rec, gz_chpf_entry_t *pe)
{
    size_t o = 0, i, n, pl;
    if (!out) return -1;
    memset(out, 0, sizeof *out);
    if (!pt || !rec || !pe || (cap && !entries)) return -1;
    if (len != gz_twc_copy_size() || len < COPY_HEAD || pt[0] != GZ_TWM_VERSION) goto bad;
    o = 1;
    memcpy(out->bk.ref, pt + o, 8), o += 8;
    memcpy(out->bk.factory_id, pt + o, 32), o += 32;
    memcpy(out->bk.channel, pt + o, 4), o += 4;
    out->bk.fixed_len = (size_t)get(pt + o, 2), o += 2;
    if (len - o < out->bk.fixed_len + 4) goto bad;
    out->bk.fixed = pt + o, o += out->bk.fixed_len;
    n = (size_t)get(pt + o, 4), o += 4;
    if (n > GZ_TWM_MAX_ENTRIES || n > cap || n * 40 > len - o) goto bad;
    for (i = 0; i < n; i++) {
        entries[i].number = get(pt + o, 8);
        memcpy(entries[i].secret, pt + o + 8, 32);
        o += 40;
    }
    out->bk.n = n;
    out->bk.e = entries;
    if (len - o < 12) goto bad;
    out->bk.highest = get(pt + o, 8), o += 8;
    pl = (size_t)get(pt + o, 4), o += 4;
    if (pl > len - o) goto bad;
    out->pen = pt + o;
    out->pen_len = pl;
    o += pl;
    for (i = o; i < len; i++)
        if (pt[i]) goto bad;
    if (!copy_ok(out, rec, pe)) goto bad;
    return 0;
bad:
    if (entries && cap) sodium_memzero(entries, cap * sizeof *entries);
    memset(out, 0, sizeof *out);
    memset(rec, 0, sizeof *rec);
    memset(pe, 0, sizeof *pe);
    return -1;
}

/* backup_root ‖ folder_key ‖ ref ‖ u64(i), as 2.4's derivation, under the
 * folder copy's own tags (D-sl2b7-1). */
static void copy_th(const char *tag, const uint8_t root[32], const uint8_t folder_id[32], const uint8_t ref[8],
                    uint64_t i, uint8_t out[32])
{
    uint8_t pre[32 + 33 + 8 + 8];
    memcpy(pre, root, 32);
    gz_twc_folder_key(folder_id, pre + 32);
    memcpy(pre + 65, ref, 8);
    put(pre + 73, i, 8);
    gz_tw_tagged(tag, pre, sizeof pre, out);
    sodium_memzero(pre, sizeof pre);
}

void gz_twc_copy_locator(const uint8_t root[32], const uint8_t folder_id[32], const uint8_t ref[8], uint64_t i,
                         uint8_t loc[GZ_TW_LOCATOR_LEN])
{
    uint8_t h[32];
    copy_th("gazpacho/folder-copy-locator", root, folder_id, ref, i, h);
    memcpy(loc, h, GZ_TW_LOCATOR_LEN);
}

int gz_twc_copy_seal(const uint8_t root[32], const uint8_t folder_id[32], uint64_t i, const gz_twc_copy *c,
                     uint8_t **blob, size_t *len, uint8_t loc[GZ_TW_LOCATOR_LEN])
{
    uint8_t key[32], *pt;
    size_t cap, pl = 0;
    if (blob) *blob = NULL;
    if (len) *len = 0;
    if (!root || !folder_id || !c || !blob || !len || !loc) return -1;
    /* the item of state n only under counter n, which a restore's scan reaches (rev327a R1-M1) */
    if (c->bk.highest != i) return -1;
    cap = gz_twc_copy_size();
    if (!cap || !(pt = malloc(cap))) return -1;
    if (gz_twc_copy_encode(c, pt, cap, &pl) != 0 || !(*blob = malloc(pl + GZ_TW_TAG_LEN))) {
        free(pt);
        return -1;
    }
    copy_th("gazpacho/folder-copy-key", root, folder_id, c->bk.ref, i, key);
    gz_tw_seal_zero(key, pt, pl, *blob);
    gz_twc_copy_locator(root, folder_id, c->bk.ref, i, loc);
    *len = pl + GZ_TW_TAG_LEN;
    sodium_memzero(key, sizeof key);
    sodium_memzero(pt, pl);
    free(pt);
    return 0;
}

int gz_twc_copy_open(const uint8_t root[32], const uint8_t folder_id[32], const uint8_t ref[8], uint64_t i,
                     const uint8_t *blob, size_t len, gz_twc_copy *out, gz_twm_secret_entry *entries, size_t cap,
                     gz_che_record_t *rec, gz_chpf_entry_t *pe, uint8_t **pt)
{
    uint8_t key[32];
    if (!pt) return -1;
    *pt = NULL;
    if (!root || !folder_id || !ref || !blob || !out || len < GZ_TW_TAG_LEN || !(*pt = malloc(len))) return -1;
    copy_th("gazpacho/folder-copy-key", root, folder_id, ref, i, key);
    /* an item of another ref is under another key: it does not open; and
     * one that names another ref is refused (2.4's reader), as is one
     * whose state is not its counter (rev327a R1-M1) */
    if (gz_tw_open_zero(key, blob, len, *pt) != 0 ||
        gz_twc_copy_decode(*pt, len - GZ_TW_TAG_LEN, out, entries, cap, rec, pe) != 0 ||
        memcmp(out->bk.ref, ref, 8) != 0 || out->bk.highest != i) {
        sodium_memzero(key, sizeof key);
        sodium_memzero(*pt, len);
        free(*pt);
        *pt = NULL;
        memset(out, 0, sizeof *out);
        return -1;
    }
    sodium_memzero(key, sizeof key);
    return 0;
}

/* --------------------------------------------------------------- the tally */

static int cmp_u64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

/* Sorts and removes repeats in place; the count left. */
static size_t uniq(uint64_t *v, size_t n)
{
    size_t i, k = 0;
    if (n == 0) return 0;
    qsort(v, n, sizeof *v, cmp_u64);
    for (i = 1; i < n; i++)
        if (v[i] != v[k]) v[++k] = v[i];
    return k + 1;
}

/* The factory blob whose payouts count for channel ref: the lowest j whose
 * blob is live and lists ref, provided every lower j was read back as a
 * blob or a tombstone (2.4.1's gap rule, 2.4.2). NULL when there is none. */
static const gz_twm_fb *counting_fb(const uint8_t ref[8], const gz_twm_fb *fbs, size_t n_fb)
{
    size_t x, c;
    for (x = 0; x < n_fb; x++) {
        const gz_twm_fb *f = &fbs[x];
        if (f->j != x || (f->status != GZ_TWM_FB_LIVE && f->status != GZ_TWM_FB_ENDED)) return NULL;
        if (f->status != GZ_TWM_FB_LIVE || !f->held || !f->held_len) continue;
        for (c = 0; c < f->n_chan && c < GZ_TWM_MAX_CHAN; c++)
            if (memcmp(f->chan[c].ref, ref, 8) == 0) return f;
    }
    return NULL;
}

int gz_twc_tally(const uint8_t ref[8], const gz_twm_fb *fbs, size_t n_fb, const gz_twc_copy *items,
                 const uint64_t *item_i, size_t n_items, uint64_t *record_n, size_t rcap, uint64_t *penalty_n, size_t pcap, gz_chc_copy_t *out)
{
    size_t i, k, nr = 0, np = 0;
    const gz_twm_fb *fb;
    if (!out) return -1;
    memset(out, 0, sizeof *out);
    if (!ref || (n_items && (!items || !item_i)) || (n_fb && !fbs)) return -1;
    for (i = 0; i < n_items; i++) {
        if (memcmp(items[i].bk.ref, ref, 8) != 0 || (items[i].bk.n && !items[i].bk.e)) goto bad;
        if (items[i].bk.highest != item_i[i]) goto bad;   /* read under another counter (rev327a R1-M1) */
        for (k = 0; k < items[i].bk.n; k++) {
            if (nr == rcap || !record_n) goto bad;
            record_n[nr++] = items[i].bk.e[k].number;
        }
        if (np == pcap || !penalty_n) goto bad;
        penalty_n[np++] = items[i].bk.highest;
    }
    nr = uniq(record_n, nr);
    np = uniq(penalty_n, np);
    out->record_n = record_n;
    out->n_record = (uint32_t)nr;
    out->penalty_n = penalty_n;
    out->n_penalty = (uint32_t)np;
    if ((fb = counting_fb(ref, fbs, n_fb)) != NULL) {
        gz_xe_held_t *h = calloc(1, sizeof *h);
        out->has_payouts = 1;
        gz_tw_sha256(fb->held, fb->held_len, out->payouts_hash);
        if (h && gz_xe_held_decode(fb->held, fb->held_len, h) == 1) {
            gz_tw_tx tx;
            if (gz_tw_tx_parse(h->leaf, h->leaf_len, &tx) == 0) {
                out->has_leaf = 1;
                memcpy(out->leaf_txid, tx.txid, 32);
                gz_tw_tx_free(&tx);
            }
        }
        free(h);
    }
    return 0;
bad:
    memset(out, 0, sizeof *out);
    return -1;
}

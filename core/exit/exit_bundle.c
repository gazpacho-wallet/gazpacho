/* The bundle's design-2 contents and the locked watcher's engine (see
 * gazpacho/exit_bundle.h). */
#include "gazpacho/exit_bundle.h"
#include "gazpacho/autospend.h"
#include "gazpacho/exit_engine.h"

#include <string.h>

#include "gazpacho/envelope.h"

#define F_SCOPE 0u   /* a record's field 0: its factory's scope (exit_engine.c) */
#define F_FUND  4u   /* the exit_plan record's funding outpoint (txid, vout big-endian) */
#define F_END   6u   /* the exit_plan record's E */
#define F_OUTPOINT 2u   /* the funding outpoint of payouts_held and exit_live */
#define F_HOW   2u   /* exit_ended's field */
#define E_PLAN  2u
#define E_HELD  4u
#define C_FORMAT 0u
#define C_DEADLINES 6u   /* B10 (storage-encryption.md 8.7.2), taken by the numbers rule; D-lockbuild-10 */
#define C_FIRST  10u

/* Every type of a well-formed stream: 1 when each is allowed by `ok`. */
static int types_ok(gz_bytes_t s, int (*ok)(uint64_t type))
{
    size_t at = 0;
    if (!gz_rec_valid(s)) return 0;
    while (at < s.len) {
        uint64_t t, l;
        size_t n = gz_bigsize_get(s.data + at, s.len - at, &t);
        if (!n) return 0;
        at += n;
        n = gz_bigsize_get(s.data + at, s.len - at, &l);
        if (!n || l > s.len - at - n) return 0;
        at += n + (size_t)l;
        if (!ok(t)) return 0;
    }
    return 1;
}

static int entry_type(uint64_t t) { return t == E_PLAN || t == E_HELD; }

/* The local number from the funding outpoint in field `f` of a record. */
static int local_from(gz_bytes_t rec, uint64_t f, uint8_t local[32])
{
    gz_bytes_t v;
    if (!local || !rec.data || !gz_rec_valid(rec) || gz_rec_find(rec, f, &v) != 1 || v.len != 36) return 0;
    memcpy(local, v.data, 32);
    for (size_t k = 0; k < 4; k++) local[k] ^= v.data[32 + k];
    return 1;
}

int gz_xb_local_id(gz_bytes_t plan_rec, uint8_t local[32]) { return local_from(plan_rec, F_FUND, local); }

/* rec put as field `type` of out, its scope field (field 0, `from`) replaced by `to`. */
static int put_swapped(uint8_t *out, size_t cap, size_t *at, uint64_t type, gz_bytes_t rec, const uint8_t from[32],
                       const uint8_t to[32])
{
    gz_bytes_t v;
    if (!gz_rec_valid(rec) || gz_rec_find(rec, F_SCOPE, &v) != 1 || v.len != 32 || memcmp(v.data, from, 32) != 0)
        return -1;
    size_t off = (size_t)(v.data - rec.data);
    if (gz_rec_put(out, cap, at, type, rec.data, rec.len) != GZ_OK) return 0;
    memcpy(out + *at - rec.len + off, to, 32);
    return 1;
}

static int contents_type(uint64_t t)
{
    return t == C_FORMAT || t == C_DEADLINES || (t >= C_FIRST && t < C_FIRST + 2u * GZ_XB_MAX_FACTORIES && (t & 1u) == 0);
}

gz_xb_err_t gz_xb_entry(const uint8_t scope[32], gz_bytes_t plan_rec, gz_bytes_t held_rec, uint8_t *out, size_t cap,
                        size_t *len)
{
    size_t at = 0;
    uint8_t local[32];
    int r;
    GZ_AX_LABEL(PAYOUT);         /* spec/safety-rule.md 3b (review a M2): the held set handed to the locked */
    GZ_AX_LABEL(DISTRIBUTION);   /* watcher's bundle, watch.gzw: its payouts, its distribution and the leaf */
    GZ_AX_LABEL(TREE);           /* transaction; the watcher's load asks the register again (gz_xe_load) */
    if (!gz_xe_held_admitted()) {   /* first: nothing is written */
        if (len) *len = 0;
        return GZ_XB_FAMILY;
    }
    if (!scope || !plan_rec.data || !held_rec.data || !out || !len) return GZ_XB_ARGUMENT;
    /* storage-encryption.md 8.7.2: never a lobby id; the scope gives way to the local number (B3) */
    if (!gz_xb_local_id(plan_rec, local)) return GZ_XB_CORRUPT;
    if ((r = put_swapped(out, cap, &at, E_PLAN, plan_rec, scope, local)) != 1 ||
        (r = put_swapped(out, cap, &at, E_HELD, held_rec, scope, local)) != 1)
        return r < 0 ? GZ_XB_CORRUPT : GZ_XB_NO_SPACE;
    *len = at;
    return GZ_XB_OK;
}

static int dl_kind_ok(uint8_t k) { return k == GZ_XB_DL_PAYMENT || k == GZ_XB_DL_EXIT_STEP; }

gz_xb_err_t gz_xb_contents(const gz_bytes_t *entries, size_t n, uint8_t *out, size_t cap, size_t *len)
{
    return gz_xb_contents_dl(entries, n, NULL, 0, out, cap, len);
}

gz_xb_err_t gz_xb_contents_dl(const gz_bytes_t *entries, size_t n, const gz_xb_deadline_t *dl, size_t ndl,
                              uint8_t *out, size_t cap, size_t *len)
{
    static const uint8_t fmt = GZ_XB_FORMAT;
    size_t at = 0;
    if (!out || !len || (n && !entries) || n > GZ_XB_MAX_FACTORIES) return GZ_XB_ARGUMENT;
    if (ndl > GZ_XB_MAX_DEADLINES || (ndl && !dl)) return GZ_XB_ARGUMENT;
    if (gz_rec_put(out, cap, &at, C_FORMAT, &fmt, 1) != GZ_OK) return GZ_XB_NO_SPACE;
    if (ndl) {
        uint8_t v[GZ_XB_MAX_DEADLINES * GZ_XB_DL_LEN];
        for (size_t i = 0; i < ndl; i++) {
            uint8_t *e = v + i * GZ_XB_DL_LEN;
            if (!dl_kind_ok(dl[i].kind) || !dl[i].deadline) return GZ_XB_ARGUMENT;
            e[0] = dl[i].kind;
            gz_put_u32(e + 1, dl[i].a);
            gz_put_u32(e + 5, dl[i].b);
            gz_put_u32(e + 9, dl[i].h);
            gz_put_u32(e + 13, dl[i].deadline);
        }
        if (gz_rec_put(out, cap, &at, C_DEADLINES, v, ndl * GZ_XB_DL_LEN) != GZ_OK) return GZ_XB_NO_SPACE;
    }
    for (size_t i = 0; i < n; i++) {
        if (!entries[i].data) return GZ_XB_ARGUMENT;
        if (gz_rec_put(out, cap, &at, C_FIRST + 2u * i, entries[i].data, entries[i].len) != GZ_OK)
            return GZ_XB_NO_SPACE;
    }
    *len = at;
    return GZ_XB_OK;
}

int gz_xb_contents_get(gz_bytes_t contents, size_t i, gz_bytes_t *entry)
{
    gz_bytes_t v;
    size_t k;
    if (!entry || !contents.data || !types_ok(contents, contents_type)) return -1;
    if (gz_rec_find(contents, C_FORMAT, &v) != 1 || v.len != 1 || v.data[0] != GZ_XB_FORMAT) return -1;
    /* no gap: entries 0 .. n-1 */
    for (k = 0; k < GZ_XB_MAX_FACTORIES; k++)
        if (gz_rec_find(contents, C_FIRST + 2u * k, &v) != 1) break;
    for (size_t m = k + 1; m < GZ_XB_MAX_FACTORIES; m++)
        if (gz_rec_find(contents, C_FIRST + 2u * m, &v) != 0) return -1;
    if (i >= k) return 0;
    if (gz_rec_find(contents, C_FIRST + 2u * i, entry) != 1) return -1;
    return 1;
}

int gz_xb_deadlines_get(gz_bytes_t contents, gz_xb_deadline_t *out, size_t cap, size_t *n)
{
    gz_bytes_t v, e;
    size_t k;
    int f;
    if (!out || !n) return -1;
    *n = 0;
    if (gz_xb_contents_get(contents, 0, &e) < 0) return -1;   /* the contents read, format included */
    f = gz_rec_find(contents, C_DEADLINES, &v);
    if (f == 0) return 1;
    if (f != 1 || v.len == 0 || v.len % GZ_XB_DL_LEN != 0) return -1;
    k = v.len / GZ_XB_DL_LEN;
    if (k > cap || k > GZ_XB_MAX_DEADLINES) return -1;
    for (size_t i = 0; i < k; i++) {
        const uint8_t *p = v.data + i * GZ_XB_DL_LEN;
        out[i].kind = p[0];
        out[i].a = gz_get_u32(p + 1);
        out[i].b = gz_get_u32(p + 5);
        out[i].h = gz_get_u32(p + 9);
        out[i].deadline = gz_get_u32(p + 13);
        if (!dl_kind_ok(out[i].kind) || !out[i].deadline) return -1;
    }
    *n = k;
    return 1;
}

uint32_t gz_xb_unlock_by(const gz_xb_deadline_t *dl, size_t n)
{
    uint32_t e = 0;
    for (size_t i = 0; dl && i < n; i++)
        if (dl[i].deadline && (!e || dl[i].deadline < e)) e = dl[i].deadline;
    return e;
}

static int dl_same(const gz_xb_deadline_t *x, const gz_xb_deadline_t *y)
{
    return x->kind == y->kind && x->a == y->a && x->b == y->b;
}

static int dl_has(const gz_xb_deadline_t *d, size_t n, const gz_xb_deadline_t *e)
{
    for (size_t k = 0; d && k < n; k++)
        if (dl_same(&d[k], e)) return 1;
    return 0;
}

size_t gz_xb_dl_merge(const gz_xb_deadline_t *old, size_t n_old, const gz_xb_deadline_t *cur, size_t n_cur,
                      const gz_xb_deadline_t *snap, size_t n_snap, int have_rec, gz_xb_deadline_t *out, size_t cap)
{
    size_t n = 0;
    for (size_t k = 0; old && k < n_old && n < cap; k++) {
        if (have_rec && !dl_has(snap, n_snap, &old[k]) && !dl_has(cur, n_cur, &old[k])) continue;   /* RULE-B10:REMOVE */
        out[n++] = old[k];
    }
    for (size_t k = 0; cur && k < n_cur; k++) {
        size_t j = 0;
        while (j < n && !dl_same(&out[j], &cur[k])) j++;
        if (j < n) out[j] = cur[k];               /* RULE-B10:UPDATE */
        else if (n < cap) out[n++] = cur[k];      /* RULE-B10:ADD */
    }
    return n;
}

static int same_outpoint(const gz_outpoint_t *a, const gz_outpoint_t *b)
{
    return memcmp(a->txid, b->txid, 32) == 0 && a->vout == b->vout;
}

/* `solo`: the walk's memory, or NULL for a caller that does not run it. */
static gz_xb_err_t load(gz_xe_t *x, gz_xe_solo_t *solo, const gz_xe_port_t *port, gz_bytes_t entry)
{
    /* empty until found: a field the entry lacks is never read as stack bytes */
    gz_bytes_t plan = {NULL, 0}, held = {NULL, 0}, sc = {NULL, 0};
    gz_record_t r;
    gz_batch_id_t at;
    gz_status_t st;
    uint8_t local[32];
    if (!x || !entry.data) return GZ_XB_ARGUMENT;
    if (!types_ok(entry, entry_type) || gz_rec_find(entry, E_PLAN, &plan) != 1 || gz_rec_find(entry, E_HELD, &held) != 1)
        return GZ_XB_CORRUPT;
    /* the local number in place of the scope, in both records (8.7.2): an entry carrying anything else (a lobby
     * id) is refused */
    if (!gz_xb_local_id(plan, local) || !gz_rec_valid(plan) || gz_rec_find(plan, F_SCOPE, &sc) != 1 || sc.len != 32 ||
        memcmp(sc.data, local, 32) != 0)
        return GZ_XB_CORRUPT;
    if (gz_xe_init(x, local, port) != GZ_OK) return GZ_XB_ARGUMENT;
    if (solo && gz_xe_solo_on(x, solo, NULL, NULL, NULL) != GZ_OK) return GZ_XB_ARGUMENT;
    memset(&at, 0, sizeof at);
    r.type = GZ_XE_REC_PLAN;
    r.bytes = plan;
    /* another factory's plan is ignored by the engine: then there is none */
    st = gz_xe_load(x, &r, at);
    if (st == GZ_ERR_VERSION) return GZ_XB_VERSION;   /* RULE-EXIT:SOLO_BUNDLE_VERSION */
    if (st != GZ_OK || !x->have_plan) return GZ_XB_CORRUPT;
    if (x->plan.host) return GZ_XB_NOT_PAYOUT;
    if (solo && !x->plan.solo) return GZ_XB_ARGUMENT;
    if (GZ_XB_RULE(GZ_XB_RULE_PAYOUTS)) {
        r.type = GZ_XE_REC_PAYOUTS_HELD;
        r.bytes = held;
        /* the engine checks them against the plan's path (held_fits) */
        if (gz_xe_load(x, &r, at) != GZ_OK || !x->have_held) return GZ_XB_CORRUPT;
        if (x->held.end_height != x->plan.end_height || x->held.member != x->plan.member ||
            !same_outpoint(&x->held.funding, &x->plan.funding))
            return GZ_XB_CORRUPT;
    }
    return GZ_XB_OK;
}

gz_xb_err_t gz_xb_load(gz_xe_t *x, const gz_xe_port_t *port, gz_bytes_t entry)
{
    return load(x, NULL, port, entry);
}

/* A port with a key, a coin or a fee of its own: the locked watcher has none. */
static int port_acts(const gz_xe_port_t *p) { return p->sweep || p->fee_rate || p->bump || p->child || p->estimate; }

gz_xb_err_t gz_xb_load_solo(gz_xe_t *x, gz_xe_solo_t *solo, const gz_xe_port_t *port, gz_bytes_t entry)
{
    if (!solo || (port && port_acts(port))) return GZ_XB_ARGUMENT;   /* RULE-EXIT:SOLO_BUNDLE_KEYLESS */
    return load(x, solo, port, entry);
}

int gz_xb_may_send(const gz_xe_t *x, const uint8_t *txs, size_t len, size_t parent_len)
{
    if (!x || !txs) return 0;
    if (!x->plan.solo) return 1;
    if (!x->have_held || !x->tip_known || !x->tip_synced || x->tip < x->plan.end_height) return 0;
    for (size_t j = 0; j < x->held.n; j++) {
        const gz_xe_held_payout_t *h = &x->held.p[j];
        if (parent_len == h->len && len == parent_len + GZ_XE_CHILD_LEN && memcmp(txs, h->tx, h->len) == 0 &&
            memcmp(txs + parent_len, h->child, GZ_XE_CHILD_LEN) == 0)
            return 1;
    }
    return 0;
}

int gz_xb_entry_end(gz_bytes_t entry, uint32_t *end_height)
{
    gz_bytes_t plan = {NULL, 0}, v = {NULL, 0};
    if (!entry.data || !end_height || !types_ok(entry, entry_type) || gz_rec_find(entry, E_PLAN, &plan) != 1 ||
        !gz_rec_valid(plan) || gz_rec_find(plan, F_END, &v) != 1 || v.len != 4)
        return 0;
    *end_height = gz_get_u32(v.data);
    return 1;
}

/* ---- which records make the bundle's entries ---------------------------------- */

/* The attempt a plan or another record (payouts_held, exit_live) belongs to. */
static int attempt_of(const gz_record_t *r, uint8_t local[32])
{
    return local_from(r->bytes, r->type == GZ_XE_REC_PLAN ? F_FUND : F_OUTPOINT, local);
}

static int same_scope(const gz_xb_set_t *s, const uint8_t scope[32]) { return memcmp(s->scope, scope, 32) == 0; }

static gz_xb_note_t note_ended(gz_xb_set_t *set, size_t *n, const uint8_t *scope, gz_bytes_t b, size_t *at)
{
    gz_bytes_t v = {NULL, 0};
    int never;               /* the end says that the funding can never exist: not a live attempt's */
    if (gz_rec_find(b, F_HOW, &v) != 1 || v.len != 1 || v.data[0] < GZ_XE_END_TREE_PATH_DONE ||
        v.data[0] > GZ_XE_END_MAX)
        return GZ_XB_NOTE_NONE;
    never = v.data[0] == GZ_XE_END_VOID_FUNDING;
    for (size_t i = 0; i < *n; i++) {
        if (!same_scope(&set[i], scope) || !(never ? set[i].newest : set[i].current)) continue;   /* RULE-EXIT:BUNDLE_END_ONE */
        set[i] = set[--*n];
        *at = i;
        return GZ_XB_NOTE_DROP;
    }
    return GZ_XB_NOTE_NONE;
}

static gz_xb_note_t note_live(gz_xb_set_t *set, size_t n, const uint8_t *scope, const gz_record_t *r, size_t *at)
{
    uint8_t local[32];
    int named = attempt_of(r, local);
    for (size_t i = 0; i < n; i++) {
        if (!same_scope(&set[i], scope) || (named ? memcmp(set[i].local, local, 32) != 0 : !set[i].newest)) continue;
        *at = i;
        if (set[i].live) return GZ_XB_NOTE_NONE;
        for (size_t k = 0; k < n; k++)
            if (same_scope(&set[k], scope)) set[k].current = 0;
        set[i].live = set[i].current = 1;
        return GZ_XB_NOTE_MARK;
    }
    return GZ_XB_NOTE_NONE;
}

gz_xb_note_t gz_xb_note(gz_xb_set_t *set, size_t *n, size_t cap, const gz_record_t *r, size_t *at)
{
    gz_bytes_t v = {NULL, 0};
    uint8_t local[32];
    size_t i;
    if (!set || !n || !r || !at) return GZ_XB_NOTE_NONE;
    if (r->type != GZ_XE_REC_PLAN && r->type != GZ_XE_REC_PAYOUTS_HELD && r->type != GZ_XE_REC_ENDED &&
        r->type != GZ_XS_REC_LIVE)
        return GZ_XB_NOTE_NONE;
    if (!gz_rec_valid(r->bytes) || gz_rec_find(r->bytes, F_SCOPE, &v) != 1 || v.len != 32)
        return GZ_XB_NOTE_NONE;                                        /* the engine's to refuse */
    if (r->type == GZ_XE_REC_ENDED) return note_ended(set, n, v.data, r->bytes, at);
    if (r->type == GZ_XS_REC_LIVE) return note_live(set, *n, v.data, r, at);
    if (!attempt_of(r, local)) return GZ_XB_NOTE_NONE;
    for (i = 0; i < *n; i++)                                           /* RULE-EXIT:BUNDLE_BY_ATTEMPT */
        if (same_scope(&set[i], v.data) && memcmp(set[i].local, local, 32) == 0) break;
    if (i == *n) {
        if (*n >= cap) return GZ_XB_NOTE_FULL;
        memset(&set[i], 0, sizeof set[i]);
        memcpy(set[i].scope, v.data, 32);
        memcpy(set[i].local, local, 32);
        ++*n;
    }
    *at = i;
    if (r->type == GZ_XE_REC_PLAN) {
        for (size_t k = 0; k < *n; k++)
            if (same_scope(&set[k], v.data)) set[k].newest = set[k].current = 0;
        set[i].newest = set[i].current = 1;
        set[i].has_plan = 1;
    } else {
        set[i].has_held = 1;
    }
    return GZ_XB_NOTE_PUT;
}

int gz_xb_rank(const gz_xb_set_t *s)
{
    return s->live ? 0 : s->newest ? 1 : 2;
}

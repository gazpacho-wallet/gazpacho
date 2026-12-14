/* The bundle's design-2 contents and the locked watcher's engine (see
 * gazpacho/exit_bundle.h). */
#include "gazpacho/exit_bundle.h"

#include <string.h>

#include "gazpacho/envelope.h"

#define F_SCOPE 0u   /* a record's field 0: its factory's scope (exit_engine.c) */
#define F_FUND  4u   /* the exit_plan record's funding outpoint (txid, vout big-endian) */
#define E_PLAN  2u
#define E_HELD  4u
#define C_FORMAT 0u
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

int gz_xb_local_id(gz_bytes_t plan_rec, uint8_t local[32])
{
    gz_bytes_t v;
    if (!local || !plan_rec.data || !gz_rec_valid(plan_rec) || gz_rec_find(plan_rec, F_FUND, &v) != 1 || v.len != 36)
        return 0;
    memcpy(local, v.data, 32);
    for (size_t k = 0; k < 4; k++) local[k] ^= v.data[32 + k];
    return 1;
}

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
    return t == C_FORMAT || (t >= C_FIRST && t < C_FIRST + 2u * GZ_XB_MAX_FACTORIES && (t & 1u) == 0);
}

gz_xb_err_t gz_xb_entry(const uint8_t scope[32], gz_bytes_t plan_rec, gz_bytes_t held_rec, uint8_t *out, size_t cap,
                        size_t *len)
{
    size_t at = 0;
    uint8_t local[32];
    int r;
    if (!scope || !plan_rec.data || !held_rec.data || !out || !len) return GZ_XB_ARGUMENT;
    /* storage-encryption.md 8.7.2: never a lobby id; the scope gives way to the local number (B3) */
    if (!gz_xb_local_id(plan_rec, local)) return GZ_XB_CORRUPT;
    if ((r = put_swapped(out, cap, &at, E_PLAN, plan_rec, scope, local)) != 1 ||
        (r = put_swapped(out, cap, &at, E_HELD, held_rec, scope, local)) != 1)
        return r < 0 ? GZ_XB_CORRUPT : GZ_XB_NO_SPACE;
    *len = at;
    return GZ_XB_OK;
}

gz_xb_err_t gz_xb_contents(const gz_bytes_t *entries, size_t n, uint8_t *out, size_t cap, size_t *len)
{
    static const uint8_t fmt = GZ_XB_FORMAT;
    size_t at = 0;
    if (!out || !len || (n && !entries) || n > GZ_XB_MAX_FACTORIES) return GZ_XB_ARGUMENT;
    if (gz_rec_put(out, cap, &at, C_FORMAT, &fmt, 1) != GZ_OK) return GZ_XB_NO_SPACE;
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

static int same_outpoint(const gz_outpoint_t *a, const gz_outpoint_t *b)
{
    return memcmp(a->txid, b->txid, 32) == 0 && a->vout == b->vout;
}

gz_xb_err_t gz_xb_load(gz_xe_t *x, const gz_xe_port_t *port, gz_bytes_t entry)
{
    /* empty until found: a field the entry lacks is never read as stack bytes */
    gz_bytes_t plan = {NULL, 0}, held = {NULL, 0}, sc = {NULL, 0};
    gz_record_t r;
    gz_batch_id_t at;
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
    memset(&at, 0, sizeof at);
    r.type = GZ_XE_REC_PLAN;
    r.bytes = plan;
    /* another factory's plan is ignored by the engine: then there is none */
    if (gz_xe_load(x, &r, at) != GZ_OK || !x->have_plan) return GZ_XB_CORRUPT;
    if (x->plan.host) return GZ_XB_NOT_PAYOUT;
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

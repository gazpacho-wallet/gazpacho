/* The host's forcing scheduler, design 2 (exit_force.h; spec/exit.md 4.4,
 * H6, H20; piece H2). Built on tentative owner decisions (2026-12-07). */
#include "gazpacho/exit_force.h"
#include "gazpacho/envelope.h"
#include <string.h>

void gz_xf_consts_signet(gz_xf_consts_t *k, uint32_t s_spare)
{
    if (!k) return;
    k->B = 3; k->A = 6; k->M_host = 8; k->S_spare = s_spare; k->pay_stop = 6; k->notice_lead = GZ_XF_FORCE_NOTICE_LEAD;
}

/* a - b, or 0 and *bad set when it would wrap */
static uint32_t sub(uint32_t a, uint64_t b, int *bad)
{
    if (b > a) { *bad = 1; return 0; }
    return (uint32_t)(a - b);
}

gz_xf_err_t gz_xf_dates(uint32_t end_height, uint8_t n_tree, const gz_xf_consts_t *k, uint32_t *notice_at,
                        uint32_t *spare_by, uint32_t *force_by, uint32_t *stop_credit)
{
    int bad = 0;
    if (!k || !notice_at || !spare_by || !force_by || !stop_credit || k->B == 0 || k->notice_lead == 0)
        return GZ_XF_ARGUMENT;                                                              /* RULE:H6_NOTICE_LEAD_POSITIVE */
    uint32_t last_safe = sub(end_height, (uint64_t)k->B - 1u, &bad);                       /* E - (B - 1) */
    uint64_t n_host = (uint64_t)n_tree + 1u;                                                /* the tree steps, then the commitment */
    /* the leaf transaction S_spare deep, plus the spare sweep's own allowance (the + 1), before E + 1 */
    uint32_t sb = sub(last_safe, (uint64_t)k->S_spare + n_host * k->A + k->M_host, &bad);  /* RULE:H6_SPARE_BY */
    uint32_t fb = sub(last_safe, n_host * k->A + k->M_host, &bad);                          /* RULE:H6_FORCE_BY */
    uint32_t sc = sub(fb, k->pay_stop, &bad);                                               /* RULE:H6_STOP_CREDIT */
    uint32_t na = sub(sb, k->notice_lead, &bad);
    if (bad) return GZ_XF_TOO_EARLY;
    *notice_at = na; *spare_by = sb; *force_by = fb; *stop_credit = sc;
    return GZ_XF_OK;
}

gz_xf_err_t gz_xf_dates_solo(uint32_t end_height, uint32_t wind_down, uint8_t n_tree, const gz_xf_consts_t *k,
                             uint32_t *notice_at, uint32_t *force_by, uint32_t *stop_credit)
{
    int bad = 0;
    if (!k || !notice_at || !force_by || !stop_credit || k->B == 0 || k->notice_lead == 0 || k->S_spare != 0)
        return GZ_XF_ARGUMENT;                                                              /* RULE:SOLO_NO_SPARE_DELAY */
    uint32_t last_safe = sub(end_height, (uint64_t)k->B - 1u, &bad);
    uint32_t fb = sub(last_safe, ((uint64_t)n_tree + 1u) * k->A + k->M_host, &bad);         /* RULE:SOLO_FORCE_BY */
    uint32_t sc = sub(fb, k->pay_stop, &bad);
    /* the first block a member may be forced at is E_wd, so the notice goes out its lead before that; a wind-down
     * that ends after the last start leaves the notice at the last start less the lead */
    uint32_t na = sub(wind_down < fb ? wind_down : fb, k->notice_lead, &bad);               /* RULE:SOLO_NOTICE_BEFORE_WIND_DOWN */
    if (bad) return GZ_XF_TOO_EARLY;
    *notice_at = na; *force_by = fb; *stop_credit = sc;
    return GZ_XF_OK;
}

/* The dates of one member of either leaf form. A solo member has no spare_by: it is 0, so the wind-down's end alone
 * opens its forcing. */
static gz_xf_err_t dates(int solo, uint32_t end_height, uint32_t wind_down, uint8_t n_tree, const gz_xf_consts_t *k,
                         gz_xf_member_t *m)
{
    m->spare_by = 0;
    if (solo) return gz_xf_dates_solo(end_height, wind_down, n_tree, k, &m->notice_at, &m->force_by, &m->stop_credit);
    return gz_xf_dates(end_height, n_tree, k, &m->notice_at, &m->spare_by, &m->force_by, &m->stop_credit);
}

/* a whole path's tree steps: the d tree transactions, and for a leaf pair its kickoff and leaf transaction */
static uint8_t whole_path(int solo, uint8_t depth)
{
    return (uint8_t)(solo ? depth : depth + 2u);                                            /* RULE:SOLO_PATH_STEPS */
}

static gz_xf_err_t make_plan(int solo, const uint8_t scope[32], uint32_t end_height, uint32_t wind_down,
                             const gz_xf_consts_t *k, uint32_t n, const uint8_t *depth, const uint8_t *n_tree,
                             const gz_xf_plan_t *prev, gz_xf_plan_t *out)
{
    /* what a rebuild carries over, by member (taken before out is written: prev may be out) */
    struct { uint8_t notified, requested; uint32_t notified_at, requested_at; } carry[GZ_TREE_MAX_MEMBERS];
    if (!scope || !k || !depth || !out || n == 0 || n > GZ_TREE_MAX_MEMBERS) return GZ_XF_ARGUMENT;
    uint8_t sc[32];
    gz_xf_consts_t kk = *k;                                     /* scope and k may point into out */
    memcpy(sc, scope, 32);
    memset(carry, 0, sizeof carry);
    if (prev) {
        if (prev->n != n || memcmp(prev->scope, sc, 32) != 0 || prev->end_height != end_height ||
            prev->wind_down != wind_down || prev->solo != solo) return GZ_XF_CARRY;            /* RULE:H4_CARRY_SAME_FACTORY */
        for (uint32_t i = 0; i < n; i++) {
            if (prev->m[i].member != i) return GZ_XF_CARRY;
            carry[i].notified = prev->m[i].notified; carry[i].notified_at = prev->m[i].notified_at;
            carry[i].requested = prev->m[i].requested; carry[i].requested_at = prev->m[i].requested_at;   /* RULE:H4_CARRY_REQUESTS */
        }
    }
    /* every refusal before out is touched, so a refused rebuild in place leaves the old plan whole (rev266b M-1) */
    for (uint32_t i = 0; i < n; i++) {
        gz_xf_member_t t;
        if (depth[i] == 0 || depth[i] >= GZ_TREE_MAX_DEPTH) return GZ_XF_ARGUMENT;
        uint8_t steps = n_tree ? n_tree[i] : whole_path(solo, depth[i]);                     /* the whole path missing */
        if (steps > whole_path(solo, depth[i])) return GZ_XF_STEPS;
        gz_xf_err_t e = dates(solo, end_height, wind_down, steps, &kk, &t);
        if (e != GZ_XF_OK) return e;
        if (carry[i].requested && carry[i].requested_at > t.force_by) return GZ_XF_CARRY;           /* RULE:H4_CARRY_IN_TIME */
    }
    memset(out, 0, sizeof *out);
    memcpy(out->scope, sc, 32);
    out->end_height = end_height; out->wind_down = wind_down; out->k = kk; out->n = n;
    out->solo = (uint8_t)solo;
    for (uint32_t i = 0; i < n; i++) {
        gz_xf_member_t *m = &out->m[i];
        m->member = i; m->depth = depth[i]; m->n_tree = n_tree ? n_tree[i] : whole_path(solo, depth[i]);
        (void)dates(solo, end_height, wind_down, m->n_tree, &kk, m);
        m->notified = carry[i].notified; m->notified_at = carry[i].notified_at;
        m->requested = carry[i].requested; m->requested_at = carry[i].requested_at;
    }
    return GZ_XF_OK;
}

gz_xf_err_t gz_xf_plan(const uint8_t scope[32], uint32_t end_height, uint32_t wind_down, const gz_xf_consts_t *k,
                       uint32_t n, const uint8_t *depth, const uint8_t *n_tree, const gz_xf_plan_t *prev,
                       gz_xf_plan_t *out)
{
    return make_plan(0, scope, end_height, wind_down, k, n, depth, n_tree, prev, out);
}

gz_xf_err_t gz_xf_plan_solo(const uint8_t scope[32], uint32_t end_height, uint32_t wind_down, const gz_xf_consts_t *k,
                            uint32_t n, const uint8_t *depth, const uint8_t *n_tree, const gz_xf_plan_t *prev,
                            gz_xf_plan_t *out)
{
    return make_plan(1, scope, end_height, wind_down, k, n, depth, n_tree, prev, out);
}

/* ---- force_plan ---- */

static int put(uint8_t *buf, size_t cap, size_t *at, uint64_t type, const uint8_t *v, size_t len)
{
    return gz_rec_put(buf, cap, at, type, v, len) == GZ_OK;
}

/* field 14, only in a solo tree's plan: the record's end, or 0 if cap is short */
static size_t put_solo(const gz_xf_plan_t *p, uint8_t *buf, size_t cap, size_t at)
{
    static const uint8_t one = 1;
    if (p->solo && !put(buf, cap, &at, 14, &one, 1)) return 0;                              /* RULE:SOLO_PLAN_MARKED */
    return at;
}

size_t gz_xf_plan_encode(const gz_xf_plan_t *p, uint8_t *buf, size_t cap)
{
    uint8_t v[24], *q;
    size_t at = 0, len;
    if (!p || !buf || p->n == 0 || p->n > GZ_TREE_MAX_MEMBERS) return 0;
    if (!put(buf, cap, &at, 0, p->scope, 32)) return 0;
    gz_put_u32(v, p->end_height);
    if (!put(buf, cap, &at, 2, v, 4)) return 0;
    gz_put_u32(v, p->wind_down);
    if (!put(buf, cap, &at, 4, v, 4)) return 0;
    gz_put_u32(v, p->k.B); gz_put_u32(v + 4, p->k.A); gz_put_u32(v + 8, p->k.M_host);
    gz_put_u32(v + 12, p->k.S_spare); gz_put_u32(v + 16, p->k.pay_stop); gz_put_u32(v + 20, p->k.notice_lead);
    if (!put(buf, cap, &at, 6, v, 24)) return 0;
    /* field 8: written in place (type 8, BigSize length, then the entries) */
    len = (size_t)p->n * GZ_XF_MEMBER_LEN;
    uint8_t hdr[10];
    size_t h = 1;
    hdr[0] = 8;
    h += gz_bigsize_put(len, hdr + 1);
    if (cap - at < h + len || at > cap) return 0;
    memcpy(buf + at, hdr, h);
    q = buf + at + h;
    for (uint32_t i = 0; i < p->n; i++, q += GZ_XF_MEMBER_LEN) {
        const gz_xf_member_t *m = &p->m[i];
        gz_put_u32(q, m->member); q[4] = m->depth; q[5] = m->n_tree;
        gz_put_u32(q + 6, m->notice_at); gz_put_u32(q + 10, m->spare_by);
        gz_put_u32(q + 14, m->force_by); gz_put_u32(q + 18, m->stop_credit);
    }
    at += h + len;
    /* field 10: the notices, only once one went out */
    size_t told = 0;
    for (uint32_t i = 0; i < p->n; i++) told += p->m[i].notified != 0;
    if (told) {
        len = told * GZ_XF_NOTICE_LEN;
        h = 1;
        hdr[0] = 10;
        h += gz_bigsize_put(len, hdr + 1);
        if (cap - at < h + len || at > cap) return 0;
        memcpy(buf + at, hdr, h);
        q = buf + at + h;
        for (uint32_t i = 0; i < p->n; i++)
            if (p->m[i].notified) { gz_put_u32(q, p->m[i].member); gz_put_u32(q + 4, p->m[i].notified_at); q += GZ_XF_NOTICE_LEN; }
        at += h + len;
    }
    /* field 12 (Slice 3): the saved close requests, only once one was saved */
    size_t asked = 0;
    for (uint32_t i = 0; i < p->n; i++) asked += p->m[i].requested != 0;
    if (!asked) return put_solo(p, buf, cap, at);
    len = asked * GZ_XF_REQUEST_LEN;
    h = 1;
    hdr[0] = 12;
    h += gz_bigsize_put(len, hdr + 1);
    if (cap - at < h + len || at > cap) return 0;
    memcpy(buf + at, hdr, h);
    q = buf + at + h;
    for (uint32_t i = 0; i < p->n; i++)
        if (p->m[i].requested) { gz_put_u32(q, p->m[i].member); gz_put_u32(q + 4, p->m[i].requested_at); q += GZ_XF_REQUEST_LEN; }   /* RULE:H4_REQUEST_SAVED */
    return put_solo(p, buf, cap, at + h + len);
}

static int field(gz_bytes_t s, uint64_t type, size_t want, gz_bytes_t *v)
{
    return gz_rec_find(s, type, v) == 1 && (want == 0 || v->len == want);
}

int gz_xf_plan_decode(const uint8_t *bytes, size_t len, gz_xf_plan_t *out)
{
    gz_bytes_t s, v;
    uint64_t type, l;
    size_t at = 0, n;
    if (!bytes || !out) return 0;
    s.data = bytes; s.len = len;
    if (!gz_rec_valid(s)) return 0;
    /* only the known fields */
    while (at < len) {
        size_t a = gz_bigsize_get(bytes + at, len - at, &type), b;
        if (!a || type > 14 || (type & 1u)) return 0;
        b = gz_bigsize_get(bytes + at + a, len - at - a, &l);
        if (!b) return 0;
        at += a + b + (size_t)l;
    }
    memset(out, 0, sizeof *out);
    if (!field(s, 0, 32, &v)) return 0;
    memcpy(out->scope, v.data, 32);
    if (!field(s, 2, 4, &v)) return 0;
    out->end_height = gz_get_u32(v.data);
    if (!field(s, 4, 4, &v)) return 0;
    out->wind_down = gz_get_u32(v.data);
    if (!field(s, 6, 24, &v)) return 0;
    out->k.B = gz_get_u32(v.data); out->k.A = gz_get_u32(v.data + 4); out->k.M_host = gz_get_u32(v.data + 8);
    out->k.S_spare = gz_get_u32(v.data + 12); out->k.pay_stop = gz_get_u32(v.data + 16);
    out->k.notice_lead = gz_get_u32(v.data + 20);
    /* the leaf form first: every date below depends on it */
    int r = gz_rec_find(s, 14, &v);
    if (r < 0 || (r == 1 && (v.len != 1 || v.data[0] != 1))) return 0;                       /* RULE:SOLO_PLAN_MARK_ONE */
    out->solo = r == 1;
    if (!field(s, 8, 0, &v) || v.len == 0 || v.len % GZ_XF_MEMBER_LEN) return 0;
    n = v.len / GZ_XF_MEMBER_LEN;
    if (n > GZ_TREE_MAX_MEMBERS) return 0;
    out->n = (uint32_t)n;
    for (size_t i = 0; i < n; i++) {
        const uint8_t *q = v.data + i * GZ_XF_MEMBER_LEN;
        gz_xf_member_t *m = &out->m[i];
        gz_xf_member_t t;
        m->member = gz_get_u32(q); m->depth = q[4]; m->n_tree = q[5];
        m->notice_at = gz_get_u32(q + 6); m->spare_by = gz_get_u32(q + 10);
        m->force_by = gz_get_u32(q + 14); m->stop_credit = gz_get_u32(q + 18);
        if (i && m->member <= out->m[i - 1].member) return 0;                                /* in order, once each */
        if (m->depth == 0 || m->depth >= GZ_TREE_MAX_DEPTH || m->n_tree > whole_path(out->solo, m->depth)) return 0;
        /* the dates are the constants', never taken on trust */
        if (dates(out->solo, out->end_height, out->wind_down, m->n_tree, &out->k, &t) != GZ_XF_OK ||
            t.notice_at != m->notice_at || t.spare_by != m->spare_by || t.force_by != m->force_by ||
            t.stop_credit != m->stop_credit) return 0;   /* RULE:H6_PLAN_RECHECKED */
    }
    /* the notices: each for a member of the plan, in member order, once each */
    r = gz_rec_find(s, 10, &v);
    if (r < 0) return 0;
    if (r == 1) {
        if (v.len == 0 || v.len % GZ_XF_NOTICE_LEN) return 0;
        size_t j = 0;
        for (size_t at2 = 0; at2 < v.len; at2 += GZ_XF_NOTICE_LEN) {
            uint32_t who = gz_get_u32(v.data + at2);
            while (j < n && out->m[j].member < who) j++;                                      /* RULE:H6_NOTICE_ORDER */
            if (j == n || out->m[j].member != who || out->m[j].notified) return 0;
            out->m[j].notified = 1;
            out->m[j].notified_at = gz_get_u32(v.data + at2 + 4);
        }
    }
    /* the close requests: each for a member of the plan, in member order, once each, never after its force_by */
    r = gz_rec_find(s, 12, &v);
    if (r < 0) return 0;
    if (r == 1) {
        if (v.len == 0 || v.len % GZ_XF_REQUEST_LEN) return 0;
        size_t j = 0;
        for (size_t at2 = 0; at2 < v.len; at2 += GZ_XF_REQUEST_LEN) {
            uint32_t who = gz_get_u32(v.data + at2), when = gz_get_u32(v.data + at2 + 4);
            while (j < n && out->m[j].member < who) j++;
            if (j == n || out->m[j].member != who || out->m[j].requested) return 0;
            if (when > out->m[j].force_by) return 0;                                           /* RULE:H4_LATE_NEVER_SAVED */
            out->m[j].requested = 1;
            out->m[j].requested_at = when;
        }
    }
    return 1;
}

/* ---- the schedule ---- */

static int in(const gz_xf_state_t *s) { return s->status == GZ_XF_IN; }

/* m asked to leave (CH-21): only a request saved in the plan counts, so forcing for it never starts before the
 * save; deferred to H6's normal forcing while m has nothing at stake (D-s3spec-12) */
static int asked(const gz_xf_member_t *m, const gz_xf_state_t *s, uint32_t tip)
{
    return m->requested && tip >= m->requested_at && !s->zero_stake;                         /* RULE:H4_ZERO_STAKE_DEFERRED */
}

size_t gz_xf_due(const gz_xf_plan_t *p, const gz_xf_state_t *st, uint32_t tip, gz_xf_act_t *out, size_t cap)
{
    size_t k = 0;
    if (!p || !st || !out || p->n == 0 || p->n > GZ_TREE_MAX_MEMBERS) return 0;
    if (cap < 3u * (size_t)p->n) return 0;                                                  /* never a member cut short */
    for (uint32_t i = 0; i < p->n; i++) {
        const gz_xf_member_t *m = &p->m[i];
        const gz_xf_state_t *s = &st[i];
        if (!in(s) || s->forced_out) continue;
        int req = asked(m, s, tip);
        /* the advance notice, once, before forcing (owner row 240); none for a member that asked to leave */
        if (!m->notified && !s->forcing && !req && (tip >= m->notice_at || s->chan_failed)) {  /* RULE:H6_NOTICE */
            out[k].kind = GZ_XF_ACT_NOTICE; out[k].member = m->member; k++;
        }
        /* from host_spare_by, never before the wind-down ends unless m asked to leave or its channel failed */
        int early_ok = req || s->chan_failed;
        /* never after host_force_by: the commitment could no longer be buried before the payouts are valid */
        int in_time = tip <= m->force_by;                                                       /* RULE:H6_NO_START_AFTER_FORCE_BY */
        if (!s->forcing && in_time && (early_ok || (tip >= m->spare_by && tip >= p->wind_down))) { /* RULE:H6_FORCE_FROM_SPARE_BY */
            /* end of life: told in an earlier block, FORCE_NOTICE_LEAD ago; the lead is never shortened. A
             * failed channel is forced at once (its HTLCs within H18's delta), told in the same block */
            uint64_t ready = (uint64_t)m->notified_at + p->k.notice_lead;
            int told = m->notified && tip > m->notified_at;                                    /* RULE:H6_NOTICE_BEFORE_FORCE */
            int lead = told && tip >= ready;                                                   /* RULE:H6_NOTICE_LEAD */
            int at_once = req || s->chan_failed;                                               /* RULE:H6_FAILED_AT_ONCE */
            if (at_once || lead) {                                                              /* RULE:H6_ASKED_NO_NOTICE */
                out[k].kind = GZ_XF_ACT_FORCE; out[k].member = m->member; k++;
            }
        }
        /* still in at host_force_by: what it stands to lose at E (H20) */
        if (!s->loss_recorded && tip >= m->force_by) {                                     /* RULE:H20_END_LOSS */
            out[k].kind = GZ_XF_ACT_END_LOSS; out[k].member = m->member; k++;
        }
    }
    return k;
}

gz_xf_err_t gz_xf_noticed(gz_xf_plan_t *p, uint32_t i, uint32_t tip)
{
    if (!p || i >= p->n || p->m[i].notified) return GZ_XF_ARGUMENT;                         /* RULE:H6_NOTICE_ONCE */
    p->m[i].notified = 1;
    p->m[i].notified_at = tip;
    return GZ_XF_OK;
}

gz_xf_req_t gz_xf_request(gz_xf_plan_t *p, uint32_t i, const gz_xf_state_t *st, uint32_t t_recv)
{
    if (!p || !st || i >= p->n || p->n > GZ_TREE_MAX_MEMBERS) return GZ_XF_REQ_BAD;
    gz_xf_member_t *m = &p->m[i];
    if (m->requested) return GZ_XF_REQ_HELD;                                                /* RULE:H4_T_RECV_NEVER_MOVED */
    if (!in(st) || st->forcing || st->forced_out) return GZ_XF_REQ_NOTHING;                 /* RULE:H4_FORCING_UNCHANGED */
    if (t_recv > m->force_by) return GZ_XF_REQ_LATE;                                        /* RULE:H4_LATE_STARTS_NOTHING */
    m->requested = 1;
    m->requested_at = t_recv;
    return GZ_XF_REQ_SAVE;
}

gz_xf_err_t gz_xf_answer_dates(const gz_xf_plan_t *p, uint32_t i, uint32_t *start_by, uint32_t *due)
{
    if (!p || !start_by || !due || i >= p->n || !p->m[i].requested) return GZ_XF_ARGUMENT;
    const gz_xf_member_t *m = &p->m[i];
    uint64_t n_host = (uint64_t)m->n_tree + 1u;                                             /* the tree steps, then the commitment */
    uint64_t need = n_host * p->k.A + p->k.M_host;
    if (need > GZ_EXIT_CLOSE_ANSWER_BLOCKS) return GZ_XF_STEPS;                             /* RULE:H4_PATH_FITS */
    uint64_t latest = (uint64_t)m->requested_at + GZ_EXIT_CLOSE_ANSWER_BLOCKS - need;      /* RULE:H4_START_BY */
    uint64_t d = (uint64_t)m->requested_at + GZ_EXIT_CLOSE_ANSWER_BLOCKS;
    if (d > UINT32_MAX) return GZ_XF_ARGUMENT;
    *start_by = latest < m->force_by ? (uint32_t)latest : m->force_by;                     /* RULE:H4_START_BY_FORCE_BY */
    *due = (uint32_t)d;
    return GZ_XF_OK;
}

int gz_xf_may_credit(const gz_xf_plan_t *p, const gz_xf_state_t *st, size_t i, uint32_t tip)
{
    if (!p || !st || i >= p->n) return 0;
    if (!in(&st[i]) || st[i].forcing || st[i].forced_out) return 0;
    return tip < p->m[i].stop_credit;                                                       /* RULE:H6_NO_CREDIT */
}

/* ---- end_loss ---- */

size_t gz_xf_end_loss_encode(const uint8_t scope[32], uint32_t member, uint64_t capacity, uint64_t balance,
                             uint64_t spare, uint32_t height, uint8_t *buf, size_t cap)
{
    uint8_t v[8];
    size_t at = 0;
    if (!scope || !buf || balance > capacity) return 0;                                     /* RULE:H20_BALANCE_IN_CAPACITY */
    if (!put(buf, cap, &at, 0, scope, 32)) return 0;
    gz_put_u32(v, member);
    if (!put(buf, cap, &at, 2, v, 4)) return 0;
    gz_put_u64(v, capacity);
    if (!put(buf, cap, &at, 4, v, 8)) return 0;
    gz_put_u64(v, balance);
    if (!put(buf, cap, &at, 6, v, 8)) return 0;
    gz_put_u64(v, spare);
    if (!put(buf, cap, &at, 8, v, 8)) return 0;
    gz_put_u32(v, height);
    if (!put(buf, cap, &at, 10, v, 4)) return 0;
    return at;
}

int gz_xf_end_loss_decode(const uint8_t *bytes, size_t len, uint8_t scope[32], uint32_t *member, uint64_t *capacity,
                          uint64_t *balance, uint64_t *spare, uint32_t *height)
{
    gz_bytes_t s, v;
    if (!bytes || !scope || !member || !capacity || !balance || !spare || !height || len != GZ_XF_END_LOSS_LEN) return 0;
    s.data = bytes; s.len = len;
    if (!gz_rec_valid(s)) return 0;
    if (!field(s, 0, 32, &v)) return 0;
    memcpy(scope, v.data, 32);
    if (!field(s, 2, 4, &v)) return 0;
    *member = gz_get_u32(v.data);
    if (!field(s, 4, 8, &v)) return 0;
    *capacity = gz_get_u64(v.data);
    if (!field(s, 6, 8, &v)) return 0;
    *balance = gz_get_u64(v.data);
    if (*balance > *capacity) return 0;                                                     /* RULE:H20_BALANCE_IN_CAPACITY */
    if (!field(s, 8, 8, &v)) return 0;
    *spare = gz_get_u64(v.data);
    if (!field(s, 10, 4, &v)) return 0;
    *height = gz_get_u32(v.data);
    return 1;
}

/* ---- force_notice, the notice on the wire ---- */

size_t gz_xf_notice_msg_encode(uint32_t force_from, uint32_t force_by, uint8_t why, uint8_t *buf, size_t cap)
{
    uint8_t v[4];
    size_t at = 0;
    if (!buf || why > GZ_XF_WHY_CHANNEL_FAILED || force_from > force_by) return 0;
    gz_put_u32(v, force_from);
    if (!put(buf, cap, &at, 2, v, 4)) return 0;
    gz_put_u32(v, force_by);
    if (!put(buf, cap, &at, 4, v, 4)) return 0;
    if (!put(buf, cap, &at, 6, &why, 1)) return 0;
    return at;
}

int gz_xf_notice_msg_decode(const uint8_t *bytes, size_t len, uint32_t *force_from, uint32_t *force_by, uint8_t *why)
{
    gz_bytes_t s, v;
    uint64_t type, l;
    size_t at = 0;
    if (!bytes || !force_from || !force_by || !why) return 0;
    s.data = bytes; s.len = len;
    if (!gz_rec_valid(s)) return 0;
    while (at < len) {                                                                      /* unknown even: refused */
        size_t a = gz_bigsize_get(bytes + at, len - at, &type), b;
        if (!a || (!(type & 1u) && type != 2 && type != 4 && type != 6)) return 0;
        b = gz_bigsize_get(bytes + at + a, len - at - a, &l);
        if (!b) return 0;
        at += a + b + (size_t)l;
    }
    if (!field(s, 2, 4, &v)) return 0;
    *force_from = gz_get_u32(v.data);
    if (!field(s, 4, 4, &v)) return 0;
    *force_by = gz_get_u32(v.data);
    if (!field(s, 6, 1, &v) || v.data[0] > GZ_XF_WHY_CHANNEL_FAILED) return 0;
    *why = v.data[0];
    return *force_from <= *force_by;
}

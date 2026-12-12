/* The tower's wire format (spec/watchtower.md 3.4). See tower_wire.h. */
#include <stdlib.h>
#include <string.h>

#include "gazpacho/tower.h"
#include "gazpacho/tower_wire.h"

static const uint8_t PROTO[4] = {0x67, 0x7a, 0x74, 0x01};

const gz_tww_record_def gz_tww_records[] = {
    {GZ_TWW_R_SESSION, "session", 32, 32},
    {GZ_TWW_R_LOCATOR, "locator", 16, 16},
    {GZ_TWW_R_SIGNATURE, "signature", 64, 64},
    {GZ_TWW_R_RETAIN_UNTIL, "retain_until", 4, 4},
    {GZ_TWW_R_BLOB_KIND, "blob_kind", 1, 1},
    {GZ_TWW_R_BLOB, "blob", 1, GZ_TWW_BLOB_MAX},
    {GZ_TWW_R_CHALLENGE, "challenge", 32, 32},
    {GZ_TWW_R_STATE_BLOB_SIZE, "state_blob_size", 4, 4},
    {GZ_TWW_R_START_HEIGHT, "start_height", 4, 4},
    {GZ_TWW_R_BLOB_HASH, "blob_hash", 32, 32},
    {GZ_TWW_R_TOWER_SIG, "tower_sig", 64, 64},
    {GZ_TWW_R_ANSWER, "answer", 32, 32},
    {GZ_TWW_R_TIP_HEIGHT, "tip_height", 4, 4},
    {GZ_TWW_R_TIP_HASH, "tip_hash", 32, 32},
    {GZ_TWW_R_BLOB_COUNT, "blob_count", 4, 4},
    {GZ_TWW_R_REASON, "reason", 2, 2},
    {GZ_TWW_R_TEXT, "text", 0, GZ_TWW_TEXT_MAX},
    {GZ_TWW_R_NETWORK, "network", 1, 1},
    {GZ_TWW_R_MAX_BLOB, "max_blob", 4, 4},
    {GZ_TWW_R_MAX_BLOBS, "max_blobs_per_session", 4, 4},
    {GZ_TWW_R_MAX_RETENTION, "max_retention", 4, 4},
    {GZ_TWW_R_MAX_SESSIONS, "max_sessions_per_connection", 2, 2},
    {GZ_TWW_R_PRICE, "price", 8, 8},
    {GZ_TWW_R_REQUEST_KIND, "request_kind", 2, 2},
    {GZ_TWW_R_BLOBS, "blobs", 2, GZ_TWW_BLOB_MAX},
};
const size_t gz_tww_n_records = sizeof gz_tww_records / sizeof gz_tww_records[0];

uint32_t gz_tww_bit(unsigned type)
{
    if (type == GZ_TWW_R_TEXT) return 1u << 17;
    return type < 64 && !(type & 1) ? 1u << (type / 2) : 0;
}

void gz_tww_set(gz_tww_msg *m, unsigned type)
{
    m->has |= gz_tww_bit(type);
}

static const gz_tww_record_def *def_of(unsigned type)
{
    size_t i;
    for (i = 0; i < gz_tww_n_records; i++)
        if (gz_tww_records[i].type == type) return &gz_tww_records[i];
    return NULL;
}

#define B(t) (1u << ((t) / 2))
/* required records, and the optional ones each kind knows */
static int kind_bits(uint16_t kind, uint32_t *req, uint32_t *opt)
{
    *opt = 0;
    switch (kind) {
    case GZ_TWW_K_TERMS_REQUEST: *req = 0; break;
    case GZ_TWW_K_TERMS:
        *req = B(GZ_TWW_R_NETWORK) | B(GZ_TWW_R_MAX_BLOB) | B(GZ_TWW_R_MAX_BLOBS) | B(GZ_TWW_R_MAX_RETENTION) |
               B(GZ_TWW_R_MAX_SESSIONS) | B(GZ_TWW_R_PRICE);
        break;
    case GZ_TWW_K_SESSION_OPEN:
        *req = B(GZ_TWW_R_SESSION) | B(GZ_TWW_R_STATE_BLOB_SIZE) | B(GZ_TWW_R_SIGNATURE) | B(GZ_TWW_R_NETWORK);
        break;
    case GZ_TWW_K_SESSION_OPENED: *req = B(GZ_TWW_R_SESSION); break;
    case GZ_TWW_K_STORE:
        *req = B(GZ_TWW_R_SESSION) | B(GZ_TWW_R_LOCATOR) | B(GZ_TWW_R_SIGNATURE) | B(GZ_TWW_R_RETAIN_UNTIL) |
               B(GZ_TWW_R_BLOB_KIND) | B(GZ_TWW_R_BLOB);
        break;
    case GZ_TWW_K_STORED:
        *req = B(GZ_TWW_R_LOCATOR) | B(GZ_TWW_R_RETAIN_UNTIL) | B(GZ_TWW_R_BLOB_KIND) | B(GZ_TWW_R_START_HEIGHT) |
               B(GZ_TWW_R_BLOB_HASH) | B(GZ_TWW_R_TOWER_SIG);
        break;
    case GZ_TWW_K_EXTEND:
        *req = B(GZ_TWW_R_SESSION) | B(GZ_TWW_R_LOCATOR) | B(GZ_TWW_R_SIGNATURE) | B(GZ_TWW_R_RETAIN_UNTIL);
        break;
    case GZ_TWW_K_DELETE: *req = B(GZ_TWW_R_SESSION) | B(GZ_TWW_R_LOCATOR) | B(GZ_TWW_R_SIGNATURE); break;
    case GZ_TWW_K_DELETED: *req = B(GZ_TWW_R_LOCATOR); break;
    case GZ_TWW_K_CHECK:
        *req = B(GZ_TWW_R_SESSION) | B(GZ_TWW_R_LOCATOR) | B(GZ_TWW_R_SIGNATURE) | B(GZ_TWW_R_CHALLENGE);
        break;
    case GZ_TWW_K_CHECKED:
        *req = B(GZ_TWW_R_LOCATOR) | B(GZ_TWW_R_CHALLENGE) | B(GZ_TWW_R_TOWER_SIG) | B(GZ_TWW_R_ANSWER);
        break;
    case GZ_TWW_K_STATUS_REQUEST: *req = B(GZ_TWW_R_SESSION) | B(GZ_TWW_R_SIGNATURE) | B(GZ_TWW_R_CHALLENGE); break;
    case GZ_TWW_K_STATUS:
        *req = B(GZ_TWW_R_CHALLENGE) | B(GZ_TWW_R_TOWER_SIG) | B(GZ_TWW_R_TIP_HEIGHT) | B(GZ_TWW_R_TIP_HASH) |
               B(GZ_TWW_R_BLOB_COUNT);
        break;
    case GZ_TWW_K_BACKUP_READ: *req = B(GZ_TWW_R_LOCATOR); break;
    case GZ_TWW_K_BACKUP_BLOB: *req = B(GZ_TWW_R_LOCATOR) | B(GZ_TWW_R_BLOBS); break;
    case GZ_TWW_K_REJECT:
        *req = B(GZ_TWW_R_REASON) | B(GZ_TWW_R_REQUEST_KIND);
        *opt = B(GZ_TWW_R_LOCATOR) | (1u << 17);
        break;
    default: *req = 0; return -1;
    }
    return 0;
}

int gz_tww_required(uint16_t kind, uint32_t *bits)
{
    uint32_t opt;
    return kind_bits(kind, bits, &opt);
}

/* ------------------------------------------------------------- BigSize */

static size_t bs_len(uint64_t v)
{
    return v < 0xfd ? 1 : v <= 0xffff ? 3 : v <= 0xffffffffu ? 5 : 9;
}

static size_t bs_put(uint8_t *p, uint64_t v)
{
    size_t n = bs_len(v), i;
    if (n == 1) {
        p[0] = (uint8_t)v;
        return 1;
    }
    p[0] = n == 3 ? 0xfd : n == 5 ? 0xfe : 0xff;
    for (i = 1; i < n; i++) p[i] = (uint8_t)(v >> (8 * (n - 1 - i)));
    return n;
}

/* minimal encodings only (BOLT 1) */
static int bs_get(const uint8_t *p, size_t len, size_t *off, uint64_t *v)
{
    size_t n, i;
    uint64_t x = 0;
    if (*off >= len) return -1;
    n = p[*off] < 0xfd ? 1 : p[*off] == 0xfd ? 3 : p[*off] == 0xfe ? 5 : 9;
    if (n == 1) {
        *v = p[(*off)++];
        return 0;
    }
    if (len - *off < n) return -1;
    for (i = 1; i < n; i++) x = x << 8 | p[*off + i];
    if (bs_len(x) != n) return -1;
    *off += n;
    *v = x;
    return 0;
}

static void put_be(uint8_t *p, uint64_t v, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8 * (n - 1 - i)));
}

static uint64_t get_be(const uint8_t *p, size_t n)
{
    uint64_t v = 0;
    size_t i;
    for (i = 0; i < n; i++) v = v << 8 | p[i];
    return v;
}

/* ------------------------------------------------------------- records */

/* the value bytes of a record in m (for encoding) */
static const uint8_t *value_of(const gz_tww_msg *m, unsigned type, uint8_t tmp[8], size_t *n)
{
    switch (type) {
    case GZ_TWW_R_SESSION: *n = 32; return m->session;
    case GZ_TWW_R_LOCATOR: *n = 16; return m->locator;
    case GZ_TWW_R_SIGNATURE: *n = 64; return m->signature;
    case GZ_TWW_R_RETAIN_UNTIL: *n = 4; put_be(tmp, m->retain_until, 4); return tmp;
    case GZ_TWW_R_BLOB_KIND: *n = 1; tmp[0] = m->blob_kind; return tmp;
    case GZ_TWW_R_BLOB: *n = m->blob_len; return m->blob;
    case GZ_TWW_R_CHALLENGE: *n = 32; return m->challenge;
    case GZ_TWW_R_STATE_BLOB_SIZE: *n = 4; put_be(tmp, m->state_blob_size, 4); return tmp;
    case GZ_TWW_R_START_HEIGHT: *n = 4; put_be(tmp, m->start_height, 4); return tmp;
    case GZ_TWW_R_BLOB_HASH: *n = 32; return m->blob_hash;
    case GZ_TWW_R_TOWER_SIG: *n = 64; return m->tower_sig;
    case GZ_TWW_R_ANSWER: *n = 32; return m->answer;
    case GZ_TWW_R_TIP_HEIGHT: *n = 4; put_be(tmp, m->tip_height, 4); return tmp;
    case GZ_TWW_R_TIP_HASH: *n = 32; return m->tip_hash;
    case GZ_TWW_R_BLOB_COUNT: *n = 4; put_be(tmp, m->blob_count, 4); return tmp;
    case GZ_TWW_R_REASON: *n = 2; put_be(tmp, m->reason, 2); return tmp;
    case GZ_TWW_R_TEXT: *n = m->text_len; return m->text;
    case GZ_TWW_R_NETWORK: *n = 1; tmp[0] = m->network; return tmp;
    case GZ_TWW_R_MAX_BLOB: *n = 4; put_be(tmp, m->max_blob, 4); return tmp;
    case GZ_TWW_R_MAX_BLOBS: *n = 4; put_be(tmp, m->max_blobs, 4); return tmp;
    case GZ_TWW_R_MAX_RETENTION: *n = 4; put_be(tmp, m->max_retention, 4); return tmp;
    case GZ_TWW_R_MAX_SESSIONS: *n = 2; put_be(tmp, m->max_sessions, 2); return tmp;
    case GZ_TWW_R_PRICE: *n = 8; put_be(tmp, m->price, 8); return tmp;
    case GZ_TWW_R_REQUEST_KIND: *n = 2; put_be(tmp, m->request_kind, 2); return tmp;
    case GZ_TWW_R_BLOBS: *n = m->blobs_len; return m->blobs;
    default: *n = 0; return NULL;
    }
}

static void take(gz_tww_msg *m, unsigned type, const uint8_t *v, size_t n)
{
    switch (type) {
    case GZ_TWW_R_SESSION: memcpy(m->session, v, 32); break;
    case GZ_TWW_R_LOCATOR: memcpy(m->locator, v, 16); break;
    case GZ_TWW_R_SIGNATURE: memcpy(m->signature, v, 64); break;
    case GZ_TWW_R_RETAIN_UNTIL: m->retain_until = (uint32_t)get_be(v, 4); break;
    case GZ_TWW_R_BLOB_KIND: m->blob_kind = v[0]; break;
    case GZ_TWW_R_BLOB: m->blob = v; m->blob_len = n; break;
    case GZ_TWW_R_CHALLENGE: memcpy(m->challenge, v, 32); break;
    case GZ_TWW_R_STATE_BLOB_SIZE: m->state_blob_size = (uint32_t)get_be(v, 4); break;
    case GZ_TWW_R_START_HEIGHT: m->start_height = (uint32_t)get_be(v, 4); break;
    case GZ_TWW_R_BLOB_HASH: memcpy(m->blob_hash, v, 32); break;
    case GZ_TWW_R_TOWER_SIG: memcpy(m->tower_sig, v, 64); break;
    case GZ_TWW_R_ANSWER: memcpy(m->answer, v, 32); break;
    case GZ_TWW_R_TIP_HEIGHT: m->tip_height = (uint32_t)get_be(v, 4); break;
    case GZ_TWW_R_TIP_HASH: memcpy(m->tip_hash, v, 32); break;
    case GZ_TWW_R_BLOB_COUNT: m->blob_count = (uint32_t)get_be(v, 4); break;
    case GZ_TWW_R_REASON: m->reason = (uint16_t)get_be(v, 2); break;
    case GZ_TWW_R_TEXT: m->text = v; m->text_len = n; break;
    case GZ_TWW_R_NETWORK: m->network = v[0]; break;
    case GZ_TWW_R_MAX_BLOB: m->max_blob = (uint32_t)get_be(v, 4); break;
    case GZ_TWW_R_MAX_BLOBS: m->max_blobs = (uint32_t)get_be(v, 4); break;
    case GZ_TWW_R_MAX_RETENTION: m->max_retention = (uint32_t)get_be(v, 4); break;
    case GZ_TWW_R_MAX_SESSIONS: m->max_sessions = (uint16_t)get_be(v, 2); break;
    case GZ_TWW_R_PRICE: m->price = get_be(v, 8); break;
    case GZ_TWW_R_REQUEST_KIND: m->request_kind = (uint16_t)get_be(v, 2); break;
    case GZ_TWW_R_BLOBS: m->blobs = v; m->blobs_len = n; break;
    default: break;
    }
}

gz_tww_err gz_tww_encode(const gz_tww_msg *m, uint8_t *out, size_t cap, size_t *len)
{
    uint32_t req, opt;
    size_t o = GZ_TWW_HDR, i;
    if (m->kind == GZ_TWW_K_PART || kind_bits(m->kind, &req, &opt)) return GZ_TWW_E_KIND;
    if ((m->has & req) != req || (m->has & ~(req | opt))) return GZ_TWW_E_MISSING;
    if (cap < GZ_TWW_HDR) return GZ_TWW_E_SPACE;
    put_be(out, GZ_TWW_TYPE, 2);
    memcpy(out + 2, PROTO, 4);
    put_be(out + 6, m->kind, 2);
    for (i = 0; i < gz_tww_n_records; i++) {
        const gz_tww_record_def *d = &gz_tww_records[i];
        uint8_t tmp[8];
        size_t n;
        const uint8_t *v;
        if (!(m->has & gz_tww_bit(d->type))) continue;
        v = value_of(m, d->type, tmp, &n);
        if (n < d->min || n > d->max || (n && !v)) return GZ_TWW_E_RECORDS;
        if (cap - o < bs_len(d->type) + bs_len(n) + n) return GZ_TWW_E_SPACE;
        o += bs_put(out + o, d->type);
        o += bs_put(out + o, n);
        if (n) memcpy(out + o, v, n);
        o += n;
    }
    if (o - GZ_TWW_HDR > GZ_TWW_WHOLE_MAX) return GZ_TWW_E_SPACE;
    *len = o;
    return GZ_TWW_OK;
}

static int header_ok(const uint8_t *in, size_t len)
{
    return len >= GZ_TWW_HDR && get_be(in, 2) == GZ_TWW_TYPE && !memcmp(in + 2, PROTO, 4);
}

gz_tww_err gz_tww_decode(const uint8_t *in, size_t len, gz_tww_msg *m)
{
    uint32_t req, opt;
    size_t off = GZ_TWW_HDR;
    uint64_t prev = 0;
    int first = 1;
    memset(m, 0, sizeof *m);
    if (!header_ok(in, len)) return GZ_TWW_E_HEADER;
    m->kind = (uint16_t)get_be(in + 6, 2);
    if (m->kind == GZ_TWW_K_PART) return GZ_TWW_E_KIND;
    if (kind_bits(m->kind, &req, &opt)) return (m->kind & 1) ? GZ_TWW_IGNORE : GZ_TWW_E_KIND;
    if (len - GZ_TWW_HDR > GZ_TWW_WHOLE_MAX) return GZ_TWW_E_RECORDS;
    while (off < len) {
        uint64_t type, n;
        const gz_tww_record_def *d;
        if (bs_get(in, len, &off, &type) || bs_get(in, len, &off, &n)) return GZ_TWW_E_RECORDS;
        if (!first && type <= prev) return GZ_TWW_E_RECORDS;
        first = 0;
        prev = type;
        if (n > len - off) return GZ_TWW_E_RECORDS;
        d = def_of((unsigned)(type > 0xffff ? 0 : type));
        if (!d || !(gz_tww_bit(d->type) & (req | opt))) {
            /* not a record this kind knows: even refuses, odd is skipped */
            if (!(type & 1)) return GZ_TWW_E_RECORDS;
            off += (size_t)n;
            continue;
        }
        if (n < d->min || n > d->max) return GZ_TWW_E_RECORDS;
        take(m, d->type, in + off, (size_t)n);
        m->has |= gz_tww_bit(d->type);
        off += (size_t)n;
    }
    if ((m->has & req) != req) return GZ_TWW_E_MISSING;
    return GZ_TWW_OK;
}

/* --------------------------------------------------------------- parts */

unsigned gz_tww_part_count(size_t len)
{
    size_t rec;
    if (len <= GZ_TWW_LN_MAX) return 1;
    rec = len - GZ_TWW_HDR;
    if (rec > GZ_TWW_WHOLE_MAX) return 0;
    return (unsigned)((rec + GZ_TWW_PART_DATA - 1) / GZ_TWW_PART_DATA);
}

static void transfer_id(uint16_t inner_kind, const uint8_t *rec, size_t n, uint8_t out[32])
{
    uint8_t *b = malloc(n + 2);
    if (!b) {
        memset(out, 0, 32);
        return;
    }
    put_be(b, inner_kind, 2);
    if (n) memcpy(b + 2, rec, n);
    gz_tw_tagged("gazpacho/part", b, n + 2, out);
    free(b);
}

gz_tww_err gz_tww_part(const uint8_t *whole, size_t len, unsigned index, uint8_t *out, size_t cap, size_t *out_len)
{
    unsigned count = gz_tww_part_count(len);
    const uint8_t *rec = whole + GZ_TWW_HDR;
    size_t rn = len - GZ_TWW_HDR, from, dn, o = GZ_TWW_HDR;
    uint8_t tid[32], tmp[4];
    if (!header_ok(whole, len) || count < 2 || index >= count) return GZ_TWW_E_RECORDS;
    from = (size_t)index * GZ_TWW_PART_DATA;
    dn = rn - from < GZ_TWW_PART_DATA ? rn - from : GZ_TWW_PART_DATA;
    if (cap < GZ_TWW_HDR + 34 + 4 + 7 + 4 + 4 + 5 + dn) return GZ_TWW_E_SPACE;
    transfer_id((uint16_t)get_be(whole + 6, 2), rec, rn, tid);
    memcpy(out, whole, 6);
    put_be(out + 6, GZ_TWW_K_PART, 2);
    o += bs_put(out + o, GZ_TWW_P_TRANSFER_ID);
    o += bs_put(out + o, 32);
    memcpy(out + o, tid, 32);
    o += 32;
    o += bs_put(out + o, GZ_TWW_P_INNER_KIND);
    o += bs_put(out + o, 2);
    memcpy(out + o, whole + 6, 2);
    o += 2;
    o += bs_put(out + o, GZ_TWW_P_TOTAL_LEN);
    o += bs_put(out + o, 4);
    put_be(tmp, rn, 4);
    memcpy(out + o, tmp, 4);
    o += 4;
    o += bs_put(out + o, GZ_TWW_P_INDEX);
    o += bs_put(out + o, 2);
    put_be(out + o, index, 2);
    o += 2;
    o += bs_put(out + o, GZ_TWW_P_COUNT);
    o += bs_put(out + o, 2);
    put_be(out + o, count, 2);
    o += 2;
    o += bs_put(out + o, GZ_TWW_P_DATA);
    o += bs_put(out + o, dn);
    memcpy(out + o, rec + from, dn);
    o += dn;
    *out_len = o;
    return GZ_TWW_OK;
}

void gz_tww_reasm_init(gz_tww_reasm *r)
{
    memset(r, 0, sizeof *r);
}

void gz_tww_reasm_free(gz_tww_reasm *r)
{
    free(r->buf);
    memset(r, 0, sizeof *r);
}

typedef struct part_f {
    const uint8_t *tid, *data;
    size_t data_len;
    uint16_t inner_kind, index, count;
    uint32_t total;
    unsigned seen;
} part_f;

static int read_part(const uint8_t *msg, size_t len, part_f *p)
{
    size_t off = GZ_TWW_HDR;
    uint64_t prev = 0;
    int first = 1;
    memset(p, 0, sizeof *p);
    while (off < len) {
        uint64_t type, n;
        if (bs_get(msg, len, &off, &type) || bs_get(msg, len, &off, &n)) return -1;
        if ((!first && type <= prev) || n > len - off) return -1;
        first = 0;
        prev = type;
        switch (type) {
        case GZ_TWW_P_TRANSFER_ID:
            if (n != 32) return -1;
            p->tid = msg + off;
            break;
        case GZ_TWW_P_INNER_KIND:
            if (n != 2) return -1;
            p->inner_kind = (uint16_t)get_be(msg + off, 2);
            break;
        case GZ_TWW_P_TOTAL_LEN:
            if (n != 4) return -1;
            p->total = (uint32_t)get_be(msg + off, 4);
            break;
        case GZ_TWW_P_INDEX:
            if (n != 2) return -1;
            p->index = (uint16_t)get_be(msg + off, 2);
            break;
        case GZ_TWW_P_COUNT:
            if (n != 2) return -1;
            p->count = (uint16_t)get_be(msg + off, 2);
            break;
        case GZ_TWW_P_DATA:
            if (n < 1 || n > GZ_TWW_PART_DATA) return -1;
            p->data = msg + off;
            p->data_len = (size_t)n;
            break;
        default:
            if (!(type & 1)) return -1;
            off += (size_t)n;
            continue;
        }
        p->seen |= 1u << (type / 2);
        off += (size_t)n;
    }
    return p->seen == 0x7e ? 0 : -1;
}

int gz_tww_reasm_add(gz_tww_reasm *r, const uint8_t *msg, size_t len, const uint8_t **whole, size_t *whole_len)
{
    part_f p;
    size_t want;
    uint8_t tid[32];
    if (!header_ok(msg, len) || len > GZ_TWW_LN_MAX) return GZ_TWW_E_HEADER;
    if (get_be(msg + 6, 2) != GZ_TWW_K_PART) {
        if (r->open) return GZ_TWW_E_RECORDS;      /* parts of one transfer go back to back */
        *whole = msg;
        *whole_len = len;
        return 1;
    }
    if (read_part(msg, len, &p)) return GZ_TWW_E_RECORDS;
    /* a message that fits whole is never split (3.4; rev2nd196 N2) */
    if (p.inner_kind == GZ_TWW_K_PART || p.total > GZ_TWW_WHOLE_MAX || p.total <= GZ_TWW_LN_MAX - GZ_TWW_HDR || p.count < 2 ||
        p.count != (p.total + GZ_TWW_PART_DATA - 1) / GZ_TWW_PART_DATA || p.index >= p.count)
        return GZ_TWW_E_RECORDS;
    want = p.index + 1u == p.count ? p.total - (size_t)p.index * GZ_TWW_PART_DATA : GZ_TWW_PART_DATA;
    if (p.data_len != want) return GZ_TWW_E_RECORDS;
    if (!r->open) {
        if (p.index != 0) return GZ_TWW_E_RECORDS;
        free(r->buf);
        r->buf = malloc(GZ_TWW_HDR + (size_t)p.total);
        if (!r->buf) return GZ_TWW_E_SPACE;
        memcpy(r->buf, msg, 6);
        put_be(r->buf + 6, p.inner_kind, 2);
        memcpy(r->transfer_id, p.tid, 32);
        r->total = p.total;
        r->inner_kind = p.inner_kind;
        r->count = p.count;
        r->next = 0;
        r->have = 0;
        r->open = 1;
    } else if (memcmp(r->transfer_id, p.tid, 32) || p.index != r->next || p.total != r->total ||
               p.inner_kind != r->inner_kind) {
        r->open = 0;
        return GZ_TWW_E_RECORDS;
    }
    memcpy(r->buf + GZ_TWW_HDR + r->have, p.data, p.data_len);
    r->have += p.data_len;
    r->next++;
    if (r->next < r->count) return 0;
    r->open = 0;
    transfer_id(r->inner_kind, r->buf + GZ_TWW_HDR, r->have, tid);
    if (r->have != r->total || memcmp(tid, r->transfer_id, 32)) return GZ_TWW_E_RECORDS;
    *whole = r->buf;
    *whole_len = GZ_TWW_HDR + r->have;
    return 1;
}

/* ------------------------------------------------------------- blobs */

int gz_tww_blobs_each(const uint8_t *rec, size_t len, void (*fn)(void *ctx, const uint8_t *b, size_t n), void *ctx)
{
    size_t off = 2;
    unsigned count, i;
    if (len < 2) return -1;
    count = (unsigned)get_be(rec, 2);
    if (count > GZ_TWW_BLOBS_MAX_COUNT) return -1;
    for (i = 0; i < count; i++) {
        size_t n;
        if (len - off < 4) return -1;
        n = (size_t)get_be(rec + off, 4);
        off += 4;
        if (n < 1 || n > len - off) return -1;
        off += n;
    }
    if (off != len) return -1;
    off = 2;
    for (i = 0; i < count; i++) {
        size_t n = (size_t)get_be(rec + off, 4);
        if (fn) fn(ctx, rec + off + 4, n);
        off += 4 + n;
    }
    return (int)count;
}

/* The tower's wire format (spec/watchtower.md 3.4, TB-S1): every kind round
 * trips with its required records, each required record removed is refused,
 * every size, order and encoding rule refuses, and parts join back to the
 * exact message and refuse every disorder. `--dump` prints the code's tables
 * for wire_table.py, which compares them with the spec's. */
#include "tw_test.h"
#include "gazpacho/tower_wire.h"

static const uint16_t KINDS[] = {GZ_TWW_K_TERMS_REQUEST, GZ_TWW_K_TERMS, GZ_TWW_K_SESSION_OPEN,
                                 GZ_TWW_K_SESSION_OPENED, GZ_TWW_K_STORE, GZ_TWW_K_STORED,
                                 GZ_TWW_K_EXTEND, GZ_TWW_K_DELETE, GZ_TWW_K_DELETED,
                                 GZ_TWW_K_CHECK, GZ_TWW_K_CHECKED, GZ_TWW_K_STATUS_REQUEST,
                                 GZ_TWW_K_STATUS, GZ_TWW_K_BACKUP_READ, GZ_TWW_K_BACKUP_BLOB,
                                 GZ_TWW_K_REJECT};
#define NK (sizeof KINDS / sizeof KINDS[0])

static uint8_t blob[GZ_TWW_BLOB_MAX + 64];
static uint8_t blobs_rec[2 + 4 + 5 + 4 + 3];

static void fill(gz_tww_msg *m, uint16_t kind, uint32_t bits)
{
    size_t i;
    memset(m, 0, sizeof *m);
    m->kind = kind;
    m->has = bits;
    for (i = 0; i < 32; i++) {
        m->session[i] = (uint8_t)(1 + i);
        m->challenge[i] = (uint8_t)(2 + i);
        m->blob_hash[i] = (uint8_t)(3 + i);
        m->answer[i] = (uint8_t)(4 + i);
        m->tip_hash[i] = (uint8_t)(5 + i);
    }
    for (i = 0; i < 16; i++) m->locator[i] = (uint8_t)(0xa0 + i);
    for (i = 0; i < 64; i++) {
        m->signature[i] = (uint8_t)(0x40 + i);
        m->tower_sig[i] = (uint8_t)(0x80 + i);
    }
    m->retain_until = 0x01020304;
    m->state_blob_size = 4096;
    m->start_height = 777;
    m->tip_height = 888;
    m->blob_count = 9;
    m->max_blob = 131072;
    m->max_blobs = 20000;
    m->max_retention = 52560;
    m->max_sessions = 8;
    m->reason = 7;
    m->request_kind = GZ_TWW_K_STORE;
    m->blob_kind = 2;
    m->network = 3;
    m->price = 0;
    m->blob = blob;
    m->blob_len = 1000;
    m->text = (const uint8_t *)"why";
    m->text_len = 3;
    m->blobs = blobs_rec;
    m->blobs_len = sizeof blobs_rec;
}

static int same(const gz_tww_msg *a, const gz_tww_msg *b)
{
    return a->kind == b->kind && a->has == b->has &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_SESSION)) || !memcmp(a->session, b->session, 32)) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_LOCATOR)) || !memcmp(a->locator, b->locator, 16)) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_SIGNATURE)) || !memcmp(a->signature, b->signature, 64)) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_TOWER_SIG)) || !memcmp(a->tower_sig, b->tower_sig, 64)) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_CHALLENGE)) || !memcmp(a->challenge, b->challenge, 32)) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_ANSWER)) || !memcmp(a->answer, b->answer, 32)) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_TIP_HASH)) || !memcmp(a->tip_hash, b->tip_hash, 32)) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_BLOB_HASH)) || !memcmp(a->blob_hash, b->blob_hash, 32)) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_RETAIN_UNTIL)) || a->retain_until == b->retain_until) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_STATE_BLOB_SIZE)) || a->state_blob_size == b->state_blob_size) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_START_HEIGHT)) || a->start_height == b->start_height) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_TIP_HEIGHT)) || a->tip_height == b->tip_height) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_BLOB_COUNT)) || a->blob_count == b->blob_count) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_MAX_BLOB)) || a->max_blob == b->max_blob) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_MAX_BLOBS)) || a->max_blobs == b->max_blobs) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_MAX_RETENTION)) || a->max_retention == b->max_retention) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_MAX_SESSIONS)) || a->max_sessions == b->max_sessions) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_REASON)) || a->reason == b->reason) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_REQUEST_KIND)) || a->request_kind == b->request_kind) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_BLOB_KIND)) || a->blob_kind == b->blob_kind) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_NETWORK)) || a->network == b->network) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_PRICE)) || a->price == b->price) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_BLOB)) ||
            (a->blob_len == b->blob_len && !memcmp(a->blob, b->blob, a->blob_len))) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_TEXT)) ||
            (a->text_len == b->text_len && !memcmp(a->text, b->text, a->text_len))) &&
           (!(a->has & gz_tww_bit(GZ_TWW_R_BLOBS)) ||
            (a->blobs_len == b->blobs_len && !memcmp(a->blobs, b->blobs, a->blobs_len)));
}

static uint8_t buf[GZ_TWW_HDR + GZ_TWW_WHOLE_MAX + 64];

static void test_round_trip_and_required(void)
{
    size_t k, i;
    for (k = 0; k < NK; k++) {
        uint32_t req;
        gz_tww_msg m, d;
        size_t len;
        CHECK_EQ(gz_tww_required(KINDS[k], &req), 0);
        fill(&m, KINDS[k], req);
        CHECK_EQ(gz_tww_encode(&m, buf, sizeof buf, &len), GZ_TWW_OK);
        CHECK_EQ(gz_tww_decode(buf, len, &d), GZ_TWW_OK);
        CHECK(same(&m, &d));
        /* each required record left out is refused, on both sides */
        for (i = 0; i < gz_tww_n_records; i++) {
            uint32_t bit = gz_tww_bit(gz_tww_records[i].type);
            gz_tww_msg e;
            size_t full_len = len, l2;
            if (!(req & bit)) continue;
            e = m;
            e.has &= ~bit;
            CHECK_EQ(gz_tww_encode(&e, buf, sizeof buf, &l2), GZ_TWW_E_MISSING);
            /* the decoder: build the stream without it by hand (encode the rest as a reject's optional set fails) */
            {
                size_t o = GZ_TWW_HDR, j;
                uint8_t *q = malloc(full_len);
                gz_tww_msg dd;
                memcpy(q, buf, GZ_TWW_HDR);
                CHECK_EQ(gz_tww_encode(&m, q, full_len, &l2), GZ_TWW_OK);
                /* walk q's records, copy all but this type */
                {
                    uint8_t *r = malloc(full_len);
                    size_t off = GZ_TWW_HDR;
                    memcpy(r, q, GZ_TWW_HDR);
                    while (off < l2) {
                        size_t t = q[off], ln, hl = 1;
                        if (q[off + 1] < 0xfd) {
                            ln = q[off + 1];
                            hl += 1;
                        } else if (q[off + 1] == 0xfd) {
                            ln = (size_t)q[off + 2] << 8 | q[off + 3];
                            hl += 3;
                        } else {
                            ln = (size_t)q[off + 2] << 24 | (size_t)q[off + 3] << 16 | (size_t)q[off + 4] << 8 | q[off + 5];
                            hl += 5;
                        }
                        if (t != gz_tww_records[i].type) {
                            memcpy(r + o, q + off, hl + ln);
                            o += hl + ln;
                        }
                        off += hl + ln;
                    }
                    for (j = 0; j < 1; j++) CHECK_EQ(gz_tww_decode(r, o, &dd), GZ_TWW_E_MISSING);
                    free(r);
                }
                free(q);
            }
        }
    }
}

static size_t enc(gz_tww_msg *m)
{
    size_t len = 0;
    CHECK_EQ(gz_tww_encode(m, buf, sizeof buf, &len), GZ_TWW_OK);
    return len;
}

static void test_record_rules(void)
{
    gz_tww_msg m, d;
    uint32_t req;
    size_t len, i;
    uint8_t q[512];
    gz_tww_required(GZ_TWW_K_CHECK, &req);
    fill(&m, GZ_TWW_K_CHECK, req);
    len = enc(&m);
    CHECK(len < sizeof q);
    memcpy(q, buf, len);
    /* header */
    q[2] ^= 1;
    CHECK_EQ(gz_tww_decode(q, len, &d), GZ_TWW_E_HEADER);
    q[2] ^= 1;
    q[0] = 0xce;
    q[1] = 0x37;   /* the factory type */
    CHECK_EQ(gz_tww_decode(q, len, &d), GZ_TWW_E_HEADER);
    memcpy(q, buf, len);
    CHECK_EQ(gz_tww_decode(q, len, &d), GZ_TWW_OK);
    /* records: session (type 2) first, 32 bytes. A wrong length is refused */
    CHECK_EQ(q[8], GZ_TWW_R_SESSION);
    CHECK_EQ(q[9], 32);
    q[9] = 31;
    CHECK(gz_tww_decode(q, len, &d) < 0);
    q[9] = 32;
    /* every fixed-size record of the table refuses one byte more and one less */
    for (i = 0; i < gz_tww_n_records; i++) {
        const gz_tww_record_def *r = &gz_tww_records[i];
        uint8_t s[400];
        size_t o = GZ_TWW_HDR, n;
        uint32_t rq, bit = gz_tww_bit(r->type);
        size_t kk;
        uint16_t kind = 0;
        for (kk = 0; kk < NK; kk++) {
            gz_tww_required(KINDS[kk], &rq);
            if (rq & bit) {
                kind = KINDS[kk];
                break;
            }
        }
        if (r->min != r->max) continue;
        if (!kind) continue;
        for (n = r->min - 1; n <= r->min + 1; n += 2) {
            gz_tww_msg z;
            if (n > 300) continue;
            memcpy(s, buf, 6);
            s[6] = (uint8_t)(kind >> 8);
            s[7] = (uint8_t)kind;
            o = GZ_TWW_HDR;
            s[o++] = (uint8_t)r->type;
            s[o++] = (uint8_t)n;
            memset(s + o, 1, n);
            o += n;
            CHECK_EQ(gz_tww_decode(s, o, &z), GZ_TWW_E_RECORDS);
        }
    }
    /* order: two records swapped, and a record repeated */
    {
        uint8_t s[256];
        gz_tww_msg z;
        size_t o = GZ_TWW_HDR;
        memcpy(s, buf, GZ_TWW_HDR);
        s[7] = GZ_TWW_K_BACKUP_READ;
        s[o++] = GZ_TWW_R_LOCATOR;
        s[o++] = 16;
        memset(s + o, 7, 16);
        o += 16;
        CHECK_EQ(gz_tww_decode(s, o, &z), GZ_TWW_OK);
        memcpy(s + o, s + GZ_TWW_HDR, 18);
        CHECK_EQ(gz_tww_decode(s, o + 18, &z), GZ_TWW_E_RECORDS);   /* repeated */
        /* an unknown odd record after it is skipped; an unknown even one refuses */
        s[o] = 61;
        s[o + 1] = 1;
        s[o + 2] = 0;
        CHECK_EQ(gz_tww_decode(s, o + 3, &z), GZ_TWW_OK);
        s[o] = 60;
        CHECK_EQ(gz_tww_decode(s, o + 3, &z), GZ_TWW_E_RECORDS);
        /* a record of another kind (even) refuses; text (odd) is skipped outside a reject */
        s[o] = GZ_TWW_R_BLOB_COUNT;
        s[o + 1] = 4;
        memset(s + o + 2, 0, 4);
        CHECK_EQ(gz_tww_decode(s, o + 6, &z), GZ_TWW_E_RECORDS);
        s[o] = GZ_TWW_R_TEXT;
        s[o + 1] = 1;
        CHECK_EQ(gz_tww_decode(s, o + 3, &z), GZ_TWW_OK);
        CHECK(!(z.has & gz_tww_bit(GZ_TWW_R_TEXT)));
        /* a record before an earlier type */
        s[GZ_TWW_HDR] = GZ_TWW_R_LOCATOR;
        s[o] = GZ_TWW_R_SESSION;
        s[o + 1] = 32;
        memset(s + o + 2, 0, 32);
        CHECK_EQ(gz_tww_decode(s, o + 34, &z), GZ_TWW_E_RECORDS);
        /* a length beyond the end */
        s[GZ_TWW_HDR + 1] = 17;
        CHECK_EQ(gz_tww_decode(s, o, &z), GZ_TWW_E_RECORDS);
        s[GZ_TWW_HDR + 1] = 16;
        /* a non-minimal BigSize length (0xfd 00 10 for 16) */
        {
            uint8_t t[64];
            size_t p = GZ_TWW_HDR;
            memcpy(t, s, GZ_TWW_HDR);
            t[p++] = GZ_TWW_R_LOCATOR;
            t[p++] = 0xfd;
            t[p++] = 0;
            t[p++] = 16;
            memset(t + p, 7, 16);
            p += 16;
            CHECK_EQ(gz_tww_decode(t, p, &z), GZ_TWW_E_RECORDS);
        }
    }
    /* kinds: an unknown even kind refuses, an unknown odd one is ignored, a whole kind 2 refuses */
    {
        uint8_t s[GZ_TWW_HDR];
        gz_tww_msg z;
        memcpy(s, buf, GZ_TWW_HDR);
        s[6] = 0;
        s[7] = 200;
        CHECK_EQ(gz_tww_decode(s, sizeof s, &z), GZ_TWW_E_KIND);
        s[7] = 201;
        CHECK_EQ(gz_tww_decode(s, sizeof s, &z), GZ_TWW_IGNORE);
        s[7] = GZ_TWW_K_PART;
        CHECK_EQ(gz_tww_decode(s, sizeof s, &z), GZ_TWW_E_KIND);
    }
    /* the text cap */
    {
        gz_tww_msg r;
        uint8_t big[300];
        gz_tww_required(GZ_TWW_K_REJECT, &req);
        fill(&r, GZ_TWW_K_REJECT, req | gz_tww_bit(GZ_TWW_R_TEXT) | gz_tww_bit(GZ_TWW_R_LOCATOR));
        len = enc(&r);
        CHECK_EQ(gz_tww_decode(buf, len, &d), GZ_TWW_OK);
        CHECK(same(&r, &d));
        memset(big, 'a', sizeof big);
        r.text = big;
        r.text_len = 257;
        CHECK_EQ(gz_tww_encode(&r, buf, sizeof buf, &len), GZ_TWW_E_RECORDS);
        /* a record the kind does not know is not encoded */
        r.text_len = 3;
        r.has |= gz_tww_bit(GZ_TWW_R_SESSION);
        CHECK_EQ(gz_tww_encode(&r, buf, sizeof buf, &len), GZ_TWW_E_MISSING);
    }
}

/* ------------------------------------------------------------------ parts */

static uint8_t parts[GZ_TWW_MAX_PARTS + 2][GZ_TWW_LN_MAX];
static size_t part_len[GZ_TWW_MAX_PARTS + 2];

static unsigned split(const uint8_t *whole, size_t len)
{
    unsigned n = gz_tww_part_count(len), i;
    for (i = 0; i < n && n > 1; i++) {
        CHECK_EQ(gz_tww_part(whole, len, i, parts[i], GZ_TWW_LN_MAX, &part_len[i]), GZ_TWW_OK);
        CHECK(part_len[i] <= GZ_TWW_LN_MAX);
    }
    return n;
}

static int feed(gz_tww_reasm *r, const unsigned *order, unsigned n, const uint8_t **w, size_t *wl)
{
    unsigned i;
    int rc = 0;
    for (i = 0; i < n; i++) {
        rc = gz_tww_reasm_add(r, parts[order[i]], part_len[order[i]], w, wl);
        if (rc != 0) return i + 1 == n ? rc : (rc < 0 ? rc : 99);
    }
    return rc;
}

static void test_parts(void)
{
    gz_tww_msg m, d;
    uint32_t req;
    size_t len, wl, i;
    unsigned n;
    const uint8_t *w;
    gz_tww_reasm r;
    uint8_t *whole;
    unsigned in_order[GZ_TWW_MAX_PARTS], k;
    for (i = 0; i < sizeof blob; i++) blob[i] = (uint8_t)(i * 7 + 3);
    gz_tww_required(GZ_TWW_K_STORE, &req);
    fill(&m, GZ_TWW_K_STORE, req);
    /* a message that fits is never split */
    m.blob_len = 65000;
    len = enc(&m);
    CHECK(len > GZ_TWW_LN_MAX - 1000 && len <= GZ_TWW_LN_MAX);
    CHECK_EQ(gz_tww_part_count(len), 1);
    /* a 131,072-byte state blob: three parts */
    m.blob_len = 131072 + 16;
    len = enc(&m);
    whole = malloc(len);
    memcpy(whole, buf, len);
    n = split(whole, len);
    CHECK_EQ(n, 3);
    for (k = 0; k < GZ_TWW_MAX_PARTS; k++) in_order[k] = k;
    gz_tww_reasm_init(&r);
    CHECK_EQ(feed(&r, in_order, n, &w, &wl), 1);
    CHECK_EQ(wl, len);
    CHECK(!memcmp(w, whole, len));
    CHECK_EQ(gz_tww_decode(w, wl, &d), GZ_TWW_OK);
    CHECK(same(&m, &d));
    /* the same transfer again on the same reassembler works */
    CHECK_EQ(feed(&r, in_order, n, &w, &wl), 1);
    gz_tww_reasm_free(&r);
    /* out of order: refused */
    {
        unsigned o1[3] = {0, 2, 1}, o2[2] = {1, 0};
        gz_tww_reasm_init(&r);
        CHECK(feed(&r, o1, 3, &w, &wl) < 0);
        gz_tww_reasm_free(&r);
        gz_tww_reasm_init(&r);
        CHECK(feed(&r, o2, 2, &w, &wl) < 0);
        gz_tww_reasm_free(&r);
    }
    /* a repeated part: refused (back to back, in order) */
    {
        unsigned o[3] = {0, 0, 1};
        gz_tww_reasm_init(&r);
        CHECK(feed(&r, o, 3, &w, &wl) < 0);
        gz_tww_reasm_free(&r);
    }
    /* a whole message between parts: refused */
    {
        gz_tww_msg b;
        uint32_t rq;
        size_t bl;
        uint8_t small[64];
        gz_tww_required(GZ_TWW_K_BACKUP_READ, &rq);
        fill(&b, GZ_TWW_K_BACKUP_READ, rq);
        CHECK_EQ(gz_tww_encode(&b, small, sizeof small, &bl), GZ_TWW_OK);
        gz_tww_reasm_init(&r);
        CHECK_EQ(gz_tww_reasm_add(&r, parts[0], part_len[0], &w, &wl), 0);
        CHECK(gz_tww_reasm_add(&r, small, bl, &w, &wl) < 0);
        gz_tww_reasm_free(&r);
        /* outside a transfer it is returned as it is */
        gz_tww_reasm_init(&r);
        CHECK_EQ(gz_tww_reasm_add(&r, small, bl, &w, &wl), 1);
        CHECK(w == small && wl == bl);
        gz_tww_reasm_free(&r);
    }
    /* a part of another transfer while one is open: refused */
    {
        uint8_t *other = malloc(len), save[GZ_TWW_LN_MAX];
        size_t sl;
        memcpy(other, whole, len);
        other[len - 1] ^= 1;
        CHECK_EQ(gz_tww_part(other, len, 1, save, sizeof save, &sl), GZ_TWW_OK);
        gz_tww_reasm_init(&r);
        CHECK_EQ(gz_tww_reasm_add(&r, parts[0], part_len[0], &w, &wl), 0);
        CHECK(gz_tww_reasm_add(&r, save, sl, &w, &wl) < 0);
        gz_tww_reasm_free(&r);
        free(other);
    }
    /* data changed in transit (transfer id no longer matches): refused at the end */
    {
        unsigned o[3] = {0, 1, 2};
        gz_tww_reasm_init(&r);
        parts[1][part_len[1] - 1] ^= 1;
        CHECK(feed(&r, o, 3, &w, &wl) < 0);
        parts[1][part_len[1] - 1] ^= 1;
        CHECK_EQ(feed(&r, o, 3, &w, &wl), 1);
        gz_tww_reasm_free(&r);
    }
    /* a short middle part, a count that does not match total_len, kind 2 inside: refused */
    {
        uint8_t t[GZ_TWW_LN_MAX];
        size_t tl = part_len[0];
        size_t p;
        gz_tww_reasm_init(&r);
        memcpy(t, parts[0], tl);
        /* count record: find "0a 02" followed by 00 03 */
        for (p = GZ_TWW_HDR; p + 3 < tl; p++)
            if (t[p] == GZ_TWW_P_COUNT && t[p + 1] == 2 && t[p + 2] == 0 && t[p + 3] == 3) break;
        CHECK(p + 3 < tl);
        t[p + 3] = 4;
        CHECK(gz_tww_reasm_add(&r, t, tl, &w, &wl) < 0);
        t[p + 3] = 3;
        /* inner kind 2 */
        for (p = GZ_TWW_HDR; p + 3 < tl; p++)
            if (t[p] == GZ_TWW_P_INNER_KIND && t[p + 1] == 2 && t[p + 2] == 0 && t[p + 3] == GZ_TWW_K_STORE) break;
        CHECK(p + 3 < tl);
        t[p + 3] = GZ_TWW_K_PART;
        CHECK(gz_tww_reasm_add(&r, t, tl, &w, &wl) < 0);
        gz_tww_reasm_free(&r);
        /* a short first part (one byte of data dropped, length fixed up) */
        gz_tww_reasm_init(&r);
        memcpy(t, parts[0], tl);
        /* the data record is last: 0c fd <u16 65000> */
        CHECK_EQ(t[tl - 65000 - 4], GZ_TWW_P_DATA);
        t[tl - 65000 - 1] = (uint8_t)(64999 & 0xff);
        t[tl - 65000 - 2] = (uint8_t)(64999 >> 8);
        CHECK(gz_tww_reasm_add(&r, t, tl - 1, &w, &wl) < 0);
        gz_tww_reasm_free(&r);
    }
    free(whole);
    /* a transfer whose whole message would have fitted (total_len 65,527 in two parts): refused at
       its first part (3.4: a message that fits whole is never split; rev2nd196 N2) */
    {
        uint8_t t[GZ_TWW_LN_MAX];
        size_t tl, p;
        m.blob_len = 65600;
        len = enc(&m);
        whole = malloc(len);
        memcpy(whole, buf, len);
        CHECK_EQ(split(whole, len), 2);
        tl = part_len[0];
        memcpy(t, parts[0], tl);
        for (p = GZ_TWW_HDR; p + 5 < tl; p++)
            if (t[p] == GZ_TWW_P_TOTAL_LEN && t[p + 1] == 4) break;
        CHECK(p + 5 < tl);
        gz_tww_reasm_init(&r);
        CHECK_EQ(gz_tww_reasm_add(&r, t, tl, &w, &wl), 0);   /* the real total: taken */
        gz_tww_reasm_free(&r);
        t[p + 2] = 0;
        t[p + 3] = 0;
        t[p + 4] = (uint8_t)((GZ_TWW_LN_MAX - GZ_TWW_HDR) >> 8);
        t[p + 5] = (uint8_t)(GZ_TWW_LN_MAX - GZ_TWW_HDR);
        gz_tww_reasm_init(&r);
        CHECK(gz_tww_reasm_add(&r, t, tl, &w, &wl) < 0);
        gz_tww_reasm_free(&r);
        free(whole);
    }
    /* the 1 MiB bound: a store of the largest blob still splits (17 parts); one byte more cannot be encoded */
    {
        static uint8_t big[GZ_TWW_HDR + GZ_TWW_WHOLE_MAX + 64];
        m.blob_len = GZ_TWW_BLOB_MAX;
        CHECK_EQ(gz_tww_encode(&m, big, sizeof big, &len), GZ_TWW_OK);
        CHECK(gz_tww_part_count(len) <= GZ_TWW_MAX_PARTS);
        m.blob_len = GZ_TWW_BLOB_MAX + 1;
        CHECK(gz_tww_encode(&m, big, sizeof big, &len) != GZ_TWW_OK);
        CHECK_EQ(gz_tww_part_count(GZ_TWW_HDR + GZ_TWW_WHOLE_MAX + 1), 0);
    }
}

static void count_cb(void *ctx, const uint8_t *b, size_t n)
{
    size_t *t = ctx;
    *t += n + (b[0] == 0xee ? 1000 : 0);
}

static void test_blobs(void)
{
    uint8_t r[2 + 4 + 5 + 4 + 3];
    size_t t = 0;
    r[0] = 0;
    r[1] = 2;
    r[2] = r[3] = r[4] = 0;
    r[5] = 5;
    memset(r + 6, 0xee, 5);
    r[11] = r[12] = r[13] = 0;
    r[14] = 3;
    memset(r + 15, 1, 3);
    CHECK_EQ(gz_tww_blobs_each(r, sizeof r, count_cb, &t), 2);
    CHECK_EQ(t, 1008);
    CHECK_EQ(gz_tww_blobs_each(r, sizeof r - 1, count_cb, &t), -1);   /* short */
    r[14] = 2;
    CHECK_EQ(gz_tww_blobs_each(r, sizeof r, count_cb, &t), -1);       /* trailing byte */
    r[1] = 17;
    CHECK_EQ(gz_tww_blobs_each(r, sizeof r, count_cb, &t), -1);       /* over 16 */
    r[0] = r[1] = 0;
    CHECK_EQ(gz_tww_blobs_each(r, 2, count_cb, &t), 0);               /* "none" */
    /* 16 well-formed blobs are read; 17 are refused (3.4: at most 16) */
    {
        uint8_t m[2 + 17 * 5];
        size_t k;
        memset(m, 0, sizeof m);
        for (k = 0; k < 17; k++) {
            m[2 + k * 5 + 3] = 1;
            m[2 + k * 5 + 4] = (uint8_t)k;
        }
        m[1] = 16;
        CHECK_EQ(gz_tww_blobs_each(m, 2 + 16 * 5, NULL, NULL), 16);
        m[1] = 17;
        CHECK_EQ(gz_tww_blobs_each(m, sizeof m, NULL, NULL), -1);
    }
}

static void dump(void)
{
    size_t i, k;
    for (i = 0; i < gz_tww_n_records; i++)
        printf("record %u %s %zu %zu\n", gz_tww_records[i].type, gz_tww_records[i].name, gz_tww_records[i].min,
               gz_tww_records[i].max);
    for (k = 0; k < NK; k++) {
        uint32_t req;
        gz_tww_required(KINDS[k], &req);
        printf("kind %u", KINDS[k]);
        for (i = 0; i < gz_tww_n_records; i++)
            if (req & gz_tww_bit(gz_tww_records[i].type)) printf(" %u", gz_tww_records[i].type);
        printf("\n");
    }
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--dump")) {
        dump();
        return 0;
    }
    test_round_trip_and_required();
    test_record_rules();
    test_parts();
    test_blobs();
    return tw_done("tower_wire");
}

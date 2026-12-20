/* SPDX-License-Identifier: MIT */
/* Exports of the diagnostic trace and the chain lookup (spec/diagnostics.md
 * 12; local-api.md 20.5). An export is built in guarded memory only, never
 * on disk; it is kept for 10 minutes or one download, and a lock or a stop
 * wipes it. One export key per export: one value one pseudonym within it,
 * different across two. */
#include "diag_prog.h"

#include "diag.h"
#include "diag_types.h"
#include "gzp.h"
#include "gz_storage_crypto.h"

#include <openssl/crypto.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* At most two exports kept in the program (12.4); the server has no
 * per-session view here, so one being made or ready at a time is the rule
 * (stricter than one per session). */
#define SLOTS 1

typedef struct {
    int used, full;
    char id[24];
    uint8_t *data; /* gz_sc_salloc */
    size_t len, cap;
    uint64_t entries, made_mono;
    char name[96];
} export_t;

static export_t X[SLOTS];

/* The cap of 12.4, checked twice: by the segments' size before work, and by
 * the file's size while it is built. Tests may lower each (below). */
static uint64_t cap_estimate = GZPD_EXPORT_CAP, cap_build = GZPD_EXPORT_CAP;
#ifdef GZP_TEST_BUILD
void gzpd_test_export_cap(uint64_t estimate, uint64_t build)
{
    cap_estimate = estimate ? estimate : GZPD_EXPORT_CAP;
    cap_build = build ? build : GZPD_EXPORT_CAP;
}
#endif

static void wipe(export_t *x)
{
    if (x->data)
        gz_sc_sfree(x->data); /* wiped and unmapped */
    memset(x, 0, sizeof *x);
}

void gzpd_export_wipe_all(void)
{
    for (int i = 0; i < SLOTS; i++)
        wipe(&X[i]);
}

static void expire(uint64_t now_mono)
{
    for (int i = 0; i < SLOTS; i++)
        if (X[i].used && now_mono - X[i].made_mono >= GZPD_EXPORT_KEEP_MS)
            wipe(&X[i]);
}

/* ---- a growing buffer in guarded memory ------------------------------------- */
typedef struct {
    uint8_t *p;
    size_t n, cap;
    int over, fail;
} gbuf_t;

static int gb_add(gbuf_t *b, const void *d, size_t n)
{
    if (b->over || b->fail)
        return -1;
    if (b->n + n > cap_build) {
        b->over = 1;
        return -1;
    }
    if (b->n + n > b->cap) {
        size_t nc = b->cap ? b->cap : 1u << 20;
        while (nc < b->n + n)
            nc *= 2;
        if (nc > cap_build + 65536u)
            nc = (size_t)cap_build + 65536u;
        uint8_t *q = gz_sc_salloc(nc);
        if (!q) {
            b->fail = 1;
            return -1;
        }
        if (b->p) {
            memcpy(q, b->p, b->n);
            gz_sc_sfree(b->p);
        }
        b->p = q;
        b->cap = nc;
    }
    memcpy(b->p + b->n, d, n);
    b->n += n;
    return 0;
}

/* ---- gzip with stored deflate blocks (RFC 1951 3.2.4, RFC 1952) ------------- */
static uint32_t crc_table[256];
static void crc_init(void)
{
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++)
            c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
        crc_table[i] = c;
    }
}
static uint32_t crc32_of(const uint8_t *p, size_t n)
{
    uint32_t c = 0xffffffffu;
    if (!crc_table[1])
        crc_init();
    for (size_t i = 0; i < n; i++)
        c = crc_table[(c ^ p[i]) & 0xff] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

static int gzip_stored(const uint8_t *in, size_t n, gbuf_t *out)
{
    static const uint8_t HDR[10] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 255}; /* no name, no time */
    gb_add(out, HDR, sizeof HDR);
    size_t off = 0;
    do {
        size_t k = n - off > 65535 ? 65535 : n - off;
        uint8_t h[5] = {(uint8_t)(off + k == n ? 1 : 0), (uint8_t)(k & 0xff), (uint8_t)(k >> 8),
                        (uint8_t)(~k & 0xff), (uint8_t)((~k >> 8) & 0xff)};
        gb_add(out, h, 5);
        gb_add(out, in + off, k);
        off += k;
    } while (off < n);
    uint32_t crc = crc32_of(in, n), isz = (uint32_t)n;
    uint8_t t[8] = {(uint8_t)crc, (uint8_t)(crc >> 8), (uint8_t)(crc >> 16), (uint8_t)(crc >> 24),
                    (uint8_t)isz, (uint8_t)(isz >> 8), (uint8_t)(isz >> 16), (uint8_t)(isz >> 24)};
    gb_add(out, t, 8);
    return out->over ? GZPD_EXPORT_TOO_LARGE : out->fail ? GZPD_EXPORT_FAILED : GZPD_EXPORT_OK;
}

/* ---- the entries -------------------------------------------------------------- */
typedef struct {
    gzd_redact_t r;
    int full, comp;
    int64_t ids[3]; /* factory, lobby, channel; -1: any */
    uint64_t from_ms, to_ms;
    gbuf_t body;
    uint64_t entries, first_ms, last_ms;
    char *line;
} make_t;

static void first_height(gzd_redact_t *r, const gzd_entry_t *e)
{
    const gzd_type_info_t *t = &gzd_types[e->type];
    for (unsigned f = 0; f < t->n && !r->have_height; f++)
        if ((e->present >> f & 1) && t->fields[f].kind == GZD_K_HEIGHT) {
            r->have_height = 1;
            r->first_height = e->v[e->off[f]];
        }
}

static int make_cb(void *ctx, const gzd_entry_t *e)
{
    make_t *m = ctx;
    if (e->type >= GZD_T__COUNT)
        return 0;
    if (m->comp >= 0 && gzd_types[e->type].component != m->comp)
        return 0;
    if ((m->from_ms && e->t_ms < m->from_ms) || (m->to_ms && e->t_ms > m->to_ms))
        return 0;
    for (int i = 0; i < 3; i++)
        if (m->ids[i] >= 0 && e->ids[i] != m->ids[i])
            return 0;
    if (!m->entries) {
        m->r.have_time = 1;
        m->r.first_t_ms = e->t_ms;
        m->first_ms = e->t_ms;
    }
    m->last_ms = e->t_ms;
    first_height(&m->r, e);
    size_t len = gzd_format(e, m->full ? NULL : &m->r, m->line, GZD_ENTRY_MAX * 4);
    if (!len)
        return 0;
    m->line[len++] = '\n';
    if (gb_add(&m->body, m->line, len))
        return 1; /* over the cap or no memory: stop */
    m->entries++;
    return 0;
}

int gzpd_export_make(const gz_sc_vault_t *v, int full, const gzpd_filter_t *flt, uint64_t now_mono, char id_out[24])
{
    gzpd_filter_t any;
    if (!flt) {
        gzpd_filter_any(&any);
        flt = &any;
    }
    const char *component = flt->component;
    const char *dir = gzpd_data_dir();
    expire(now_mono);
    for (int i = 0; i < SLOTS; i++)
        if (X[i].used)
            return GZPD_EXPORT_BUSY;
    if (!v || !dir)
        return GZPD_EXPORT_FAILED;
    /* Refused before work by an estimate from the segments' sizes (12.4). */
    if (gzd_space_used(dir, NULL) > cap_estimate)
        return GZPD_EXPORT_TOO_LARGE;
    make_t m;
    memset(&m, 0, sizeof m);
    m.full = full;
    m.comp = -1;
    m.from_ms = flt->from_ms;
    m.to_ms = flt->to_ms;
    m.ids[0] = flt->factory;
    m.ids[1] = flt->lobby;
    m.ids[2] = flt->channel;
    if (component && (m.comp = gzd_enum_index(gzd_component_names, component, strlen(component))) < 0)
        return GZPD_EXPORT_EMPTY;
    if (gz_sc_random(m.r.key, sizeof m.r.key) != GZ_SC_OK)
        return GZPD_EXPORT_FAILED;
    GZP_SECRET("export_key", m.r.key, sizeof m.r.key); /* the secret scan (8.3), test build */
    m.line = malloc(GZD_ENTRY_MAX * 4 + 2);
    uint8_t *dsk = gz_sc_salloc(32), dpk[32], chain[32], vault_id[16];
    gzd_read_stats_t st;
    memset(&st, 0, sizeof st);
    int rc = GZPD_EXPORT_FAILED;
    if (m.line && dsk && gz_sc_diag_keypair(v, dsk, dpk) == GZ_SC_OK) {
        gz_sc_vault_ids(v, chain, vault_id);
        rc = gzd_read(dir, chain, vault_id, dsk, make_cb, &m, &st) == 0 ? GZPD_EXPORT_OK : GZPD_EXPORT_FAILED;
    }
    gz_sc_sfree(dsk);
    OPENSSL_cleanse(m.r.key, sizeof m.r.key); /* the export key, wiped when the export is made (12.2) */
    if (m.line) {
        OPENSSL_cleanse(m.line, GZD_ENTRY_MAX * 4 + 2);
        free(m.line);
    }
    if (rc == GZPD_EXPORT_OK && (m.body.over || m.body.fail))
        rc = m.body.over ? GZPD_EXPORT_TOO_LARGE : GZPD_EXPORT_FAILED;
    if (rc == GZPD_EXPORT_OK && !m.entries)
        rc = GZPD_EXPORT_EMPTY;
    gbuf_t file;
    memset(&file, 0, sizeof file);
    if (rc == GZPD_EXPORT_OK) {
        /* The manifest (12.3): redacted, the range as a duration and a UTC
         * date only; full, the exact start and end. */
        char man[1536], date[32], stamp[32], common[512], idf[160], one[3][32];
        for (int i = 0; i < 3; i++) {
            if (m.ids[i] >= 0)
                snprintf(one[i], sizeof one[i], "%lld", (long long)m.ids[i]);
            else
                snprintf(one[i], sizeof one[i], "null");
        }
        snprintf(idf, sizeof idf, "\"factory\":%s,\"lobby\":%s,\"channel\":%s", one[0], one[1], one[2]);
        time_t now = (time_t)(gzp_wall_ms() / 1000u);
        struct tm tm;
        gmtime_r(&now, &tm);
        strftime(date, sizeof date, "%Y-%m-%d", &tm);
        strftime(stamp, sizeof stamp, "%Y%m%dT%H%M%SZ", &tm);
        int n = gzpd_manifest_common(common, sizeof common);
        if (n < 0)
            rc = GZPD_EXPORT_FAILED;
        else if (full)
            n = snprintf(man, sizeof man,
                         "{\"manifest\":1,\"schema\":1,\"level\":\"full\",\"program\":\"0.1.0\",%s,\"diag_default_on\":%s,"
                         "\"os\":\"%s\",\"from_ms\":%llu,\"to_ms\":%llu,\"duration_ms\":%llu,\"filters\":{\"component\":%s%s%s,%s},"
                         "\"entries\":%llu,\"dropped\":%llu,\"segments_unreadable\":%llu,\"entries_invalid\":%llu}\n",
                         common, gzp_diag_build_default() ? "true" : "false", "linux", (unsigned long long)m.first_ms,
                         (unsigned long long)m.last_ms, (unsigned long long)(m.last_ms - m.first_ms),
                         component ? "\"" : "", component ? component : "null", component ? "\"" : "", idf,
                         (unsigned long long)m.entries, (unsigned long long)gzd_dropped(),
                         (unsigned long long)st.segments_unreadable, (unsigned long long)st.entries_invalid);
        else
            n = snprintf(man, sizeof man,
                         "{\"manifest\":1,\"schema\":1,\"level\":\"redacted\",\"program\":\"0.1.0\",%s,"
                         "\"diag_default_on\":%s,\"os\":\"%s\",\"date\":\"%s\",\"duration_ms\":%llu,"
                         "\"filters\":{\"component\":%s%s%s,%s},\"entries\":%llu,\"dropped\":%llu,\"segments_unreadable\":%llu,"
                         "\"entries_invalid\":%llu}\n",
                         common, gzp_diag_build_default() ? "true" : "false", "linux", date,
                         (unsigned long long)(m.last_ms - m.first_ms), component ? "\"" : "",
                         component ? component : "null", component ? "\"" : "", idf, (unsigned long long)m.entries,
                         (unsigned long long)gzd_dropped(), (unsigned long long)st.segments_unreadable,
                         (unsigned long long)st.entries_invalid);
        gbuf_t plain;
        memset(&plain, 0, sizeof plain);
        if (n <= 0 || (size_t)n >= sizeof man || gb_add(&plain, man, (size_t)n) ||
            gb_add(&plain, m.body.p, m.body.n))
            rc = plain.over ? GZPD_EXPORT_TOO_LARGE : GZPD_EXPORT_FAILED;
        else
            rc = gzip_stored(plain.p, plain.n, &file);
        if (plain.p)
            gz_sc_sfree(plain.p);
        if (rc == GZPD_EXPORT_OK) {
            export_t *x = &X[0];
            memset(x, 0, sizeof *x);
            x->used = 1;
            x->full = full;
            x->data = file.p;
            x->len = file.n;
            x->cap = file.cap;
            x->entries = m.entries;
            x->made_mono = now_mono;
            uint8_t rid[8];
            gz_sc_random(rid, sizeof rid);
            snprintf(x->id, sizeof x->id, "exp_%02x%02x%02x%02x%02x%02x%02x%02x", rid[0], rid[1], rid[2], rid[3],
                     rid[4], rid[5], rid[6], rid[7]);
            snprintf(x->name, sizeof x->name, "gazpacho-diagnostics-%s-%s.jsonl.gz", stamp,
                     full ? "full" : "redacted");
            memcpy(id_out, x->id, sizeof x->id);
            file.p = NULL;
        }
    }
    if (file.p)
        gz_sc_sfree(file.p);
    if (m.body.p)
        gz_sc_sfree(m.body.p);
    return rc;
}

static export_t *find(const char *id, uint64_t now_mono)
{
    expire(now_mono);
    for (int i = 0; i < SLOTS; i++)
        if (X[i].used && id && strcmp(X[i].id, id) == 0)
            return &X[i];
    return NULL;
}

int gzpd_export_info(const char *id, uint64_t now_mono, int *full, uint64_t *entries, uint64_t *bytes)
{
    export_t *x = find(id, now_mono);
    if (!x)
        return -1;
    *full = x->full;
    *entries = x->entries;
    *bytes = x->len;
    return 0;
}

int gzpd_export_take(const char *id, uint64_t now_mono,
                     void (*emit)(void *ctx, const uint8_t *data, size_t len, const char *name), void *ctx)
{
    export_t *x = find(id, now_mono);
    if (!x)
        return -1;
    emit(ctx, x->data, x->len, x->name);
    wipe(x); /* downloaded once (12.4) */
    return 0;
}

/* ---- the chain lookup ----------------------------------------------------------- */
typedef struct {
    uint64_t corr;
    int want_run;
    uint8_t run[16];
    size_t max;
    gzd_entry_t *got;
    size_t n;
    int truncated;
} chain_t;

static int chain_cb(void *ctx, const gzd_entry_t *e)
{
    chain_t *c = ctx;
    if (e->corr != c->corr)
        return 0;
    if (c->want_run) {
        if (memcmp(e->run, c->run, 16) != 0)
            return 0;
    } else if (c->n && memcmp(e->run, c->got[0].run, 16) != 0) {
        /* a newer run with the same corr: it replaces the older one */
        c->n = 0;
        c->truncated = 0;
    }
    if (c->n == c->max) {
        c->truncated = 1;
        return 0;
    }
    c->got[c->n++] = *e;
    return 0;
}

static int unhex(const char *h, uint8_t *out, size_t n)
{
    if (!h || strlen(h) != 2 * n)
        return -1;
    for (size_t i = 0; i < n; i++) {
        unsigned v;
        if (sscanf(h + 2 * i, "%2x", &v) != 1)
            return -1;
        out[i] = (uint8_t)v;
    }
    return 0;
}

int gzpd_read_chain(const gz_sc_vault_t *v, uint64_t corr, const char *run, int full, size_t max, char ***lines,
                    size_t *n, int *truncated, char run_out[33])
{
    const char *dir = gzpd_data_dir();
    chain_t c;
    memset(&c, 0, sizeof c);
    *lines = NULL;
    *n = 0;
    *truncated = 0;
    run_out[0] = 0;
    if (!v || !dir || !max)
        return -1;
    if (run) {
        if (unhex(run, c.run, 16))
            return -2;
        c.want_run = 1;
    }
    c.corr = corr;
    c.max = max;
    c.got = calloc(max, sizeof *c.got);
    uint8_t *dsk = gz_sc_salloc(32), dpk[32], chain[32], vault_id[16];
    int rc = -1;
    gzd_read_stats_t st;
    if (c.got && dsk && gz_sc_diag_keypair(v, dsk, dpk) == GZ_SC_OK) {
        gz_sc_vault_ids(v, chain, vault_id);
        rc = gzd_read(dir, chain, vault_id, dsk, chain_cb, &c, &st);
    }
    gz_sc_sfree(dsk);
    if (rc != 0) {
        free(c.got);
        return -1;
    }
    gzd_redact_t r, *rp = NULL;
    if (!full) {
        memset(&r, 0, sizeof r);
        gz_sc_random(r.key, sizeof r.key);
        GZP_SECRET("export_key", r.key, sizeof r.key);
        if (c.n) {
            r.have_time = 1;
            r.first_t_ms = c.got[0].t_ms;
            for (size_t i = 0; i < c.n; i++)
                first_height(&r, &c.got[i]);
        }
        rp = &r;
    }
    char **ls = calloc(c.n ? c.n : 1, sizeof *ls);
    char *buf = malloc(GZD_ENTRY_MAX * 4 + 1);
    size_t out = 0;
    for (size_t i = 0; ls && buf && i < c.n; i++) {
        size_t len = gzd_format(&c.got[i], rp, buf, GZD_ENTRY_MAX * 4);
        if (!len || !(ls[out] = malloc(len + 1)))
            continue;
        memcpy(ls[out], buf, len);
        ls[out][len] = 0;
        out++;
    }
    if (rp)
        OPENSSL_cleanse(r.key, sizeof r.key);
    if (c.n)
        for (int i = 0; i < 16; i++)
            snprintf(run_out + 2 * i, 3, "%02x", c.got[0].run[i]);
    free(buf);
    free(c.got);
    if (!ls)
        return -1;
    *lines = ls;
    *n = out;
    *truncated = c.truncated;
    return 0;
}

/* The member's penalty file and the locked watcher's log on disk
 * (pfile.h; spec/storage-encryption.md 8.7.3 to 8.7.6; SL2-D1). Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers. */
#define _POSIX_C_SOURCE 200809L
#include "pfile.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "gz_storage_crypto.h"
#include "gz_storage_files.h"
#include "gazpacho/autospend.h"

#define HDR_LEN 57u
#define MARK_LEN (GZ_SC_FRAME_OVERHEAD + 8u)
#define REC_PAYLOAD_V1 24u   /* penalty_file_id, penalty_count */
#define REC_PAYLOAD 32u      /* and bundle_counter_seen (8.7.4 rule 7; rev207b M-3) */

static const char PF_MAGIC[8] = {'G', 'Z', 'P', 'E', 'N', 'A', 'L', 'T'};
static const char LOG_MAGIC[8] = {'G', 'Z', 'W', 'A', 'T', 'L', 'O', 'G'};

static void put64(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (56 - 8 * i));
}
static uint64_t get64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v = v << 8 | p[i];
    return v;
}

const char *gzp_pfile_state_name(gzp_pf_state_t s)
{
    switch (s) {
    case GZP_PF_OFF: return "off";
    case GZP_PF_OK: return "ok";
    case GZP_PF_SHORT: return "short";
    case GZP_PF_KEY_UNAVAILABLE: return "key_unavailable";
    }
    return "?";
}

/* ---- files ---------------------------------------------------------------- */

static int join(char out[4096], const char *dir, const char *name)
{
    int n = snprintf(out, 4096, "%s/%s", dir, name);
    return n > 0 && n < 4096 ? 0 : -1;
}

/* The whole file, or NULL (*len 0) when it does not exist; -1 in *err on
 * any other failure. */
static uint8_t *slurp(const char *path, size_t *len, int *err)
{
    struct stat st;
    uint8_t *b;
    size_t got = 0;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    *len = 0;
    *err = 0;
    if (fd < 0) {
        if (errno != ENOENT) *err = -1;
        return NULL;
    }
    if (fstat(fd, &st) != 0 || st.st_size < 0 || st.st_size > (off_t)(256u << 20)) {
        close(fd);
        *err = -1;
        return NULL;
    }
    b = malloc((size_t)st.st_size + 1);
    if (!b) abort();
    while (got < (size_t)st.st_size) {
        ssize_t r = read(fd, b + got, (size_t)st.st_size - got);
        if (r <= 0) {
            if (r < 0 && errno == EINTR) continue;
            break;
        }
        got += (size_t)r;
    }
    close(fd);
    if (got < (size_t)st.st_size) {     /* a read that stopped short is an error, never a shorter file */
        free(b);
        *err = -1;
        return NULL;
    }
    *len = got;
    return b;
}

static int sync_dir_of(const char *path)
{
    char d[4096];
    char *slash;
    int fd, r;
    snprintf(d, sizeof d, "%s", path);
    slash = strrchr(d, '/');
    if (!slash) return -1;
    *slash = 0;
    fd = open(d[0] ? d : "/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return -1;
    r = fsync(fd);
    close(fd);
    return r;
}

static int write_all(int fd, const uint8_t *b, size_t n)
{
    while (n) {
        ssize_t w = write(fd, b, n);
        if (w < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        b += w;
        n -= (size_t)w;
    }
    return 0;
}

/* Written under a temporary name, synced, renamed over `path`, the folder
 * synced: the old contents or the new, never a mix. */
static int replace_file(const char *path, const uint8_t *b, size_t n)
{
    char tmp[4096];
    int fd;
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) return -1;
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    if (write_all(fd, b, n) != 0 || fsync(fd) != 0) {
        close(fd);
        unlink(tmp);
        return -1;
    }
    close(fd);
    if (rename(tmp, path) != 0) {
        unlink(tmp);
        return -1;
    }
    return sync_dir_of(path);
}

/* Appends at `at` (the file is cut there first: a torn tail goes), syncs. */
static int append_at(const char *path, uint64_t at, const uint8_t *b, size_t n)
{
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    if (ftruncate(fd, (off_t)at) != 0 || lseek(fd, (off_t)at, SEEK_SET) != (off_t)at || write_all(fd, b, n) != 0 ||
        fsync(fd) != 0) {
        close(fd);
        return -1;
    }
    close(fd);
    return 0;
}

/* ---- the key store (the test build's stand-in) --------------------------- */

static int kb_load(gzp_pfile_t *pf, int create)
{
    char p[4096];
    size_t len;
    int err;
    uint8_t *b;
    if (join(p, pf->store_dir, "kb") != 0) return -1;
    b = slurp(p, &len, &err);
    if (err) return -1;
    pf->kb = gz_sc_salloc(32);
    if (!pf->kb) return -1;
    if (b && len == 32) {
        memcpy(pf->kb, b, 32);
        memset(b, 0, len);
        free(b);
        return 1;
    }
    if (b) {
        memset(b, 0, len);
        free(b);
    }
    if (!create) return 0;
    if (gz_sc_random(pf->kb, 32) != GZ_SC_OK || replace_file(p, pf->kb, 32) != 0) return -1;
    return 1;
}

static int record_key(const gzp_pfile_t *pf, gz_sc_framekey_t **k)
{
    static const uint8_t zero[16];
    return gz_sc_framekey_derive(pf->kb, 32, "gazpacho store record", pf->chain, zero, k) == GZ_SC_OK ? 0 : -1;
}

/* The store record: 0 read, 1 none (or not opening), -1 an I/O error. */
static int record_read(gzp_pfile_t *pf)
{
    char p[4096];
    uint8_t *b, pl[REC_PAYLOAD];
    size_t len;
    int err, r = 1;
    gz_sc_framekey_t *k = NULL;
    gz_sc_frame_t f;
    if (join(p, pf->store_dir, "record") != 0) return -1;
    b = slurp(p, &len, &err);
    if (err) return -1;
    if (b && record_key(pf, &k) == 0 && gz_sc_frame_open(k, b, len, 0, &f, pl, sizeof pl) == GZ_SC_OK &&
        f.kind == 2 && (f.payload_len == REC_PAYLOAD || f.payload_len == REC_PAYLOAD_V1) && f.entry_len == len) {
        memcpy(pf->rec_file_id, pl, 16);
        pf->rec_count = get64(pl + 16);
        pf->rec_bundle_seen = f.payload_len == REC_PAYLOAD ? get64(pl + 24) : 0;   /* a record before M-3: none seen */
        pf->rec_ok = 1;
        r = 0;
    }
    gz_sc_framekey_free(k);
    free(b);
    return r;
}

static int record_write(gzp_pfile_t *pf, const uint8_t file_id[16], uint64_t count)
{
    char p[4096];
    uint8_t pl[REC_PAYLOAD], out[GZ_SC_FRAME_OVERHEAD + REC_PAYLOAD];
    size_t n;
    int r = -1;
    gz_sc_framekey_t *k = NULL;
    memcpy(pl, file_id, 16);
    put64(pl + 16, count);
    put64(pl + 24, pf->rec_bundle_seen);
    if (join(p, pf->store_dir, "record") == 0 && record_key(pf, &k) == 0 &&
        gz_sc_frame_seal(k, 0, 2, 0, 1, pl, sizeof pl, out, sizeof out, &n) == GZ_SC_OK &&
        replace_file(p, out, n) == 0) {
        memcpy(pf->rec_file_id, file_id, 16);
        pf->rec_count = count;
        pf->rec_ok = 1;
        r = 0;
    }
    gz_sc_framekey_free(k);
    return r;
}

/* ---- the framed files ------------------------------------------------------ */

static int key_for(const gzp_pfile_t *pf, const char *label, const uint8_t id[16], gz_sc_framekey_t **k)
{
    return gz_sc_framekey_derive(pf->kb, 32, label, pf->chain, id, k) == GZ_SC_OK ? 0 : -1;
}

/* A 97-byte header (8.7.6, vector E13p) for a file of `magic` and `format`:
 * the 57 clear bytes and seal(K, empty, ad = them). */
static int header(const char magic[8], uint8_t format, const uint8_t chain[32], const uint8_t id[16],
                  const gz_sc_framekey_t *k, uint8_t out[GZ_SC_WATCH_HDR_LEN])
{
    memcpy(out, magic, 8);
    out[8] = format;
    memcpy(out + 9, chain, 32);
    memcpy(out + 41, id, 16);
    return gz_sc_watch_header_seal(k, out, out + HDR_LEN) == GZ_SC_OK ? 0 : -1;
}

/* Walks a framed file: calls fn for each kind-2 entry (sequence 1, 2, ...
 * with no gap), each followed by its sync mark. *end: the offset after the
 * last whole entry and mark. Returns the entries, or -1 when the header does
 * not open under this key. */
static long long walk(const uint8_t *b, size_t len, const char magic[8], uint8_t format, const uint8_t chain[32],
                      const gz_sc_framekey_t *k, uint64_t *end,
                      int (*fn)(void *ctx, const uint8_t *pl, size_t n), void *ctx)
{
    static uint8_t pl[GZ_CHPF_MAX_ENTRY];
    gz_sc_frame_t f;
    uint64_t at = GZ_SC_WATCH_HDR_LEN, seq = 0;
    if (len < GZ_SC_WATCH_HDR_LEN || memcmp(b, magic, 8) != 0 || b[8] != format || memcmp(b + 9, chain, 32) != 0)
        return -1;
    if (!gz_sc_watch_header_ok(k, b)) return -1;
    *end = at;
    for (;;) {
        uint64_t e_at = at;
        if (at >= len || gz_sc_frame_open(k, b + at, len - at, at, &f, pl, sizeof pl) != GZ_SC_OK || f.kind != 2 ||
            f.incarnation != 0 || f.sequence != seq + 1)
            break;
        at += f.entry_len;
        {
            gz_sc_frame_t m;
            if (at >= len || gz_sc_frame_open(k, b + at, len - at, at, &m, NULL, 0) != GZ_SC_OK || m.kind != 3) break;
            at += m.entry_len;
        }
        if (fn && fn(ctx, pl, f.payload_len) != 0) {
            at = e_at;
            break;
        }
        seq++;
        *end = at;
    }
    return (long long)seq;
}

typedef struct {
    void (*fn)(void *ctx, const gz_chpf_entry_t *e);
    void *ctx;
    gz_chpf_entry_t e;
    const uint8_t *want_txid;
    uint32_t want_vout;
    uint64_t want_n;
    int found;
} each_t;

static int each_entry(void *ctx, const uint8_t *pl, size_t n)
{
    each_t *x = ctx;
    if (gz_chpf_decode(pl, n, &x->e) != GZ_CHPF_OK) return -1;   /* a torn or foreign entry: the tail stops here */
    if (x->want_txid && memcmp(x->e.funding_txid, x->want_txid, 32) == 0 && x->e.funding_vout == x->want_vout &&
        x->e.n == x->want_n)
        x->found = 1;
    if (x->fn) x->fn(x->ctx, &x->e);
    return 0;
}

static each_t EACH;   /* large; one walk at a time, on the loop's thread */

static long long walk_pf(gzp_pfile_t *pf, uint64_t *end)
{
    uint8_t *b;
    size_t len;
    int err;
    long long r;
    b = slurp(pf->path, &len, &err);
    if (!b) return err ? -2 : -1;
    r = walk(b, len, PF_MAGIC, 2, pf->chain, pf->kwp, end, each_entry, &EACH);
    free(b);
    return r;
}

static int new_file(gzp_pfile_t *pf, const char *path)
{
    uint8_t h[GZ_SC_WATCH_HDR_LEN];
    gz_sc_framekey_free(pf->kwp);
    pf->kwp = NULL;
    if (gz_sc_random(pf->file_id, 16) != GZ_SC_OK || key_for(pf, "watch penalties", pf->file_id, &pf->kwp) != 0 ||
        header(PF_MAGIC, 2, pf->chain, pf->file_id, pf->kwp, h) != 0 || replace_file(path, h, sizeof h) != 0)
        return -1;
    pf->count = 0;
    pf->end = sizeof h;
    return 0;
}

int gzp_pfile_open(gzp_pfile_t *pf, const char *data_dir, const char *store_dir, const uint8_t chain[32], int create)
{
    uint8_t *b;
    size_t len;
    int err, r;
    long long n;
    memset(pf, 0, sizeof *pf);
    memcpy(pf->chain, chain, 32);
    if (join(pf->path, data_dir, "watch.gzp") != 0 || join(pf->log_path, data_dir, "watch.gzl") != 0 ||
        join(pf->bundle_path, data_dir, "watch.gzw") != 0)
        return -1;
    if (!store_dir || !store_dir[0]) {
        pf->state = GZP_PF_OFF;
        return 0;
    }
    snprintf(pf->store_dir, sizeof pf->store_dir, "%s", store_dir);
    if ((r = kb_load(pf, create)) < 0) return -1;
    if (r == 0) {
        pf->state = GZP_PF_KEY_UNAVAILABLE;
        return 0;
    }
    if ((r = record_read(pf)) < 0) return -1;
    /* the file's own id, from its clear header */
    b = slurp(pf->path, &len, &err);
    if (err) return -1;
    pf->state = GZP_PF_SHORT;
    if (b && len >= HDR_LEN) {
        memcpy(pf->file_id, b + 41, 16);
        if (key_for(pf, "watch penalties", pf->file_id, &pf->kwp) != 0) {
            free(b);
            return -1;
        }
        memset(&EACH, 0, sizeof EACH);
        n = walk(b, len, PF_MAGIC, 2, pf->chain, pf->kwp, &pf->end, each_entry, &EACH);
        if (n >= 0) {
            pf->count = (uint64_t)n;
            /* rule 7: the store record's file and count, or more (a crash
             * after the sync and before the store write) */
            if (r == 0 && memcmp(pf->rec_file_id, pf->file_id, 16) == 0 && pf->count >= pf->rec_count)
                pf->state = GZP_PF_OK;
        } else {
            pf->count = 0;
            pf->end = 0;
        }
    }
    free(b);
    {
        char nb[4200];
        struct stat st;
        if (snprintf(nb, sizeof nb, "%s.newer", pf->path) < (int)sizeof nb && stat(nb, &st) == 0) pf->newer_kept = 1;
        if (snprintf(nb, sizeof nb, "%s.newer", pf->bundle_path) < (int)sizeof nb && stat(nb, &st) == 0) pf->newer_kept = 1;
    }
    if (!create) return 0;
    /* The unlocked node: a file it cannot use is started again (the journal
     * rebuilds it, gzp_pfile_rewrite); a missing record is written. */
    if (pf->state != GZP_PF_OK && (!pf->kwp || pf->end == 0)) {
        if (new_file(pf, pf->path) != 0 || record_write(pf, pf->file_id, 0) != 0) return -1;
        pf->state = GZP_PF_SHORT;   /* until the journal's entries are in (the caller rewrites) */
    }
    if (pf->state == GZP_PF_OK && pf->count > pf->rec_count && record_write(pf, pf->file_id, pf->count) != 0)
        return -1;
    return 0;
}

void gzp_pfile_close(gzp_pfile_t *pf)
{
    if (pf->kb) gz_sc_sfree(pf->kb);
    gz_sc_framekey_free(pf->kwp);
    gz_sc_framekey_free(pf->kwl);
    memset(pf, 0, sizeof *pf);
}

uint64_t gzp_pfile_each(gzp_pfile_t *pf, void (*fn)(void *ctx, const gz_chpf_entry_t *e), void *ctx)
{
    uint64_t end;
    long long n;
    if (!pf->kwp) return 0;
    memset(&EACH, 0, sizeof EACH);
    EACH.fn = fn;
    EACH.ctx = ctx;
    n = walk_pf(pf, &end);
    return n > 0 ? (uint64_t)n : 0;
}

int gzp_pfile_has(gzp_pfile_t *pf, const uint8_t funding_txid[32], uint32_t funding_vout, uint64_t n)
{
    uint64_t end;
    if (!pf->kwp) return 0;
    memset(&EACH, 0, sizeof EACH);
    EACH.want_txid = funding_txid;
    EACH.want_vout = funding_vout;
    EACH.want_n = n;
    (void)walk_pf(pf, &end);
    return EACH.found;
}

static uint8_t ENC[GZ_CHPF_MAX_ENTRY], FRAME[GZ_CHPF_MAX_ENTRY + GZ_SC_FRAME_OVERHEAD + MARK_LEN];

static int append_to(gzp_pfile_t *pf, const char *path, const gz_chpf_entry_t *e)
{
    size_t len, n, m;
    uint8_t pl[8];
    GZ_AX_LABEL(PENALTY);   /* spec/safety-rule.md 3b (review a M2): AX-1 to watch.gzp; gz_chpf_encode admits it */
    if (gz_chpf_encode(e, ENC, sizeof ENC, &len) != GZ_CHPF_OK) return -1;
    if (gz_sc_frame_seal(pf->kwp, pf->end, 2, 0, pf->count + 1, ENC, len, FRAME, sizeof FRAME, &n) != GZ_SC_OK)
        return -1;
    put64(pl, pf->end + n);
    if (gz_sc_frame_seal(pf->kwp, pf->end + n, 3, 0, 0, pl, 8, FRAME + n, sizeof FRAME - n, &m) != GZ_SC_OK)
        return -1;
    if (append_at(path, pf->end, FRAME, n + m) != 0) return -1;
    pf->end += n + m;
    pf->count++;
    return 0;
}

static int REWRITING;
static char REWRITE_PATH[4100];

int gzp_pfile_append(gzp_pfile_t *pf, const gz_chpf_entry_t *e)
{
    if (pf->state == GZP_PF_OFF || pf->state == GZP_PF_KEY_UNAVAILABLE || !pf->kwp) return -1;
    if (REWRITING) return append_to(pf, REWRITE_PATH, e);
    if (append_to(pf, pf->path, e) != 0) return -1;
    /* the count only after the entry is synced (8.7.6); never lowered for
     * the same file (rule 7: a short file stays short until it holds as
     * many as the record says) */
    if (pf->state == GZP_PF_OK || memcmp(pf->rec_file_id, pf->file_id, 16) == 0) {
        uint64_t c = pf->count;
        if (memcmp(pf->rec_file_id, pf->file_id, 16) == 0 && pf->rec_count > c) c = pf->rec_count;
        return record_write(pf, pf->file_id, c);
    }
    return 0;
}

static int keep_newer(gzp_pfile_t *pf, const char *path)
{
    char nb[4200];
    struct stat st;
    uint8_t *b;
    size_t len;
    int err, r;
    if (snprintf(nb, sizeof nb, "%s.newer", path) >= (int)sizeof nb) return -1;
    pf->newer_kept = 1;
    if (stat(nb, &st) == 0) return 0;   /* the first evidence kept is never replaced */
    b = slurp(path, &len, &err);
    if (!b) return err ? -1 : 0;
    r = replace_file(nb, b, len);
    free(b);
    return r;
}

int gzp_pfile_keep_newer(gzp_pfile_t *pf) { return keep_newer(pf, pf->path); }

/* Every write of the bundle takes out what lost its place, so one copy is not enough: a second restore can leave the
 * next file as the only one that holds another factory. */
#define MAX_KEPT 99u
int gzp_bundle_keep_newer(gzp_pfile_t *pf)
{
    char nb[4200];
    size_t len, olen;
    int err, r = -1;
    uint8_t *old, *b = slurp(pf->bundle_path, &len, &err);
    if (!b) return -1;
    for (unsigned k = 1; r != 0 && k <= MAX_KEPT; k++) {
        int w = k == 1 ? snprintf(nb, sizeof nb, "%s.newer", pf->bundle_path)
                       : snprintf(nb, sizeof nb, "%s.newer.%u", pf->bundle_path, k);
        if (w < 0 || w >= (int)sizeof nb) break;
        old = slurp(nb, &olen, &err);
        if (old) {                      /* never replaced; the same bytes are kept already */
            if (olen == len && memcmp(old, b, len) == 0) r = 0;
            free(old);
        } else if (!err) {
            r = replace_file(nb, b, len);
            break;
        }
    }
    free(b);
    if (r == 0) pf->newer_kept = 1;
    return r;
}

int gzp_pfile_settle(gzp_pfile_t *pf)
{
    uint64_t want = pf->count;
    if (pf->state == GZP_PF_OFF || pf->state == GZP_PF_KEY_UNAVAILABLE || !pf->kwp) return -1;
    if (memcmp(pf->rec_file_id, pf->file_id, 16) == 0 && pf->rec_count > want) want = pf->rec_count;
    if ((memcmp(pf->rec_file_id, pf->file_id, 16) != 0 || pf->rec_count != want) &&
        record_write(pf, pf->file_id, want) != 0)
        return -1;
    pf->state = pf->count >= want ? GZP_PF_OK : GZP_PF_SHORT;
    return 0;
}

int gzp_pfile_rewrite(gzp_pfile_t *pf, int (*fill)(void *ctx, gzp_pfile_t *pf), void *ctx)
{
    int r;
    if (pf->state == GZP_PF_OFF || pf->state == GZP_PF_KEY_UNAVAILABLE) return -1;
    if (snprintf(REWRITE_PATH, sizeof REWRITE_PATH, "%s.new", pf->path) >= (int)sizeof REWRITE_PATH) return -1;
    if (new_file(pf, REWRITE_PATH) != 0) return -1;
    REWRITING = 1;
    r = fill(ctx, pf);
    REWRITING = 0;
    if (r != 0 || rename(REWRITE_PATH, pf->path) != 0 || sync_dir_of(pf->path) != 0) {
        unlink(REWRITE_PATH);
        return -1;
    }
    if (record_write(pf, pf->file_id, pf->count) != 0) return -1;
    pf->state = GZP_PF_OK;
    return 0;
}

/* ---- the watcher's log --------------------------------------------------- */

static int log_new(gzp_pfile_t *pf);

static int log_open(gzp_pfile_t *pf, int create)
{
    uint8_t *b;
    size_t len;
    int err;
    long long n;
    if (pf->kwl) return 0;
    b = slurp(pf->log_path, &len, &err);
    if (err) return -1;
    if (b && len >= HDR_LEN) {
        memcpy(pf->log_id, b + 41, 16);
        if (key_for(pf, "watch log", pf->log_id, &pf->kwl) == 0) {
            n = walk(b, len, LOG_MAGIC, 1, pf->chain, pf->kwl, &pf->log_end, NULL, NULL);
            if (n >= 0) {
                pf->log_count = (uint64_t)n;
                free(b);
                return 0;
            }
        }
        gz_sc_framekey_free(pf->kwl);
        pf->kwl = NULL;
    }
    free(b);
    if (!create) return -1;
    return log_new(pf);
}

/* A new, empty log (a new log_id), replacing any. */
static int log_new(gzp_pfile_t *pf)
{
    uint8_t h[GZ_SC_WATCH_HDR_LEN];
    gz_sc_framekey_free(pf->kwl);
    pf->kwl = NULL;
    if (gz_sc_random(pf->log_id, 16) != GZ_SC_OK || key_for(pf, "watch log", pf->log_id, &pf->kwl) != 0 ||
        header(LOG_MAGIC, 1, pf->chain, pf->log_id, pf->kwl, h) != 0 || replace_file(pf->log_path, h, sizeof h) != 0)
        return -1;
    pf->log_count = 0;
    pf->log_end = sizeof h;
    return 0;
}

int gzp_pfile_log_append(gzp_pfile_t *pf, const gz_chpf_claim_t *c)
{
    uint8_t raw[GZ_CHPF_CLAIM_LEN], out[2 * GZ_SC_FRAME_OVERHEAD + GZ_CHPF_CLAIM_LEN + 8], pl[8];
    size_t n, m;
    if (!pf->kb || log_open(pf, 1) != 0) return -1;
    gz_chpf_claim_encode(c, raw);
    if (gz_sc_frame_seal(pf->kwl, pf->log_end, 2, 0, pf->log_count + 1, raw, sizeof raw, out, sizeof out, &n) !=
        GZ_SC_OK)
        return -1;
    put64(pl, pf->log_end + n);
    if (gz_sc_frame_seal(pf->kwl, pf->log_end + n, 3, 0, 0, pl, 8, out + n, sizeof out - n, &m) != GZ_SC_OK) return -1;
    if (append_at(pf->log_path, pf->log_end, out, n + m) != 0) return -1;
    pf->log_end += n + m;
    pf->log_count++;
    return 0;
}

typedef struct {
    void (*fn)(void *ctx, const gz_chpf_claim_t *c);
    void *ctx;
} log_each_t;

static int each_claim(void *ctx, const uint8_t *pl, size_t n)
{
    log_each_t *x = ctx;
    gz_chpf_claim_t c;
    if (gz_chpf_claim_decode(pl, n, &c) != GZ_CHPF_OK) return -1;
    if (x->fn) x->fn(x->ctx, &c);
    return 0;
}

uint64_t gzp_pfile_log_each(gzp_pfile_t *pf, void (*fn)(void *ctx, const gz_chpf_claim_t *c), void *ctx)
{
    uint8_t *b;
    size_t len;
    int err;
    long long n;
    uint64_t end;
    log_each_t x;
    if (!pf->kb || log_open(pf, 0) != 0) return 0;
    b = slurp(pf->log_path, &len, &err);
    if (!b) return 0;
    x.fn = fn;
    x.ctx = ctx;
    n = walk(b, len, LOG_MAGIC, 1, pf->chain, pf->kwl, &end, each_claim, &x);
    free(b);
    return n > 0 ? (uint64_t)n : 0;
}

int gzp_pfile_log_reset(gzp_pfile_t *pf)
{
    if (!pf->kb) return -1;
    return log_new(pf);
}

/* ---- the bundle ------------------------------------------------------------ */

/* 8.7.4 rule 7: bundle_counter_seen raised to ctr (never lowered), in a
 * store record that exists (the penalty fields kept). 0, or -1. */
static int bundle_seen_raise(gzp_pfile_t *pf, uint64_t ctr)
{
    uint64_t was = pf->rec_bundle_seen;
    if (!pf->rec_ok || ctr <= was) return 0;
    pf->rec_bundle_seen = ctr;
    if (record_write(pf, pf->rec_file_id, pf->rec_count) == 0) return 0;
    pf->rec_bundle_seen = was;
    return -1;
}

/* L-3 of rev207b: a bundle that does not open, or is refused, is kept aside
 * as watch.gzw.bad before a new one replaces it (an existing copy is never
 * replaced: the first is the evidence). */
static void bundle_set_aside(gzp_pfile_t *pf)
{
    char bad[4200];
    struct stat st;
    if (snprintf(bad, sizeof bad, "%s.bad", pf->bundle_path) >= (int)sizeof bad) return;
    if (stat(pf->bundle_path, &st) != 0 || stat(bad, &st) == 0) return;
    if (rename(pf->bundle_path, bad) == 0) pf->bundle_set_aside = 1;
}

uint8_t *gzp_bundle_read(gzp_pfile_t *pf, size_t *len, const char **why)
{
    uint8_t *b, *c;
    size_t n, cl = 0;
    int err;
    uint64_t ctr = 0;
    *len = 0;
    *why = "no_bundle";
    if (!pf->kb) return NULL;
    b = slurp(pf->bundle_path, &n, &err);
    if (!b) {
        if (err) *why = "bundle_damaged";
        return NULL;
    }
    c = malloc(n + 1);
    if (!c) abort();
    if (gz_sc_bundle_open(pf->kb, pf->chain, b, n, pf->bundle_id, &ctr, c, n, &cl) != GZ_SC_OK) {
        free(b);
        free(c);
        *why = "bundle_damaged";
        return NULL;
    }
    free(b);
    /* rule 7 (rev207b M-3): an older copy than one this wallet has seen is refused, never run */
    if (ctr < pf->rec_bundle_seen) {
        free(c);
        pf->bundle_refused_counter = ctr;
        *why = "bundle_refused";
        return NULL;
    }
    /* opened: seen from now on. A store write that fails leaves it lower, which costs only the refusal of a
     * copy between the two; the bundle still runs (a locked watcher that stopped would pay nobody). */
    if (bundle_seen_raise(pf, ctr) != 0) pf->bundle_seen_failed = 1;
    pf->bundle_known = 1;
    pf->bundle_counter = ctr;
    *len = cl;
    *why = NULL;
    return c;
}

int gzp_bundle_write(gzp_pfile_t *pf, const uint8_t *contents, size_t len)
{
    uint8_t *out;
    size_t n = 0;
    int r = -1;
    if (pf->state == GZP_PF_OFF || pf->state == GZP_PF_KEY_UNAVAILABLE || !pf->kb) return -1;
    if (!pf->bundle_known) {
        /* the file's own id and counter, when one opens; else a new bundle */
        const char *why;
        size_t l;
        uint8_t *old = gzp_bundle_read(pf, &l, &why);
        free(old);
        if (!pf->bundle_known) {
            /* a new bundle; one that is there and does not open (or is refused) is kept aside (L-3), and the
             * counter goes on from the highest seen, so no older copy ever reads as newer (rule 7) */
            bundle_set_aside(pf);
            if (gz_sc_random(pf->bundle_id, 16) != GZ_SC_OK) return -1;
            pf->bundle_counter = pf->rec_bundle_seen;
            pf->bundle_known = 1;
        }
    }
    out = malloc(GZ_SC_BUNDLE_OVERHEAD + len);
    if (!out) abort();
    if (gz_sc_bundle_seal(pf->kb, pf->chain, pf->bundle_id, pf->bundle_counter + 1, contents, len, out,
                          GZ_SC_BUNDLE_OVERHEAD + len, &n) == GZ_SC_OK &&
        replace_file(pf->bundle_path, out, n) == 0) {
        pf->bundle_counter++;
        r = bundle_seen_raise(pf, pf->bundle_counter);   /* written: raised before the batch is confirmed */
    }
    free(out);
    return r;
}

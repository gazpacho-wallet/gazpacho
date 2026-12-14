/* The tower's durable store and key file (TB-P2, WTB-2, WTB-26). See twstore.h. */
#define _GNU_SOURCE
#include "twstore.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <unistd.h>
#include <secp256k1.h>
#include <sodium.h>

static int p_open(const char *p, int f, mode_t m) { return open(p, f, m); }
static ssize_t p_write(int fd, const void *b, size_t n) { return write(fd, b, n); }
static ssize_t p_read(int fd, void *b, size_t n) { return read(fd, b, n); }
static int p_fsync(int fd) { return fsync(fd); }
static int p_ftruncate(int fd, off_t l) { return ftruncate(fd, l); }
static int p_rename(const char *a, const char *b) { return rename(a, b); }
static int p_close(int fd) { return close(fd); }
static int p_unlink(const char *p) { return unlink(p); }
static off_t p_lseek(int fd, off_t o, int w) { return lseek(fd, o, w); }

const gz_tws_os GZ_TWS_POSIX = {p_open, p_write, p_read, p_fsync, p_ftruncate, p_rename, p_close, p_unlink, p_lseek};

#define HDR_MAGIC "GZTWLOG1"
#define HDR_LEN (8 + 32 + 1)
#define ENTRY_MAGIC 0x47545752u
#define MAX_BODY (64u * 1024 * 1024)

struct gz_tws {
    const gz_tws_os *os;
    char dir[4096];
    int fd;
    uint64_t size;
    uint8_t keyhash[32];
    uint8_t network;
    size_t damaged;     /* bad entries skipped at the last load, with checked entries after them */
};

static void path_of(const gz_tws *s, const char *name, char *out, size_t cap)
{
    snprintf(out, cap, "%s/%s", s->dir, name);
}

static int write_all(const gz_tws_os *os, int fd, const uint8_t *b, size_t n)
{
    while (n) {
        ssize_t w = os->write(fd, b, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        b += w;
        n -= (size_t)w;
    }
    return 0;
}

/* 1 when all n bytes were read, 0 at a clean or short end, -1 on error. */
static int read_all(const gz_tws_os *os, int fd, uint8_t *b, size_t n)
{
    size_t got = 0;
    while (got < n) {
        ssize_t r = os->read(fd, b + got, n - got);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) return -1;
        if (r == 0) return 0;
        got += (size_t)r;
    }
    return 1;
}

static int sync_dir(const gz_tws *s)
{
    int fd = s->os->open(s->dir, O_RDONLY | O_DIRECTORY, 0);
    int r;
    if (fd < 0) return -1;
    r = s->os->fsync(fd);
    s->os->close(fd);
    return r;
}

/* The hash of the key's public key, through signer/ (WT-8): the secret goes
 * in, only the public key comes out. */
static void key_hash(const uint8_t secret[32], uint8_t out[32])
{
    uint8_t pub[33];
    gz_sg_tw_key *k = gz_sg_tw_key_import(GZ_SG_TW_ROLE_TOWER, secret);
    if (!k || gz_sg_tw_key_pubkeys(k, NULL, pub)) abort();
    gz_sg_tw_key_free(k);
    gz_tw_sha256(pub, 33, out);
}

static int exists(const gz_tws *s, const char *name)
{
    char p[4200];
    int fd;
    path_of(s, name, p, sizeof p);
    fd = s->os->open(p, O_RDONLY, 0);
    if (fd < 0) return 0;
    s->os->close(fd);
    return 1;
}

static int read_key(const gz_tws *s, uint8_t secret[32])
{
    char p[4200];
    int fd, r;
    path_of(s, "tower.key", p, sizeof p);
    fd = s->os->open(p, O_RDONLY, 0);
    if (fd < 0) return -1;
    r = read_all(s->os, fd, secret, 32);
    s->os->close(fd);
    return r == 1 ? 0 : -1;
}

static void header_bytes(const gz_tws *s, uint8_t h[HDR_LEN])
{
    memcpy(h, HDR_MAGIC, 8);
    memcpy(h + 8, s->keyhash, 32);
    h[40] = s->network;
}

/* A new tower: the log (header only) is written to tower.log.new and the key
 * to tower.key (exclusive, 0600), both synced, then the log is renamed in.
 * nonnull states the contract (gz_tws_open passes its caller's buffer). It also
 * keeps gcc's -fsanitize=nonnull-attribute build from failing with a false
 * -Wnonnull at getrandom: UBSan's own "secret == NULL" report branch before
 * the validity check loops back to getrandom; no caller passes NULL. The
 * store draws and keeps the bytes, as the wallet's storage keeps its seed;
 * only signer/ ever makes a key of them (gz_sg_tw_secret_ok here, and
 * gz_sg_tw_key_import in the program, WT-8). */
static gz_tws_status __attribute__((nonnull)) create_new(gz_tws *s, uint8_t secret[32])
{
    char kp[4200], lp[4200], np[4200];
    uint8_t h[HDR_LEN];
    int kfd, lfd;
    uint8_t fresh[32];   /* drawn here, then copied out: gcc's -Wnonnull cannot see secret is never NULL */
    do {
        if (getrandom(fresh, sizeof fresh, 0) != (ssize_t)sizeof fresh) {
            explicit_bzero(fresh, sizeof fresh);
            return GZ_TWS_IO;
        }
    } while (!gz_sg_tw_secret_ok(fresh));
    memcpy(secret, fresh, 32);
    explicit_bzero(fresh, sizeof fresh);
    key_hash(secret, s->keyhash);
    path_of(s, "tower.key", kp, sizeof kp);
    path_of(s, "tower.log", lp, sizeof lp);
    path_of(s, "tower.log.new", np, sizeof np);
    header_bytes(s, h);
    lfd = s->os->open(np, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (lfd < 0) return GZ_TWS_IO;
    if (write_all(s->os, lfd, h, HDR_LEN) || s->os->fsync(lfd)) {
        s->os->close(lfd);
        return GZ_TWS_IO;
    }
    s->os->close(lfd);
    kfd = s->os->open(kp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (kfd < 0) return GZ_TWS_IO;
    if (write_all(s->os, kfd, secret, 32) || s->os->fsync(kfd)) {
        s->os->close(kfd);
        return GZ_TWS_IO;
    }
    s->os->close(kfd);
    if (s->os->rename(np, lp) || sync_dir(s)) return GZ_TWS_IO;
    return GZ_TWS_OK;
}

gz_tws_status gz_tws_open(const gz_tws_os *os, const char *dir, uint8_t network, gz_tws **out, uint8_t secret[32])
{
    gz_tws *s;
    char lp[4200];
    uint8_t h[HDR_LEN], want[32];
    gz_tws_status st = GZ_TWS_OK;
    int have_log, have_key;
    *out = NULL;
    if (sodium_init() < 0) return GZ_TWS_IO;
    s = calloc(1, sizeof *s);
    if (!s) return GZ_TWS_IO;
    s->os = os;
    s->fd = -1;
    s->network = network;
    snprintf(s->dir, sizeof s->dir, "%s", dir);
    have_log = exists(s, "tower.log");
    have_key = exists(s, "tower.key");
    if (!have_log && have_key) {
        /* finish a creation cut short between the key and the rename */
        if (exists(s, "tower.log.new") && read_key(s, secret) == 0) {
            char np[4200];
            path_of(s, "tower.log.new", np, sizeof np);
            path_of(s, "tower.log", lp, sizeof lp);
            {
                int fd = os->open(np, O_RDONLY, 0);
                int ok = fd >= 0 && read_all(os, fd, h, HDR_LEN) == 1;
                if (fd >= 0) os->close(fd);
                key_hash(secret, want);
                if (ok && memcmp(h, HDR_MAGIC, 8) == 0 && memcmp(h + 8, want, 32) == 0 && h[40] == network &&
                    os->rename(np, lp) == 0 && sync_dir(s) == 0)
                    have_log = 1;
            }
        }
        if (!have_log) {
            st = GZ_TWS_STORE_MISSING;   /* never a new store under an old key, nor the reverse */
            goto fail;
        }
    }
    if (!have_log) {
        st = create_new(s, secret);
        if (st != GZ_TWS_OK) goto fail;
    } else {
        if (!have_key) {
            st = GZ_TWS_KEY_MISSING;   /* never a new key for a store that has one (a-M4) */
            goto fail;
        }
        if (read_key(s, secret)) {
            st = GZ_TWS_IO;
            goto fail;
        }
        key_hash(secret, s->keyhash);
    }
    path_of(s, "tower.log", lp, sizeof lp);
    s->fd = os->open(lp, O_RDWR | O_CLOEXEC, 0);
    if (s->fd < 0) {
        st = GZ_TWS_IO;
        goto fail;
    }
    if (read_all(os, s->fd, h, HDR_LEN) != 1 || memcmp(h, HDR_MAGIC, 8) != 0) {
        st = GZ_TWS_BAD_HEADER;
        goto fail;
    }
    if (memcmp(h + 8, s->keyhash, 32) != 0) {
        st = GZ_TWS_KEY_MISMATCH;
        goto fail;
    }
    if (h[40] != network) {
        st = GZ_TWS_WRONG_NETWORK;
        goto fail;
    }
    s->size = HDR_LEN;
    *out = s;
    return GZ_TWS_OK;
fail:
    sodium_memzero(secret, 32);
    if (s->fd >= 0) os->close(s->fd);
    free(s);
    return st;
}

/* ---- entries */

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

/* body: kind, session, then per kind */
static size_t body_len(const gz_tw_persist_rec *r)
{
    switch (r->kind) {
    case GZ_TW_P_SESSION: return 1 + 32 + 4 + 4 + 16 + 16 + 1;
    case GZ_TW_P_STORE: return 1 + 32 + 16 + 1 + 4 + 4 + 4 + r->blob_len;
    case GZ_TW_P_EXTEND: return 1 + 32 + 16 + 4;
    case GZ_TW_P_DELETE:
    case GZ_TW_P_ARM:
    case GZ_TW_P_DISARM: return 1 + 32 + 16;
    default: return 0;
    }
}

static size_t encode(const gz_tw_persist_rec *r, uint8_t *e)
{
    size_t bl = body_len(r), o = 8;
    uint8_t h[32];
    put32(e, ENTRY_MAGIC);
    put32(e + 4, (uint32_t)bl);
    e[o++] = r->kind;
    memcpy(e + o, r->session, 32);
    o += 32;
    switch (r->kind) {
    case GZ_TW_P_SESSION:
        put32(e + o, r->state_blob_size);
        put32(e + o + 4, r->opened_height);
        memcpy(e + o + 8, r->addr, 16);
        memcpy(e + o + 24, r->prefix, 16);
        e[o + 40] = r->used ? 1 : 0;
        o += 41;
        break;
    case GZ_TW_P_STORE:
        memcpy(e + o, r->locator, 16);
        e[o + 16] = r->blob_kind;
        put32(e + o + 17, r->retain_until);
        put32(e + o + 21, r->start_height);
        put32(e + o + 25, (uint32_t)r->blob_len);
        memcpy(e + o + 29, r->blob, r->blob_len);
        o += 29 + r->blob_len;
        break;
    case GZ_TW_P_EXTEND:
        memcpy(e + o, r->locator, 16);
        put32(e + o + 16, r->retain_until);
        o += 20;
        break;
    default:
        memcpy(e + o, r->locator, 16);
        o += 16;
        break;
    }
    gz_tw_sha256(e, o, h);
    memcpy(e + o, h, 32);
    return o + 32;
}

static int decode(const uint8_t *b, size_t n, gz_tw_persist_rec *r)
{
    memset(r, 0, sizeof *r);
    if (n < 33) return -1;
    r->kind = b[0];
    memcpy(r->session, b + 1, 32);
    b += 33;
    n -= 33;
    switch (r->kind) {
    case GZ_TW_P_SESSION:
        if (n != 41 || b[40] > 1) return -1;
        r->state_blob_size = get32(b);
        r->opened_height = get32(b + 4);
        memcpy(r->addr, b + 8, 16);
        memcpy(r->prefix, b + 24, 16);
        r->used = b[40];
        return 0;
    case GZ_TW_P_STORE:
        if (n < 29) return -1;
        memcpy(r->locator, b, 16);
        r->blob_kind = b[16];
        r->retain_until = get32(b + 17);
        r->start_height = get32(b + 21);
        r->blob_len = get32(b + 25);
        if (r->blob_len != n - 29) return -1;
        r->blob = b + 29;
        return 0;
    case GZ_TW_P_EXTEND:
        if (n != 20) return -1;
        memcpy(r->locator, b, 16);
        r->retain_until = get32(b + 16);
        return 0;
    case GZ_TW_P_DELETE:
    case GZ_TW_P_ARM:
    case GZ_TW_P_DISARM:
        if (n != 16) return -1;
        memcpy(r->locator, b, 16);
        return 0;
    default:
        return -1;
    }
}

static int append(gz_tws *s, int fd, const gz_tw_persist_rec *r, uint64_t *size)
{
    size_t bl = body_len(r), n;
    uint8_t *e;
    if (!bl || bl > MAX_BODY) return -1;
    e = malloc(8 + bl + 32);
    if (!e) return -1;
    n = encode(r, e);
    if (write_all(s->os, fd, e, n)) {
        free(e);
        return -1;
    }
    free(e);
    *size += n;
    return 0;
}

int gz_tws_persist(void *store, const gz_tw_persist_rec *rec)
{
    gz_tws *s = store;
    uint64_t before = s->size;
    if (s->fd < 0) return -1;
    if (append(s, s->fd, rec, &s->size) || s->os->fsync(s->fd)) {
        /* a failed write leaves the store refusing until restart: what is on
         * disk past `before` is not trusted, and the next start cuts it if torn */
        s->size = before;
        s->os->close(s->fd);
        s->fd = -1;
        return -1;
    }
    return 0;
}

/* The entry at pos: 1 when its magic, length and hash check out (*buf gets
 * the whole entry, malloc'd, *n its length), 0 when not, -1 on an error. */
static int entry_at(gz_tws *s, uint64_t pos, uint8_t **buf, size_t *n)
{
    uint8_t hd[8], h[32], *b;
    uint32_t bl;
    int r;
    *buf = NULL;
    if (s->os->lseek(s->fd, (off_t)pos, SEEK_SET) != (off_t)pos) return -1;
    r = read_all(s->os, s->fd, hd, 8);
    if (r <= 0) return r;
    if (get32(hd) != ENTRY_MAGIC) return 0;
    bl = get32(hd + 4);
    if (bl == 0 || bl > MAX_BODY) return 0;
    b = malloc(8 + (size_t)bl + 32);
    if (!b) return -1;
    memcpy(b, hd, 8);
    r = read_all(s->os, s->fd, b + 8, (size_t)bl + 32);
    if (r <= 0) {
        free(b);
        return r;
    }
    gz_tw_sha256(b, 8 + (size_t)bl, h);
    if (memcmp(h, b + 8 + bl, 32) != 0) {
        free(b);
        return 0;
    }
    *buf = b;
    *n = 8 + (size_t)bl + 32;
    return 1;
}

/* The first position after `from` holding a whole, checked entry: 1 and *at,
 * 0 when there is none, -1 on an error. */
static int next_entry(gz_tws *s, uint64_t from, uint64_t end, uint64_t *at)
{
    static const uint8_t magic[4] = {0x47, 0x54, 0x57, 0x52};
    enum { CHUNK = 1 << 20 };
    uint8_t *c = malloc(CHUNK + 3);
    uint64_t pos = from + 1;
    if (!c) return -1;
    while (pos + 8 <= end) {
        size_t want = (size_t)(end - pos < CHUNK + 3 ? end - pos : CHUNK + 3), i;
        if (s->os->lseek(s->fd, (off_t)pos, SEEK_SET) != (off_t)pos || read_all(s->os, s->fd, c, want) != 1) {
            free(c);
            return -1;
        }
        for (i = 0; i + 4 <= want; i++) {
            uint8_t *b;
            size_t n;
            int r;
            if (memcmp(c + i, magic, 4) != 0) continue;
            r = entry_at(s, pos + i, &b, &n);
            free(b);
            if (r < 0) {
                free(c);
                return -1;
            }
            if (r == 1) {
                *at = pos + i;
                free(c);
                return 1;
            }
        }
        if (want < CHUNK + 3) break;
        pos += CHUNK;
    }
    free(c);
    return 0;
}

gz_tws_status gz_tws_load(gz_tws *s, gz_tw_engine *e, size_t *entries)
{
    uint64_t pos = HDR_LEN, end;
    size_t n = 0;
    off_t fend = s->os->lseek(s->fd, 0, SEEK_END);
    if (fend < (off_t)HDR_LEN) return GZ_TWS_IO;
    end = (uint64_t)fend;
    s->damaged = 0;
    for (;;) {
        uint8_t *buf;
        size_t len;
        gz_tw_persist_rec rec;
        int r = entry_at(s, pos, &buf, &len);
        if (r < 0) return GZ_TWS_IO;
        if (r == 1 && decode(buf + 8, len - 40, &rec) != 0) {
            free(buf);
            r = 0;
        }
        if (r == 0) {
            /* a bad entry: a torn tail when nothing checked follows it, which
             * is cut; damage when an entry follows, which is skipped and
             * counted, and nothing after it is lost (review rev2nd184 M2) */
            uint64_t at;
            int f = next_entry(s, pos, end, &at);
            if (f < 0) return GZ_TWS_IO;
            if (f == 0) break;
            s->damaged++;
            pos = at;
            continue;
        }
        gz_tw_engine_replay(e, &rec);
        free(buf);
        pos += len;
        n++;
    }
    /* cut a torn tail so the next entry starts on a boundary; only bytes
     * after the last checked entry are ever cut */
    if (pos < end && (s->os->ftruncate(s->fd, (off_t)pos) || s->os->fsync(s->fd))) return GZ_TWS_IO;
    if (s->os->lseek(s->fd, (off_t)pos, SEEK_SET) != (off_t)pos) return GZ_TWS_IO;
    s->size = pos;
    if (entries) *entries = n;
    return GZ_TWS_OK;
}

size_t gz_tws_damaged(const gz_tws *s)
{
    return s->damaged;
}

typedef struct compact_ctx {
    gz_tws *s;
    int fd;
    uint64_t size;
} compact_ctx;

static int compact_one(void *c, const gz_tw_persist_rec *r)
{
    compact_ctx *cc = c;
    return append(cc->s, cc->fd, r, &cc->size);
}

gz_tws_status gz_tws_compact(gz_tws *s, const gz_tw_engine *e)
{
    char lp[4200], np[4200];
    uint8_t h[HDR_LEN];
    compact_ctx cc;
    path_of(s, "tower.log", lp, sizeof lp);
    path_of(s, "tower.log.compact", np, sizeof np);
    header_bytes(s, h);
    cc.s = s;
    cc.size = HDR_LEN;
    cc.fd = s->os->open(np, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (cc.fd < 0) return GZ_TWS_IO;
    if (write_all(s->os, cc.fd, h, HDR_LEN) || gz_tw_engine_export(e, compact_one, &cc) || s->os->fsync(cc.fd)) {
        s->os->close(cc.fd);
        s->os->unlink(np);
        return GZ_TWS_IO;
    }
    if (s->os->rename(np, lp) || sync_dir(s)) {
        s->os->close(cc.fd);
        return GZ_TWS_IO;
    }
    s->os->close(cc.fd);
    if (s->fd >= 0) s->os->close(s->fd);
    s->fd = s->os->open(lp, O_RDWR | O_CLOEXEC, 0);
    if (s->fd < 0 || s->os->lseek(s->fd, 0, SEEK_END) != (off_t)cc.size) return GZ_TWS_IO;
    s->size = cc.size;
    return GZ_TWS_OK;
}

uint64_t gz_tws_size(const gz_tws *s)
{
    return s->size;
}

void gz_tws_close(gz_tws *s)
{
    if (!s) return;
    if (s->fd >= 0) s->os->close(s->fd);
    free(s);
}

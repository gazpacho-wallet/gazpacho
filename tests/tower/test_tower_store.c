/* The tower's durable store (TB-P2) and key file rule (TB-P3, WTB-26):
 * a crash at every write and sync of a workload; after restart every
 * acknowledged blob is returned byte for byte, and nothing is held that was
 * neither acknowledged nor in flight. Compaction keeps exactly the live
 * blobs. The key is created only with the store, and a start with one
 * without the other is refused. */
#define _GNU_SOURCE
#include "tw_test.h"

#include <errno.h>
#include <fcntl.h>
#include <secp256k1.h>
#include <sodium.h>
#include <sys/stat.h>
#include <unistd.h>

#include "twstore.h"

static secp256k1_context *ctx;

/* ---- an OS table that crashes at the n-th write or sync */
static long crash_at = -1, ops;
static int crashed;
static off_t synced_size = -1;   /* the log's size at its last successful sync */

static ssize_t c_write(int fd, const void *b, size_t n)
{
    if (crashed) {
        errno = EIO;
        return -1;
    }
    if (++ops == crash_at) {
        crashed = 1;
        if (n > 1 && write(fd, b, n / 2) < 0) crashed = 1;   /* a torn write */
        errno = EIO;
        return -1;
    }
    return write(fd, b, n);
}

static int c_fsync(int fd)
{
    if (crashed) {
        errno = EIO;
        return -1;
    }
    if (++ops == crash_at) {
        crashed = 1;
        errno = EIO;
        return -1;
    }
    if (fsync(fd) != 0) return -1;
    {
        struct stat st;
        if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode)) synced_size = st.st_size;
    }
    return 0;
}

static gz_tws_os crash_os;

static gz_tw_terms terms(void)
{
    gz_tw_terms t;
    memset(&t, 0, sizeof t);
    t.network = 3;
    t.max_blob = 131072;
    t.max_blobs_per_session = 1000;
    t.max_retention = 10000;
    t.storage_budget = 1ull << 30;
    t.max_sessions_per_addr = 1000;
    t.max_sessions_per_prefix = 1000;
    t.empty_session_expiry = 144;
    return t;
}

typedef struct held {
    uint8_t loc[16];
    uint8_t blob[2048 + 16];
    size_t len;
    uint32_t retain;
    int acked, deleted;
} held;

static uint8_t msk[32], mpk[32];

static void fresh_dir(char *dir)
{
    strcpy(dir, "/tmp/gz-tower-store-XXXXXX");
    if (!mkdtemp(dir)) abort();
}

static void rm_dir(const char *dir)
{
    char p[4200];
    const char *names[] = {"tower.log", "tower.key", "tower.log.new", "tower.log.compact"};
    size_t i;
    for (i = 0; i < 4; i++) {
        snprintf(p, sizeof p, "%s/%s", dir, names[i]);
        unlink(p);
    }
    rmdir(dir);
}

/* The workload: open a session, store 8 blobs (state and backup), extend
 * one, delete one, store a resend. Returns when done or when a request
 * fails for storage. */
static int workload(gz_tw_engine *e, held *h, int *inflight)
{
    uint8_t sig[64], a[16] = {0}, hh[32];
    int i, r;
    *inflight = -1;
    {
        uint8_t tk[33];
        gz_tw_engine_tower_key(e, tk);
        tws_session(msk, tk, mpk, 2048, sig);
    }
    r = gz_tw_session_open(e, mpk, 2048, sig, a, a);
    if (r != GZ_TW_OK) return r;
    for (i = 0; i < 8; i++) {
        uint8_t kind = (uint8_t)(i % 2 ? 2 : 1);
        gz_tw_ack ack;
        *inflight = i;
        gz_tw_sha256(h[i].blob, h[i].len, hh);
        tws_store(msk, h[i].loc, kind, h[i].retain, hh, sig);
        r = gz_tw_store(e, mpk, kind, h[i].loc, h[i].retain, h[i].blob, h[i].len, sig, &ack);
        if (r != GZ_TW_OK) return r;
        h[i].acked = 1;
    }
    *inflight = -1;
    {
        uint8_t tk[33];
        gz_tw_ack ack;
        gz_tw_engine_tower_key(e, tk);
        tws_extend(msk, tk, mpk, h[2].loc, 900, sig);
        *inflight = 100 + 2;
        r = gz_tw_extend(e, mpk, h[2].loc, 900, sig, &ack);
        if (r != GZ_TW_OK) return r;
        h[2].retain = 900;
        tws_delete(msk, tk, mpk, h[5].loc, sig);
        *inflight = 200 + 5;
        r = gz_tw_delete(e, mpk, h[5].loc, sig);
        if (r != GZ_TW_OK) return r;
        h[5].deleted = 1;
    }
    *inflight = -1;
    return GZ_TW_OK;
}

static void make_blobs(held *h)
{
    int i;
    for (i = 0; i < 8; i++) {
        memset(&h[i], 0, sizeof h[i]);
        memset(h[i].loc, 0x30 + i, 16);
        h[i].len = i % 2 ? 300 + (size_t)i : 2048 + 16;
        randombytes_buf(h[i].blob, h[i].len);
        h[i].retain = 500 + (uint32_t)i;
    }
}

static int returned(gz_tw_engine *e, const held *x)
{
    uint8_t tk[33], chal[32], sig[64], ans[32], tsig[64], pre[32 + sizeof x->blob], want[32];
    gz_tw_engine_tower_key(e, tk);
    randombytes_buf(chal, 32);
    tws_query(msk, tk, mpk, chal, x->loc, sig);
    if (gz_tw_check_blob(e, mpk, x->loc, chal, sig, ans, tsig) != GZ_TW_OK) return 0;
    memcpy(pre, chal, 32);
    memcpy(pre + 32, x->blob, x->len);
    gz_tw_sha256(pre, 32 + x->len, want);
    return memcmp(ans, want, 32) == 0;
}

static void test_crashes(void)
{
    long n;
    int finished = 0;
    gz_tw_terms t = terms();
    for (n = 1; !finished && n < 200; n++) {
        char dir[64];
        uint8_t sk[32], sk2[32];
        gz_tws *s;
        gz_tw_engine *e;
        held h[8];
        int inflight, r, i;
        size_t entries;
        fresh_dir(dir);
        make_blobs(h);
        CHECK_EQ(gz_tws_open(&GZ_TWS_POSIX, dir, 3, &s, sk), GZ_TWS_OK);
        gz_tws_close(s);
        /* the workload with a crash at write or sync number n */
        crashed = 0;
        ops = 0;
        crash_at = -1;
        synced_size = -1;
        CHECK_EQ(gz_tws_open(&crash_os, dir, 3, &s, sk2), GZ_TWS_OK);
        CHECK(memcmp(sk, sk2, 32) == 0);
        e = tws_engine_new(sk, &t, gz_tws_persist, s);
        gz_tw_engine_set_tip(e, 100, NULL);
        CHECK_EQ(gz_tws_load(s, e, &entries), GZ_TWS_OK);
        {
            /* what is on disk before the workload was synced when the store was made */
            char lp[128];
            struct stat lst;
            snprintf(lp, sizeof lp, "%s/tower.log", dir);
            CHECK(stat(lp, &lst) == 0);
            synced_size = lst.st_size;
        }
        ops = 0;
        crash_at = n;
        r = workload(e, h, &inflight);
        if (r == GZ_TW_OK) finished = 1;
        else CHECK_EQ(r, GZ_TW_R_STORAGE);
        /* after a refused write nothing more is acknowledged until restart */
        if (!finished) {
            uint8_t sig[64], hh[32];
            gz_tw_ack ack;
            crashed = 0;
            crash_at = -1;
            gz_tw_sha256(h[7].blob, h[7].len, hh);
            tws_store(msk, (const uint8_t *)"after-the-crash!", 2, 600, hh, sig);
            r = gz_tw_store(e, mpk, 2, (const uint8_t *)"after-the-crash!", 600, h[7].blob, h[7].len, sig, &ack);
            CHECK(r == GZ_TW_R_STORAGE || r == GZ_TW_R_UNKNOWN_SESSION);
        }
        tws_engine_free(e);
        gz_tws_close(s);
        /* a power cut: whatever was written after the last sync is lost */
        if (!finished) {
            char lp[128];
            snprintf(lp, sizeof lp, "%s/tower.log", dir);
            CHECK(synced_size > 0 && truncate(lp, synced_size) == 0);
        }
        /* restart */
        CHECK_EQ(gz_tws_open(&GZ_TWS_POSIX, dir, 3, &s, sk2), GZ_TWS_OK);
        e = tws_engine_new(sk2, &t, gz_tws_persist, s);
        gz_tw_engine_set_tip(e, 100, NULL);
        CHECK_EQ(gz_tws_load(s, e, &entries), GZ_TWS_OK);
        for (i = 0; i < 8; i++) {
            int in_flight = inflight == i || inflight == 100 + i || inflight == 200 + i;
            if (in_flight) continue;   /* either outcome: neither acknowledged nor refused */
            if (h[i].acked && !h[i].deleted) {
                if (!returned(e, &h[i])) fprintf(stderr, "crash at %ld: blob %d (inflight %d) lost\n", n, i, inflight);
                CHECK(returned(e, &h[i]));   /* every acknowledged blob survives */
            } else if (h[i].deleted) {
                CHECK(!returned(e, &h[i]));
            } else {
                CHECK(!returned(e, &h[i]));  /* never one that was not sent */
            }
        }
        /* the extend: acknowledged means durable */
        if (finished || inflight > 102) {
            uint8_t tk[33], sig[64];
            gz_tw_engine_tower_key(e, tk);
            tws_extend(msk, tk, mpk, h[2].loc, 899, sig);
            CHECK_EQ(gz_tw_extend(e, mpk, h[2].loc, 899, sig, NULL), GZ_TW_R_RETENTION_LOWERED);
        }
        /* and the store takes new work after the restart */
        {
            uint8_t sig[64], hh[32];
            gz_tw_ack ack;
            if (gz_tw_engine_sessions(e) == 1) {
                gz_tw_sha256(h[7].blob, h[7].len, hh);
                tws_store(msk, (const uint8_t *)"after-restart-01", 2, 600, hh, sig);
                CHECK_EQ(gz_tw_store(e, mpk, 2, (const uint8_t *)"after-restart-01", 600, h[7].blob, h[7].len, sig,
                                     &ack),
                         GZ_TW_OK);
            }
        }
        tws_engine_free(e);
        gz_tws_close(s);
        rm_dir(dir);
    }
    CHECK(finished);
    CHECK(n > 15);   /* the workload has at least 13 syncs and as many writes */
}

static void test_compaction(void)
{
    char dir[64];
    uint8_t sk[32];
    gz_tws *s;
    gz_tw_engine *e;
    gz_tw_terms t = terms();
    held h[8];
    int inflight, i;
    size_t entries;
    uint64_t before;
    fresh_dir(dir);
    make_blobs(h);
    CHECK_EQ(gz_tws_open(&GZ_TWS_POSIX, dir, 3, &s, sk), GZ_TWS_OK);
    e = tws_engine_new(sk, &t, gz_tws_persist, s);
    gz_tw_engine_set_tip(e, 100, NULL);
    gz_tws_load(s, e, &entries);
    CHECK_EQ(workload(e, h, &inflight), GZ_TW_OK);
    tws_engine_free(e);
    gz_tws_close(s);
    /* restart at tip 504: blobs with retain_until 500 .. 503 are gone, 504 .. 507 kept */
    CHECK_EQ(gz_tws_open(&GZ_TWS_POSIX, dir, 3, &s, sk), GZ_TWS_OK);
    e = tws_engine_new(sk, &t, gz_tws_persist, s);
    gz_tw_engine_set_tip(e, 504, NULL);
    gz_tws_load(s, e, &entries);
    CHECK_EQ(entries, 11);   /* session, 8 stores, an extend, a delete */
    gz_tw_engine_expire(e);
    before = gz_tws_size(s);
    CHECK_EQ(gz_tws_compact(s, e), GZ_TWS_OK);
    CHECK(gz_tws_size(s) < before);
    tws_engine_free(e);
    gz_tws_close(s);
    CHECK_EQ(gz_tws_open(&GZ_TWS_POSIX, dir, 3, &s, sk), GZ_TWS_OK);
    e = tws_engine_new(sk, &t, gz_tws_persist, s);
    gz_tw_engine_set_tip(e, 504, NULL);
    gz_tws_load(s, e, &entries);
    CHECK_EQ(entries, 1 + 4);   /* the session and the blobs of 2 (extended), 4, 6, 7 */
    for (i = 0; i < 8; i++) {
        int live = !h[i].deleted && h[i].retain >= 504;
        CHECK_EQ(returned(e, &h[i]), live);
    }
    tws_engine_free(e);
    gz_tws_close(s);
    rm_dir(dir);
}

static off_t file_size(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 ? st.st_size : -1;
}

/* Flips one bit at the given offset of the file. */
static void flip(const char *p, off_t at)
{
    int fd = open(p, O_RDWR);
    uint8_t b = 0;
    CHECK(fd >= 0 && pread(fd, &b, 1, at) == 1);
    b ^= 0x10;
    CHECK(pwrite(fd, &b, 1, at) == 1);
    close(fd);
}

static off_t find_in(const char *p, const uint8_t *what, size_t n)
{
    int fd = open(p, O_RDONLY);
    uint8_t *all = malloc(1 << 20);
    ssize_t got = fd >= 0 ? read(fd, all, 1 << 20) : -1;
    uint8_t *hit = got > 0 ? memmem(all, (size_t)got, what, n) : NULL;
    off_t at = hit ? (off_t)(hit - all) : -1;
    free(all);
    if (fd >= 0) close(fd);
    return at;
}

/* Review rev2nd184 M2: a damaged entry with checked entries after it is
 * skipped and counted, nothing after it is lost and nothing is cut; a bad
 * last entry is a torn tail and is cut, as before (mutant 32). */
static void test_damage(void)
{
    char dir[64], lp[128];
    uint8_t sk[32];
    gz_tws *s;
    gz_tw_engine *e;
    gz_tw_terms t = terms();
    held h[8];
    int inflight, i, tail;
    size_t entries;
    for (tail = 0; tail < 2; tail++) {
        off_t size, at;
        fresh_dir(dir);
        snprintf(lp, sizeof lp, "%s/tower.log", dir);
        make_blobs(h);
        CHECK_EQ(gz_tws_open(&GZ_TWS_POSIX, dir, 3, &s, sk), GZ_TWS_OK);
        e = tws_engine_new(sk, &t, gz_tws_persist, s);
        gz_tw_engine_set_tip(e, 100, NULL);
        gz_tws_load(s, e, &entries);
        CHECK_EQ(workload(e, h, &inflight), GZ_TW_OK);
        tws_engine_free(e);
        gz_tws_close(s);
        size = file_size(lp);
        /* the middle: blob 3's entry; the tail: the last entry (the delete of blob 5) */
        at = tail ? size - 40 : find_in(lp, h[3].blob, h[3].len) + 100;
        CHECK(at > 0);
        flip(lp, at);
        CHECK_EQ(gz_tws_open(&GZ_TWS_POSIX, dir, 3, &s, sk), GZ_TWS_OK);
        e = tws_engine_new(sk, &t, gz_tws_persist, s);
        gz_tw_engine_set_tip(e, 100, NULL);
        CHECK_EQ(gz_tws_load(s, e, &entries), GZ_TWS_OK);
        if (!tail) {
            CHECK_EQ(gz_tws_damaged(s), 1);
            CHECK_EQ(entries, 10);               /* all but the damaged one */
            CHECK_EQ(file_size(lp), size);       /* nothing cut */
            for (i = 0; i < 8; i++) CHECK_EQ(returned(e, &h[i]), i != 3 && !h[i].deleted);
        } else {
            CHECK_EQ(gz_tws_damaged(s), 0);
            CHECK_EQ(entries, 10);
            CHECK(file_size(lp) < size);         /* the torn tail is cut */
            for (i = 0; i < 8; i++) CHECK_EQ(returned(e, &h[i]), 1);   /* the delete was the tail */
        }
        tws_engine_free(e);
        gz_tws_close(s);
        rm_dir(dir);
    }
}

static void test_key_rules(void)
{
    char dir[64], kp[128], lp[128];
    uint8_t sk[32], sk2[32];
    gz_tws *s;
    struct stat st;
    int fd;
    fresh_dir(dir);
    snprintf(kp, sizeof kp, "%s/tower.key", dir);
    snprintf(lp, sizeof lp, "%s/tower.log", dir);
    CHECK_EQ(gz_tws_open(&GZ_TWS_POSIX, dir, 3, &s, sk), GZ_TWS_OK);
    gz_tws_close(s);
    CHECK(stat(kp, &st) == 0 && (st.st_mode & 0777) == 0600);
    /* the wrong network */
    CHECK_EQ(gz_tws_open(&GZ_TWS_POSIX, dir, 1, &s, sk2), GZ_TWS_WRONG_NETWORK);
    /* the key file removed from an existing store: refused, no new key written (mutant 31) */
    CHECK(rename(kp, "/tmp/gz-tower-key-aside") == 0);
    CHECK_EQ(gz_tws_open(&GZ_TWS_POSIX, dir, 3, &s, sk2), GZ_TWS_KEY_MISSING);
    CHECK(stat(kp, &st) != 0);
    /* another key in its place: refused */
    fd = open(kp, O_WRONLY | O_CREAT, 0600);
    memset(sk2, 0x42, 32);
    CHECK(write(fd, sk2, 32) == 32);
    close(fd);
    CHECK_EQ(gz_tws_open(&GZ_TWS_POSIX, dir, 3, &s, sk2), GZ_TWS_KEY_MISMATCH);
    unlink(kp);
    CHECK(rename("/tmp/gz-tower-key-aside", kp) == 0);
    CHECK_EQ(gz_tws_open(&GZ_TWS_POSIX, dir, 3, &s, sk2), GZ_TWS_OK);
    CHECK(memcmp(sk, sk2, 32) == 0);
    gz_tws_close(s);
    /* the store gone, the key kept: refused, the key not replaced */
    unlink(lp);
    CHECK_EQ(gz_tws_open(&GZ_TWS_POSIX, dir, 3, &s, sk2), GZ_TWS_STORE_MISSING);
    fd = open(kp, O_RDONLY);
    CHECK(read(fd, sk2, 32) == 32 && memcmp(sk, sk2, 32) == 0);
    close(fd);
    rm_dir(dir);
}

/* spec/safety-rule.md 3b AX-R4 and watchtower.md 2.2 (review b M-2, fix round 1): the store's replay keeps only
 * blob kinds 1 (state) and 2 (backup), as the live store does. A store entry of kind 3 (the late blob, AX-7, a
 * planned family), 0 or an unknown kind, read back from the file, is refused (-1, counted damaged by the loader)
 * and nothing is held under its locator; kinds 1 and 2 replay as before. */
static void test_replay_kinds(void)
{
    static const uint8_t kinds[] = {0, 3, 4, 0x7e, 0xff};
    uint8_t sk[32], blob[2048 + 16];
    gz_tw_terms t = terms();
    gz_tw_persist_rec r;
    gz_tw_engine *e;
    size_t i;
    memset(sk, 0x21, 32);
    memset(blob, 0x33, sizeof blob);
    e = tws_engine_new(sk, &t, NULL, NULL);
    CHECK(e != NULL);
    if (!e) return;
    gz_tw_engine_set_tip(e, 100, NULL);
    memset(&r, 0, sizeof r);
    r.kind = GZ_TW_P_SESSION;
    memset(r.session, 0x44, 32);
    r.state_blob_size = 2048;
    r.opened_height = 90;
    CHECK_EQ(gz_tw_engine_replay(e, &r), 0);
    for (i = 0; i < sizeof kinds; i++) {
        r.kind = GZ_TW_P_STORE;
        memset(r.locator, 0x50 + (int)i, 16);
        r.blob_kind = kinds[i];
        r.retain_until = 500;
        r.start_height = 95;
        r.blob = blob;
        r.blob_len = 300;
        /* kinds 0, 3 and unknown refused at replay. Kills m16d-replay-any-kind
         * (tests/tower/tower_mutants.txt). */
        CHECK_EQ(gz_tw_engine_replay(e, &r), -1);
        r.kind = GZ_TW_P_DELETE;                    /* nothing was held under its locator */
        CHECK_EQ(gz_tw_engine_replay(e, &r), -1);
    }
    r.kind = GZ_TW_P_STORE;                         /* the controls: a state blob and a backup blob */
    memset(r.locator, 0x61, 16);
    r.blob_kind = GZ_TW_BLOB_STATE;
    r.blob_len = sizeof blob;
    /* a state blob replays. Kills m16e-replay-kind-or and m16g-replay-no-state. */
    CHECK_EQ(gz_tw_engine_replay(e, &r), 0);
    memset(r.locator, 0x62, 16);
    r.blob_kind = GZ_TW_BLOB_BACKUP;
    r.blob_len = 300;
    /* a backup blob replays. Kills m16e-replay-kind-or and m16f-replay-no-backup. */
    CHECK_EQ(gz_tw_engine_replay(e, &r), 0);
    r.kind = GZ_TW_P_DELETE;
    CHECK_EQ(gz_tw_engine_replay(e, &r), 0);
    tws_engine_free(e);
}

int main(void)
{
    if (sodium_init() < 0) return 2;
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    crash_os = GZ_TWS_POSIX;
    crash_os.write = c_write;
    crash_os.fsync = c_fsync;
    gz_tw_sha256((const uint8_t *)"member", 6, msk);
    tws_pubkeys(msk, mpk, NULL);
    test_crashes();
    test_compaction();
    test_damage();
    test_key_rules();
    test_replay_kinds();
    secp256k1_context_destroy(ctx);
    return tw_done("tower_store");
}

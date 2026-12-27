/* The diagnostic trace's writer and reader (spec/diagnostics.md DG-1).
 *
 *   kinds      every field kind formats and parses back to the same entry; the
 *              reader's validation refuses every deviation (9.7)
 *   off        DG-T5 (part): with the mode off nothing is made and diag/ is
 *              never created
 *   held       DG-T9 (part): before a trusted key nothing reaches diag/; after
 *              it the held entries are written with their original seq
 *   flush      the test flush answers only once every entry made before it
 *              is on disk: never while the writer is stalled with them in
 *              the ring (a flush answered early left an export empty)
 *   blocks     DG-T7: with the writer stalled, making entries never waits, and
 *              diag.dropped counts exactly the refused records
 *   failure    DG-T8: a failing write stops tracing for the run, state failed,
 *              nothing more is made
 *   cut        DG-T3 (part): a segment cut at every byte of its last two
 *              frames gives back every complete frame and nothing else
 *   kill       DG-T3 (part): SIGKILL at 200 random points once the first entry
 *              is durable; every segment reads back with no invalid entry, and
 *              the next run never reopens it
 *   forged     DG-T17: a segment sealed to dpk with bad entries: each dropped
 *              and counted, the good ones served
 *   rotate     9.3: the cap removes the oldest segments, never the open one
 *   default    DG-T20: mainnet is never on by default */
#include "diag.h"
#include "gz_storage_crypto.h"
#include "gzp.h"

#include "../check.h"

#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static uint8_t CHAIN[32], VID[16], DPK[32];
static uint8_t *DSK;
static char ROOT[256];

static void mkfolder(char *out, size_t cap, const char *name)
{
    snprintf(out, cap, "%s/%s", ROOT, name);
    mkdir(out, 0700);
}

static int count_files(const char *data_dir, const char *suffix)
{
    char p[512];
    snprintf(p, sizeof p, "%s/diag", data_dir);
    DIR *d = opendir(p);
    if (!d)
        return -1;
    int n = 0;
    struct dirent *de;
    while ((de = readdir(d))) {
        size_t l = strlen(de->d_name), s = strlen(suffix);
        if (l >= s && strcmp(de->d_name + l - s, suffix) == 0)
            n++;
    }
    closedir(d);
    return n;
}

static gzd_config_t config(const char *dir)
{
    gzd_config_t c = {0};
    c.data_dir = dir;
    memcpy(c.chain, CHAIN, 32);
    c.flush_ms = 20;
    return c;
}

/* Makes one program.counters entry with value v. */
static gzd_ref_t emit(uint64_t v)
{
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_PROGRAM_COUNTERS, (gzd_ref_t){0, 0}))
        return (gzd_ref_t){0, 0};
    gzd_u64(&e, v);
    gzd_u64(&e, v + 1);
    gzd_u64(&e, v + 2);
    return gzd_end(&e);
}

typedef struct {
    uint64_t n, first_seq, last_seq, dropped_count, dropped_entries;
    int seq_rising, values_ok;
} tally_t;

static int tally_cb(void *ctx, const gzd_entry_t *e)
{
    tally_t *t = ctx;
    if (e->type == GZD_T_DIAG_DROPPED) {
        t->dropped_entries++;
        t->dropped_count += e->v[e->off[0]];
        return 0;
    }
    if (e->type != GZD_T_PROGRAM_COUNTERS)
        return 0;
    uint64_t v = e->v[e->off[0]];
    if (e->v[e->off[1]] != v + 1 || e->v[e->off[2]] != v + 2)
        t->values_ok = 0;
    if (t->n && e->seq <= t->last_seq)
        t->seq_rising = 0;
    if (!t->n)
        t->first_seq = e->seq;
    t->last_seq = e->seq;
    t->n++;
    return 0;
}

static tally_t read_all(const char *dir, gzd_read_stats_t *st)
{
    tally_t t = {0};
    t.seq_rising = t.values_ok = 1;
    CHECK(gzd_read(dir, CHAIN, VID, DSK, tally_cb, &t, st) == 0);
    return t;
}

/* ---- kinds --------------------------------------------------------------------- */
static void test_kinds(void)
{
    gzd_entry_t e;
    memset(&e, 0, sizeof e);
    /* gzd_begin needs the mode on: build by hand through a running writer. */
    char dir[512];
    mkfolder(dir, sizeof dir, "kinds");
    gzd_config_t c = config(dir);
    CHECK(gzd_start(&c, NULL) == 0);
    uint8_t txid[32], hash[32], peer[8] = {1, 2, 3, 4, 5, 6, 7, 8}, dg[3][8], script[34];
    for (int i = 0; i < 32; i++) {
        txid[i] = (uint8_t)i;
        hash[i] = (uint8_t)(0xa0 + i);
    }
    memset(dg, 0x5a, sizeof dg);
    memset(script, 0x51, sizeof script);
    uint32_t types[3] = {1, 70000, 4294967295u};
    gzd_ref_t root = emit(1), mid;
    CHECK(gzd_begin(&e, GZD_T_PROGRAM_COUNTERS, root));
    gzd_u64(&e, 1);
    gzd_u64(&e, 2);
    gzd_u64(&e, 3);
    mid = gzd_end(&e);
    CHECK(mid.corr == root.seq && mid.seq > root.seq);
    CHECK(gzd_begin(&e, GZD_T_TEST_KINDS, mid));
    gzd_ids(&e, 4, -1, 9);
    gzd_u64(&e, (1ull << 53) + 5); /* a big number: a decimal string */
    gzd_i64(&e, -42);
    gzd_bool(&e, 1);
    gzd_u64(&e, 1);
    gzd_u64(&e, 182400);
    gzd_u64(&e, 1000);
    gzd_u64(&e, 250000);
    gzd_u64(&e, 1765000000123ull);
    gzd_u64(&e, 12);
    gzd_u64(&e, 13);
    gzd_u64(&e, 300);
    gzd_u64(&e, 150);
    gzd_u64(&e, 2);
    gzd_hash(&e, txid);
    gzd_outpoint(&e, txid, 3);
    gzd_hash(&e, hash);
    gzd_script(&e, script, sizeof script);
    gzd_id8(&e, peer);
    gzd_id8(&e, dg[0]);
    gzd_list_id8(&e, (const uint8_t(*)[8])dg, 3);
    gzd_list_u32(&e, types, 3);
    CHECK(!e.bad && e.nf == gzd_types[GZD_T_TEST_KINDS].n);
    gzd_ref_t ref = gzd_end(&e);
    CHECK(ref.seq > mid.seq && ref.corr == root.seq);
    char line[GZD_ENTRY_MAX];
    size_t n = gzd_format(&e, NULL, line, sizeof line);
    CHECK(n > 0);
    line[n] = 0;
    /* Display order: reversed from the core's. */
    CHECK(strstr(line, "\"txid\":\"1f1e1d1c") != NULL);
    CHECK(strstr(line, "\"u\":\"9007199254740997\"") != NULL);
    char cause[40];
    snprintf(cause, sizeof cause, "\"cause\":%llu,", (unsigned long long)mid.seq);
    CHECK(strstr(line, cause) != NULL && strstr(line, "\"lobby\":null") != NULL);
    gzd_entry_t back;
    if (gzd_parse(line, n, &back) != 0)
        printf("did not parse back: %s\n", line);
    CHECK(gzd_parse(line, n, &back) == 0);
    char again[GZD_ENTRY_MAX];
    size_t m = gzd_format(&back, NULL, again, sizeof again);
    CHECK(m == n && memcmp(line, again, n) == 0);
    /* Redacted: pseudonyms, sizes and fees dropped, amounts bucketed, heights relative. */
    gzd_redact_t r = {0};
    memset(r.key, 7, 32);
    r.first_height = 249990;
    r.first_t_ms = e.t_ms - 2500;
    char red[GZD_ENTRY_MAX];
    size_t rn = gzd_format(&e, &r, red, sizeof red);
    red[rn] = 0;
    CHECK(rn > 0);
    CHECK(strstr(red, "1f1e1d1c") == NULL && strstr(red, "\"txid\":\"txid:") != NULL);
    CHECK(strstr(red, "\"outpoint\":\"outpoint:") != NULL && strstr(red, "\"peer\":\"peer:") != NULL);
    CHECK(strstr(red, "\"size\"") == NULL && strstr(red, "\"fee_sat\"") == NULL);
    CHECK(strstr(red, "\"sat\":180000") != NULL && strstr(red, "\"height\":\"h+10\"") != NULL);
    CHECK(strstr(red, "\"t_ms\":2000") != NULL);
    char wall[32];
    snprintf(wall, sizeof wall, "%llu", 1765000000123ull);
    CHECK(strstr(red, wall) == NULL);
    /* One value, one pseudonym; another export key, another pseudonym. */
    char red2[GZD_ENTRY_MAX];
    size_t rn2 = gzd_format(&e, &r, red2, sizeof red2);
    CHECK(rn2 == rn && memcmp(red, red2, rn) == 0);
    gzd_redact_t r3 = r;
    r3.key[0] ^= 1;
    rn2 = gzd_format(&e, &r3, red2, sizeof red2);
    CHECK(rn2 > 0 && memcmp(red, red2, rn) != 0);

    /* The reader refuses every deviation from the table. */
    const char *bad[] = {
        "x",
        "{\"v\":2",
        NULL,
    };
    for (int i = 0; bad[i]; i++)
        CHECK(gzd_parse(bad[i], strlen(bad[i]), &back) != 0);
    char mut[GZD_ENTRY_MAX + 64];
    struct {
        const char *from, *to;
    } edits[] = {
        {"\"v\":1", "\"v\":2"},                 /* unknown version */
        {"\"type\":\"test.kinds\"", "\"type\":\"test.nothing\""}, /* unknown type */
        {"\"e\":\"on\"", "\"e\":\"maybe\""},    /* a string outside its enumeration */
        {"\"b\":true", "\"b\":1"},              /* wrong kind */
        {"\"i\":-42", "\"i\":-042"},            /* not the canonical form */
        {"\"ms\":12", "\"ms\":12,\"note\":\"hello\""}, /* an extra field */
        {"\"ms\":12,", ""},                     /* a missing field */
        {"\"txid\":\"1f", "\"txid\":\"1F"},     /* uppercase hex */
        {"\"c\":\"diag\"", "\"c\":\"net\""},    /* the wrong component */
        {"\"u\":\"9007199254740997\"", "\"u\":9007199254740997"}, /* a big number unquoted */
    };
    for (size_t i = 0; i < sizeof edits / sizeof edits[0]; i++) {
        const char *at = strstr(line, edits[i].from);
        CHECK(at != NULL);
        if (!at)
            continue;
        size_t pre = (size_t)(at - line);
        int k = snprintf(mut, sizeof mut, "%.*s%s%s", (int)pre, line, edits[i].to, at + strlen(edits[i].from));
        if (gzd_parse(mut, (size_t)k, &back) == 0)
            printf("accepted edit %zu: %s\n", i, mut);
        CHECK(gzd_parse(mut, (size_t)k, &back) != 0);
    }
    /* More than 4 KiB: refused. */
    memset(mut, ' ', GZD_ENTRY_MAX + 1);
    CHECK(gzd_parse(mut, GZD_ENTRY_MAX + 1, &back) != 0);
    /* A builder misuse (a field of the wrong kind) makes no entry. */
    CHECK(gzd_begin(&e, GZD_T_PROGRAM_COUNTERS, (gzd_ref_t){0, 0}));
    gzd_bool(&e, 1);
    gzd_u64(&e, 1);
    gzd_u64(&e, 1);
    CHECK(gzd_end(&e).seq == 0);
    /* An enumeration value outside its list makes no entry. */
    CHECK(gzd_begin(&e, GZD_T_DIAG_KEY, (gzd_ref_t){0, 0}));
    gzd_u64(&e, 99);
    gzd_u64(&e, 1);
    CHECK(gzd_end(&e).seq == 0);
    gzd_stop();
}

/* ---- off ------------------------------------------------------------------------ */
static void test_off(void)
{
    char dir[512];
    mkfolder(dir, sizeof dir, "off");
    CHECK(!gzd_on());
    gzd_entry_t e;
    CHECK(gzd_begin(&e, GZD_T_PROGRAM_COUNTERS, (gzd_ref_t){0, 0}) == 0);
    CHECK(emit(1).seq == 0);
    struct stat st;
    char p[600];
    snprintf(p, sizeof p, "%s/diag", dir);
    CHECK(stat(p, &st) != 0); /* nothing created */
}

/* ---- held ------------------------------------------------------------------------- */
static void test_held(void)
{
    char dir[512];
    mkfolder(dir, sizeof dir, "held");
    gzd_config_t c = config(dir);
    CHECK(gzd_start(&c, NULL) == 0);
    CHECK(gzd_state() == GZD_STATE_HOLDING);
    uint64_t seqs[10];
    for (int i = 0; i < 10; i++)
        seqs[i] = emit((uint64_t)i * 10).seq;
    gzd_test_flush();
    CHECK(count_files(dir, ".gzt") == 0); /* no trusted key: nothing reaches diag/ */
    gzd_set_key(VID, DPK);
    for (int i = 0; i < 5; i++)
        emit(1000 + (uint64_t)i);
    gzd_test_flush();
    CHECK(gzd_state() == GZD_STATE_WRITING);
    CHECK(count_files(dir, ".gzt") == 1);
    gzd_read_stats_t st;
    tally_t t = read_all(dir, &st);
    CHECK(t.n == 15 && t.first_seq == seqs[0] && t.seq_rising && t.values_ok);
    CHECK(st.entries_invalid == 0 && st.segments_unreadable == 0);
    /* Off after the unlock: held entries discarded unwritten (3.1). */
    gzd_stop();
    CHECK(count_files(dir, "run") == 0); /* clean stop: marker removed */
    char dir2[512];
    mkfolder(dir2, sizeof dir2, "held2");
    c = config(dir2);
    CHECK(gzd_start(&c, NULL) == 0);
    emit(1);
    emit(2);
    gzd_test_flush();
    gzd_discard_held();
    gzd_set_key(VID, DPK);
    emit(3);
    gzd_test_flush();
    t = read_all(dir2, &st);
    CHECK(t.n == 1);
    gzd_stop();
}

/* ---- flush ------------------------------------------------------------------------- */
static atomic_int flushed;
static void *flush_thread(void *arg)
{
    (void)arg;
    gzd_test_flush();
    atomic_store(&flushed, 1);
    return NULL;
}

static void test_flush(void)
{
    char dir[512];
    mkfolder(dir, sizeof dir, "flush");
    gzd_config_t c = config(dir);
    CHECK(gzd_start(&c, NULL) == 0);
    gzd_set_key(VID, DPK);
    gzd_test_flush();
    uint64_t before = read_all(dir, NULL).n;
    /* The entries stay in the ring while the writer is stalled: a flush asked
     * now cannot be answered until they are taken and written. */
    gzd_test_stall(1);
    for (int i = 0; i < 17; i++)
        emit(500 + (uint64_t)i);
    atomic_store(&flushed, 0);
    pthread_t th;
    int made = pthread_create(&th, NULL, flush_thread, NULL) == 0;
    CHECK(made);
    struct timespec nap = {0, 300 * 1000 * 1000};
    nanosleep(&nap, NULL);
    CHECK(!atomic_load(&flushed)); /* never answered with the entries still in the ring */
    gzd_test_stall(0);
    if (made)
        pthread_join(th, NULL);
    CHECK(atomic_load(&flushed));
    tally_t t = read_all(dir, NULL);
    CHECK(t.n == before + 17 && t.seq_rising && t.values_ok);
    gzd_stop();
}

/* ---- never blocks ------------------------------------------------------------------ */
static uint64_t mono_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

static void test_blocks(void)
{
    /* The ring is allocated once per process (16384 records). */
    char dir[512];
    mkfolder(dir, sizeof dir, "blocks");
    gzd_config_t c = config(dir);
    CHECK(gzd_start(&c, NULL) == 0);
    gzd_set_key(VID, DPK);
    gzd_test_flush();
    uint64_t before = gzd_dropped();
    gzd_test_stall(1);
    const int N = 16384 + 5000;
    uint64_t t0 = mono_us(), worst = 0;
    for (int i = 0; i < N; i++) {
        uint64_t a = mono_us();
        emit((uint64_t)i);
        uint64_t d = mono_us() - a;
        if (d > worst)
            worst = d;
    }
    uint64_t total = mono_us() - t0;
    uint64_t dropped = gzd_dropped() - before;
    printf("blocks: %d entries in %llu us (worst %llu us), %llu dropped\n", N, (unsigned long long)total,
           (unsigned long long)worst, (unsigned long long)dropped);
    CHECK(dropped == 5000);
    CHECK(total < 2000000); /* a stalled writer never makes a caller wait */
    gzd_test_stall(0);
    gzd_test_flush();
    gzd_test_flush();
    tally_t t = read_all(dir, NULL);
    CHECK(t.n == 16384);
    CHECK(t.dropped_entries == 1 && t.dropped_count == 5000);
    gzd_stop();
}

/* ---- writer failure ------------------------------------------------------------------- */
static void test_failure(void)
{
    char dir[512];
    mkfolder(dir, sizeof dir, "failure");
    gzd_config_t c = config(dir);
    CHECK(gzd_start(&c, NULL) == 0);
    gzd_set_key(VID, DPK);
    emit(1);
    gzd_test_flush();
    gzd_test_fail_writes(1);
    emit(2);
    gzd_new_segment();
    emit(3);
    gzd_test_flush();
    CHECK(gzd_state() == GZD_STATE_FAILED);
    CHECK(!gzd_on());
    CHECK(emit(4).seq == 0); /* nothing more this run */
    gzd_test_fail_writes(0);
    gzd_stop();
    CHECK(gzd_state() == GZD_STATE_FAILED);
    tally_t t = read_all(dir, NULL);
    CHECK(t.n >= 1 && t.n <= 2);
}

/* ---- cut at every byte ------------------------------------------------------------------ */
typedef struct {
    size_t off, end, entries;
} frame_info_t;

static void test_cut(void)
{
    char dir[512];
    mkfolder(dir, sizeof dir, "cut");
    gzd_config_t c = config(dir);
    c.flush_ms = 100000; /* frames only when asked */
    CHECK(gzd_start(&c, NULL) == 0);
    gzd_set_key(VID, DPK);
    size_t per[5] = {3, 1, 7, 2, 4};
    for (int f = 0; f < 5; f++) {
        for (size_t i = 0; i < per[f]; i++)
            emit(100 * (uint64_t)f + i);
        gzd_test_flush();
    }
    gzd_stop();
    char seg[600], copy_dir[512], copy_diag[600], copy_seg[700];
    snprintf(seg, sizeof seg, "%s/diag/0000000000000001.gzt", dir);
    int fd = open(seg, O_RDONLY);
    CHECK(fd >= 0);
    uint8_t *b = malloc(1 << 20);
    ssize_t len = read(fd, b, 1 << 20);
    close(fd);
    CHECK(len > 0);
    /* Frame boundaries from the length fields. */
    frame_info_t fr[8];
    size_t nf = 0, off = GZ_SC_DIAG_HEADER_LEN;
    while (off + 4 <= (size_t)len && nf < 8) {
        uint32_t l = (uint32_t)b[off] << 24 | (uint32_t)b[off + 1] << 16 | (uint32_t)b[off + 2] << 8 | b[off + 3];
        fr[nf].off = off;
        fr[nf].end = off + 4 + l;
        fr[nf].entries = per[nf];
        off = fr[nf].end;
        nf++;
    }
    CHECK(nf == 5 && off == (size_t)len);
    mkfolder(copy_dir, sizeof copy_dir, "cutcopy");
    snprintf(copy_diag, sizeof copy_diag, "%s/diag", copy_dir);
    mkdir(copy_diag, 0700);
    snprintf(copy_seg, sizeof copy_seg, "%s/0000000000000001.gzt", copy_diag);
    int bad = 0;
    for (size_t cut = fr[3].off; cut <= (size_t)len; cut++) {
        int w = open(copy_seg, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (write(w, b, cut) != (ssize_t)cut)
            bad++;
        close(w);
        size_t want = 0;
        for (size_t i = 0; i < nf; i++)
            if (fr[i].end <= cut)
                want += fr[i].entries;
        gzd_read_stats_t st;
        tally_t t = read_all(copy_dir, &st);
        if (t.n != want || st.entries_invalid || !t.values_ok)
            bad++;
    }
    CHECK(bad == 0);
    /* A byte changed inside the last frame: the frames before it stand. */
    b[fr[4].off + 30] ^= 1;
    int w = open(copy_seg, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    CHECK(write(w, b, (size_t)len) == len);
    close(w);
    tally_t t = read_all(copy_dir, NULL);
    CHECK(t.n == 3 + 1 + 7 + 2);
    free(b);
}

/* ---- SIGKILL at random points --------------------------------------------------------------- */
typedef struct {
    char name[32];
    long size;
} snap_t;

static int snapshot(const char *data_dir, snap_t *out, int cap)
{
    char p[600]; /* the data folder (512) and "/diag" */
    snprintf(p, sizeof p, "%s/diag", data_dir);
    DIR *d = opendir(p);
    if (!d)
        return 0;
    int n = 0;
    struct dirent *de;
    while ((de = readdir(d)) && n < cap) {
        size_t l = strlen(de->d_name);
        struct stat st;
        if (l < 4 || strcmp(de->d_name + l - 4, ".gzt") != 0 || fstatat(dirfd(d), de->d_name, &st, 0))
            continue;
        if (l >= sizeof out[n].name)
            continue;
        memcpy(out[n].name, de->d_name, l + 1);
        out[n].size = (long)st.st_size;
        n++;
    }
    closedir(d);
    return n;
}

static void test_kill(void)
{
    char dir[512];
    mkfolder(dir, sizeof dir, "kill");
    srand(12345);
    int runs = 200, bad = 0, reopened = 0;
    static snap_t before[512], after[512];
    for (int k = 0; k < runs; k++) {
        int nb = snapshot(dir, before, 512);
        /* The kill is timed from the child's first durable entry, not from
         * fork(): start-up (the run marker, the segment header) costs several
         * syncs, which on a real disk outlast any kill window, so every kill
         * would land before anything is written. */
        int ready[2];
        if (pipe(ready)) {
            bad++;
            continue;
        }
        pid_t pid = fork();
        if (pid == 0) {
            close(ready[0]);
            gzd_config_t c = config(dir);
            c.flush_ms = 1;
            if (gzd_start(&c, NULL))
                _exit(3);
            gzd_set_key(VID, DPK);
            emit(0);
            /* Two flushes: the second is answered only on a writer pass that
             * began after the first returned, so the key and entry 0 have been
             * placed, framed and synced. */
            gzd_test_flush();
            gzd_test_flush();
            if (write(ready[1], "r", 1) != 1)
                _exit(4);
            for (uint64_t i = 1;; i++) {
                emit(i);
                if (i % 64 == 0) {
                    struct timespec ts = {0, 200000};
                    nanosleep(&ts, NULL);
                }
            }
        }
        close(ready[1]);
        struct pollfd pfd = {ready[0], POLLIN, 0};
        char r;
        if (poll(&pfd, 1, 10000) != 1 || read(ready[0], &r, 1) != 1)
            bad++; /* never became ready within 10 s */
        close(ready[0]);
        struct timespec ts = {0, (long)(rand() % 40 + 5) * 1000000L};
        nanosleep(&ts, NULL);
        kill(pid, SIGKILL);
        int status;
        waitpid(pid, &status, 0);
        if (!WIFSIGNALED(status))
            bad++;
        /* Every earlier segment is still there, byte for byte the same size:
         * never reopened for writing (9.5). */
        int na = snapshot(dir, after, 512);
        for (int i = 0; i < nb; i++) {
            int found = 0;
            for (int j = 0; j < na; j++)
                if (strcmp(before[i].name, after[j].name) == 0)
                    found = after[j].size == before[i].size;
            if (!found)
                reopened++;
        }
    }
    gzd_read_stats_t st;
    tally_t t = read_all(dir, &st);
    printf("kill: %d runs, %llu entries read, %llu segments\n", runs, (unsigned long long)t.n,
           (unsigned long long)st.segments);
    CHECK(bad == 0 && reopened == 0);
    CHECK(st.entries_invalid == 0 && st.segments_unreadable == 0 && t.values_ok);
    CHECK(t.n > 0 && st.segments > 0);
    /* The marker says the last run did not stop cleanly. */
    gzd_previous_t prev;
    gzd_config_t c = config(dir);
    CHECK(gzd_start(&c, &prev) == 0);
    CHECK(prev.found);
    gzd_stop();
}

/* ---- forged segments ---------------------------------------------------------------------- */
static void test_forged(void)
{
    char dir[512], d2[600], path[700];
    mkfolder(dir, sizeof dir, "forged");
    snprintf(d2, sizeof d2, "%s/diag", dir);
    mkdir(d2, 0700);
    uint8_t sid[16] = {9}, run[16] = {1}, hdr[GZ_SC_DIAG_HEADER_LEN];
    gz_sc_framekey_t *kt = NULL;
    CHECK(gz_sc_diag_segment_new(CHAIN, VID, DPK, sid, 1, run, 1, hdr, &kt) == GZ_SC_OK);
    const char *good1 = "{\"v\":1,\"run\":\"01000000000000000000000000000000\",\"seq\":1,\"t_ms\":5,\"mono_ms\":0,"
                        "\"c\":\"program\",\"type\":\"program.counters\",\"corr\":1,\"factory\":null,\"lobby\":null,"
                        "\"channel\":null,\"random_draws\":1,\"clock_reads\":2,\"ring_dropped\":3}";
    char big[5200];
    memset(big, 'a', sizeof big);
    memcpy(big, good1, strlen(good1) - 1);
    big[sizeof big - 2] = '}';
    big[sizeof big - 1] = 0;
    const char *lines[] = {
        good1,
        /* unknown type */
        "{\"v\":1,\"run\":\"01000000000000000000000000000000\",\"seq\":2,\"t_ms\":5,\"mono_ms\":0,\"c\":\"program\","
        "\"type\":\"program.secrets\",\"corr\":2,\"factory\":null,\"lobby\":null,\"channel\":null}",
        /* an extra field */
        "{\"v\":1,\"run\":\"01000000000000000000000000000000\",\"seq\":3,\"t_ms\":5,\"mono_ms\":0,\"c\":\"program\","
        "\"type\":\"program.counters\",\"corr\":3,\"factory\":null,\"lobby\":null,\"channel\":null,"
        "\"random_draws\":1,\"clock_reads\":2,\"ring_dropped\":3,\"seed\":\"abandon\"}",
        /* a string outside its table */
        "{\"v\":1,\"run\":\"01000000000000000000000000000000\",\"seq\":4,\"t_ms\":5,\"mono_ms\":0,\"c\":\"diag\","
        "\"type\":\"diag.key\",\"corr\":4,\"factory\":null,\"lobby\":null,\"channel\":null,\"what\":\"<script>\","
        "\"count\":1}",
        big, /* more than 4 KiB */
        "not json at all",
        /* good, seq 7 */
        "{\"v\":1,\"run\":\"01000000000000000000000000000000\",\"seq\":7,\"t_ms\":5,\"mono_ms\":0,\"c\":\"program\","
        "\"type\":\"program.counters\",\"corr\":7,\"factory\":null,\"lobby\":null,\"channel\":null,"
        "\"random_draws\":7,\"clock_reads\":8,\"ring_dropped\":9}",
        /* seq not rising */
        "{\"v\":1,\"run\":\"01000000000000000000000000000000\",\"seq\":6,\"t_ms\":5,\"mono_ms\":0,\"c\":\"program\","
        "\"type\":\"program.counters\",\"corr\":6,\"factory\":null,\"lobby\":null,\"channel\":null,"
        "\"random_draws\":6,\"clock_reads\":7,\"ring_dropped\":8}",
        NULL,
    };
    snprintf(path, sizeof path, "%s/0000000000000001.gzt", d2);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    CHECK(write(fd, hdr, sizeof hdr) == (ssize_t)sizeof hdr);
    uint64_t off = sizeof hdr, seq = 1;
    for (int i = 0; lines[i]; i++) {
        /* one line per frame, padded */
        static uint8_t pt[8192], out[8192 + 64];
        size_t l = strlen(lines[i]);
        size_t pad = (l + 1 + 1023) / 1024 * 1024;
        memset(pt, ' ', pad);
        memcpy(pt, lines[i], l);
        pt[l] = '\n';
        size_t ol = 0;
        CHECK(gz_sc_frame_seal(kt, off, 2, 0, seq++, pt, pad, out, sizeof out, &ol) == GZ_SC_OK);
        CHECK(write(fd, out, ol) == (ssize_t)ol);
        off += ol;
    }
    close(fd);
    gz_sc_framekey_free(kt);
    /* A second segment, sealed to another key: unreadable. */
    uint8_t other_dpk[32];
    memset(other_dpk, 9, 32);
    other_dpk[31] &= 0x7f;
    CHECK(gz_sc_diag_segment_new(CHAIN, VID, other_dpk, sid, 2, run, 1, hdr, &kt) == GZ_SC_OK);
    gz_sc_framekey_free(kt);
    snprintf(path, sizeof path, "%s/0000000000000002.gzt", d2);
    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    CHECK(write(fd, hdr, sizeof hdr) == (ssize_t)sizeof hdr);
    close(fd);
    gzd_read_stats_t st;
    tally_t t = read_all(dir, &st);
    CHECK(t.n == 2 && t.first_seq == 1 && t.last_seq == 7);
    CHECK(st.entries_invalid == 6);
    CHECK(st.segments == 2 && st.segments_unreadable == 1);
}

/* ---- rotation -------------------------------------------------------------------------------- */
static void test_rotate(void)
{
    char dir[512];
    mkfolder(dir, sizeof dir, "rotate");
    gzd_config_t c = config(dir);
    c.segment_max = 4096; /* a new segment every few frames */
    c.cap_bytes = 16384;
    CHECK(gzd_start(&c, NULL) == 0);
    gzd_set_key(VID, DPK);
    for (int i = 0; i < 60; i++) {
        for (int j = 0; j < 4; j++)
            emit((uint64_t)i);
        gzd_test_flush();
    }
    uint64_t segs = 0, used = gzd_space_used(dir, &segs);
    printf("rotate: %llu bytes in %llu segments\n", (unsigned long long)used, (unsigned long long)segs);
    /* At most the cap plus the open segment's growth. */
    CHECK(used <= 16384 + 4096 + 2048);
    CHECK(segs >= 2);
    /* The newest entries are there; the oldest went. */
    tally_t t = read_all(dir, NULL);
    CHECK(t.n > 0 && t.n < 240);
    /* Erase removes every segment. */
    CHECK(gzd_erase(dir) == 0);
    gzd_stop();
    CHECK(count_files(dir, ".gzt") <= 1);
}

/* No field of any type is named like a header key or twice in its type: a
 * reader keyed by name would take the wrong value (net.frame_own's message
 * type was once a field "type", which hid the entry's own type). */
static void test_field_names(void)
{
    static const char *const header[] = {"v", "run", "seq", "t_ms", "mono_ms", "c", "type", "corr", "cause",
                                         "factory", "lobby", "channel"};
    int clash = 0;
    for (int t = 0; t < GZD_T__COUNT; t++)
        for (unsigned f = 0; f < gzd_types[t].n; f++) {
            for (size_t h = 0; h < sizeof header / sizeof header[0]; h++)
                if (strcmp(gzd_types[t].fields[f].name, header[h]) == 0) {
                    fprintf(stderr, "%s: field %s is a header key\n", gzd_types[t].name, header[h]);
                    clash++;
                }
            for (unsigned g = 0; g < f; g++)
                if (strcmp(gzd_types[t].fields[f].name, gzd_types[t].fields[g].name) == 0) clash++;
        }
    CHECK(clash == 0);
}

int main(void)
{
    if (gz_sc_init() != GZ_SC_OK)
        return 1;
    const char *tmp = getenv("TMPDIR");
    snprintf(ROOT, sizeof ROOT, "%s/gz-diag-XXXXXX", tmp ? tmp : "/tmp");
    if (!mkdtemp(ROOT))
        return 1;
    uint8_t msk[32];
    for (int i = 0; i < 32; i++) {
        msk[i] = (uint8_t)(i * 7 + 1);
        CHAIN[i] = (uint8_t)(0xf0 ^ i);
    }
    memset(VID, 0x11, 16);
    uint8_t seed[64] = {0};
    gz_sc_vault_t *v = NULL;
    if (gz_sc_vault_new(CHAIN, VID, msk, seed, &v) != GZ_SC_OK)
        return 1;
    DSK = gz_sc_salloc(32);
    if (gz_sc_diag_keypair(v, DSK, DPK) != GZ_SC_OK)
        return 1;
    gz_sc_vault_free(v);

    test_field_names();
    test_off();
    test_kinds();
    test_held();
    test_flush();
    test_blocks();
    test_cut();
    test_forged();
    test_rotate();
    test_kill();
    test_failure(); /* last: a failure ends tracing for the process's run */
    /* DG-T20 */
    CHECK(gzp_diag_default_on("mainnet") == 0);
    CHECK(gzp_diag_default_on("signet") == gzp_diag_build_default());
    gz_sc_sfree(DSK);
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", ROOT);
    if (system(cmd) != 0)
        printf("could not remove %s\n", ROOT);
    return check_done();
}

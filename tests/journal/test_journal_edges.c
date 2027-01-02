/* Boundaries and rarely taken paths of the journal, added after mutation
 * testing showed them unchecked: constants, exact limits, failures inside an
 * open (creating the file, cutting a tail), the reader's re-check of durable
 * bytes, and the writer's argument checks. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __linux__
#include <dirent.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "../check.h"
#include "harness.h"

#define HL GZ_JOURNAL_HEADER_LEN
#define ML GZ_JOURNAL_MARK_LEN
#define C0 (HL + 2 * ML) /* a fresh journal: header, incarnation, mark */

static size_t small(uint8_t *out, uint64_t at, uint8_t kind, uint64_t inc, uint64_t v)
{
    return gz_journal_encode_small(out, h_salt, at, kind, inc, v);
}

static size_t one_batch(uint8_t *out, uint64_t at, uint64_t inc, uint64_t seq, uint32_t type, size_t len)
{
    static uint8_t zero[64];
    gz_record_t r = {type, {zero, len}};
    return gz_journal_encode_batch(out, h_salt, at, (gz_batch_id_t){inc, seq}, &r, 1);
}

static gz_journal_t *open_on(memfs_t *fs, uint64_t soft, uint64_t hard, uint64_t unsynced,
                             gz_journal_status_t *st, gz_journal_open_info_t *info)
{
    gz_journal_t *j = NULL;
    gz_journal_config_t cfg = {H_DIR, gz_journal_chain_signet, 3, &fs->os, soft, hard, unsynced, 0, 0, NULL, NULL};
    *st = gz_journal_open(&j, &cfg, info);
    if (j) gz_journal_attach(j, NULL, NULL, NULL); /* nobody confirms */
    return j;
}

static gz_journal_status_t save_n(gz_journal_t *j, uint64_t inc, uint64_t seq, size_t len, uint32_t type)
{
    static uint8_t buf[256];
    gz_record_t r = {type, {buf, len}};
    gz_action_t a = {.kind = GZ_ACTION_SAVE};
    a.u.save.batch = (gz_batch_id_t){inc, seq};
    a.u.save.records = &r;
    a.u.save.n_records = 1;
    return gz_journal_save(j, &a);
}

static uint64_t marks_in(memfs_t *fs)
{
    size_t len;
    const uint8_t *d = memfs_get(fs, H_JOURNAL, &len);
    gz_journal_scan_t s;
    gz_journal_scan(d, len, gz_journal_chain_signet, &s, NULL, NULL);
    return s.n_marks;
}

static void test_constants(void)
{
    static const uint8_t mainnet[32] = {
        0x6f, 0xe2, 0x8c, 0x0a, 0xb6, 0xf1, 0xb3, 0x72, 0xc1, 0xa6, 0xa2, 0x46, 0xae, 0x63, 0xf7, 0x4f,
        0x93, 0x1e, 0x83, 0x65, 0xe1, 0x5a, 0x08, 0x9c, 0x68, 0xd6, 0x19, 0x00, 0x00, 0x00, 0x00, 0x00};
    CHECK(memcmp(gz_journal_chain_mainnet, mainnet, 32) == 0); /* the genesis block hash */
    static const char *const names[] = {"ok", "argument", "io", "locked", "header", "network",
                                        "corrupt", "order", "unknown_record", "full", "too_large",
                                        "sequence", "guard", "no_memory", "failed", "marker",
                                        "incarnation"};
    for (int s = 0; s <= GZ_JOURNAL_ERR_INCARNATION; s++)
        CHECK(strcmp(gz_journal_status_name((gz_journal_status_t)s), names[s]) == 0);
    CHECK(strcmp(gz_journal_status_name((gz_journal_status_t)(GZ_JOURNAL_ERR_NOT_THIS_WALLET + 1)), "?") == 0);
    /* Every type of spec section 9, and none of its odd neighbours. */
    static const uint32_t known[] = {
        0x00040002, 0x00040004, 0x00040006, 0x0004000a, 0x00010002, 0x00010004, 0x00010006,
        0x00010008, 0x0001000a, 0x0001000c, 0x0001000e, 0x00010010, 0x00010012, 0x00010014,
        0x00010016, 0x00020002, 0x00020004, 0x00020006, 0x00020008, 0x0002000a, 0x0002000c,
        0x0002000e, 0x00030002, 0x00030004, 0x00030006, 0x0004000c, 0x0004000e, 0x00010018,
        0x00040012,   /* restore_dated (journal.md 9): a restored member's journal holds one */
        0x0001001c,   /* seat_key (K1, journal.md 9.1): a member's journal holds one after its first ready */
        0x00010020,   /* watch_dropped (journal.md 9.1; re-reviews of #137, round 4) */
        /* Exit and Watch (journal.md 9.1): the types the host's exit engines write (P5 step 4). */
        0x00070002, 0x00070004, 0x00070006, 0x0007000c, 0x00070010, 0x00070012, 0x00070014, 0x00070016, 0x00070024, 0x00080002,
        /* Local API, area 0x000d (journal.md 9): the Slice 1 rows (F6). */
        0x000d0002, 0x000d0004, 0x000d0006, 0x000d0008, 0x000d000a, 0x000d000c, 0x000d000e, 0x000d0010, 0x000d0012, 0x000d0014, 0x000d0016, 0x000d0024,
        /* Channel, area 0x0005 (journal.md 9.2; SL2-E1a) */
        0x00050002, 0x00050004, 0x00050006, 0x00050008, 0x0005000a, 0x0005000c, 0x0005000e, 0x00050010,
        0x00050012, 0x00050014, 0x00050018,
        0x00030008,   /* tree_profile (journal.md 9.4): a member's journal holds one from Live on; without it here no start
                       * after that was possible */
        0x0003000a};  /* funding_guard (spec/exit.md C-9): a restart after a factory went Live reads it */
    for (size_t i = 0; i < sizeof known / sizeof known[0]; i++)
        CHECK(gz_journal_type_known(known[i]) == 1 && gz_journal_type_known(known[i] + 1) == 0);
    CHECK(gz_journal_type_known(0x00040008) == 0 && gz_journal_type_known(0x0001001a) == 0 &&
          gz_journal_type_known(0x00040010) == 0);
    CHECK(gz_journal_type_known(0x00050000) == 0 && gz_journal_type_known(0x0005001a) == 0 &&
          gz_journal_type_known(0x00060000) == 0 && gz_journal_type_known(0x00060012) == 0 &&
          gz_journal_type_known(0x00060003) == 0);
    /* SL2-E2b: chan_spend and the payment records */
    CHECK(gz_journal_type_known(0x00050016) == 1);
    for (uint32_t t = 0x00060002; t <= 0x00060010; t += 2) CHECK(gz_journal_type_known(t) == 1);
    /* journal.md 9.3 (Slice 5 piece 3): P8 to P12, every one anchored; 0x00060012 skipped */
    for (uint32_t t = 0x00060014; t <= 0x0006001c; t += 2)
        CHECK(gz_journal_type_known(t) == 1 && gz_journal_type_anchored(t) == 1);
    CHECK(gz_journal_type_known(0x0006001e) == 0 && gz_journal_type_known(0x00060015) == 0);
    CHECK(gz_journal_type_anchored(0x00050016) == 1 && gz_journal_type_anchored(0x00060002) == 1 &&
          gz_journal_type_anchored(0x00060004) == 1 && gz_journal_type_anchored(0x00060008) == 1 &&
          gz_journal_type_anchored(0x0006000a) == 1);
    CHECK(gz_journal_type_anchored(0x00060006) == 0 && gz_journal_type_anchored(0x0006000c) == 0 &&
          gz_journal_type_anchored(0x0006000e) == 0 && gz_journal_type_anchored(0x00060010) == 0);
    /* journal.md 9.2's Anchored column: channel_open, penalty_record, S5, S1, S2, S3, S4 yes;
     * local_secret, refused, channel_status no. */
    {
        static const uint32_t anchored[] = {0x00050002, 0x00050004, 0x00050006, 0x00050008, 0x0005000a,
                                            0x0005000c, 0x0005000e, 0x00050018};
        static const uint32_t not_anchored[] = {0x00050000, 0x00050010, 0x00050012, 0x00050014, 0x00050003,
                                                0x0005000d, 0x00040002, 0x00030002};
        for (size_t i = 0; i < sizeof anchored / sizeof anchored[0]; i++)
            CHECK(gz_journal_type_anchored(anchored[i]) == 1);
        for (size_t i = 0; i < sizeof not_anchored / sizeof not_anchored[0]; i++)
            CHECK(gz_journal_type_anchored(not_anchored[i]) == 0);
        CHECK(gz_journal_type_anchored(GZ_RECORD_GUARD) == 1 && gz_journal_type_anchored(0x00020008) == 1);
    }
    /* Exit records nothing writes yet stay unknown: a journal holding one stops the start. */
    CHECK(gz_journal_type_known(0x00070008) == 0 && gz_journal_type_known(0x0007000a) == 0 &&
          gz_journal_type_known(0x0007000e) == 0 && gz_journal_type_known(0x0007001c) == 0 &&
          gz_journal_type_known(0x00070018) == 0 && gz_journal_type_known(0x00080004) == 0);
    CHECK(gz_journal_type_known(0x7e570000) == 1 && gz_journal_type_known(0x7e56ffff) == 0 &&
          gz_journal_type_known(0x7e580000) == 1 && gz_journal_type_known(0x7e5a0004) == 1 &&
          gz_journal_type_known(0x7e5b0000) == 0);
}

static void test_scan_edges(void)
{
    uint8_t d[600];
    size_t n = gz_journal_encode_header(d, gz_journal_chain_signet, h_salt);
    gz_journal_scan_t s;
    /* Incarnations above 2^32 (the high word counts). */
    uint64_t big = 0x100000005ull;
    n += small(d + n, n, 1, big, 0);
    n += one_batch(d + n, n, big, 1, 0x7e570001, 3);
    n += small(d + n, n, 3, big, n);
    CHECK(gz_journal_scan(d, n, gz_journal_chain_signet, &s, NULL, NULL) == GZ_JOURNAL_OK &&
          s.verdict == GZ_JOURNAL_CLEAN && s.highest_incarnation == big);
    CHECK(s.n_incarnations == 1 && s.n_batches == 1 && s.n_marks == 1 && s.n_records == 1 &&
          s.file_end == n && s.valid_end == n);
    /* A mark found at V + 1 exactly. */
    size_t v = n;
    d[n++] = 0xee;
    n += small(d + n, n, 3, big, n);
    CHECK(gz_journal_scan(d, n, gz_journal_chain_signet, &s, NULL, NULL) == GZ_JOURNAL_ERR_CORRUPT &&
          s.error_at == v && s.mark_at == v + 1);
    /* A length of 16 with a correct check over its 20 bytes: invalid. */
    n = v;
    uint8_t *e = d + n;
    memset(e, 0, 20 + GZ_JOURNAL_CHECK_LEN);
    e[3] = 16; e[4] = 2;
    gz_journal_entry_check(h_salt, n, e, 20, e + 20);
    CHECK(gz_journal_scan(d, n + 20 + GZ_JOURNAL_CHECK_LEN, gz_journal_chain_signet, &s, NULL, NULL) == GZ_JOURNAL_OK &&
          s.verdict == GZ_JOURNAL_TORN && s.valid_end == v);
    /* The last possible incarnation cannot be followed (and none at or
     * above 2^63 is used: contract-v2 section 8). */
    n = HL;
    n += small(d + n, n, 1, UINT64_MAX, 0);
    memfs_t fs;
    memfs_init(&fs);
    memfs_put(&fs, H_JOURNAL, d, n);
    gz_journal_status_t st;
    gz_journal_t *j = open_on(&fs, 0, 0, 0, &st, NULL);
    CHECK(st == GZ_JOURNAL_ERR_INCARNATION && j == NULL);
    memfs_free(&fs);
}

/* Exact limits: soft, hard (at open and on save), the unsynced bound. */
static void test_limit_edges(void)
{
    memfs_t fs;
    gz_journal_status_t st;
    gz_journal_open_info_t info;
    /* Fresh journal after open: 88 + 45 + 45 = 178 bytes. */
    memfs_init(&fs);
    gz_journal_t *j = open_on(&fs, C0, C0, 0, &st, &info);
    CHECK(st == GZ_JOURNAL_OK && info.soft_full && gz_journal_soft_full(j) && gz_journal_size(j) == C0);
    gz_journal_close(j);
    memfs_free(&fs);
    memfs_init(&fs);
    j = open_on(&fs, C0 + 1, C0 - 1, 0, &st, &info);
    CHECK(st == GZ_JOURNAL_ERR_FULL && j == NULL);
    memfs_free(&fs);
    memfs_init(&fs);
    j = open_on(&fs, C0 + 1, 500, 0, &st, &info);
    CHECK(st == GZ_JOURNAL_OK && !info.soft_full && !gz_journal_soft_full(j));
    gz_journal_close(j);
    /* A file larger than the hard limit is refused before it is read, even
     * when cutting its tail would make room; one of exactly the limit is not. */
    size_t len;
    const uint8_t *cur = memfs_get(&fs, H_JOURNAL, &len);
    uint8_t *copy = calloc(1, len + 200);
    memcpy(copy, cur, len);
    for (unsigned z = 2 * ML; z <= 2 * ML + 26; z += 26) {
        memfs_put(&fs, H_JOURNAL, copy, len + (size_t)z);
        j = open_on(&fs, 0, len + 2 * ML, 0, &st, &info);
        CHECK(z != 2 * ML ? st == GZ_JOURNAL_ERR_FULL && j == NULL
                          : st == GZ_JOURNAL_OK && info.cut_bytes == 2 * ML);
        gz_journal_close(j);
    }
    free(copy);
    memfs_free(&fs);

    /* A batch fits exactly with its mark; one byte less of room and it does not. */
    for (int room = 0; room < 2; room++) {
        memfs_init(&fs);
        uint64_t batch = 4 + 17 + 4 + 8 + 10 + GZ_JOURNAL_CHECK_LEN; /* 59 */
        j = open_on(&fs, 0, C0 + batch + ML - (uint64_t)room, 0, &st, NULL);
        CHECK(st == GZ_JOURNAL_OK);
        gz_journal_status_t s = save_n(j, 1, 1, 10, 0x7e570001);
        CHECK(room ? s == GZ_JOURNAL_ERR_FULL && gz_journal_size(j) == C0
                   : s == GZ_JOURNAL_OK && gz_journal_flush(j) == GZ_JOURNAL_OK);
        gz_journal_close(j);
        memfs_free(&fs);
    }

    /* The unsynced bound: two batches of 59 bytes fill 118 exactly and stay
     * unsynced; a third passes it and makes the first two durable first. */
    memfs_init(&fs);
    j = open_on(&fs, 0, 0, 118, &st, NULL);
    CHECK(save_n(j, 1, 1, 10, 0x7e570001) == GZ_JOURNAL_OK && save_n(j, 1, 2, 10, 0x7e570001) == GZ_JOURNAL_OK);
    CHECK(marks_in(&fs) == 1);
    CHECK(save_n(j, 1, 3, 10, 0x7e570001) == GZ_JOURNAL_OK && marks_in(&fs) == 2);
    gz_storage_reader_t rd = gz_journal_reader(j);
    gz_stored_batch_t sb;
    int k = 0;
    while (rd.next(rd.ctx, &sb)) k++;
    CHECK(k == 2 && gz_journal_pending(j) == 3);
    CHECK(gz_journal_flush(j) == GZ_JOURNAL_OK && marks_in(&fs) == 3 && gz_journal_pending(j) == 0);
    gz_journal_close(j);
    memfs_free(&fs);
    /* With the default bound, saves alone never sync. */
    memfs_init(&fs);
    j = open_on(&fs, 0, 0, 0, &st, NULL);
    for (uint64_t s = 1; s <= 32; s++) CHECK(save_n(j, 1, s, 200, 0x7e570001) == GZ_JOURNAL_OK);
    CHECK(marks_in(&fs) == 1);
    /* A 33rd unconfirmed batch is more than the runner can issue. */
    CHECK(save_n(j, 1, 33, 1, 0x7e570001) == GZ_JOURNAL_ERR_SEQUENCE && gz_journal_failed(j));
    gz_journal_close(j);
    memfs_free(&fs);
}

static void test_save_arguments(void)
{
    memfs_t fs;
    gz_journal_status_t st;
    memfs_init(&fs);
    gz_journal_t *j = open_on(&fs, 0, 0, 0, &st, NULL);
    CHECK(gz_journal_save(NULL, NULL) == GZ_JOURNAL_ERR_ARGUMENT);
    CHECK(gz_journal_save(j, NULL) == GZ_JOURNAL_ERR_ARGUMENT && gz_journal_failed(j));
    gz_journal_close(j);
    j = open_on(&fs, 0, 0, 0, &st, NULL);
    gz_action_t send = {.kind = GZ_ACTION_SEND};
    CHECK(gz_journal_save(j, &send) == GZ_JOURNAL_ERR_ARGUMENT && gz_journal_failed(j));
    gz_journal_close(j);
    j = open_on(&fs, 0, 0, 0, &st, NULL);
    gz_action_t a = {.kind = GZ_ACTION_SAVE};
    a.u.save.batch = (gz_batch_id_t){gz_journal_incarnation(j), 1};
    a.u.save.n_records = 2; /* and no records */
    CHECK(gz_journal_save(j, &a) != GZ_JOURNAL_OK && gz_journal_failed(j));
    gz_journal_close(j);
    j = open_on(&fs, 0, 0, 0, &st, NULL);
    gz_record_t r = {0x7e570001, {NULL, 3}}; /* a length with no bytes */
    a.u.save.batch = (gz_batch_id_t){gz_journal_incarnation(j), 1};
    a.u.save.records = &r;
    a.u.save.n_records = 1;
    CHECK(gz_journal_save(j, &a) == GZ_JOURNAL_ERR_ARGUMENT && gz_journal_failed(j));
    gz_journal_close(j);
    /* A record longer than an entry may be. */
    j = open_on(&fs, 0, 0, 0, &st, NULL);
    static uint8_t one;
    r.bytes.data = &one;
    r.bytes.len = (size_t)GZ_JOURNAL_ENTRY_MAX + 1;
    CHECK(gz_journal_batch_size(&r, 1) == 0);
    a.u.save.batch = (gz_batch_id_t){gz_journal_incarnation(j), 1};
    size_t before;
    memfs_get(&fs, H_JOURNAL, &before);
    CHECK(gz_journal_save(j, &a) == GZ_JOURNAL_ERR_TOO_LARGE && gz_journal_failed(j));
    size_t after;
    memfs_get(&fs, H_JOURNAL, &after);
    CHECK(before == after);
    CHECK(gz_journal_flush(j) == GZ_JOURNAL_ERR_FAILED && gz_journal_flush(NULL) == GZ_JOURNAL_ERR_ARGUMENT);
    gz_journal_close(j);
    gz_journal_close(NULL);
    /* Guards with no epochs and with 256 epochs are guards. */
    static uint8_t g[66 + 255 * 8];
    for (int epochs = 0; epochs <= 256; epochs += 256) {
        j = open_on(&fs, 0, 0, 0, &st, NULL);
        h_guard_bytes(g, 4);
        g[48] = (uint8_t)(epochs >> 8);
        g[49] = (uint8_t)epochs;
        gz_record_t gr = {GZ_RECORD_GUARD, {g, GZ_GUARD_MIN_LEN + 8 * (size_t)epochs}};
        a.u.save.batch = (gz_batch_id_t){gz_journal_incarnation(j), 1};
        a.u.save.records = &gr;
        CHECK(gz_journal_save(j, &a) == GZ_JOURNAL_OK && gz_journal_flush(j) == GZ_JOURNAL_OK);
        size_t glen;
        CHECK(memfs_get(&fs, H_GUARD, &glen) && glen == gr.bytes.len + 8);
        gz_journal_close(j);
    }
    /* Arguments of open. */
    gz_journal_t *jj;
    gz_journal_config_t cfg = {H_DIR, NULL, 3, &fs.os, 0, 0, 0, 0, 0, NULL, NULL};
    CHECK(gz_journal_open(&jj, &cfg, NULL) == GZ_JOURNAL_ERR_ARGUMENT && jj == NULL);
    cfg.chain = gz_journal_chain_signet;
    cfg.dir = NULL;
    CHECK(gz_journal_open(&jj, &cfg, NULL) == GZ_JOURNAL_ERR_ARGUMENT && jj == NULL);
    memfs_free(&fs);
}

/* The runner refuses a confirmation: the journal stops too. */
static void test_runner_refusal(void)
{
    h_t *h = calloc(1, sizeof *h);
    memfs_init(&h->fs);
    CHECK(h_open(h, NULL) == GZ_JOURNAL_OK);
    h_step(h);
    gz_runner_storage_failed(&h->runner);
    CHECK(gz_journal_flush(h->j) == GZ_JOURNAL_ERR_FAILED && gz_journal_failed(h->j) == 1 && !h->confirmed[0]);
    CHECK(gz_journal_flush(h->j) == GZ_JOURNAL_ERR_FAILED);
    h_close(h);
    memfs_free(&h->fs);
    free(h);
}

/* Durable bytes changed or lost behind the journal's back: the reader fails
 * the journal and the runner instead of yielding less. */
static void test_reader_recheck(void)
{
    for (int how = 0; how < 3; how++) {
        h_t *h = calloc(1, sizeof *h);
        memfs_init(&h->fs);
        CHECK(h_open(h, NULL) == GZ_JOURNAL_OK);
        gz_journal_attach(h->j, NULL, NULL, NULL);
        CHECK(save_n(h->j, 1, 1, 5, 0x7e570001) == GZ_JOURNAL_OK && gz_journal_flush(h->j) == GZ_JOURNAL_OK);
        gz_journal_attach(h->j, &h->runner, NULL, NULL);
        size_t len;
        const uint8_t *cur = memfs_get(&h->fs, H_JOURNAL, &len);
        uint8_t *d = malloc(len);
        memcpy(d, cur, len);
        if (how == 0) d[C0 + 8] ^= 1;              /* inside the batch */
        if (how == 1) len = C0 + 10;                /* cut inside it */
        if (how == 2) d[C0 + 4] = 3;               /* now a mark-kind entry */
        memfs_put(&h->fs, H_JOURNAL, d, len);
        gz_storage_reader_t rd = gz_journal_reader(h->j);
        gz_stored_batch_t sb;
        CHECK(rd.next(rd.ctx, &sb) == 0 && gz_journal_failed(h->j) && gz_runner_failed(&h->runner));
        free(d);
        h_close(h);
        memfs_free(&h->fs);
        free(h);
    }
}

static void test_open_points(void)
{
    uint8_t torn[512];
    /* (The same points crashed instead of failed: test_journal_crash.c.) */
    size_t n = gz_journal_encode_header(torn, gz_journal_chain_signet, h_salt);
    n += small(torn + n, n, 1, 1, 0);
    n += small(torn + n, n, 3, 1, n);
    n += one_batch(torn + n, n, 1, 1, 0x7e570001, 4);
    n += small(torn + n, n, 3, 1, n);
    n += one_batch(torn + n, n, 1, 2, 0x7e570001, 4) - 5; /* torn */
    int runs = 0;
    for (int seeded = 0; seeded < 2; seeded++) {
        runs += open_points(seeded ? torn : NULL, n, 0, MEMFS_LOSE);
    }
    printf("  open failure points: %d runs\n", runs);
    CHECK(runs >= 15); /* 10 points creating, 6 cutting */
}

/* Found by the second mutation run: descriptors, index growth past 64
 * batches, reads that return little, a lone batch over the unsynced bound,
 * another valid batch where a durable one was, and a refused open that must
 * leave the file as it was. */
static void test_more(void)
{
    memfs_t fs;
    gz_journal_status_t st;
    gz_journal_open_info_t info;
    memfs_init(&fs);
    gz_journal_t *j = open_on(&fs, 0, 0, 0, &st, NULL);
    CHECK(st == GZ_JOURNAL_OK && memfs_open_fds(&fs) == 2); /* journal and lock */
    static uint8_t g[66];
    h_guard_bytes(g, 1);
    gz_record_t gr = {GZ_RECORD_GUARD, {g, 66}};
    gz_action_t a = {.kind = GZ_ACTION_SAVE};
    a.u.save.batch = (gz_batch_id_t){1, 1};
    a.u.save.records = &gr;
    a.u.save.n_records = 1;
    CHECK(gz_journal_save(j, &a) == GZ_JOURNAL_OK && gz_journal_flush(j) == GZ_JOURNAL_OK);
    CHECK(memfs_open_fds(&fs) == 2); /* the guard's temporary file is closed */
    for (uint64_t s = 2; s <= 200; s++) {
        CHECK(save_n(j, 1, s, 3, 0x7e570001) == GZ_JOURNAL_OK);
        if (s % 7 == 0 || s == 200) CHECK(gz_journal_flush(j) == GZ_JOURNAL_OK);
    }
    gz_storage_reader_t rd = gz_journal_reader(j);
    gz_stored_batch_t sb;
    uint64_t k = 0;
    while (rd.next(rd.ctx, &sb)) k += sb.id.sequence == k + 1;
    CHECK(k == 200 && !gz_journal_failed(j));
    gz_journal_close(j);
    CHECK(memfs_open_fds(&fs) == 0 && fs.bad_closes == 0);
    /* Reads that return 7 bytes at a time. */
    fs.max_read = 7;
    j = open_on(&fs, 0, 0, 0, &st, &info);
    CHECK(st == GZ_JOURNAL_OK && info.scan.n_batches == 200 && info.scan.verdict == GZ_JOURNAL_CLEAN);
    rd = gz_journal_reader(j);
    k = 0;
    while (rd.next(rd.ctx, &sb)) k += sb.id.sequence == k + 1 && sb.n_records == 1;
    CHECK(k == 200 && !gz_journal_failed(j));
    gz_journal_close(j);
    fs.max_read = 0;
    /* A refused open leaves the file as it was, and nothing open. */
    size_t before, after;
    memfs_get(&fs, H_JOURNAL, &before);
    j = open_on(&fs, 0, before + 2 * ML - 1, 0, &st, NULL);
    memfs_get(&fs, H_JOURNAL, &after);
    CHECK(st == GZ_JOURNAL_ERR_FULL && j == NULL && after == before);
    CHECK(memfs_open_fds(&fs) == 0 && fs.bad_closes == 0);
    memfs_free(&fs);

    /* One batch larger than the unsynced bound, right after an open: there
     * is nothing unsynced to make durable first, so no extra mark. */
    memfs_init(&fs);
    j = open_on(&fs, 0, 0, 40, &st, NULL);
    CHECK(save_n(j, 1, 1, 10, 0x7e570001) == GZ_JOURNAL_OK && marks_in(&fs) == 1);
    CHECK(save_n(j, 1, 2, 10, 0x7e570001) == GZ_JOURNAL_OK && marks_in(&fs) == 2);
    gz_journal_close(j);
    memfs_free(&fs);

    /* Another valid batch, shorter, written over a durable one. */
    memfs_init(&fs);
    j = open_on(&fs, 0, 0, 0, &st, NULL);
    CHECK(save_n(j, 1, 1, 20, 0x7e570001) == GZ_JOURNAL_OK && gz_journal_flush(j) == GZ_JOURNAL_OK);
    size_t len;
    const uint8_t *cur = memfs_get(&fs, H_JOURNAL, &len);
    uint8_t *d = malloc(len);
    memcpy(d, cur, len);
    one_batch(d + C0, C0, 1, 1, 0x7e570001, 2);
    memfs_put(&fs, H_JOURNAL, d, len);
    rd = gz_journal_reader(j);
    CHECK(rd.next(rd.ctx, &sb) == 0 && gz_journal_failed(j));
    free(d);
    gz_journal_close(j);
    memfs_free(&fs);
}

/* A small journal written by the journal itself (three incarnations, marked
 * and unmarked batches), cut at every length and damaged at every byte with
 * two different bit flips. The expected outcome is worked out from the entry
 * map alone: a cut is a torn tail at the entry it falls in (or clean on a
 * boundary); damage to entry k is corruption if a sync mark starts after k,
 * else a torn tail cut at k. Corruption must leave the file untouched; a cut
 * must keep exactly the bytes before k. */
static void test_every_byte(void)
{
    memfs_t fs;
    gz_journal_status_t st;
    memfs_init(&fs);
    for (uint64_t inc = 1; inc <= 3; inc++) {
        gz_journal_t *j = open_on(&fs, 0, 0, 0, &st, NULL);
        for (uint64_t s = 1; s <= 3; s++) {
            CHECK(save_n(j, inc, s, (size_t)(s * 5), 0x00020006) == GZ_JOURNAL_OK);
            if (inc < 3 && s != 2) gz_journal_flush(j);
        }
        gz_journal_close(j); /* the last batches of each run stay unmarked */
    }
    size_t len;
    const uint8_t *cur = memfs_get(&fs, H_JOURNAL, &len);
    uint8_t *orig = malloc(len), *d = malloc(len);
    memcpy(orig, cur, len);
    memfs_free(&fs);
    /* The entry map. */
    uint64_t start[128], last_mark = 0;
    size_t n = 0;
    for (uint64_t p = HL; p < len; n++) {
        start[n] = p;
        if (orig[p + 4] == GZ_JOURNAL_KIND_MARK) last_mark = p;
        p += 4 + GZ_JOURNAL_CHECK_LEN + ((uint64_t)orig[p] << 24 | (uint64_t)orig[p + 1] << 16 | (uint64_t)orig[p + 2] << 8 | orig[p + 3]);
    }
    start[n] = len;
    int bad = 0, cases = 0;
    for (size_t cut = 0; cut <= len; cut++) {
        gz_journal_open_info_t info;
        memfs_init(&fs);
        memfs_put(&fs, H_JOURNAL, orig, cut);
        gz_journal_t *j = open_on(&fs, 0, 0, 0, &st, &info);
        size_t k = 0; /* the last entry starting at or before the cut */
        while (k < n && start[k + 1] <= cut) k++;
        uint64_t v = k < n && start[k] < cut ? start[k] : cut;
        if (cut < HL) bad += st != GZ_JOURNAL_ERR_HEADER;
        else bad += st != GZ_JOURNAL_OK || info.scan.valid_end != v || info.cut_bytes != cut - v;
        gz_journal_close(j);
        memfs_free(&fs);
        cases++;
    }
    for (size_t i = 0; i < len; i++)
        for (int f = 0; f < 2; f++) {
            memcpy(d, orig, len);
            d[i] ^= f ? 0x80 : 0x01;
            gz_journal_open_info_t info;
            memfs_init(&fs);
            memfs_put(&fs, H_JOURNAL, d, len);
            gz_journal_t *j = open_on(&fs, 0, 0, 0, &st, &info);
            size_t now;
            const uint8_t *after = memfs_get(&fs, H_JOURNAL, &now);
            if (i < HL) {
                bad += st != GZ_JOURNAL_ERR_HEADER || now != len;
            } else {
                size_t k = 0;
                while (start[k + 1] <= i) k++;
                if (last_mark > start[k]) /* a mark starts after the damaged entry */
                    bad += st != GZ_JOURNAL_ERR_CORRUPT || info.scan.error_at != start[k] || now != len ||
                           memcmp(after, d, len) != 0;
                else
                    bad += st != GZ_JOURNAL_OK || info.scan.valid_end != start[k] ||
                           now != start[k] + 2 * ML || memcmp(after, orig, start[k]) != 0;
            }
            gz_journal_close(j);
            memfs_free(&fs);
            cases++;
        }
    printf("  every byte: %zu-byte journal, %zu entries, %d cuts and flips\n", len, n, cases);
    CHECK(bad == 0 && n > 15 && last_mark > HL);
    free(orig);
    free(d);
}

/* --- The sealed format, through a test seal ----------------------------------
 * The product opens its journal sealed (program/store_journal.c): every frame,
 * the header, the mark file's anchors, the guard file and the start rule go
 * through a gz_journal_seal_t. The table here is the test's own, with no
 * cryptography: a frame is length, kind, incarnation, sequence, the tag "TOY!",
 * the payload XORed with a keystream of its offset, and the clear format's
 * check under a fixed salt; the header is "TOYJRNL1", the chain and a file id.
 * Its mark file, guard file and start rule follow storage 6.3 in memory: the
 * newest anchor must name a sync mark the kept journal still has, the guard
 * file's counter must not be above the journal's newest guard record, and the
 * restore marker makes the start a restore. The tests below are the gaps the
 * generated mutants of ports/storage/journal.c showed (docs/notes/
 * generated-mutants.md): before them, no test the journal's mutation runner
 * runs opened a sealed journal at all. */

#define TOY_HL   48u
#define TOY_HEAD 25u                 /* length, kind, incarnation, sequence, "TOY!" */
#define TOY_OVER (TOY_HEAD + GZ_JOURNAL_CHECK_LEN)
#define TOY_MS   (TOY_OVER + 8u)

static const uint8_t TOY_SALT[GZ_JOURNAL_SALT_LEN] = {0x70, 0x6f, 0x79, 0x21, 9, 8, 7, 6};
static const uint8_t TOY_FID[8] = {'F', 'I', 'L', 'E', 'I', 'D', '0', '1'};

typedef struct {
    uint64_t anc_inc[64], anc_off[64];
    size_t n_anc;
    int restore_marker;            /* the mark file's newest entry is the restore marker */
    int n_restart, fail_restart;
    uint8_t guard[256];
    size_t guard_len;              /* 0: no guard file */
    int n_guard_writes;
    int rule_calls;
    uint64_t seen_highest, seen_guard;
} toy_t;

static toy_t TOY;

static void t_put32(uint8_t *p, uint32_t v)
{
    for (int i = 3; i >= 0; i--, v >>= 8) p[i] = (uint8_t)v;
}
static void t_put64(uint8_t *p, uint64_t v)
{
    for (int i = 7; i >= 0; i--, v >>= 8) p[i] = (uint8_t)v;
}
static uint32_t t_get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static uint64_t t_get64(const uint8_t *p) { return (uint64_t)t_get32(p) << 32 | t_get32(p + 4); }
static uint8_t toy_ks(uint64_t off, size_t i) { return (uint8_t)h_mix(off * 131 + i); }

static gz_journal_status_t toy_header(void *ctx, const uint8_t *d, size_t len, const uint8_t chain[32])
{
    (void)ctx;
    if (len < TOY_HL || memcmp(d, "TOYJRNL1", 8) != 0) return GZ_JOURNAL_ERR_HEADER;
    if (memcmp(d + 8, chain, 32) != 0) return GZ_JOURNAL_ERR_NETWORK;
    if (memcmp(d + 40, TOY_FID, 8) != 0) return GZ_JOURNAL_ERR_NOT_THIS_WALLET;
    return GZ_JOURNAL_OK;
}

static int toy_seal(void *ctx, uint64_t off, uint8_t kind, uint64_t inc, uint64_t seq, const uint8_t *p, size_t len,
                    uint8_t *out)
{
    (void)ctx;
    t_put32(out, (uint32_t)(TOY_OVER - 4 + len));
    out[4] = kind;
    t_put64(out + 5, inc);
    t_put64(out + 13, seq);
    memcpy(out + 21, "TOY!", 4);
    for (size_t i = 0; i < len; i++) out[TOY_HEAD + i] = (uint8_t)(p[i] ^ toy_ks(off, i));
    gz_journal_entry_check(TOY_SALT, off, out, TOY_HEAD + len, out + TOY_HEAD + len);
    return 0;
}

static int toy_open(void *ctx, const uint8_t *q, uint64_t avail, uint64_t off, gz_journal_frame_t *f, uint8_t *pl,
                    size_t cap)
{
    uint8_t c[GZ_JOURNAL_CHECK_LEN];
    (void)ctx;
    if (avail < 4) return 0;
    uint64_t size = 4 + (uint64_t)t_get32(q);
    if (size < TOY_OVER || size > avail || memcmp(q + 21, "TOY!", 4) != 0) return 0;
    size_t n = (size_t)(size - TOY_OVER);
    if (n > cap) return 0;
    gz_journal_entry_check(TOY_SALT, off, q, TOY_HEAD + n, c);
    if (memcmp(c, q + TOY_HEAD + n, sizeof c) != 0) return 0;
    for (size_t i = 0; i < n; i++) pl[i] = (uint8_t)(q[TOY_HEAD + i] ^ toy_ks(off, i));
    f->kind = q[4];
    f->incarnation = t_get64(q + 5);
    f->sequence = t_get64(q + 13);
    f->size = size;
    f->payload_len = n;
    return 1;
}

static gz_journal_status_t toy_rule(void *ctx, const gz_journal_view_t *v, gz_journal_start_t *out)
{
    toy_t *t = ctx;
    t->rule_calls++;
    t->seen_highest = v->highest_incarnation;
    t->seen_guard = v->newest_guard_counter;
    *out = GZ_JOURNAL_START_OK;
    if (t->restore_marker) {
        *out = GZ_JOURNAL_START_RESTORE;
    } else if (t->n_anc) {
        uint64_t inc = t->anc_inc[t->n_anc - 1], off = t->anc_off[t->n_anc - 1];
        if (inc > v->highest_incarnation || !v->has_sync_mark(v->ctx, inc, off)) *out = GZ_JOURNAL_START_BEHIND;
    }
    if (*out == GZ_JOURNAL_START_OK && t->guard_len >= GZ_GUARD_MIN_LEN &&
        t_get64(t->guard + 40) > v->newest_guard_counter)
        *out = GZ_JOURNAL_START_BEHIND;
    return GZ_JOURNAL_OK;
}

static int toy_restart(void *ctx)
{
    toy_t *t = ctx;
    t->n_restart++;
    if (t->fail_restart) return -1;
    t->restore_marker = 1;
    return 0;
}

static int toy_anchor(void *ctx, uint64_t inc, uint64_t off)
{
    toy_t *t = ctx;
    if (t->n_anc == 64) return -1;
    t->anc_inc[t->n_anc] = inc;
    t->anc_off[t->n_anc++] = off;
    t->restore_marker = 0;
    return 0;
}

static int toy_guard_write(void *ctx, const uint8_t *rec, size_t len)
{
    toy_t *t = ctx;
    if (len > sizeof t->guard) return -1;
    memcpy(t->guard, rec, len);
    t->guard_len = len;
    t->n_guard_writes++;
    return 0;
}

static int toy_guard_read(void *ctx, uint8_t **rec, size_t *len)
{
    toy_t *t = ctx;
    *rec = NULL;
    *len = 0;
    if (!t->guard_len) return 0;
    *rec = malloc(t->guard_len);
    if (!*rec) return -1;
    memcpy(*rec, t->guard, t->guard_len);
    *len = t->guard_len;
    return 1;
}

static gz_journal_seal_t toy_table(void)
{
    gz_journal_seal_t t;
    memset(&t, 0, sizeof t);
    t.header_len = TOY_HL;
    t.overhead = TOY_OVER;
    t.mark_size = TOY_MS;
    t.mark_length = TOY_MS - 4;
    t.header_open = toy_header;
    t.frame_seal = toy_seal;
    t.frame_open = toy_open;
    t.start_rule = toy_rule;
    t.mark_restart = toy_restart;
    t.anchor = toy_anchor;
    t.guard_write = toy_guard_write;
    t.guard_read = toy_guard_read;
    t.ctx = &TOY;
    return t;
}

/* A new sealed journal as set-up makes it: the header alone. */
static void toy_new(memfs_t *fs, const char *path)
{
    uint8_t h[TOY_HL];
    memcpy(h, "TOYJRNL1", 8);
    memcpy(h + 8, gz_journal_chain_signet, 32);
    memcpy(h + 40, TOY_FID, 8);
    memfs_put(fs, path, h, sizeof h);
}

static gz_journal_t *toy_open_journal(memfs_t *fs, const gz_journal_seal_t *t, gz_journal_status_t *st,
                                      gz_journal_open_info_t *info)
{
    gz_journal_t *j = NULL;
    gz_journal_config_t cfg = {H_DIR, gz_journal_chain_signet, 3, &fs->os, 0, 0, 0, 0, 0, NULL, NULL};
    *st = gz_journal_open_sealed(&j, &cfg, t, info);
    if (j) gz_journal_attach(j, NULL, NULL, NULL);
    return j;
}

static gz_journal_status_t toy_save(gz_journal_t *j, uint64_t inc, uint64_t seq, const gz_record_t *r, size_t n)
{
    gz_action_t a = {.kind = GZ_ACTION_SAVE};
    a.u.save.batch = (gz_batch_id_t){inc, seq};
    a.u.save.records = r;
    a.u.save.n_records = n;
    return gz_journal_save(j, &a);
}

/* 1 if a valid sync mark of `inc` naming its own offset starts at `off`. */
static int toy_mark_at(memfs_t *fs, uint64_t inc, uint64_t off)
{
    size_t len;
    const uint8_t *d = memfs_get(fs, H_JOURNAL, &len);
    uint8_t pl[8];
    gz_journal_frame_t f;
    if (!d || off >= len || !toy_open(NULL, d + off, len - off, off, &f, pl, sizeof pl)) return 0;
    return f.kind == GZ_JOURNAL_KIND_MARK && f.incarnation == inc && f.payload_len == 8 && t_get64(pl) == off &&
           f.size == TOY_MS;
}

static const uint8_t TOY_SECRET[] = "member secret: 21000 sat";
#define TOY_SECRET_LEN (sizeof TOY_SECRET - 1)

/* Batches 1 to 3 of incarnation `inc`: a plain record, an exposure (anchored),
 * a guard record of counter `gc`. */
static int toy_three(gz_journal_t *j, uint64_t inc, uint64_t gc)
{
    static uint8_t g[66];
    h_guard_bytes(g, gc);
    gz_record_t r1[2] = {{0x7e570001, {TOY_SECRET, TOY_SECRET_LEN}}, {0x7e570002, {NULL, 0}}};
    gz_record_t r2 = {0x00020006 /* exposure */, {TOY_SECRET, 7}};
    gz_record_t r3 = {GZ_RECORD_GUARD, {g, sizeof g}};
    return toy_save(j, inc, 1, r1, 2) == GZ_JOURNAL_OK && toy_save(j, inc, 2, &r2, 1) == GZ_JOURNAL_OK &&
           toy_save(j, inc, 3, &r3, 1) == GZ_JOURNAL_OK;
}

static int toy_contains(memfs_t *fs, const uint8_t *s, size_t n)
{
    size_t len;
    const uint8_t *d = memfs_get(fs, H_JOURNAL, &len);
    for (size_t i = 0; d && i + n <= len; i++)
        if (memcmp(d + i, s, n) == 0) return 1;
    return 0;
}

/* What a sealed journal keeps comes back as it was saved, across a reopen;
 * the anchored batch is anchored at the sync mark that covers it; the guard
 * record reaches the guard file and, at the next start, the start rule. */
static void test_sealed_round_trip(void)
{
    memfs_t fs;
    gz_journal_status_t st;
    gz_journal_open_info_t info;
    gz_journal_seal_t t = toy_table();
    memset(&TOY, 0, sizeof TOY);
    memfs_init(&fs);
    toy_new(&fs, H_JOURNAL);
    gz_journal_t *j = toy_open_journal(&fs, &t, &st, &info);
    CHECK(st == GZ_JOURNAL_OK && info.incarnation == 1 && !info.created && !info.restored);
    CHECK(TOY.rule_calls == 1 && TOY.seen_highest == 0 && TOY.seen_guard == 0);
    size_t len;
    memfs_get(&fs, H_JOURNAL, &len);
    CHECK(len == TOY_HL + 2 * TOY_MS && toy_mark_at(&fs, 1, TOY_HL + TOY_MS));
    CHECK(toy_three(j, 1, 7));
    CHECK(gz_journal_flush(j) == GZ_JOURNAL_OK && !gz_journal_failed(j));
    memfs_get(&fs, H_JOURNAL, &len);
    /* One anchor for the group, naming the mark that ends the file. */
    CHECK(TOY.n_anc == 1 && TOY.anc_inc[0] == 1 && TOY.anc_off[0] == len - TOY_MS &&
          toy_mark_at(&fs, 1, len - TOY_MS));
    CHECK(TOY.n_guard_writes == 1 && TOY.guard_len == 66 && t_get64(TOY.guard + 40) == 7);
    CHECK(!toy_contains(&fs, TOY_SECRET, TOY_SECRET_LEN)); /* sealed: no clear payload in the file */
    gz_journal_close(j);

    j = toy_open_journal(&fs, &t, &st, &info);
    CHECK(st == GZ_JOURNAL_OK && info.incarnation == 2 && info.cut_bytes == 0 &&
          info.scan.verdict == GZ_JOURNAL_CLEAN && info.scan.n_batches == 3 && info.scan.n_marks == 2 &&
          info.scan.valid_end == len);
    CHECK(TOY.rule_calls == 2 && TOY.seen_highest == 1 && TOY.seen_guard == 7);
    if (!j) return; /* failed above: nothing to read */
    gz_storage_reader_t rd = gz_journal_reader(j);
    gz_stored_batch_t sb;
    int ok = rd.next(rd.ctx, &sb) && sb.id.incarnation == 1 && sb.id.sequence == 1 && sb.n_records == 2 &&
             sb.records[0].type == 0x7e570001 && sb.records[0].bytes.len == TOY_SECRET_LEN &&
             memcmp(sb.records[0].bytes.data, TOY_SECRET, TOY_SECRET_LEN) == 0 &&
             sb.records[1].type == 0x7e570002 && sb.records[1].bytes.len == 0;
    ok = ok && rd.next(rd.ctx, &sb) && sb.id.sequence == 2 && sb.n_records == 1 && sb.records[0].type == 0x00020006 &&
         sb.records[0].bytes.len == 7 && memcmp(sb.records[0].bytes.data, TOY_SECRET, 7) == 0;
    ok = ok && rd.next(rd.ctx, &sb) && sb.id.sequence == 3 && sb.n_records == 1 &&
         sb.records[0].type == GZ_RECORD_GUARD && sb.records[0].bytes.len == 66;
    CHECK(ok && !rd.next(rd.ctx, &sb) && !gz_journal_failed(j));
    /* A batch with no anchored record adds no anchor. */
    gz_record_t r = {0x7e570001, {TOY_SECRET, 3}};
    CHECK(toy_save(j, 2, 1, &r, 1) == GZ_JOURNAL_OK && gz_journal_flush(j) == GZ_JOURNAL_OK && TOY.n_anc == 1);
    gz_journal_close(j);
    CHECK(memfs_open_fds(&fs) == 0);

    /* The table's sizes must agree: a mark that is not overhead + 8 bytes. */
    gz_journal_seal_t bad = t;
    bad.mark_size = TOY_MS + 1;
    j = toy_open_journal(&fs, &bad, &st, NULL);
    CHECK(st == GZ_JOURNAL_ERR_ARGUMENT && j == NULL);
    bad = t;
    bad.overhead = TOY_OVER + 200;
    bad.mark_size = TOY_OVER + 208;
    j = toy_open_journal(&fs, &bad, &st, NULL);
    CHECK(st == GZ_JOURNAL_ERR_ARGUMENT && j == NULL);
    /* A sealed journal that is missing is not created. */
    memfs_free(&fs);
    memfs_init(&fs);
    j = toy_open_journal(&fs, &t, &st, NULL);
    CHECK(st == GZ_JOURNAL_ERR_HEADER && j == NULL && memfs_get(&fs, H_JOURNAL, &len) == NULL);
    memfs_free(&fs);
}

/* Hostile and broken files: damage before the last sync mark is corruption,
 * refused with the file untouched (a torn-tail cut there would drop durable,
 * confirmed batches); damage after it is a torn tail, cut; a journal put back
 * from an older copy fails the start rule (its anchor is gone). */
static void test_sealed_damage(void)
{
    memfs_t fs;
    gz_journal_status_t st;
    gz_journal_open_info_t info;
    gz_journal_seal_t t = toy_table();
    memset(&TOY, 0, sizeof TOY);
    memfs_init(&fs);
    toy_new(&fs, H_JOURNAL);
    gz_journal_t *j = toy_open_journal(&fs, &t, &st, NULL);
    CHECK(st == GZ_JOURNAL_OK && toy_three(j, 1, 5) && gz_journal_flush(j) == GZ_JOURNAL_OK);
    gz_journal_close(j);
    size_t len;
    const uint8_t *cur = memfs_get(&fs, H_JOURNAL, &len);
    uint8_t *good = malloc(len + 64), *d = malloc(len + 64);
    memcpy(good, cur, len);
    toy_t saved = TOY;

    /* A flipped byte in the first batch's payload: a sync mark follows. */
    uint64_t first = TOY_HL + 2 * TOY_MS;
    memcpy(d, good, len);
    d[first + TOY_HEAD + 3] ^= 0x40;
    memfs_put(&fs, H_JOURNAL, d, len);
    j = toy_open_journal(&fs, &t, &st, &info);
    size_t now;
    cur = memfs_get(&fs, H_JOURNAL, &now);
    CHECK(st == GZ_JOURNAL_ERR_CORRUPT && j == NULL && info.scan.error_at == first &&
          info.scan.mark_at > first && now == len && memcmp(cur, d, len) == 0);

    /* A torn tail: part of a frame after the last mark. */
    TOY = saved;
    memcpy(d, good, len);
    memcpy(d + len, good + first, 30);
    memfs_put(&fs, H_JOURNAL, d, len + 30);
    j = toy_open_journal(&fs, &t, &st, &info);
    CHECK(st == GZ_JOURNAL_OK && info.cut_bytes == 30 && info.scan.verdict == GZ_JOURNAL_TORN &&
          info.scan.n_batches == 3 && info.scan.valid_end == len);
    gz_journal_close(j);

    /* The journal of before the anchored batch, put back. */
    memfs_free(&fs);
    memset(&TOY, 0, sizeof TOY);
    memfs_init(&fs);
    toy_new(&fs, H_JOURNAL);
    j = toy_open_journal(&fs, &t, &st, NULL);
    gz_record_t r = {0x7e570001, {TOY_SECRET, 5}};
    CHECK(st == GZ_JOURNAL_OK && toy_save(j, 1, 1, &r, 1) == GZ_JOURNAL_OK && gz_journal_flush(j) == GZ_JOURNAL_OK);
    CHECK(TOY.n_anc == 0);
    cur = memfs_get(&fs, H_JOURNAL, &len);
    memcpy(d, cur, len);
    size_t old_len = len;
    gz_record_t ra = {0x00020008 /* round_signed */, {TOY_SECRET, 9}};
    CHECK(toy_save(j, 1, 2, &ra, 1) == GZ_JOURNAL_OK && gz_journal_flush(j) == GZ_JOURNAL_OK && TOY.n_anc == 1);
    gz_journal_close(j);
    memfs_put(&fs, H_JOURNAL, d, old_len);
    j = toy_open_journal(&fs, &t, &st, NULL);
    cur = memfs_get(&fs, H_JOURNAL, &now);
    CHECK(st == GZ_JOURNAL_ERR_BEHIND && j == NULL && now == old_len);
    /* The same rollback with a guard: the guard file is ahead of the copy. */
    memfs_free(&fs);
    memset(&TOY, 0, sizeof TOY);
    memfs_init(&fs);
    toy_new(&fs, H_JOURNAL);
    j = toy_open_journal(&fs, &t, &st, NULL);
    static uint8_t g1[66], g2[66];
    h_guard_bytes(g1, 3);
    h_guard_bytes(g2, 4);
    gz_record_t rg1 = {GZ_RECORD_GUARD, {g1, 66}}, rg2 = {GZ_RECORD_GUARD, {g2, 66}};
    CHECK(toy_save(j, 1, 1, &rg1, 1) == GZ_JOURNAL_OK && gz_journal_flush(j) == GZ_JOURNAL_OK);
    cur = memfs_get(&fs, H_JOURNAL, &len);
    memcpy(d, cur, len);
    old_len = len;
    toy_t at_copy = TOY;
    CHECK(toy_save(j, 1, 2, &rg2, 1) == GZ_JOURNAL_OK && gz_journal_flush(j) == GZ_JOURNAL_OK &&
          t_get64(TOY.guard + 40) == 4);
    gz_journal_close(j);
    memfs_put(&fs, H_JOURNAL, d, old_len);
    TOY.n_anc = at_copy.n_anc; /* even a mark file rolled back with it: the guard file is not */
    memcpy(TOY.anc_off, at_copy.anc_off, sizeof TOY.anc_off);
    j = toy_open_journal(&fs, &t, &st, NULL);
    CHECK(st == GZ_JOURNAL_ERR_BEHIND && j == NULL && TOY.seen_guard == 3);
    free(good);
    free(d);
    memfs_free(&fs);
}

/* The restore marker and the import, sealed: the marker is the mark file's
 * (written only after the journals are read), the start is a restore, and the
 * node is handed the guard file, the stale-backup evidence. */
static void test_sealed_restore(void)
{
    memfs_t fs;
    gz_journal_status_t st;
    gz_journal_open_info_t info;
    gz_journal_seal_t t = toy_table();
    memset(&TOY, 0, sizeof TOY);
    memfs_init(&fs);
    toy_new(&fs, H_JOURNAL);
    gz_journal_t *j = toy_open_journal(&fs, &t, &st, NULL);
    CHECK(st == GZ_JOURNAL_OK && toy_three(j, 1, 6) && gz_journal_flush(j) == GZ_JOURNAL_OK);
    gz_journal_close(j);
    size_t blen;
    const uint8_t *cur = memfs_get(&fs, H_JOURNAL, &blen);
    uint8_t *backup = malloc(blen);
    memcpy(backup, cur, blen);

    /* mark_restored: the sealed marker, and the next start is a restore. */
    CHECK(gz_journal_mark_restored_sealed(H_DIR, gz_journal_chain_signet, &fs.os, &t, 0) == GZ_JOURNAL_OK);
    CHECK(TOY.n_restart == 1 && TOY.restore_marker);
    static uint8_t gf[66];
    h_guard_bytes(gf, 9); /* the guard file, newer than the journal */
    memcpy(TOY.guard, gf, 66);
    TOY.guard_len = 66;
    j = toy_open_journal(&fs, &t, &st, &info);
    CHECK(st == GZ_JOURNAL_OK && j != NULL && info.restored && gz_journal_restored(j) && info.incarnation == 2);
    if (!j) return; /* failed above: nothing to read */
    gz_storage_reader_t rd = gz_journal_reader(j);
    CHECK(rd.restored == 1 && rd.guard.len == 66 && rd.guard.data && memcmp(rd.guard.data, gf, 66) == 0);
    /* The guard file is the node's to write back: not replaced at the start. */
    CHECK(TOY.n_guard_writes == 1 && t_get64(TOY.guard + 40) == 9);
    gz_journal_close(j);
    /* A guard file for another chain gives the node nothing. */
    TOY.guard[8] ^= 1;
    j = toy_open_journal(&fs, &t, &st, &info);
    CHECK(j != NULL);
    if (!j) return;
    rd = gz_journal_reader(j);
    CHECK(st == GZ_JOURNAL_OK && info.restored && rd.guard.len == 0 && rd.guard.data == NULL);
    gz_journal_close(j);
    TOY.guard_len = 0;

    /* A failed marker write fails the call. */
    TOY.fail_restart = 1;
    CHECK(gz_journal_mark_restored_sealed(H_DIR, gz_journal_chain_signet, &fs.os, &t, 0) == GZ_JOURNAL_ERR_IO);
    TOY.fail_restart = 0;

    /* The import: a damaged backup is refused and the mark file is left as it was. */
    TOY.restore_marker = 0;
    int restarts = TOY.n_restart;
    uint8_t *bad = malloc(blen);
    memcpy(bad, backup, blen);
    bad[3] ^= 1; /* the header */
    memfs_put(&fs, H_DIR "/staged.gzj", bad, blen);
    CHECK(gz_journal_import_sealed(H_DIR, gz_journal_chain_signet, &fs.os, &t, H_DIR "/staged.gzj", 0) ==
          GZ_JOURNAL_ERR_HEADER);
    CHECK(TOY.n_restart == restarts && !TOY.restore_marker);
    /* A good backup: imported, the marker written, the start a restore. */
    memfs_put(&fs, H_DIR "/staged.gzj", backup, blen);
    CHECK(gz_journal_import_sealed(H_DIR, gz_journal_chain_signet, &fs.os, &t, H_DIR "/staged.gzj", 0) ==
          GZ_JOURNAL_OK);
    CHECK(TOY.n_restart == restarts + 1 && TOY.restore_marker);
    size_t now;
    cur = memfs_get(&fs, H_JOURNAL, &now);
    CHECK(now == blen && memcmp(cur, backup, blen) == 0);
    j = toy_open_journal(&fs, &t, &st, &info);
    CHECK(st == GZ_JOURNAL_OK && info.restored && info.scan.n_batches == 3 && info.incarnation >= 2);
    /* The restore's first batch, anchored, ends the restored state. */
    static uint8_t g7[66];
    h_guard_bytes(g7, 10);
    gz_record_t rr = {GZ_RECORD_GUARD, {g7, 66}};
    CHECK(toy_save(j, info.incarnation, 1, &rr, 1) == GZ_JOURNAL_OK && gz_journal_flush(j) == GZ_JOURNAL_OK &&
          !gz_journal_restored(j) && !TOY.restore_marker);
    gz_journal_close(j);
    free(bad);
    free(backup);
    memfs_free(&fs);
}

/* The anchored record types (storage 6.2, journal.md 9.2 and 9.3): exactly
 * these. A type dropped from the list is cut with the unanchored tail on a
 * rollback of the journal; one added only costs a sync. */
static void test_anchored_table(void)
{
    static const uint32_t yes[] = {GZ_RECORD_GUARD, 0x00020006, 0x00020008, 0x00030004, 0x00010014, 0x0007001a,
                                   0x0007000e, 0x00070002, 0x0007000c, 0x00050002, 0x00050004, 0x00050006,
                                   0x00050008, 0x0005000a, 0x0005000c, 0x0005000e, 0x00050016, 0x00060002,
                                   0x00060004, 0x00060008, 0x0006000a, 0x00060014, 0x00060016, 0x00060018,
                                   0x0006001a, 0x0006001c, 0x00050018, 0x0005001c, 0x00050022, 0x00050026};
    static const uint32_t no[] = {0x00020002, 0x00020004, 0x0002000a, 0x00030002, 0x00030006, 0x00010012,
                                  0x00010016, 0x00070018, 0x0007001c, 0x0007000a, 0x00070010, 0x00070004,
                                  0x00070000, 0x00050000, 0x00050010, 0x00050012, 0x00050014, 0x0005001a,
                                  0x0005001e, 0x00050024, 0x00060000, 0x00060006, 0x0006000c, 0x00060012, 0x0006001e,
                                  0x7e570001, 0x00040008, 0x0004000c, 0};
    int bad = 0;
    for (size_t i = 0; i < sizeof yes / sizeof yes[0]; i++) {
        bad += !gz_journal_type_anchored(yes[i]);
        bad += gz_journal_type_anchored(yes[i] + 1); /* the odd neighbour */
    }
    for (size_t i = 0; i < sizeof no / sizeof no[0]; i++) bad += gz_journal_type_anchored(no[i]) != 0;
    CHECK(bad == 0);
}

/* A restored start in the clear format hands the node guard.gzg only when it
 * is a whole, checked guard file of this chain: a damaged one is no evidence. */
static void test_restored_guard_file(void)
{
    memfs_t fs;
    gz_journal_status_t st;
    gz_journal_open_info_t info;
    uint8_t g[66 + 8], h[32];
    h_guard_bytes(g, 12);
    sha256(g, 66, h);
    memcpy(g + 66, h, 8);
    for (int v = 0; v < 6; v++) {
        uint8_t f[66 + 8 + 4];
        size_t fl = sizeof g;
        memcpy(f, g, sizeof g);
        if (v == 1) f[70] ^= 1;          /* its check */
        if (v == 2) f[9] ^= 1;           /* another chain (check redone) */
        if (v == 3) fl = 7;              /* shorter than a check */
        if (v == 4) fl = 40;             /* no counter */
        if (v == 5) f[49] = 2;           /* two epochs claimed, one there (check redone) */
        if (v == 2 || v == 5) {
            sha256(f, 66, h);
            memcpy(f + 66, h, 8);
        }
        memfs_init(&fs);
        gz_journal_t *j = open_on(&fs, 0, 0, 0, &st, NULL);
        gz_journal_close(j);
        memfs_put(&fs, H_GUARD, f, fl);
        CHECK(gz_journal_mark_restored(H_DIR, gz_journal_chain_signet, &fs.os, 0) == GZ_JOURNAL_OK);
        j = open_on(&fs, 0, 0, 0, &st, &info);
        CHECK(j != NULL);
        if (!j) {
            memfs_free(&fs);
            continue;
        }
        gz_storage_reader_t rd = gz_journal_reader(j);
        if (v == 0)
            CHECK(st == GZ_JOURNAL_OK && rd.restored && rd.guard.len == 66 && memcmp(rd.guard.data, g, 66) == 0);
        else
            CHECK(st == GZ_JOURNAL_OK && rd.restored && rd.guard.len == 0 && rd.guard.data == NULL);
        gz_journal_close(j);
        memfs_free(&fs);
    }
}

/* A batch whose first record claims more bytes than the payload has: refused,
 * and nothing read past the payload (the buffer is exactly its size, so the
 * sanitizer stage sees a read beyond it). The clear check is not keyed, so
 * anyone who can write the file can make such a batch. */
static void test_forged_record_length(void)
{
    /* Two records; the first claims 10 bytes where 4 are left: more than the payload holds, yet no more
     * than the payload's length plus the offset reached (a bound written the wrong way round still
     * refuses a far larger claim). */
    static const uint8_t shape[] = {0, 0, 0, 2, 0x7e, 0x57, 0, 1, 0, 0, 0, 10, 1, 2, 3, 4};
    uint8_t *p = malloc(sizeof shape);
    memcpy(p, shape, sizeof shape);
    gz_record_t r[2];
    size_t kept = 99;
    CHECK(gz_journal_parse_batch(p, sizeof shape, r, 2, &kept) == -1 && kept == 99);
    CHECK(gz_journal_parse_batch(p, sizeof shape, NULL, 0, NULL) == -1);
    /* Shorter than its record count: the same documented -1 (journal.h). */
    CHECK(gz_journal_parse_batch(p, 3, NULL, 0, NULL) == -1);
    free(p);
}

/* Descriptor 0 is a valid descriptor: a program started with its standard
 * input closed is handed 0 by the first open. Each of the journal's files in
 * turn gets 0 (the folder's lock, the journal, the temporary file of its
 * creation, the guard file and its temporary file, the restore marker and
 * its temporary file); every time, the journal is created, takes batches with
 * guard records, opens again with what was confirmed, is marked restored and
 * starts as a restore with its guard file, and closes holding nothing open,
 * closing nothing twice and leaving no temporary file. */
static void test_descriptor_zero(void)
{
    static const char *const at[] = {
        H_DIR "/" GZ_JOURNAL_LOCK_FILE,   H_JOURNAL,
        H_JOURNAL ".tmp",                 H_GUARD,
        H_GUARD ".tmp",                   H_DIR "/" GZ_JOURNAL_MARKER_FILE,
        H_DIR "/" GZ_JOURNAL_MARKER_FILE ".tmp",
    };
    static h_t h;
    for (size_t i = 0; i < sizeof at / sizeof at[0]; i++) {
        gz_journal_open_info_t info;
        memset(&h, 0, sizeof h);
        memfs_init(&h.fs);
        h.guards = 1;
        h.fs.fd0_path = at[i];
        int created = h_open(&h, &info) == GZ_JOURNAL_OK && info.created;
        int steps = created;
        for (int g = 0; steps && g < 12; g++) steps = h_step(&h) == GZ_OK;
        if (h.j) h_close(&h);
        int held = memfs_open_fds(&h.fs);
        int again = h_open(&h, &info) == GZ_JOURNAL_OK && !info.created && h_verify(&h, 0, 0) == 0;
        if (h.j) h_close(&h);
        int marked = gz_journal_mark_restored(H_DIR, gz_journal_chain_signet, &h.fs.os, 0) == GZ_JOURNAL_OK;
        int restored = 0;
        if (h_open(&h, &info) == GZ_JOURNAL_OK) {
            gz_storage_reader_t rd = gz_journal_reader(h.j);
            restored = info.restored && rd.restored && rd.guard.len >= 66;
            h_close(&h);
        }
        int leftovers = memfs_exists(&h.fs, H_JOURNAL ".tmp") || memfs_exists(&h.fs, H_GUARD ".tmp") ||
                        memfs_exists(&h.fs, H_DIR "/" GZ_JOURNAL_MARKER_FILE ".tmp");
        if (!(created && steps && held == 0 && again && marked && restored && !leftovers))
            printf("  descriptor 0 for %s: created %d steps %d held %d again %d marked %d restored %d leftovers %d\n",
                   at[i], created, steps, held, again, marked, restored, leftovers);
        CHECK(created && steps && again && marked && restored);
        CHECK(held == 0 && memfs_open_fds(&h.fs) == 0 && h.fs.bad_closes == 0 && !leftovers);
        CHECK(h.fs.fd0_given > 0); /* the file did get descriptor 0 */
        /* An open that fails after it was handed 0 (every read of the
         * journal fails) gives back what it holds, 0 included. */
        h.fs.fail_path = H_JOURNAL;
        h.fs.fail_path_how = 2;
        int given = h.fs.fd0_given;
        CHECK(h_open(&h, &info) == GZ_JOURNAL_ERR_IO && h.j == NULL);
        CHECK(memfs_open_fds(&h.fs) == 0 && h.fs.bad_closes == 0);
        if (i < 2) CHECK(h.fs.fd0_given > given); /* the lock or the journal got 0 in that open */
        memfs_free(&h.fs);
    }
}

#ifdef __linux__
/* The same through the POSIX table the program uses, on a real folder. The
 * process holds descriptor 0 (on /dev/null) and gives it up just before the
 * n-th call that makes a descriptor (an open, the folder sync's open of the
 * folder, the random source's open), for every n the run reaches, so each
 * of them in turn is handed 0. The umask takes the owner's bits away, so a
 * file is 0600 only through the table's own fchmod. Every run must succeed,
 * leave every file 0600, no temporary file and no descriptor open. */
static const gz_journal_os_t *zpx;
static unsigned zcalls, ztarget;
static void zpoint(void)
{
    if (++zcalls == ztarget) close(0);
}
static int z_open(void *c, const char *p, int how) { zpoint(); return zpx->open(c, p, how); }
static int z_sync_dir(void *c, const char *d) { zpoint(); return zpx->sync_dir(c, d); }
static int z_random(void *c, uint8_t *b, size_t n) { zpoint(); return zpx->random(c, b, n); }

static int open_descriptors(void)
{
    int n = 0;
    DIR *d = opendir("/proc/self/fd");
    if (!d) return -1;
    for (struct dirent *e; (e = readdir(d)) != NULL;) n += e->d_name[0] != '.';
    closedir(d);
    return n - 1; /* not the one reading the folder */
}

static int mode_0600(const char *dir, const char *name)
{
    char path[300];
    struct stat st;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    return stat(path, &st) != 0 || (st.st_mode & 0777) == 0600; /* absent is no finding */
}

static int absent(const char *dir, const char *name)
{
    char path[300];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    return access(path, F_OK) != 0;
}

static void test_descriptor_zero_posix(void)
{
    static h_t h;
    char dir[] = "/tmp/gzj-fd0-XXXXXX", cmd[300];
    CHECK(mkdtemp(dir) != NULL);
    zpx = gz_journal_os_posix();
    gz_journal_os_t z = *zpx;
    z.open = z_open;
    z.sync_dir = z_sync_dir;
    z.random = z_random;
    int saved = dup(0), runs = 0, bad = 0;
    for (ztarget = 1;; ztarget++) {
        snprintf(cmd, sizeof cmd, "rm -f '%s'/*", dir);
        if (system(cmd) != 0) bad++;
        close(0);
        if (open("/dev/null", O_RDONLY) != 0) { bad++; break; }
        int before = open_descriptors() - 1; /* the /dev/null this run holds */
        mode_t mask = umask(0277);
        memset(&h, 0, sizeof h);
        h.guards = 1;
        h.os = &z;
        h.dir = dir;
        zcalls = 0;
        gz_journal_open_info_t info;
        int created = h_open(&h, &info) == GZ_JOURNAL_OK && info.created;
        int steps = created;
        for (int g = 0; steps && g < 12; g++) steps = h_step(&h) == GZ_OK;
        if (h.j) h_close(&h);
        int again = h_open(&h, &info) == GZ_JOURNAL_OK && !info.created && h_verify(&h, 0, 0) == 0;
        if (h.j) h_close(&h);
        int marked = gz_journal_mark_restored(dir, gz_journal_chain_signet, &z, 0) == GZ_JOURNAL_OK;
        int restored = 0;
        if (h_open(&h, &info) == GZ_JOURNAL_OK) {
            gz_storage_reader_t rd = gz_journal_reader(h.j);
            restored = info.restored && rd.restored && rd.guard.len >= 66;
            h_close(&h);
        }
        umask(mask);
        int reached = zcalls >= ztarget;
        if (reached && close(0) == 0) before--; /* given up: whoever got 0 after must have closed it */
        int after = open_descriptors() - (reached ? 0 : 1);
        int modes = mode_0600(dir, GZ_JOURNAL_FILE) && mode_0600(dir, GZ_JOURNAL_GUARD_FILE) &&
                    mode_0600(dir, GZ_JOURNAL_LOCK_FILE) && mode_0600(dir, GZ_JOURNAL_MARKER_FILE);
        int clean = absent(dir, GZ_JOURNAL_FILE ".tmp") && absent(dir, GZ_JOURNAL_GUARD_FILE ".tmp") &&
                    absent(dir, GZ_JOURNAL_MARKER_FILE ".tmp");
        if (!reached) break;
        runs++;
        if (!(created && steps && again && marked && restored && modes && clean && after == before)) {
            printf("  descriptor 0 at call %u: created %d steps %d again %d marked %d restored %d modes %d clean %d "
                   "descriptors %d then %d\n", ztarget, created, steps, again, marked, restored, modes, clean,
                   before, after);
            bad++;
        }
    }
    if (saved >= 0) {
        dup2(saved, 0);
        close(saved);
    } else {
        close(0);
    }
    printf("  descriptor 0 through the POSIX table: %d runs\n", runs);
    CHECK(bad == 0 && runs >= 20);
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    CHECK(system(cmd) == 0);
}

/* The process's address space now, in bytes (Linux: /proc/self/statm). */
static unsigned long long address_space(void)
{
    unsigned long long pages = 0;
    FILE *f = fopen("/proc/self/statm", "r");
    if (f) {
        if (fscanf(f, "%llu", &pages) != 1) pages = 0;
        fclose(f);
    }
    long page = sysconf(_SC_PAGESIZE);
    return page > 0 ? pages * (unsigned long long)page : 0;
}
#endif

/* A clear restored start reads guard.gzg into a buffer of the largest guard
 * file's size (66 + 8 x 65535 + 8 bytes, about 512 KiB). With the address
 * space held to what the process has now plus 64 MiB, whatever this machine's
 * memory, the start still succeeds and hands the node its guard file: a bound
 * that wrapped (about 4 GB) would fail here with ERR_NO_MEMORY, as it would
 * on a small device. */
static void test_restored_guard_memory(void)
{
#ifdef __linux__
    memfs_t fs;
    gz_journal_status_t st;
    gz_journal_open_info_t info;
    uint8_t g[66 + 8], h[32];
    h_guard_bytes(g, 12);
    sha256(g, 66, h);
    memcpy(g + 66, h, 8);
    memfs_init(&fs);
    gz_journal_t *j = open_on(&fs, 0, 0, 0, &st, NULL);
    gz_journal_close(j);
    memfs_put(&fs, H_GUARD, g, sizeof g);
    CHECK(gz_journal_mark_restored(H_DIR, gz_journal_chain_signet, &fs.os, 0) == GZ_JOURNAL_OK);
    struct rlimit old, lim;
    unsigned long long now = address_space();
    int got = getrlimit(RLIMIT_AS, &old) == 0;
    CHECK(now > 0 && got);
    if (now == 0 || !got) {
        memfs_free(&fs);
        return;
    }
    lim = old;
    if (old.rlim_cur == RLIM_INFINITY || old.rlim_cur > now + (64ull << 20)) lim.rlim_cur = (rlim_t)(now + (64ull << 20));
    CHECK(setrlimit(RLIMIT_AS, &lim) == 0);
    j = open_on(&fs, 0, 0, 0, &st, &info);
    CHECK(setrlimit(RLIMIT_AS, &old) == 0);
    CHECK(st == GZ_JOURNAL_OK && j != NULL);
    if (j) {
        gz_storage_reader_t rd = gz_journal_reader(j);
        CHECK(rd.restored && rd.guard.len == 66 && memcmp(rd.guard.data, g, 66) == 0);
        gz_journal_close(j);
    }
    memfs_free(&fs);
#endif
}

int main(void)
{
    test_sealed_round_trip();
    test_sealed_damage();
    test_sealed_restore();
    test_anchored_table();
    test_restored_guard_file();
    test_forged_record_length();
    test_descriptor_zero();
#ifdef __linux__
    test_descriptor_zero_posix();
#endif
    test_restored_guard_memory();
    test_every_byte();
    test_more();
    test_constants();
    test_scan_edges();
    test_limit_edges();
    test_save_arguments();
    test_runner_refusal();
    test_reader_recheck();
    test_open_points();
    return check_done();
}

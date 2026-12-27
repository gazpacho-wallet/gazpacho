/* The sealed journal's open (gz_journal_open_sealed, storage 6.3, journal.md
 * 8.3) through a seal table over the storage layer's own frames and its real
 * start rule (gz_sc_start_rule), on the in-memory file system. The side files
 * (the mark file, guard.gzg) are the table's: here plain memory the test can
 * swap, as a person copying folders or a kill between two writes would.
 *
 *   1. forked folders: two copies of one folder run apart, each anchors a
 *      batch whose sync mark lands at the same offset under its own
 *      incarnation. One copy's mark file with the other copy's journal is
 *      behind (the mark it names is not in that journal: same offset, another
 *      incarnation), refused with the journal untouched; each copy's own
 *      files start.
 *   2. a guard file left behind its journal (a kill between the batch's sync
 *      and the guard write): the next open brings guard.gzg up to the newest
 *      kept guard record, so it stays the stale-backup evidence of 6.3; a
 *      guard file already there is not rewritten.
 *   3. a seal table with no start rule and restore.gzr set: the open is a
 *      restore and starts the mark file again with the restore marker
 *      (mark_restart, once); if that fails the open fails and writes nothing.
 *
 * Each mutant of tools/mutants-s5s6.txt these cases kill is named at its
 * check (view_inc, settle_newer, mark_restart). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../check.h"
#include "gz_storage_crypto.h"
#include "journal.h"
#include "memfs.h"

#define DIR_ "/node"
#define JFILE DIR_ "/" GZ_JOURNAL_FILE

static const uint8_t FID[16] = {9, 8, 7};
static gz_sc_vault_t *vault;
static gz_sc_framekey_t *kj;
static uint8_t header[GZ_SC_JHEADER_LEN];

/* The side files of one data folder. */
typedef struct {
    int has_mark;                 /* the mark file's newest entry: (mark_inc, mark_off) */
    uint64_t mark_inc, mark_off;
    uint8_t guard[128];           /* guard.gzg as a guard record; guard_len 0: missing */
    size_t guard_len;
    int guard_writes, anchors, restarts;
    int restart_fails;            /* mark_restart fails */
    int rule_calls;
    gz_journal_seal_t t;          /* the table an open journal keeps (filled by open_folder) */
} side_t;

static void put64(uint8_t *p, uint64_t v)
{
    for (int i = 7; i >= 0; i--, v >>= 8) p[i] = (uint8_t)v;
}

static uint64_t get64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v = v << 8 | p[i];
    return v;
}

/* A guard record (journal.md 8.3) with counter `counter` and one epoch. */
static size_t guard_record(uint8_t *out, uint64_t counter)
{
    memcpy(out, "GZGUARD1", 8);
    memcpy(out + 8, gz_journal_chain_signet, 32);
    put64(out + 40, counter);
    out[48] = 0; out[49] = 1;     /* one epoch */
    memset(out + 50, 0, 16);      /* epoch 0, highest index 0, rounds started 0 */
    out[57] = (uint8_t)counter;
    return GZ_GUARD_MIN_LEN + 8;
}

static gz_journal_status_t t_header(void *ctx, const uint8_t *d, size_t len, const uint8_t chain[32])
{
    (void)ctx;
    uint8_t v[16], f[16];
    gz_sc_err_t e = gz_sc_header_clear(d, len, chain, v, f);
    if (e == GZ_SC_OTHER_NETWORK) return GZ_JOURNAL_ERR_NETWORK;
    if (e != GZ_SC_OK) return GZ_JOURNAL_ERR_HEADER;
    gz_sc_framekey_t *k = NULL;
    if (memcmp(f, FID, 16) != 0 || gz_sc_header_open(d, vault, &k) != GZ_SC_OK) return GZ_JOURNAL_ERR_NOT_THIS_WALLET;
    gz_sc_framekey_free(k);
    return GZ_JOURNAL_OK;
}

static int t_seal(void *ctx, uint64_t off, uint8_t kind, uint64_t inc, uint64_t seq, const uint8_t *p, size_t len,
                  uint8_t *out)
{
    (void)ctx;
    size_t n;
    return gz_sc_frame_seal(kj, off, kind, inc, seq, p, len, out, len + GZ_SC_FRAME_OVERHEAD, &n) == GZ_SC_OK ? 0 : -1;
}

static int t_open(void *ctx, const uint8_t *q, uint64_t avail, uint64_t off, gz_journal_frame_t *f, uint8_t *pl,
                  size_t cap)
{
    (void)ctx;
    gz_sc_frame_t fr;
    if (gz_sc_frame_open(kj, q, (size_t)avail, off, &fr, pl, cap) != GZ_SC_OK) return 0;
    f->kind = fr.kind;
    f->incarnation = fr.incarnation;
    f->sequence = fr.sequence;
    f->size = fr.entry_len;
    f->payload_len = fr.payload_len;
    return 1;
}

/* The storage layer's start rule (gz_sc_start_rule) on this folder's side files, as the program's table asks it. */
static const gz_journal_view_t *rule_view;
static int rule_has_mark(void *ctx, uint64_t inc, uint64_t off)
{
    (void)ctx;
    return rule_view->has_sync_mark(rule_view->ctx, inc, off);
}

static gz_journal_status_t t_rule(void *ctx, const gz_journal_view_t *view, gz_journal_start_t *out)
{
    side_t *s = ctx;
    gz_sc_journal_view_t jv;
    s->rule_calls++;
    rule_view = view;
    memset(&jv, 0, sizeof jv);
    jv.highest_incarnation = view->highest_incarnation;
    jv.newest_guard_counter = view->newest_guard_counter;
    jv.has_sync_mark = rule_has_mark;
    gz_sc_start_t st = gz_sc_start_rule(GZ_SC_MARK_OK, s->has_mark ? s->mark_inc : 0, s->has_mark ? s->mark_off : 0,
                                        s->guard_len ? GZ_SC_OK : GZ_SC_MISSING,
                                        s->guard_len ? get64(s->guard + 40) : 0, &jv);
    *out = st == GZ_SC_START_BEHIND ? GZ_JOURNAL_START_BEHIND
         : st == GZ_SC_START_POSSIBLY_OLD ? GZ_JOURNAL_START_POSSIBLY_OLD
         : st == GZ_SC_START_RESTORE ? GZ_JOURNAL_START_RESTORE : GZ_JOURNAL_START_OK;
    return GZ_JOURNAL_OK;
}

static int t_restart(void *ctx)
{
    side_t *s = ctx;
    s->restarts++;
    return s->restart_fails ? -1 : 0;
}

static int t_anchor(void *ctx, uint64_t inc, uint64_t off)
{
    side_t *s = ctx;
    s->anchors++;
    s->has_mark = 1;
    s->mark_inc = inc;
    s->mark_off = off;
    return 0;
}

static int t_guard_write(void *ctx, const uint8_t *rec, size_t len)
{
    side_t *s = ctx;
    if (len > sizeof s->guard) return -1;
    memcpy(s->guard, rec, len);
    s->guard_len = len;
    s->guard_writes++;
    return 0;
}

static int t_guard_read(void *ctx, uint8_t **rec, size_t *len)
{
    side_t *s = ctx;
    if (!s->guard_len) return 0;
    *rec = malloc(s->guard_len);
    if (!*rec) return -1;
    memcpy(*rec, s->guard, s->guard_len);
    *len = s->guard_len;
    return 1;
}

static gz_journal_seal_t table(side_t *s, int with_rule)
{
    gz_journal_seal_t t;
    memset(&t, 0, sizeof t);
    t.header_len = GZ_SC_JHEADER_LEN;
    t.overhead = GZ_SC_FRAME_OVERHEAD;
    t.mark_size = GZ_SC_FRAME_OVERHEAD + 8;
    t.mark_length = GZ_SC_FRAME_OVERHEAD - 4 + 8;
    t.header_open = t_header;
    t.frame_seal = t_seal;
    t.frame_open = t_open;
    t.start_rule = with_rule ? t_rule : NULL;
    t.mark_restart = t_restart;
    t.anchor = t_anchor;
    t.guard_write = t_guard_write;
    t.guard_read = t_guard_read;
    t.ctx = s;
    return t;
}

static gz_journal_status_t open_folder(memfs_t *m, side_t *s, int with_rule, uint64_t start_counter,
                                       gz_journal_t **j, gz_journal_open_info_t *info)
{
    gz_journal_config_t c;
    s->t = table(s, with_rule);
    memset(&c, 0, sizeof c);
    c.dir = DIR_;
    c.chain = gz_journal_chain_signet;
    c.clock_ms = 1700000000000ull;
    c.os = &m->os;
    c.pull = 1;
    c.start_counter = start_counter;
    memset(info, 0, sizeof *info);
    return gz_journal_open_sealed(j, &c, &s->t, info);
}

/* A new folder: the sealed header (set-up writes it), guard.gzg with counter 0, no mark yet. */
static void new_folder(memfs_t *m, side_t *s)
{
    memfs_init(m);
    memfs_put(m, JFILE, header, sizeof header);
    memset(s, 0, sizeof *s);
    s->guard_len = guard_record(s->guard, 0);
}

/* One start that saves one batch holding a guard record with `counter`, made durable (anchored), then closes. */
static int start_and_save(memfs_t *m, side_t *s, uint64_t start_counter, uint64_t counter, uint64_t *inc)
{
    gz_journal_t *j = NULL;
    gz_journal_open_info_t info;
    uint8_t g[128];
    gz_record_t rec;
    gz_action_t a;
    gz_batch_id_t id;
    if (open_folder(m, s, 1, start_counter, &j, &info) != GZ_JOURNAL_OK) return 0;
    *inc = gz_journal_incarnation(j);
    rec.type = GZ_RECORD_GUARD;
    rec.bytes.data = g;
    rec.bytes.len = guard_record(g, counter);
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_SAVE;
    a.u.save.batch.incarnation = *inc;
    a.u.save.batch.sequence = 1;
    a.u.save.records = &rec;
    a.u.save.n_records = 1;
    int ok = gz_journal_save(j, &a) == GZ_JOURNAL_OK && gz_journal_flush(j) == GZ_JOURNAL_OK &&
             gz_journal_complete(j, &id) == 1 && id.incarnation == *inc && id.sequence == 1;
    gz_journal_close(j);
    return ok;
}

static int same_file(const memfs_t *m, const uint8_t *before, size_t blen)
{
    size_t len = 0;
    const uint8_t *now = memfs_get(m, JFILE, &len);
    return now && len == blen && memcmp(now, before, blen) == 0;
}

/* 1. Two copies of one folder run apart (view_inc). */
static void test_forked_folders(void)
{
    static memfs_t a, b;
    side_t sa, sb;
    uint64_t ia = 0, ib = 0;
    gz_journal_t *j = NULL;
    gz_journal_open_info_t info;
    new_folder(&a, &sa);
    memfs_copy(&b, &a);
    sb = sa;
    /* Copy A starts once (incarnation 1); copy B's start counter is higher (it was started as a restore once
     * elsewhere, say): incarnation 5. Each saves the same batch, so each one's sync mark is at the same offset. */
    CHECK(start_and_save(&a, &sa, 0, 1, &ia) && ia == 1);
    CHECK(start_and_save(&b, &sb, 4, 1, &ib) && ib == 5);
    CHECK(sa.anchors == 1 && sb.anchors == 1 && sa.mark_off == sb.mark_off && sa.mark_inc == 1 && sb.mark_inc == 5);
    size_t blen = 0;
    const uint8_t *bj = memfs_get(&b, JFILE, &blen);
    uint8_t *before = bj ? malloc(blen) : NULL;
    CHECK(before != NULL);
    if (!before) { memfs_free(&a); memfs_free(&b); return; }
    memcpy(before, bj, blen);

    /* B's journal with A's mark file (and guard file): the mark A's file names, (1, offset), is not in B's
     * journal, whose mark at that offset is incarnation 5's. Behind: refused, B's journal untouched. */
    side_t mixed = sb;
    mixed.has_mark = sa.has_mark; mixed.mark_inc = sa.mark_inc; mixed.mark_off = sa.mark_off;
    memcpy(mixed.guard, sa.guard, sa.guard_len); mixed.guard_len = sa.guard_len;
    mixed.rule_calls = mixed.guard_writes = mixed.anchors = 0;
    gz_journal_status_t st = open_folder(&b, &mixed, 1, 5, &j, &info);
    CHECK(mixed.rule_calls == 1);
    CHECK(st == GZ_JOURNAL_ERR_BEHIND && j == NULL);                     /* view_inc */
    CHECK(same_file(&b, before, blen) && mixed.guard_writes == 0 && mixed.anchors == 0);
    if (j) gz_journal_close(j);
    j = NULL;

    /* Each copy with its own files starts (the refusal above is the mixing, not the journal). */
    st = open_folder(&b, &sb, 1, 5, &j, &info);
    CHECK(st == GZ_JOURNAL_OK && j && gz_journal_incarnation(j) == 6);
    if (j) gz_journal_close(j);
    j = NULL;
    st = open_folder(&a, &sa, 1, 1, &j, &info);
    CHECK(st == GZ_JOURNAL_OK && j && gz_journal_incarnation(j) == 2);
    if (j) gz_journal_close(j);
    free(before);
    memfs_free(&a);
    memfs_free(&b);
}

/* 2. guard.gzg behind the newest kept guard record (settle_newer). */
static void test_guard_brought_up(void)
{
    static memfs_t m;
    side_t s;
    uint64_t inc = 0;
    gz_journal_t *j = NULL;
    gz_journal_open_info_t info;
    new_folder(&m, &s);
    CHECK(start_and_save(&m, &s, 0, 7, &inc) && inc == 1);
    CHECK(s.guard_writes == 1 && get64(s.guard + 40) == 7);              /* the flush wrote it */
    /* A kill between the batch's sync and the guard write: guard.gzg still holds an earlier counter, 3. */
    s.guard_len = guard_record(s.guard, 3);
    s.guard_writes = 0;
    CHECK(open_folder(&m, &s, 1, 1, &j, &info) == GZ_JOURNAL_OK && j && !info.restored);
    CHECK(s.guard_writes == 1 && s.guard_len == GZ_GUARD_MIN_LEN + 8 && get64(s.guard + 40) == 7);   /* settle_newer */
    if (j) gz_journal_close(j);
    j = NULL;
    /* Already there: not written again. */
    s.guard_writes = 0;
    CHECK(open_folder(&m, &s, 1, 2, &j, &info) == GZ_JOURNAL_OK && j);
    CHECK(s.guard_writes == 0 && get64(s.guard + 40) == 7);
    if (j) gz_journal_close(j);
    memfs_free(&m);
}

/* 3. No start rule in the table, restore.gzr set (mark_restart). */
static void test_marked_restore_restarts_mark(void)
{
    for (int fails = 0; fails <= 1; fails++) {
        static memfs_t m;
        side_t s;
        uint64_t inc = 0;
        gz_journal_t *j = NULL;
        gz_journal_open_info_t info;
        new_folder(&m, &s);
        CHECK(start_and_save(&m, &s, 0, 1, &inc) && inc == 1);
        gz_journal_seal_t t = table(&s, 0);
        CHECK(gz_journal_mark_restored_sealed(DIR_, gz_journal_chain_signet, &m.os, &t, 1) == GZ_JOURNAL_OK);
        size_t blen = 0;
        const uint8_t *now = memfs_get(&m, JFILE, &blen);
        uint8_t *before = now ? malloc(blen) : NULL;
        CHECK(before != NULL);
        if (!before) { memfs_free(&m); continue; }
        memcpy(before, now, blen);
        s.restarts = 0;
        s.restart_fails = fails;
        gz_journal_status_t st = open_folder(&m, &s, 0, 1, &j, &info);
        CHECK(s.restarts == 1);                                          /* mark_restart */
        if (!fails) {
            CHECK(st == GZ_JOURNAL_OK && j && info.restored && gz_journal_restored(j) == 1);
        } else {
            CHECK(st == GZ_JOURNAL_ERR_IO && j == NULL && same_file(&m, before, blen));   /* nothing written */
        }
        if (j) gz_journal_close(j);
        free(before);
        memfs_free(&m);
    }
}

int main(void)
{
    uint8_t msk[32] = {3}, seed[64] = {2}, vid[16] = {1};
    if (gz_sc_init() != GZ_SC_OK || gz_sc_vault_new(gz_journal_chain_signet, vid, msk, seed, &vault) != GZ_SC_OK ||
        gz_sc_header_seal(vault, FID, header) != GZ_SC_OK || gz_sc_header_open(header, vault, &kj) != GZ_SC_OK) {
        printf("FAIL: the storage layer's keys\n");
        return 1;
    }
    RUN_COUNTED(test_forked_folders);
    RUN_COUNTED(test_guard_brought_up);
    RUN_COUNTED(test_marked_restore_restarts_mark);
    gz_sc_framekey_free(kj);
    gz_sc_vault_free(vault);
    return check_done();
}

/* The program's half of the bundle for a solo tree's factory (solo-4 part 2b; spec/exit.md 6.4a, 6.6): bunset.c from the
 * journal's records to watch.gzw, and lwatch.c from watch.gzw to the chain, over the exit tests' world
 * (tests/exit/solo_walk_world.h: real records, a pretend chain and mempool). Built twice: with the test build's program
 * the watcher pays the member; with the release program's (no GZP_TEST_BUILD) it refuses the entry, says that nobody
 * watches, sends nothing, and the file still carries it. usage: test_solo_locked DIR (works in a new folder in it). */
#define _POSIX_C_SOURCE 200809L
#include "../../program/bunset.h"
#include "lwatch_probe.h"
#include "gz_storage_crypto.h"
#include "../exit/solo_walk_world.h"   /* last: its short names */

#include <sys/stat.h>
#include <unistd.h>

#define DIST_OWN 100380u
#define TREE_OWN 100253u

#ifdef GZP_TEST_BUILD
#define RELEASE 0
#else
#define RELEASE 1
#endif

static const uint8_t LOBBY_A[32] = { 0x50, 0x10, 0x04 }, LOBBY_B[32] = { 0x51, 0x77 }, CHAIN_ID[32] = { 5 };
static char DATA[400], KEYS[400];
static gzp_pfile_t PF;
static gzp_lwatch_t LW;

static void on_act(const gz_action_t *a) { run_action(a); }
static void on_feed(const gz_event_t *ev) { probe_event(&LW, ev); }

static void open_file(int create) { CHECK(gzp_pfile_open(&PF, DATA, KEYS, CHAIN_ID, create) == 0); }

/* The program's start: the file read, every record of the journal noted, the file written. */
static void write_all(void)
{
    size_t len = 0;
    const char *why = NULL;
    uint8_t *c = gzp_bundle_read(&PF, &len, &why);
    gzp_bun_clear();
    if (c) gzp_bun_keep((gz_bytes_t){ c, len });
    free(c);
    for (size_t i = 0; i < NJ; i++) {
        gz_record_t r;
        r.type = J[i].type; r.bytes.data = JB + J[i].off; r.bytes.len = J[i].len;
        (void)gzp_bun_note(&r);
    }
    CHECK(gzp_bun_write(&PF, NULL, 0) == 0);
}

/* The entries in the file; `has` is 1 when factory CI's is one. */
static int entries(int *has)
{
    size_t len = 0;
    const char *why = NULL;
    uint8_t *c = gzp_bundle_read(&PF, &len, &why);
    gz_bytes_t e, p, f;
    int n = 0;
    *has = 0;
    if (!c) return -1;
    while (gz_xb_contents_get((gz_bytes_t){ c, len }, (size_t)n, &e) == 1) {
        CHECK(gz_rec_find(e, 2, &p) == 1 && gz_rec_find(p, 4, &f) == 1);
        *has |= memcmp(f.data, PLAN.funding.txid, 32) == 0;
        n++;
    }
    free(c);
    return n;
}

/* Locked: the keys dropped, the file opened to read only, the watcher started. */
static void lock(void)
{
    gzp_pfile_close(&PF);
    open_file(0);
    AWAY = 1;
    CI = 0;
    memset(W, 0, sizeof W);
    NW = 0; NRES = 0;
    CHECK(probe_start(&LW, &PF, on_act) == 0);
    FEED = on_feed;
}

static void unlock(void)
{
    gzp_lwatch_stop(&LW);
    gzp_pfile_close(&PF);
    FEED = NULL;
    AWAY = 0;
    open_file(1);
}

static void next_lw(void) { mine(); hear(); }

static uint64_t got_of(int c) { uint64_t g; CI = c; g = got(); CI = 0; return g; }

/* One more attempt or factory: its records in the journal. It lives at place `at` of the world. */
static void factory(int at, uint8_t tag, const uint8_t scope[32], uint32_t member)
{
    int ref = 0;
    CI = at;
    FUND_TAG = tag;
    memcpy(SCOPE, scope, 32);
    build_tree();
    CX[at].built = 1;
    make_member(member);
    CHECK(engine_on(1) == GZ_OK);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_plan(&X, &PLAN, &L, &ref) == GZ_OK && ref == 0);
    run_list();
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_payouts(&X, &HELD, &L, &ref) == GZ_OK && ref == 0);
    run_list();
    memset(W, 0, sizeof W);
    NW = 0;
    FUND_TAG = 0;
    CI = 0;
}

static void fresh(uint32_t tip)
{
    world(0, tip);
    memset(UNFUNDED, 0, sizeof UNFUNDED);
    for (int k = 0; k < NCX; k++) CX[k].built = 0;
    NJ = JU = 0;
    open_file(1);
    gzp_bun_clear();
    CHECK(gzp_bun_write(&PF, NULL, 0) == 0);            /* and the last world's file emptied */
}

/* Two factories in one file: written, locked over the end date, both paid by the program's own watcher. In a release
 * program: both entries carried in the file, none run, and the person told. */
static void test_paid(void)
{
    int has;
    uint64_t ctr;
    fresh(E0 - 3);
    factory(0, 0, LOBBY_A, 0);
    factory(1, 0, LOBBY_B, 0);
    write_all();
    /* mutant slk-not-carried */
    CHECK_EQ(entries(&has), 2); CHECK(has);
    ctr = PF.bundle_counter;
    write_all();                                        /* twice: the same entries, the next counter */
    CHECK_EQ(entries(&has), 2); CHECK_EQ(PF.bundle_counter, ctr + 1);
    lock();
    /* mutant slk-release-runs, slk-test-refuses */
    CHECK_EQ(LW.n_exits, RELEASE ? 0 : 2);
    CHECK_EQ(LW.bundle_bad, RELEASE); CHECK_EQ(LW.status_runs, !RELEASE); CHECK_EQ(LW.status_take_out, RELEASE);
    CHECK(RELEASE ? LW.status_reason && strcmp(LW.status_reason, "bundle_refused") == 0 : LW.bundle_reason == NULL);
    hear();
    CHECK(NW <= 2u * (3u * PLAN.n_steps + 2u));
    CI = 1; host_node(0, 9000); CI = 0;
    next_lw(); next_lw();
    CHECK_EQ(TIP, E0 - 1); CHECK_EQ(NPU, 0);
    for (int k = 0; k < 6; k++) next_lw();
    CHECK_EQ(got_of(0), RELEASE ? 0 : DIST_OWN);
    CHECK_EQ(got_of(1), RELEASE ? 0 : TREE_OWN);
    if (RELEASE) { CHECK_EQ(NPU, 0); CHECK_EQ(NW, 0); }
    for (size_t i = 0; i < NPU; i++) CHECK(!PU[i].own);
    /* what the hand is given is what it judges, not who asks: a transaction of the tree goes nowhere */
    if (!RELEASE) {
        static uint8_t b[GZ_XE_MAX_SIGNED + GZ_XE_CHILD_LEN];
        size_t np = NPU, l = PLAN.step[0].len;
        memcpy(b, PLAN.step[0].tx, l);
        memcpy(b + l, PLAN.step[0].child, GZ_XE_CHILD_LEN);
        /* mutant slk-hand-open, slk-hand-lone (a lone transaction would abort the world) */
        probe_hand(&LW, 0, b, l + GZ_XE_CHILD_LEN, l);
        CHECK_EQ(NPU, np);
        /* and with no engine named, not even a payout */
        l = HELD.p[0].len;
        memcpy(b, HELD.p[0].tx, l);
        memcpy(b + l, HELD.p[0].child, GZ_XE_CHILD_LEN);
        /* mutant slk-hand-nobody */
        probe_hand(&LW, 99, b, l + GZ_XE_CHILD_LEN, l);
        CHECK_EQ(NPU, np);
    }
    unlock();
    /* an unlocked start rebuilds the same file from the journal: nothing the locked run did is in it */
    write_all();
    CHECK_EQ(entries(&has), 2);
    gzp_pfile_close(&PF);
    sound();
}

/* A lobby that started 18 times, the wallet signing each time: the first attempt's funding confirmed, and the file has
 * 16 places. The funded attempt and the newest keep theirs, the member is paid, and nothing stops. */
static void test_attempts(void)
{
    uint8_t b[100], op[36];
    gz_record_t r;
    size_t at = 0;
    int has;
    fresh(E0 - 2);
    factory(0, 1, LOBBY_A, 0);
    for (int k = 0; k < 17; k++) factory(1, (uint8_t)(20 + k), LOBBY_A, 0);
    UNFUNDED[1] = 1;
    memcpy(op, PLAN.funding.txid, 32);
    gz_put_u32(op + 32, PLAN.funding.vout);
    CHECK(gz_rec_put(b, sizeof b, &at, 0, LOBBY_A, 32) == GZ_OK && gz_rec_put(b, sizeof b, &at, 2, op, 36) == GZ_OK);
    write_all();
    CHECK_EQ(entries(&has), 16);
    /* the record that it is funded alone is a reason to write again, since not all fit */
    r.type = GZ_XS_REC_LIVE; r.bytes.data = b; r.bytes.len = at;
    /* mutant slk-mark-unwritten */
    CHECK_EQ(gzp_bun_note(&r), 1);
    CHECK(gzp_bun_write(&PF, NULL, 0) == 0);
    /* mutant slk-rank-lost, slk-rank-reversed */
    CHECK_EQ(entries(&has), 16); CHECK(has);
    CI = 1; CHECK_EQ(entries(&has), 16); CHECK(has); CI = 0;   /* the newest attempt too */
    lock();
    for (int k = 0; k < 5; k++) next_lw();
    CHECK_EQ(got_of(0), RELEASE ? 0 : DIST_OWN);
    CHECK_EQ(LW.watch_refused, 0);
    unlock();
    gzp_pfile_close(&PF);
    sound();
}

/* The records one by one, as the program's saves bring them: the file written again only when it changes, the end of the
 * exit takes the entry out, and a file that is damaged or cut anywhere runs nothing. */
static void test_file(void)
{
    char path[500];
    uint8_t rec[60], how = GZ_XE_END_DISTRIBUTION;
    size_t at = 0;
    long full;
    FILE *f;
    gz_record_t r;
    int has;
    fresh(E0 - 2);
    factory(0, 0, LOBBY_A, 0);
    for (size_t i = 0; i < NJ; i++) {
        r.type = J[i].type; r.bytes.data = JB + J[i].off; r.bytes.len = J[i].len;
        CHECK_EQ(gzp_bun_note(&r), 1);
        /* mutant slk-put-always */
        CHECK_EQ(gzp_bun_note(&r), 0);                  /* the same bytes again: nothing to write */
        CHECK(gzp_bun_write(&PF, NULL, 0) == 0);
        CHECK_EQ(entries(&has), i == 0 ? 0 : 1);        /* the plan alone is no entry */
    }
    snprintf(path, sizeof path, "%s/watch.gzw", DATA);
    CHECK((f = fopen(path, "rb")) != NULL && fseek(f, 0, SEEK_END) == 0);
    full = ftell(f);
    fclose(f);
    for (long cut = full - 1; cut >= 0; cut -= 1 + full / 40) {
        CHECK(truncate(path, cut) == 0);
        lock();
        CHECK_EQ(LW.n_exits, 0); CHECK(LW.bundle_bad); CHECK(LW.status_take_out);
        for (int k = 0; k < 2; k++) next_lw();
        CHECK_EQ(NPU, 0);
        unlock();
        if (cut > full - 3) {                           /* the next unlocked start writes it whole again */
            write_all();
            CHECK_EQ(entries(&has), 1);
        }
    }
    write_all();
    CHECK_EQ(entries(&has), 1);
    CHECK(gz_rec_put(rec, sizeof rec, &at, 0, LOBBY_A, 32) == GZ_OK && gz_rec_put(rec, sizeof rec, &at, 2, &how, 1) == GZ_OK);
    r.type = GZ_XE_REC_ENDED; r.bytes.data = rec; r.bytes.len = at;
    CHECK_EQ(gzp_bun_note(&r), 1);
    CHECK(gzp_bun_write(&PF, NULL, 0) == 0);
    CHECK_EQ(entries(&has), 0);                         /* written again, empty */
    /* of two factories, the end of the first leaves the other's entry whole */
    NJ = JU = 0;
    factory(0, 0, LOBBY_A, 0);
    factory(1, 0, LOBBY_B, 0);
    write_all();
    CHECK_EQ(gzp_bun_note(&r), 1);
    CHECK(gzp_bun_write(&PF, NULL, 0) == 0);
    /* mutant slk-drop-place */
    CHECK_EQ(entries(&has), 1); CHECK(!has);
    CI = 1; CHECK_EQ(entries(&has), 1); CHECK(has); CI = 0;
    gzp_pfile_close(&PF);
}

/* A journal restored from an older copy, beside a file written since: the factory only the file knows keeps its entry
 * and is paid while locked. Once the journal accounts for the factory, or holds its end, the journal decides. */
static void test_restore(void)
{
    uint8_t rec[60], how = GZ_XE_END_DISTRIBUTION;
    size_t at = 0, nj;
    int has;
    fresh(E0 - 2);
    factory(0, 0, LOBBY_A, 0);
    nj = NJ;
    factory(1, 0, LOBBY_B, 0);
    write_all();
    CHECK_EQ(entries(&has), 2);
    NJ = nj;                                            /* the older copy: LOBBY_B's records are not in it */
    CI = 1;
    /* mutant slk-keep-off */
    write_all(); CHECK_EQ(entries(&has), 2); CHECK(has);
    write_all(); CHECK_EQ(entries(&has), 2); CHECK(has);   /* and at every start after */
    NJ = nj + 1;                                        /* a copy that ends between its plan and its payouts */
    /* mutant slk-keep-half */
    write_all(); CHECK_EQ(entries(&has), 2); CHECK(has);
    NJ = nj;
    write_all();
    CI = 0;
    lock();
    for (int k = 0; k < 5; k++) next_lw();
    CHECK_EQ(got_of(0), RELEASE ? 0 : DIST_OWN);
    CHECK_EQ(got_of(1), RELEASE ? 0 : DIST_OWN);
    unlock();
    /* the journal holds the end of LOBBY_B's exit and the file was not written after it: out */
    NJ = nj + 2;
    CHECK(gz_rec_put(rec, sizeof rec, &at, 0, LOBBY_B, 32) == GZ_OK && gz_rec_put(rec, sizeof rec, &at, 2, &how, 1) == GZ_OK);
    journal_add(GZ_XE_REC_ENDED, rec, at);
    CI = 1;
    /* mutant slk-keep-ended, slk-keep-twice */
    write_all(); CHECK_EQ(entries(&has), 1); CHECK(!has);
    CI = 0;
    gzp_pfile_close(&PF);
    sound();
}

int main(int argc, char **argv)
{
    static const char *const left[] = { "data/watch.gzw", "data/watch.gzw.bad", "data/watch.gzp", "data/watch.gzl", "data" };
    char dir[300], path[400];
    if (argc != 2 || snprintf(dir, sizeof dir, "%s/slkXXXXXX", argv[1]) >= (int)sizeof dir || !mkdtemp(dir)) return 2;
    snprintf(DATA, sizeof DATA, "%s/data", dir);
    snprintf(KEYS, sizeof KEYS, "%s/keys", dir);
    if (gz_sc_init() != GZ_SC_OK) return 2;
    if (mkdir(DATA, 0700) != 0 || mkdir(KEYS, 0700) != 0) { perror(dir); return 2; }
    test_paid();
    test_attempts();
    test_file();
    test_restore();
    for (size_t i = 0; i < sizeof left / sizeof left[0]; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, left[i]);
        (void)remove(path);
    }
    return check_done();
}

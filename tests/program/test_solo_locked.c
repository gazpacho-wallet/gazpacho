/* The program's half of the bundle for a solo tree's factory (solo-4 part 2b; spec/exit.md 6.4a, 6.6): bunset.c from the
 * journal's records to watch.gzw, and lwatch.c from watch.gzw to the chain, over the exit tests' world
 * (tests/exit/solo_walk_world.h: real records, a pretend chain and mempool). Built twice: with the test build's program
 * the watcher pays the member; with the release program's (no GZP_TEST_BUILD) it refuses the entry, says that nobody
 * watches, sends nothing, and the file still carries it. usage: test_solo_locked DIR (works in a new folder in it). */
#define _POSIX_C_SOURCE 200809L
#include "gazpacho/channel_engine.h"
#include "../../program/api.h"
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
static gzp_api_t API;
static uint32_t LAST_PAY;              /* told(): the latest payment's deadline */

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
    CHECK(engine_on(!PAIR) == GZ_OK);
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
    static const char *const more[3] = { "", ".2", ".3" };
    for (int k = 0; k < 3; k++) {
        char newer[500];
        snprintf(newer, sizeof newer, "%s/watch.gzw.newer%s", DATA, more[k]);
        (void)remove(newer);
    }
    E_MORE = 0;
    PAIR = 0;
    CX[0].built = 0;                                    /* the last world's may be of another kind */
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

/* A file of the data folder: its length, 0 when there is none. */
static size_t slurp_to(const char *name, uint8_t *b, size_t cap)
{
    char path[500];
    size_t n = 0;
    FILE *f;
    snprintf(path, sizeof path, "%s/%s", DATA, name);
    if (!(f = fopen(path, "rb"))) return 0;
    n = fread(b, 1, cap, f);
    CHECK(n < cap);
    fclose(f);
    return n;
}

/* The block before which the file asks for an unlock, for a factory with no place in it; 0 none. *pay: the payments. */
static uint32_t told(size_t *pay)
{
    gz_xb_deadline_t d[GZ_XB_MAX_DEADLINES];
    size_t len = 0, n = 0;
    uint32_t by = 0;
    const char *why = NULL;
    uint8_t *c = gzp_bundle_read(&PF, &len, &why);
    CHECK(c && gz_xb_deadlines_get((gz_bytes_t){ c, len }, d, GZ_XB_MAX_DEADLINES, &n) == 1);
    free(c);
    *pay = 0;
    LAST_PAY = 0;
    for (size_t k = 0; k < n; k++) {
        if (d[k].kind == GZ_XB_DL_PAYMENT) {
            ++*pay;
            if (d[k].deadline > LAST_PAY) LAST_PAY = d[k].deadline;
            continue;
        }
        CHECK_EQ(by, 0);
        by = d[k].deadline;
    }
    return by;
}

/* The records from `from` on, as the program's saves bring them; written when the notes ask for it, with nd deadlines. */
static void saves(size_t from, const gz_xb_deadline_t *d, size_t nd)
{
    for (size_t i = from; i < NJ; i++) {
        gz_record_t r;
        r.type = J[i].type; r.bytes.data = JB + J[i].off; r.bytes.len = J[i].len;
        if (gzp_bun_note(&r)) CHECK(gzp_bun_write(&PF, d, nd) == 0);
    }
}

static void live(const uint8_t scope[32])
{
    uint8_t b[100], op[36];
    size_t at = 0;
    memcpy(op, PLAN.funding.txid, 32);
    gz_put_u32(op + 32, PLAN.funding.vout);
    CHECK(gz_rec_put(b, sizeof b, &at, 0, scope, 32) == GZ_OK && gz_rec_put(b, sizeof b, &at, 2, op, 36) == GZ_OK);
    journal_add(GZ_XS_REC_LIVE, b, at);
}

/* Sixteen factories, each its own lobby, at place 1; the journal then cut back to nothing: only the file knows them. */
static void sixteen_kept(int pair)
{
    uint8_t lobby[32] = { 0x70 };
    int has;
    fresh(E0 - 2);
    PAIR = pair;
    for (int k = 0; k < 16; k++) { lobby[1] = (uint8_t)(k + 1); factory(1, (uint8_t)(20 + k), lobby, 0); }
    UNFUNDED[1] = 1;
    write_all();
    NJ = JU = 0;
    write_all();
    CHECK_EQ(entries(&has), 16);
}

/* A restored journal beside a full file (review B of #446, M3): the entries only the file knows count toward its places,
 * so a factory joined since, with a later end date, finds none until its funding is recorded; then it has its place at
 * once, not at the next start, and the member is paid while locked. Whichever has no place, the person is told. */
static void test_crowded(int pair)
{
    static uint8_t was[1u << 20], now[1u << 20];
    gz_xb_deadline_t d[GZ_XB_MAX_DEADLINES];
    size_t pay, n;
    int has;
    sixteen_kept(pair);
    CHECK_EQ(told(&pay), 0); CHECK_EQ(pay, 0);
    memset(d, 0, sizeof d);
    for (uint32_t k = 0; k < GZ_XB_MAX_DEADLINES; k++) {
        d[k].kind = GZ_XB_DL_PAYMENT; d[k].a = k; d[k].h = E0; d[k].deadline = E0 - 88;
    }
    E_MORE = 2;
    factory(0, 1, LOBBY_A, 0);
    saves(0, d, 1);
    CHECK_EQ(entries(&has), 16); CHECK(!has);
    /* mutant slk-left-untold */
    CHECK_EQ(told(&pay), E0 + 2); CHECK_EQ(pay, 1);
    /* mutant slk-copy-always */
    CHECK_EQ(slurp_to("watch.gzw.newer", now, sizeof now), 0);      /* an unlock pays it: nothing is lost */
    n = slurp_to("watch.gzw", was, sizeof was);
    live(LOBBY_A);
    saves(NJ - 1, d, 1);
    /* mutant slk-keep-uncounted */
    CHECK_EQ(entries(&has), 16); CHECK(has);
    CHECK_EQ(told(&pay), E0); CHECK_EQ(pay, 1);
    /* the one that gave way is known to the file alone: the file as it was is kept */
    /* mutant slk-copy-none */
    CHECK(n > 0 && slurp_to("watch.gzw.newer", now, sizeof now) == n && memcmp(was, now, n) == 0);
    /* two without a place: the earlier end date is the one said */
    E_MORE = 5;
    factory(2, 2, LOBBY_B, 0);
    UNFUNDED[2] = 1;
    saves(NJ - 2, d, 1);
    /* mutant slk-left-latest */
    CHECK_EQ(told(&pay), E0);
    /* the list read back from the file at a start: its own old line is not kept beside the new one */
    d[1].kind = GZ_XB_DL_EXIT_STEP; d[1].deadline = 7;
    CHECK(gzp_bun_write(&PF, d, 2) == 0);
    /* mutant slk-left-stale */
    CHECK_EQ(told(&pay), E0); CHECK_EQ(pay, 1);
    d[1] = d[0]; d[1].a = 1;
    /* a list full of earlier payments asks for the unlock already */
    /* mutant slk-left-full */
    CHECK(gzp_bun_write(&PF, d, GZ_XB_MAX_DEADLINES) == 0);
    CHECK_EQ(told(&pay), 0); CHECK_EQ(pay, GZ_XB_MAX_DEADLINES);
    /* of later ones the latest makes room: every date before it stays */
    d[3].deadline = E0 + 1; d[5].deadline = E0 + 9;
    CHECK(gzp_bun_write(&PF, d, GZ_XB_MAX_DEADLINES) == 0);
    /* mutant slk-left-full-lost, slk-left-full-first */
    CHECK_EQ(told(&pay), E0); CHECK_EQ(pay, GZ_XB_MAX_DEADLINES - 1); CHECK_EQ(LAST_PAY, E0 + 1);
    /* one copy holds all that only the file knew at this start: the writes since made no other */
    /* mutant slk-copy-again */
    CHECK_EQ(slurp_to("watch.gzw.newer.2", now, sizeof now), 0);
    CHECK(gzp_bun_write(&PF, d, 1) == 0);
    lock();
    /* the status of a watcher with a payment and a factory without a place */
    gzp_lwatch_to_api(&LW, &API);
    CHECK_EQ(API.lw_payment_secret, 1); CHECK_EQ(API.lw_left_out, 1); CHECK_EQ(API.lw_unlock_by, E0 - 88);
    unlock();
    CHECK(gzp_bun_write(&PF, NULL, 0) == 0);
    lock();
    /* mutant slk-step-uncounted */
    CHECK_EQ(LW.n_step_deadlines, 1); CHECK_EQ(LW.n_payment_deadlines, 0); CHECK_EQ(LW.unlock_by, E0);
    CHECK_EQ(LW.n_exits, RELEASE && !pair ? 0 : 16);
    CHECK(LW.status_reason && strcmp(LW.status_reason, RELEASE && !pair ? "bundle_refused" : "bundle_kept_as_newer") == 0);
    gzp_lwatch_to_api(&LW, &API);
    /* mutant slk-status-left-out */
    CHECK_EQ(API.lw_left_out, 1); CHECK_EQ(API.lw_payment_secret, 0); CHECK_EQ(API.lw_unlock_by, E0);
    CHECK_EQ(API.lw_runs, LW.status_runs); CHECK(API.lw_reason == LW.status_reason);
    CHECK_EQ(API.lw_take_out, LW.status_take_out); CHECK_EQ(API.lw_watching, 0);
    if (!pair) {                                        /* the world pays a solo tree's */
        for (int k = 0; k < 7; k++) next_lw();
        CHECK_EQ(got_of(0), RELEASE ? 0 : DIST_OWN);
    }
    unlock();
    gzp_pfile_close(&PF);
    sound();
}

/* A second restore (review A of #446, M-1): the factory that joined after the first is now known to the file alone, and
 * the copy made then does not hold it. When it gives way in its turn, the file is copied again, under the next name. */
static void test_twice(int pair)
{
    static uint8_t first[1u << 20], was[1u << 20], now[1u << 20];
    size_t n1, n;
    int has;
    sixteen_kept(pair);
    E_MORE = 2;
    factory(0, 1, LOBBY_A, 0);
    live(LOBBY_A);
    saves(0, NULL, 0);
    CHECK_EQ(entries(&has), 16); CHECK(has);
    n1 = slurp_to("watch.gzw.newer", first, sizeof first);
    CHECK(n1 > 0);
    NJ = JU = 0;                                        /* the same older copy again */
    write_all();
    CHECK_EQ(entries(&has), 16); CHECK(has);
    E_MORE = 5;
    factory(2, 2, LOBBY_B, 0);
    UNFUNDED[2] = 1;
    saves(0, NULL, 0);
    CHECK_EQ(entries(&has), 16); CHECK(has);
    n = slurp_to("watch.gzw", was, sizeof was);
    CI = 2;
    live(LOBBY_B);
    saves(NJ - 1, NULL, 0);
    CHECK_EQ(entries(&has), 16); CHECK(has);
    CI = 0;
    CHECK_EQ(entries(&has), 16); CHECK(!has);           /* LOBBY_A's gave way: in no journal, and not in the file */
    /* mutant slk-copy-once, slk-copied-stays */
    CHECK(n > 0 && slurp_to("watch.gzw.newer.2", now, sizeof now) == n && memcmp(was, now, n) == 0);
    CHECK(slurp_to("watch.gzw.newer", now, sizeof now) == n1 && memcmp(first, now, n1) == 0);
    /* a file that a copy holds already is not copied again */
    CHECK(gzp_bundle_keep_newer(&PF) == 0);
    n = slurp_to("watch.gzw.newer.3", was, sizeof was);
    CHECK(n > 0 && gzp_bundle_keep_newer(&PF) == 0);
    /* mutant slk-copy-same */
    CHECK_EQ(slurp_to("watch.gzw.newer.4", now, sizeof now), 0);
    gzp_pfile_close(&PF);
}

/* No copy can be made (the disk refuses it, or the file itself is gone): what only the file knew keeps its place, the
 * factory left out is one the journal holds, and the person is told of it. */
static void test_no_copy(int gone)
{
    static uint8_t now[1u << 20];
    char path[500];
    size_t pay;
    int has;
    sixteen_kept(0);
    E_MORE = 2;
    factory(0, 1, LOBBY_A, 0);
    saves(0, NULL, 0);
    snprintf(path, sizeof path, "%s/%s", DATA, gone ? "watch.gzw" : "watch.gzw.newer.tmp");
    CHECK((gone ? remove(path) : mkdir(path, 0700)) == 0);
    live(LOBBY_A);
    saves(NJ - 1, NULL, 0);
    /* mutant slk-copy-failed, slk-copy-no-file */
    CHECK_EQ(entries(&has), 16); CHECK(!has);
    CHECK_EQ(told(&pay), E0 + 2);
    /* mutant slk-copy-said */
    CHECK_EQ(PF.newer_kept, 0); CHECK_EQ(slurp_to("watch.gzw.newer", now, sizeof now), 0);
    if (!gone) CHECK(rmdir(path) == 0);
    CHECK(gzp_bun_write(&PF, NULL, 0) == 0);            /* and as soon as one can be made, the funded one is in */
    CHECK_EQ(entries(&has), 16); CHECK(has);
    CHECK_EQ(PF.newer_kept, 1); CHECK(slurp_to("watch.gzw.newer", now, sizeof now) > 0);
    if (!gone) {
        /* A read of the file that stops short is no copy, never a shorter one: a folder in the file's place opens
         * and cannot be read. Something is in it: an empty one has size 0 on some file systems, and nothing of it would
         * be read at all. */
        char file[500], aside[520], copy[520], in[520];
        snprintf(file, sizeof file, "%s/watch.gzw", DATA);
        snprintf(aside, sizeof aside, "%s.aside", file);
        snprintf(copy, sizeof copy, "%s.newer.2", file);
        snprintf(in, sizeof in, "%s/in", file);
        CHECK(rename(file, aside) == 0 && mkdir(file, 0700) == 0 && mkdir(in, 0700) == 0);
        PF.newer_kept = 0;
        /* mutant slk-copy-short */
        CHECK(gzp_bundle_keep_newer(&PF) == -1);
        CHECK_EQ(PF.newer_kept, 0); CHECK(access(copy, F_OK) != 0);
        CHECK(rmdir(in) == 0 && rmdir(file) == 0 && rename(aside, file) == 0);
        CHECK(gzp_bundle_keep_newer(&PF) == 0);         /* the whole file, once it can be read */
        CHECK_EQ(PF.newer_kept, 1); CHECK(slurp_to("watch.gzw.newer.2", now, sizeof now) > 0);
    }
    gzp_pfile_close(&PF);
}

/* channel_index of the channel of place `at`'s factory, noted: what gzp_bun_note says. */
static int index_note(int at, uint8_t state, uint8_t bent)
{
    uint8_t b[80], id[32];
    size_t n = 0;
    gz_record_t r;
    CI = at;
    memcpy(id, PLAN.node[PLAN.n_nodes - 1].txid, 32);
    id[31] ^= PLAN.chan_vout;
    id[0] ^= bent;
    CI = 0;
    CHECK(gz_rec_put(b, sizeof b, &n, 2, id, 32) == GZ_OK && gz_rec_put(b, sizeof b, &n, 18, &state, 1) == GZ_OK);
    r.type = 0x0005001cu; r.bytes.data = b; r.bytes.len = n;
    return gzp_bun_note(&r);
}

/* An attempt whose channel index is retired can never be funded: its entry goes and no other, whether the journal
 * knows it or the file alone. A program that does not run an entry cannot tell its channel and keeps it. */
static void test_retired(int pair)
{
    const int knows = pair || !RELEASE;
    int has;
    sixteen_kept(pair);
    factory(0, 1, LOBBY_A, 1);                          /* member 2: in a solo tree, the second output */
    live(LOBBY_A);
    saves(0, NULL, 0);
    CHECK_EQ(entries(&has), 16); CHECK(has);
    CHECK_EQ(PLAN.chan_vout, !pair);
    /* mutant slk-retire-any-state, slk-retire-any */
    CHECK_EQ(index_note(0, 1, 0), 0); CHECK_EQ(index_note(0, 2, 0), 0); CHECK_EQ(index_note(0, 3, 1), 0);
    /* mutant slk-retire-off, slk-retire-vout */
    CHECK_EQ(index_note(0, 3, 0), knows);
    CHECK(gzp_bun_write(&PF, NULL, 0) == 0);
    CHECK_EQ(entries(&has), 16); CHECK_EQ(has, !knows);  /* the one that gave way has its place again */
    /* mutant slk-retire-kept */
    CHECK_EQ(index_note(1, 3, 0), knows);
    CHECK(gzp_bun_write(&PF, NULL, 0) == 0);
    CI = 1; CHECK_EQ(entries(&has), knows ? 15 : 16); if (knows) CHECK(!has); CI = 0;
    gzp_pfile_close(&PF);
}

/* channel.md CN-1a (D-solo4b-26): the penalty file's entry of a member's S3 names the channel's OUTPUT. A leaf
 * pair's record has no field 28 and is output 0 of the transaction its id names, as before; a solo channel's carries
 * its index, and the transaction is the id with that index taken out again. Two channels of one solo transaction,
 * with the same revoked number, are two entries. */
static size_t s3_record(uint8_t *b, size_t cap, const uint8_t id[32], uint64_t n, const uint8_t *out, size_t out_len)
{
    static gz_ch_penalty_signed_t pen;
    uint8_t u32[4], u64[8];
    size_t at = 0;
    memset(&pen, 0, sizeof pen);
    memset(pen.prev_txid, 0xc7, 32);
    gz_put_u32(u32, GZ_CHE_REC_S3);
    gz_put_u64(u64, n);
    CHECK(gz_rec_put(b, cap, &at, 2, id, 32) == GZ_OK && gz_rec_put(b, cap, &at, 4, u32, 4) == GZ_OK &&
          gz_rec_put(b, cap, &at, 8, u64, 8) == GZ_OK &&
          gz_rec_put(b, cap, &at, 10, (const uint8_t *)&pen, sizeof pen) == GZ_OK);
    if (out) CHECK(gz_rec_put(b, cap, &at, 28, out, out_len) == GZ_OK);
    return at;
}

static void test_solo_output(void)
{
    static uint8_t b[sizeof(gz_ch_penalty_signed_t) + 256];
    static gz_chpf_entry_t e, e0, e1;
    gz_record_t r = { .type = 0x0005000cu };
    uint8_t txid[32], id0[32], id1[32], out[4];
    for (int i = 0; i < 32; i++) txid[i] = (uint8_t)(0x40 + i);
    memcpy(id0, txid, 32);            /* output 0's id is the txid; output 1's differs in the last byte alone */
    memcpy(id1, txid, 32);
    id1[31] ^= 1;
    r.bytes.data = b;
    /* a leaf pair's record: output 0 of the id's transaction, as it always was */
    r.bytes.len = s3_record(b, sizeof b, id0, 7, NULL, 0);
    CHECK(gzp_lwatch_entry_of(&r, &e) == 1 && e.n == 7 && e.funding_vout == 0 && !memcmp(e.funding_txid, txid, 32));
    /* the two channels of one solo transaction, both at n = 7 */
    gz_put_u32(out, 0);
    r.bytes.len = s3_record(b, sizeof b, id0, 7, out, 4);
    CHECK(gzp_lwatch_entry_of(&r, &e0) == 1 && e0.funding_vout == 0 && !memcmp(e0.funding_txid, txid, 32));
    gz_put_u32(out, 1);
    r.bytes.len = s3_record(b, sizeof b, id1, 7, out, 4);
    CHECK(gzp_lwatch_entry_of(&r, &e1) == 1);
    CHECK(e1.funding_vout == 1);                                   /* Kills solo-lw-output-zero. */
    CHECK(!memcmp(e1.funding_txid, txid, 32));                     /* Kills solo-lw-txid-is-id. */
    /* the last index a tree transaction's channel can have (the node's own bound, channel_terms), then the anchor's,
     * and one that only the id's last two bytes together would hold */
    {
        uint8_t id[32];
        const uint32_t last = GZ_TREE_MAX_OUTPUTS - 2u;
        memcpy(id, txid, 32);
        id[31] ^= (uint8_t)last;
        gz_put_u32(out, last);
        r.bytes.len = s3_record(b, sizeof b, id, 7, out, 4);
        CHECK(gzp_lwatch_entry_of(&r, &e) == 1 && e.funding_vout == last && !memcmp(e.funding_txid, txid, 32));   /* Kills solo-lw-index-short. */
        gz_put_u32(out, last + 1u);
        r.bytes.len = s3_record(b, sizeof b, id, 7, out, 4);
        CHECK(gzp_lwatch_entry_of(&r, &e) == -1);                  /* Kills solo-lw-wide-index. */
        gz_put_u32(out, 0x0102);
        r.bytes.len = s3_record(b, sizeof b, id, 7, out, 4);
        CHECK(gzp_lwatch_entry_of(&r, &e) == -1);
    }
    /* unreadable: an index of another width, or one no id can name */
    gz_put_u32(out, 1);
    r.bytes.len = s3_record(b, sizeof b, id1, 7, out, 3);
    CHECK(gzp_lwatch_entry_of(&r, &e) == -1);                      /* Kills solo-lw-width. */
    gz_put_u32(out, 0x10000);
    r.bytes.len = s3_record(b, sizeof b, id1, 7, out, 4);
    CHECK(gzp_lwatch_entry_of(&r, &e) == -1);                      /* Kills solo-lw-wide-index. */
    /* the file's key: the neighbour's entry of the same number is not this channel's */
    CHECK(gzp_lwatch_entry_same(txid, 1, 7, &e1) == 1 && gzp_lwatch_entry_same(txid, 0, 7, &e0) == 1);
    CHECK(gzp_lwatch_entry_same(txid, 0, 7, &e1) == 0);            /* Kills solo-pf-key-no-output. */
    CHECK(gzp_lwatch_entry_same(txid, 1, 8, &e1) == 0 && gzp_lwatch_entry_same(id1, 1, 7, &e1) == 0);
}

int main(int argc, char **argv)
{
    static const char *const left[] = { "data/watch.gzw", "data/watch.gzw.bad", "data/watch.gzw.newer",
                                        "data/watch.gzw.newer.2", "data/watch.gzw.newer.3", "data/watch.gzp", "data/watch.gzl", "data" };
    char dir[300], path[400];
    if (argc != 2 || snprintf(dir, sizeof dir, "%s/slkXXXXXX", argv[1]) >= (int)sizeof dir || !mkdtemp(dir)) return 2;
    snprintf(DATA, sizeof DATA, "%s/data", dir);
    snprintf(KEYS, sizeof KEYS, "%s/keys", dir);
    if (gz_sc_init() != GZ_SC_OK) return 2;
    if (mkdir(DATA, 0700) != 0 || mkdir(KEYS, 0700) != 0) { perror(dir); return 2; }
    test_solo_output();
    test_paid();
    test_attempts();
    test_file();
    test_restore();
    test_crowded(0);
    test_crowded(1);
    test_twice(0);
    test_twice(1);
    test_no_copy(0);
    test_no_copy(1);
    test_retired(0);
    test_retired(1);
    for (size_t i = 0; i < sizeof left / sizeof left[0]; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, left[i]);
        (void)remove(path);
    }
    return check_done();
}

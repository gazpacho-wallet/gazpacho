/* The program's view of the chain (program/tower/twview.h; spec/watchtower.md
 * 4.1, 11): what it saw and what spent the watched outpoints, a block's word
 * over the mempool's, what a reorganisation or the mempool takes back, and
 * (review rev381e H-2) a lookup that costs the same whatever was seen: a
 * tick asks once or more per running ladder, so a scan made a tick cost
 * (running ladders) x (transactions seen), both of a stranger's choosing. */
#define _POSIX_C_SOURCE 200809L   /* sigaction: the timed case */
#include "tw_test.h"
#include "twview.h"

#include <signal.h>
#include <unistd.h>

static void id_of(uint32_t i, uint8_t tag, uint8_t id[32])
{
    uint8_t b[5] = {(uint8_t)(i >> 24), (uint8_t)(i >> 16), (uint8_t)(i >> 8), (uint8_t)i, tag};
    gz_tw_sha256(b, 5, id);
}

static uint32_t gone_height;
static const uint8_t *gone_id;
static int gone_at(void *ctx, uint32_t h, const uint8_t txid[32])
{
    (void)ctx;
    return h == gone_height || (gone_id && memcmp(txid, gone_id, 32) == 0);
}

/* Kills v01-seen-block-overridden, v02-seen-change-unreported,
 * v03-spend-change-unreported, v04-spend-block-overridden,
 * v05-spender-not-replaced, v06-forget-no-reindex,
 * v07-forget-spend-by-spent-txid, v08-forget-count-wrong,
 * v11-outpoint-vout-ignored. */
static void test_view_rules(void)
{
    gz_twv v;
    uint8_t a[32], b[32], c[32], by1[32], by2[32], got[32];
    const uint8_t *raw = NULL;
    size_t len = 0;
    static const uint8_t ra[3] = {1, 2, 3}, rb[2] = {4, 5}, s1[1] = {6}, s2[2] = {7, 8};
    CHECK_EQ(gz_twv_init(&v), 0);
    id_of(1, 'a', a);
    id_of(2, 'a', b);
    id_of(3, 'a', c);
    id_of(1, 'b', by1);
    id_of(2, 'b', by2);
    CHECK_EQ(gz_twv_tx(&v, a, &raw, &len), GZ_TW_HEIGHT_NONE);
    CHECK_EQ(gz_twv_note_seen(&v, a, GZ_TW_HEIGHT_MEMPOOL, ra, 3), 1);
    CHECK_EQ(gz_twv_note_seen(&v, a, GZ_TW_HEIGHT_MEMPOOL, ra, 3), 0);   /* nothing new */
    CHECK_EQ(gz_twv_tx(&v, a, &raw, &len), GZ_TW_HEIGHT_MEMPOOL);
    CHECK(len == 3 && raw && memcmp(raw, ra, 3) == 0);
    CHECK_EQ(gz_twv_note_seen(&v, a, 100, ra, 3), 1);
    CHECK_EQ(gz_twv_note_seen(&v, a, GZ_TW_HEIGHT_MEMPOOL, ra, 3), 0);   /* a block's word stands */
    CHECK_EQ(gz_twv_tx(&v, a, &raw, &len), 100);
    CHECK_EQ(gz_twv_note_seen(&v, b, 101, rb, 2), 1);
    CHECK_EQ(gz_twv_tx(&v, b, &raw, &len), 101);
    CHECK(len == 2 && memcmp(raw, rb, 2) == 0);
    CHECK_EQ(gz_twv_tx(&v, c, &raw, &len), GZ_TW_HEIGHT_NONE);
    /* spends: by outpoint, vout and txid both */
    CHECK_EQ(gz_twv_spender(&v, a, 0, got, &raw, &len), GZ_TW_HEIGHT_NONE);
    CHECK_EQ(gz_twv_note_spend(&v, a, 1, by1, GZ_TW_HEIGHT_MEMPOOL, s1, 1), 1);
    CHECK_EQ(gz_twv_note_spend(&v, a, 1, by1, GZ_TW_HEIGHT_MEMPOOL, s1, 1), 0);   /* nothing new */
    CHECK_EQ(gz_twv_spender(&v, a, 0, got, &raw, &len), GZ_TW_HEIGHT_NONE);
    CHECK_EQ(gz_twv_spender(&v, b, 1, got, &raw, &len), GZ_TW_HEIGHT_NONE);
    CHECK_EQ(gz_twv_spender(&v, a, 1, got, &raw, &len), GZ_TW_HEIGHT_MEMPOOL);
    CHECK(memcmp(got, by1, 32) == 0 && len == 1 && raw[0] == 6);
    /* replaced in the mempool by another spender */
    CHECK_EQ(gz_twv_note_spend(&v, a, 1, by2, GZ_TW_HEIGHT_MEMPOOL, s2, 2), 0);
    CHECK_EQ(gz_twv_spender(&v, a, 1, got, &raw, &len), GZ_TW_HEIGHT_MEMPOOL);
    CHECK(memcmp(got, by2, 32) == 0 && len == 2 && raw[1] == 8);
    CHECK_EQ(gz_twv_note_spend(&v, a, 1, by2, 102, s2, 2), 1);
    CHECK_EQ(gz_twv_note_spend(&v, a, 1, by1, GZ_TW_HEIGHT_MEMPOOL, s1, 1), 0);   /* a block's word stands */
    CHECK_EQ(gz_twv_spender(&v, a, 1, got, &raw, &len), 102);
    CHECK(memcmp(got, by2, 32) == 0);
    CHECK_EQ(gz_twv_note_spend(&v, b, 0, by1, 101, s1, 1), 1);
    /* a reorganisation takes block 101 back: b and its spend go, the rest is found again */
    gone_height = 101;
    CHECK_EQ(gz_twv_forget(&v, gone_at, NULL), 2);
    CHECK_EQ(gz_twv_tx(&v, b, &raw, &len), GZ_TW_HEIGHT_NONE);
    CHECK_EQ(gz_twv_spender(&v, b, 0, got, &raw, &len), GZ_TW_HEIGHT_NONE);
    CHECK_EQ(gz_twv_tx(&v, a, &raw, &len), 100);
    CHECK_EQ(gz_twv_spender(&v, a, 1, got, &raw, &len), 102);
    CHECK_EQ(gz_twv_forget(&v, gone_at, NULL), 0);
    /* a forgotten one comes back new */
    CHECK_EQ(gz_twv_note_seen(&v, b, 103, rb, 2), 1);
    CHECK_EQ(gz_twv_tx(&v, b, &raw, &len), 103);
    /* a spend is forgotten by its spender's txid (the mempool dropped the spender), not the spent one's */
    gone_height = 0;
    gone_id = by2;
    CHECK_EQ(gz_twv_forget(&v, gone_at, NULL), 1);
    CHECK_EQ(gz_twv_spender(&v, a, 1, got, &raw, &len), GZ_TW_HEIGHT_NONE);
    CHECK_EQ(gz_twv_tx(&v, a, &raw, &len), 100);
    CHECK_EQ(gz_twv_tx(&v, b, &raw, &len), 103);
    gone_id = NULL;
    gz_twv_free(&v);
}

static int instrumented(void)
{
    const char *p = getenv("LD_PRELOAD");
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    return 1;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(memory_sanitizer) || __has_feature(thread_sanitizer)
    return 1;
#endif
#endif
    return p && strstr(p, "vgpreload") != NULL;   /* valgrind */
}

static void over_budget(int sig)
{
    static const char m[] = "\nCHECK failed: the lookups of one tick outlast their budget (a scan per lookup?)\n";
    (void)sig;
    if (write(2, m, sizeof m - 1) < 0) _exit(1);
    _exit(1);
}

/* Review rev381e H-2: the work of one tick no longer grows with (running
 * ladders) x (transactions seen). 300,000 transactions seen and 300,000
 * outpoints spent (a stranger's triggers and its ladders' outpoints), then
 * a tick's lookups: one height and one spender for each of 300,000 running
 * ladders. Through the index it takes well under a second here; a scan per
 * lookup is 4.5 * 10^10 comparisons of 32 bytes for the heights alone,
 * minutes. The budget (10 s, SIGALRM) is about thirty times or more what
 * the indexed lookups take on a loaded runner and a small part of what a
 * scan takes; under a sanitizer or valgrind it runs unbudgeted, for its
 * memory. Every lookup must also find its own entry. Kills
 * v09-tx-lookup-scans, v10-spender-lookup-scans. */
#define VIEW_N 300000u
static void test_view_tick_work(void)
{
    gz_twv v;
    uint32_t i, wrong = 0;
    uint8_t id[32], by[32], got[32], *ids;
    static const uint8_t r[4] = {9, 9, 9, 9};
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = over_budget;
    sigaction(SIGALRM, &sa, NULL);
    CHECK_EQ(gz_twv_init(&v), 0);
    for (i = 0; i < VIEW_N; i++) {
        id_of(i, 't', id);
        id_of(i, 's', by);
        gz_twv_note_seen(&v, id, 1000 + i % 100, r, 4);
        gz_twv_note_spend(&v, id, i & 3, by, GZ_TW_HEIGHT_MEMPOOL, r, 4);
    }
    /* the ids are hashed before the clock starts: at -O0 their SHA-256s
     * alone took most of the budget, which timed the test, not the view */
    ids = malloc((size_t)VIEW_N * 64);
    CHECK(ids != NULL);
    if (!ids) {
        gz_twv_free(&v);
        return;
    }
    for (i = 0; i < VIEW_N; i++) {
        id_of(i, 't', ids + (size_t)i * 64);
        id_of(i, 's', ids + (size_t)i * 64 + 32);
    }
    if (!instrumented()) alarm(10);
    for (i = 0; i < VIEW_N; i++) {
        const uint8_t *raw = NULL;
        size_t len = 0;
        uint32_t q = (i * 7919u) % VIEW_N;   /* not in the order noted */
        const uint8_t *qid = ids + (size_t)q * 64, *qby = qid + 32;
        if (gz_twv_tx(&v, qid, &raw, &len) != 1000 + q % 100 || len != 4) wrong++;
        if (gz_twv_spender(&v, qid, q & 3, got, &raw, &len) != GZ_TW_HEIGHT_MEMPOOL || memcmp(got, qby, 32) != 0)
            wrong++;
    }
    alarm(0);
    CHECK_EQ(wrong, 0);
    free(ids);
    gz_twv_free(&v);
}

int main(void)
{
    test_view_rules();
    test_view_tick_work();
    return tw_done("tower_view");
}

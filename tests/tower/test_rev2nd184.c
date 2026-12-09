/* Review rev2nd184 of PR #184: failing tests for its findings (scratch).
 *   H1  a standard, consensus-valid transaction over 100,000 bytes, or with
 *       more than 4,096 outputs, does not parse; in a block that stops the
 *       watch loop for good (program/tower/main.c process_block, follow).
 *   M1  a restart after a blob's retain_until drops a ladder already armed
 *       (E5: an armed blob stays armed until its outpoints are spent B deep).
 *   M2  one damaged entry in the middle of tower.log cuts every later
 *       acknowledged blob at the next start. */
#define _GNU_SOURCE
#include "tw_test.h"

#include <fcntl.h>
#include <secp256k1.h>
#include <sodium.h>
#include <sys/stat.h>
#include <unistd.h>

#include "twstore.h"

static secp256k1_context *ctx;

/* ---- H1 */

static void put(uint8_t **p, const void *b, size_t n)
{
    memcpy(*p, b, n);
    *p += n;
}
static void le32(uint8_t **p, uint32_t v)
{
    uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    put(p, b, 4);
}
static void le64(uint8_t **p, uint64_t v)
{
    le32(p, (uint32_t)v);
    le32(p, (uint32_t)(v >> 32));
}
static void cs(uint8_t **p, uint64_t v)
{
    if (v < 0xfd) {
        uint8_t b = (uint8_t)v;
        put(p, &b, 1);
    } else {
        uint8_t b[3] = {0xfd, (uint8_t)v, (uint8_t)(v >> 8)};
        put(p, b, 3);
    }
}

/* 13 P2WSH inputs, each with Core's standard maximum witness (99 items of 80
 * bytes and a 52-byte script that drops them): about 104 KB, weight about
 * 106,000, well below MAX_STANDARD_TX_WEIGHT (400,000). Relayed by any node. */
static size_t big_standard_tx(uint8_t *out)
{
    uint8_t *p = out, z[80], script[52];
    unsigned i, k;
    memset(z, 0x5a, sizeof z);
    for (i = 0; i < 49; i++) script[i] = 0x6d;   /* OP_2DROP */
    script[49] = 0x75;                           /* OP_DROP */
    script[50] = 0x51;                           /* OP_TRUE */
    script[51] = 0x61;                           /* OP_NOP */
    le32(&p, 2);
    put(&p, "\x00\x01", 2);
    cs(&p, 13);
    for (i = 0; i < 13; i++) {
        uint8_t txid[32];
        memset(txid, (int)(i + 1), 32);
        put(&p, txid, 32);
        le32(&p, i);
        cs(&p, 0);
        le32(&p, 0xfffffffd);
    }
    cs(&p, 1);
    le64(&p, 100000);
    cs(&p, 22);
    put(&p, "\x00\x14" "aaaaaaaaaaaaaaaaaaaa", 22);
    for (i = 0; i < 13; i++) {
        cs(&p, 100);
        for (k = 0; k < 99; k++) {
            cs(&p, 80);
            put(&p, z, 80);
        }
        cs(&p, sizeof script);
        put(&p, script, sizeof script);
    }
    le32(&p, 0);
    return (size_t)(p - out);
}

/* One input, 5,000 P2WPKH outputs: consensus-valid (a miner may include it). */
static size_t many_outputs_tx(uint8_t *out)
{
    uint8_t *p = out, txid[32];
    unsigned i;
    memset(txid, 7, 32);
    le32(&p, 2);
    put(&p, "\x00\x01", 2);
    cs(&p, 1);
    put(&p, txid, 32);
    le32(&p, 0);
    cs(&p, 0);
    le32(&p, 0xfffffffd);
    cs(&p, 5000);
    for (i = 0; i < 5000; i++) {
        le64(&p, 330);
        cs(&p, 22);
        put(&p, "\x00\x14" "bbbbbbbbbbbbbbbbbbbb", 22);
    }
    cs(&p, 1);
    cs(&p, 64);
    memset(p, 1, 64);
    p += 64;
    le32(&p, 0);
    return (size_t)(p - out);
}

static void h1(void)
{
    uint8_t *raw = malloc(400000);
    size_t n, off;
    gz_tw_tx tx;
    n = big_standard_tx(raw);
    CHECK(n > 100000);
    off = 0;
    /* the block path (process_block) parses every transaction this way */
    CHECK_EQ(gz_tw_tx_parse_at(raw, n, &off, &tx), 0);
    if (off == n) gz_tw_tx_free(&tx);
    n = many_outputs_tx(raw);
    off = 0;
    CHECK_EQ(gz_tw_tx_parse_at(raw, n, &off, &tx), 0);
    if (off == n) gz_tw_tx_free(&tx);
    free(raw);
}

/* ---- M1 and M2: a real store in a temporary folder */

static uint8_t tower_key[33];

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

typedef struct member {
    uint8_t sk[32], pk[32];
} member;

static void open_session(gz_tw_engine *e, member *m, uint32_t size)
{
    uint8_t d[32], sig[64], a[16] = {0};
    gz_tw_sha256((const uint8_t *)"rev2nd184 member", 16, m->sk);
    gz_tw_pubkeys(ctx, m->sk, m->pk, NULL);
    gz_tw_digest_session(tower_key, m->pk, size, d);
    gz_tw_sign(ctx, m->sk, d, sig);
    CHECK_EQ(gz_tw_session_open(e, m->pk, size, sig, a, a), GZ_TW_OK);
}

static int store(gz_tw_engine *e, const member *m, uint8_t kind, const uint8_t loc[16], uint32_t retain,
                 const uint8_t *ct, size_t len)
{
    uint8_t h[32], d[32], sig[64];
    gz_tw_sha256(ct, len, h);
    gz_tw_digest_store(loc, kind, retain, h, d);
    gz_tw_sign(ctx, m->sk, d, sig);
    return gz_tw_store(e, m->pk, kind, loc, retain, ct, len, sig, NULL);
}

static gz_tw_engine *start(const char *dir, gz_tws **st, uint32_t tip)
{
    uint8_t secret[32];
    gz_tw_terms t = terms();
    gz_tw_engine *e;
    CHECK_EQ(gz_tws_open(&GZ_TWS_POSIX, dir, 3, st, secret), GZ_TWS_OK);
    e = gz_tw_engine_new(secret, &t, gz_tws_persist, *st);
    gz_tw_engine_tower_key(e, tower_key);
    /* main.c's start: the node's tip, the log, expiry, compaction */
    gz_tw_engine_set_tip(e, tip, NULL);
    CHECK_EQ(gz_tws_load(*st, e, NULL), GZ_TWS_OK);
    gz_tw_engine_expire(e);
    CHECK_EQ(gz_tws_compact(*st, e), GZ_TWS_OK);
    return e;
}

static void m1(void)
{
    char dir[] = "/tmp/rev2nd184-m1-XXXXXX";
    gz_tws *st;
    gz_tw_engine *e;
    gz_tw_sched *s;
    member m;
    uint8_t T[400], r0[400], r1[400], pt[1024], ct[1024 + 16], Tid[32], loc[16];
    size_t Tn, n0, n1;
    gz_tw_header hd = {1, 21, 1};
    gz_tw_record_in rec;
    uint64_t v = 100000;
    tw_in in;
    if (!mkdtemp(dir)) abort();
    memset(&in, 9, sizeof in);
    in.vout = 0;
    in.seq = 0xfffffffd;
    Tn = tw_tx(3, &in, 1, &v, 1, 0x11, T);
    tw_txid(T, Tn, Tid);
    n0 = tw_rung(Tid, 0, 0xfffffffd, 100000 - 300, r0);
    n1 = tw_rung(Tid, 0, 20, 100000 - 800, r1);   /* lock 20 */
    memset(&rec, 0, sizeof rec);
    rec.kind = GZ_TW_KIND_LADDER;
    rec.ladder.target = 0;
    memcpy(rec.ladder.spent_txid, Tid, 32);
    rec.ladder.n_rungs = 2;
    rec.ladder.rung[0] = r0;
    rec.ladder.rung_len[0] = (uint32_t)n0;
    rec.ladder.rung[1] = r1;
    rec.ladder.rung_len[1] = (uint32_t)n1;
    CHECK_EQ(gz_tw_blob_build(&hd, &rec, 1, 1024, pt), 0);
    gz_tw_state_seal(Tid, pt, 1024, ct);
    gz_tw_state_locator(Tid, loc);

    e = start(dir, &st, 100);
    open_session(e, &m, 1024);
    CHECK_EQ(store(e, &m, 1, loc, 1000, ct, sizeof ct), GZ_TW_OK);   /* retain_until 1000 */
    /* T confirms at 990, inside the retention: the blob arms */
    gz_tw_engine_set_tip(e, 990, NULL);
    s = gz_tw_sched_new(6, 100);
    CHECK_EQ(gz_tw_sched_arm(s, e, T, Tn), 1);
    gz_tw_sched_free(s);
    gz_tw_engine_free(e);
    gz_tws_close(st);

    /* the daily reboot at height 1001, rung 1 not yet out (due at 1010);
     * the rescan reads block 990 again and re-arms the trigger */
    e = start(dir, &st, 1001);
    gz_tw_engine_set_tip(e, 990, NULL);   /* follow() sets the tip to the rescanned height */
    s = gz_tw_sched_new(6, 100);
    CHECK_EQ(gz_tw_sched_arm(s, e, T, Tn), 1);   /* M1: 0, the ladder is gone */
    gz_tw_sched_free(s);
    gz_tw_engine_free(e);
    gz_tws_close(st);
}

static void m2(void)
{
    char dir[] = "/tmp/rev2nd184-m2-XXXXXX", lp[256];
    gz_tws *st;
    gz_tw_engine *e;
    member m;
    uint8_t blob[3][600], loc[3][16];
    unsigned i;
    int fd;
    off_t pos;
    if (!mkdtemp(dir)) abort();
    e = start(dir, &st, 100);
    open_session(e, &m, 1024);
    for (i = 0; i < 3; i++) {
        memset(blob[i], (int)(0x40 + i), sizeof blob[i]);
        memset(loc[i], (int)(0x10 + i), 16);
        CHECK_EQ(store(e, &m, 2, loc[i], 5000, blob[i], sizeof blob[i]), GZ_TW_OK);   /* acknowledged */
    }
    gz_tw_engine_free(e);
    gz_tws_close(st);
    /* one bit of the second blob flips on disk (the log holds session, store 0, store 1, store 2) */
    snprintf(lp, sizeof lp, "%s/tower.log", dir);
    fd = open(lp, O_RDWR);
    {
        uint8_t *all = malloc(1 << 20);
        ssize_t n = read(fd, all, 1 << 20);
        uint8_t *hit = memmem(all, (size_t)n, blob[1], sizeof blob[1]);
        CHECK(hit != NULL);
        pos = hit ? (off_t)(hit - all) + 300 : 0;
        free(all);
    }
    {
        uint8_t b;
        if (pread(fd, &b, 1, pos) != 1) abort();
        b ^= 1;
        if (pwrite(fd, &b, 1, pos) != 1) abort();
    }
    close(fd);
    e = start(dir, &st, 101);
    /* blob 2 was acknowledged and is intact on disk: it must still be held */
    {
        size_t n = 0;
        n = gz_tw_backup_read(e, loc[2], NULL, NULL);
        CHECK_EQ(n, 1);   /* M2: 0, cut with the damaged entry before it */
        n = gz_tw_backup_read(e, loc[0], NULL, NULL);
        CHECK_EQ(n, 1);
    }
    gz_tw_engine_free(e);
    gz_tws_close(st);
}

/* L1: a session whose blobs all expired is kept (11), so a check is answered
 * "none"; after a restart's compaction it is forgotten as never used. */
static void l1(void)
{
    char dir[] = "/tmp/rev2nd184-l1-XXXXXX";
    gz_tws *st;
    gz_tw_engine *e;
    member m;
    uint8_t blob[100], loc[16], ch[32] = {1}, d[32], sig[64], ans[32], tsig[64];
    if (!mkdtemp(dir)) abort();
    memset(blob, 3, sizeof blob);
    memset(loc, 4, sizeof loc);
    e = start(dir, &st, 100);
    open_session(e, &m, 1024);
    CHECK_EQ(store(e, &m, 2, loc, 200, blob, sizeof blob), GZ_TW_OK);
    gz_tw_engine_free(e);
    gz_tws_close(st);
    e = start(dir, &st, 400);   /* past retain_until: the blob expires, the log is compacted */
    gz_tw_engine_free(e);
    gz_tws_close(st);
    e = start(dir, &st, 401);   /* the next restart reads a session with no blob */
    gz_tw_digest_query(tower_key, m.pk, ch, loc, d);
    gz_tw_sign(ctx, m.sk, d, sig);
    CHECK_EQ(gz_tw_check_blob(e, m.pk, loc, ch, sig, ans, tsig), GZ_TW_OK);   /* L1: unknown_session */
    gz_tw_engine_free(e);
    gz_tws_close(st);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (sodium_init() < 0) return 1;
    h1();
    m1();
    m2();
    l1();
    secp256k1_context_destroy(ctx);
    return tw_done("rev2nd184");
}

/* The tower's session and store engine and its signed answers (TB-L5, TB-L6;
 * spec/watchtower.md 2.1, 2.4, 2.5, 3, 5, 6, 11 with E6), and the member's
 * factory-blob sequence against it (2.4.1, E3: TB-M4's pure half). */
#include "tw_test.h"

#include <secp256k1.h>
#include <sodium.h>

static secp256k1_context *ctx;
static uint8_t tower_sk[32], tower_key[33];

static void secret_of(unsigned i, uint8_t sk[32])
{
    uint8_t b[4] = {(uint8_t)(i >> 24), (uint8_t)(i >> 16), (uint8_t)(i >> 8), (uint8_t)i};
    gz_tw_sha256(b, 4, sk);
}

typedef struct member {
    uint8_t sk[32], pk[32];
} member;

static void member_of(unsigned i, member *m)
{
    secret_of(1000 + i, m->sk);
    if (tws_pubkeys(m->sk, m->pk, NULL)) abort();
}

static gz_tw_terms terms(void)
{
    gz_tw_terms t;
    memset(&t, 0, sizeof t);
    t.network = 3;
    t.max_blob = 131072;
    t.max_blobs_per_session = 20;
    t.max_retention = 1000;
    t.max_sessions_per_connection = 4;
    t.storage_budget = 100u * 1024 * 1024;
    t.storage_reserve = 1024 * 1024;
    t.max_sessions_per_addr = 1000000;
    t.max_sessions_per_prefix = 1000000;
    t.empty_session_expiry = 144;
    return t;
}

static int open_s(gz_tw_engine *e, const member *m, uint32_t size, unsigned addr)
{
    uint8_t sig[64], a[16], p[16];
    memset(a, 0, 16);
    memset(p, 0, 16);
    a[12] = (uint8_t)(addr >> 24);
    a[13] = (uint8_t)(addr >> 16);
    a[14] = (uint8_t)(addr >> 8);
    a[15] = (uint8_t)addr;
    memcpy(p, a, 15);   /* its /24 */
    tws_session(m->sk, tower_key, m->pk, size, sig);
    return gz_tw_session_open(e, m->pk, size, sig, a, p);
}

static int store_s(gz_tw_engine *e, const member *m, uint8_t kind, const uint8_t loc[16], uint32_t retain,
                   const uint8_t *blob, size_t len, gz_tw_ack *ack)
{
    uint8_t h[32], sig[64];
    gz_tw_sha256(blob, len, h);
    tws_store(m->sk, loc, kind, retain, h, sig);
    return gz_tw_store(e, m->pk, kind, loc, retain, blob, len, sig, ack);
}

static int check_s(gz_tw_engine *e, const member *m, const uint8_t loc[16], const uint8_t chal[32], uint8_t ans[32])
{
    uint8_t d[32], sig[64], tsig[64];
    int r;
    tws_query(m->sk, tower_key, m->pk, chal, loc, sig);
    r = gz_tw_check_blob(e, m->pk, loc, chal, sig, ans, tsig);
    if (r == GZ_TW_OK) {
        gz_tw_digest_check(m->pk, chal, loc, ans, d);
        CHECK(gz_tw_verify_tower(ctx, tower_key, d, tsig) == 0);
    }
    return r;
}

static int ack_ok(const member *m, const gz_tw_ack *a)
{
    uint8_t d[32];
    gz_tw_digest_ack(m->pk, a->locator, a->kind, a->retain_until, a->start_height, a->blob_hash, d);
    return gz_tw_verify_tower(ctx, tower_key, d, a->sig) == 0;
}

/* --- durability: a persist callback that can refuse */
static int persist_fail;
static size_t persist_calls;
static int persist_cb(void *c, const gz_tw_persist_rec *r)
{
    (void)c;
    (void)r;
    persist_calls++;
    return persist_fail ? -1 : 0;
}

static void test_store_rules(void)
{
    gz_tw_terms t = terms();
    gz_tw_engine *e = tws_engine_new(tower_sk, &t, persist_cb, NULL);
    member a, b;
    uint8_t loc[16], blob[1024 + 16], blob2[1024 + 16], ans[32], chal[32], h[32], d[32], sig[64];
    gz_tw_ack ack, ack2;
    member_of(1, &a);
    member_of(2, &b);
    gz_tw_engine_set_tip(e, 100, NULL);
    memset(loc, 0x10, 16);
    memset(blob, 0x55, sizeof blob);
    memset(blob2, 0x66, sizeof blob2);
    CHECK_EQ(open_s(e, &a, 1024, 1), GZ_TW_OK);
    CHECK_EQ(open_s(e, &b, 1024, 2), GZ_TW_OK);
    CHECK_EQ(open_s(e, &a, 2048, 1), GZ_TW_R_WRONG_SIZE);   /* the same session with another size */
    /* stored: acknowledged with the tower's signature over the exact bytes (5) */
    CHECK_EQ(store_s(e, &a, 1, loc, 600, blob, sizeof blob, &ack), GZ_TW_OK);
    CHECK(ack_ok(&a, &ack));
    CHECK_EQ(ack.start_height, 100);
    CHECK_EQ(ack.retain_until, 600);
    gz_tw_sha256(blob, sizeof blob, h);
    CHECK(memcmp(ack.blob_hash, h, 32) == 0);
    /* a byte-identical resend is acknowledged again; a different blob is refused (mutant 4) */
    CHECK_EQ(store_s(e, &a, 1, loc, 600, blob, sizeof blob, &ack2), GZ_TW_OK);
    CHECK(ack_ok(&a, &ack2));
    CHECK_EQ(store_s(e, &a, 1, loc, 600, blob2, sizeof blob2, &ack2), GZ_TW_R_DIFFERENT_BLOB);
    memset(chal, 0xc1, 32);
    CHECK_EQ(check_s(e, &a, loc, chal, ans), GZ_TW_OK);
    {
        uint8_t pre[32 + sizeof blob], want[32];
        memcpy(pre, chal, 32);
        memcpy(pre + 32, blob, sizeof blob);
        gz_tw_sha256(pre, sizeof pre, want);
        CHECK(memcmp(ans, want, 32) == 0);   /* the first blob still held, not replaced */
    }
    /* sessions kept apart: b stores another blob under the same locator */
    CHECK_EQ(store_s(e, &b, 1, loc, 600, blob2, sizeof blob2, &ack2), GZ_TW_OK);
    CHECK_EQ(gz_tw_engine_match(e, (const uint8_t[32]){0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
                                                        0x10, 0x10, 0x10, 0x10, 0x10, 0x10},
                                NULL, NULL),
             2);
    /* sizes: a state blob not of state_blob_size, a blob over max_blob */
    CHECK_EQ(store_s(e, &a, 1, (const uint8_t *)"0123456789abcdef", 600, blob, sizeof blob - 1, NULL),
             GZ_TW_R_WRONG_SIZE);
    {
        static uint8_t big[131073];
        CHECK_EQ(store_s(e, &a, 2, (const uint8_t *)"0123456789abcdef", 600, big, sizeof big, NULL),
                 GZ_TW_R_TOO_LARGE);
    }
    /* retention: beyond max_retention, or not above the tip */
    CHECK_EQ(store_s(e, &a, 2, (const uint8_t *)"0123456789abcdeg", 1101, blob, 100, NULL),
             GZ_TW_R_RETENTION_TOO_LONG);
    CHECK_EQ(store_s(e, &a, 2, (const uint8_t *)"0123456789abcdeg", 100, blob, 100, NULL), GZ_TW_R_RETENTION_LOWERED);
    CHECK_EQ(store_s(e, &a, 9, (const uint8_t *)"0123456789abcdeg", 600, blob, 100, NULL), GZ_TW_R_BAD_REQUEST);
    /* a bad session signature on store, check, status, extend and delete (WT-T11, mutant 16) */
    memset(sig, 0, 64);
    CHECK_EQ(gz_tw_store(e, a.pk, 2, loc, 600, blob, 100, sig, NULL), GZ_TW_R_BAD_SIGNATURE);
    {
        uint8_t tsig[64], th[32];
        uint32_t tip, cnt;
        tws_query(b.sk, tower_key, a.pk, chal, loc, sig);   /* b's key, a's session */
        CHECK_EQ(gz_tw_check_blob(e, a.pk, loc, chal, sig, ans, tsig), GZ_TW_R_BAD_SIGNATURE);
        CHECK_EQ(gz_tw_status(e, a.pk, chal, sig, &tip, th, &cnt, tsig), GZ_TW_R_BAD_SIGNATURE);
        CHECK_EQ(gz_tw_extend(e, a.pk, loc, 700, sig, NULL), GZ_TW_R_BAD_SIGNATURE);
        CHECK_EQ(gz_tw_delete(e, a.pk, loc, sig), GZ_TW_R_BAD_SIGNATURE);
        /* a valid status: tip, and the live blobs of this session */
        {
            static const uint8_t z[16];
            uint8_t hash[32];
            memset(hash, 0xee, 32);
            gz_tw_engine_set_tip(e, 100, hash);
            tws_query(a.sk, tower_key, a.pk, chal, z, sig);
            CHECK_EQ(gz_tw_status(e, a.pk, chal, sig, &tip, th, &cnt, tsig), GZ_TW_OK);
            CHECK_EQ(tip, 100);
            CHECK_EQ(cnt, 1);
            gz_tw_digest_status(a.pk, chal, tip, th, cnt, d);
            CHECK(gz_tw_verify_tower(ctx, tower_key, d, tsig) == 0);
            /* a status over an old challenge does not verify for a fresh one (WT-T9) */
            {
                uint8_t fresh[32];
                memset(fresh, 0xc2, 32);
                gz_tw_digest_status(a.pk, fresh, tip, th, cnt, d);
                CHECK(gz_tw_verify_tower(ctx, tower_key, d, tsig) != 0);
            }
        }
    }
    /* unknown session */
    {
        member c;
        member_of(3, &c);
        CHECK_EQ(store_s(e, &c, 1, loc, 600, blob, sizeof blob, NULL), GZ_TW_R_UNKNOWN_SESSION);
    }
    /* extend: lowering refused (mutant 14), raising acknowledged with the new value */
    tws_extend(a.sk, tower_key, a.pk, loc, 599, sig);
    CHECK_EQ(gz_tw_extend(e, a.pk, loc, 599, sig, NULL), GZ_TW_R_RETENTION_LOWERED);
    tws_extend(a.sk, tower_key, a.pk, loc, 900, sig);
    CHECK_EQ(gz_tw_extend(e, a.pk, loc, 900, sig, &ack), GZ_TW_OK);
    CHECK_EQ(ack.retain_until, 900);
    CHECK(ack_ok(&a, &ack));
    /* delete */
        tws_delete(b.sk, tower_key, b.pk, loc, sig);
    CHECK_EQ(gz_tw_delete(e, b.pk, loc, sig), GZ_TW_OK);
    CHECK_EQ(gz_tw_delete(e, b.pk, loc, sig), GZ_TW_R_NOT_FOUND);
    /* nothing acknowledged when the durable write fails (mutant 13) */
    persist_fail = 1;
    CHECK_EQ(store_s(e, &a, 2, (const uint8_t *)"zzzzzzzzzzzzzzzz", 600, blob, 100, &ack), GZ_TW_R_STORAGE);
    CHECK_EQ(gz_tw_backup_read(e, (const uint8_t *)"zzzzzzzzzzzzzzzz", NULL, NULL), 0);
    persist_fail = 0;
    /* retention: an acknowledged blob is returned at retain_until, gone at + 1 */
    memset(chal, 0xc3, 32);
    gz_tw_engine_set_tip(e, 900, NULL);
    gz_tw_engine_expire(e);
    CHECK_EQ(check_s(e, &a, loc, chal, ans), GZ_TW_OK);
    CHECK(ans[0] | ans[1] | ans[31]);
    gz_tw_engine_set_tip(e, 901, NULL);
    gz_tw_engine_expire(e);
    CHECK_EQ(check_s(e, &a, loc, chal, ans), GZ_TW_OK);
    {
        static const uint8_t z[32];
        CHECK(memcmp(ans, z, 32) == 0);   /* "none" */
    }
    tws_engine_free(e);
}

static void collect(void *c, const uint8_t *b, size_t n)
{
    (void)b;
    *(size_t *)c += n;
}

static void test_backup_read(void)
{
    gz_tw_terms t = terms();
    gz_tw_engine *e = tws_engine_new(tower_sk, &t, NULL, NULL);
    member a, b;
    uint8_t loc[16], sb[2048 + 16], bb[300];
    size_t got = 0;
    member_of(1, &a);
    member_of(2, &b);
    gz_tw_engine_set_tip(e, 10, NULL);
    open_s(e, &a, 2048, 1);
    open_s(e, &b, 2048, 2);
    memset(loc, 0x22, 16);
    memset(sb, 1, sizeof sb);
    memset(bb, 2, sizeof bb);
    /* a state blob under a locator: backup_read answers "none", as for an unknown locator (mutant 15) */
    CHECK_EQ(store_s(e, &a, 1, loc, 500, sb, sizeof sb, NULL), GZ_TW_OK);
    CHECK_EQ(gz_tw_backup_read(e, loc, collect, &got), 0);
    CHECK_EQ(got, 0);
    CHECK_EQ(gz_tw_backup_read(e, (const uint8_t *)"unknown-locator!", collect, &got), 0);
    /* backup blobs under one locator from two sessions: both returned */
    CHECK_EQ(store_s(e, &b, 2, loc, 500, bb, sizeof bb, NULL), GZ_TW_OK);
    CHECK_EQ(store_s(e, &a, 2, (const uint8_t *)"another-locator!", 500, bb, 100, NULL), GZ_TW_OK);
    {
        member c;
        member_of(3, &c);
        open_s(e, &c, 2048, 3);
        CHECK_EQ(store_s(e, &c, 2, loc, 500, bb, 200, NULL), GZ_TW_OK);
    }
    got = 0;
    CHECK_EQ(gz_tw_backup_read(e, loc, collect, &got), 2);
    CHECK_EQ(got, 300 + 200);
    tws_engine_free(e);
}

/* WT-T7: a host opens 1,000 sessions, each with a full-size blob under the
 * member's locator; the member's blob is still stored, acknowledged and
 * matched (no cap per locator, mutant 5). */
static void test_no_locator_cap(void)
{
    gz_tw_terms t = terms();
    gz_tw_engine *e = tws_engine_new(tower_sk, &t, NULL, NULL);
    static uint8_t blob[65536 + 16];
    uint8_t T[32], loc[16];
    member m;
    gz_tw_ack ack;
    unsigned i;
    memset(T, 0x77, 32);
    gz_tw_state_locator(T, loc);
    gz_tw_engine_set_tip(e, 10, NULL);
    for (i = 0; i < 1000; i++) {
        member h;
        member_of(5000 + i, &h);
        CHECK_EQ(open_s(e, &h, 65536, 77), GZ_TW_OK);
        blob[0] = (uint8_t)i;
        blob[1] = (uint8_t)(i >> 8);
        CHECK_EQ(store_s(e, &h, 1, loc, 500, blob, sizeof blob, NULL), GZ_TW_OK);
    }
    member_of(1, &m);
    CHECK_EQ(open_s(e, &m, 65536, 1), GZ_TW_OK);
    memset(blob, 0xab, sizeof blob);
    CHECK_EQ(store_s(e, &m, 1, loc, 500, blob, sizeof blob, &ack), GZ_TW_OK);
    CHECK(ack_ok(&m, &ack));
    CHECK_EQ(gz_tw_engine_match(e, T, NULL, NULL), 1001);
    tws_engine_free(e);
}

/* E6: admission. Sessions opened from many addresses until admission
 * refuses; an existing member's next state and backup blobs are still
 * acknowledged and its check still matches (b-M3, mutant 33). */
static void test_admission(void)
{
    gz_tw_terms t = terms();
    gz_tw_engine *e;
    member m;
    static uint8_t blob[4096 + 16];
    uint8_t chal[32], ans[32];
    unsigned i, opened = 0;
    int refused = 0;
    t.storage_budget = 200 * 4112;           /* room for 200 state blobs */
    t.storage_reserve = 20 * 4112;           /* new sessions stop with 20 blobs' room left */
    t.max_sessions_per_addr = 2;
    t.max_sessions_per_prefix = 3;
    e = tws_engine_new(tower_sk, &t, NULL, NULL);
    gz_tw_engine_set_tip(e, 10, NULL);
    member_of(1, &m);
    CHECK_EQ(open_s(e, &m, 4096, 0x0a000001), GZ_TW_OK);
    /* per address and per /24 */
    {
        member x;
        member_of(900, &x);
        CHECK_EQ(open_s(e, &x, 4096, 0x0b000001), GZ_TW_OK);
        member_of(901, &x);
        CHECK_EQ(open_s(e, &x, 4096, 0x0b000001), GZ_TW_OK);
        member_of(902, &x);
        CHECK_EQ(open_s(e, &x, 4096, 0x0b000001), GZ_TW_R_QUOTA_FULL);   /* third from one address */
        CHECK_EQ(open_s(e, &x, 4096, 0x0b000002), GZ_TW_OK);              /* third in the /24 */
        member_of(903, &x);
        CHECK_EQ(open_s(e, &x, 4096, 0x0b000003), GZ_TW_R_QUOTA_FULL);   /* fourth in the /24 */
    }
    /* a flood from many prefixes fills storage until admission refuses */
    for (i = 0; i < 400 && !refused; i++) {
        member x;
        int r;
        member_of(10000 + i, &x);
        r = open_s(e, &x, 4096, 0x0c000000u + (i << 8));
        if (r == GZ_TW_R_QUOTA_FULL) {
            refused = 1;
            break;
        }
        CHECK_EQ(r, GZ_TW_OK);
        opened++;
        memset(blob, (int)i, sizeof blob);
        CHECK_EQ(store_s(e, &x, 1, (const uint8_t *)"flood-locator-00", 500, blob, sizeof blob, NULL), GZ_TW_OK);
    }
    CHECK(refused);
    CHECK(opened >= 170 && opened <= 181);
    /* the existing member: its next state blob and backup blob are acknowledged */
    {
        gz_tw_ack ack;
        uint8_t loc[16], pre[32 + sizeof blob], want[32];
        memset(loc, 0x5e, 16);
        memset(blob, 0x5e, sizeof blob);
        CHECK_EQ(store_s(e, &m, 1, loc, 500, blob, sizeof blob, &ack), GZ_TW_OK);
        CHECK(ack_ok(&m, &ack));
        CHECK_EQ(store_s(e, &m, 2, (const uint8_t *)"member-backup-01", 500, blob, 1024, &ack), GZ_TW_OK);
        CHECK(ack_ok(&m, &ack));
        memset(chal, 0x99, 32);
        CHECK_EQ(check_s(e, &m, loc, chal, ans), GZ_TW_OK);
        memcpy(pre, chal, 32);
        memcpy(pre + 32, blob, sizeof blob);
        gz_tw_sha256(pre, sizeof pre, want);
        CHECK(memcmp(ans, want, 32) == 0);
    }
    tws_engine_free(e);
}

static void test_empty_session_expiry_and_quota(void)
{
    gz_tw_terms t = terms();
    gz_tw_engine *e = tws_engine_new(tower_sk, &t, NULL, NULL);
    member a, b;
    uint8_t blob[100], loc[16];
    unsigned i;
    member_of(1, &a);
    member_of(2, &b);
    gz_tw_engine_set_tip(e, 10, NULL);
    open_s(e, &a, 1024, 1);
    open_s(e, &b, 1024, 1);
    memset(blob, 3, sizeof blob);
    CHECK_EQ(store_s(e, &b, 2, (const uint8_t *)"b-blob-locator-1", 1000, blob, sizeof blob, NULL), GZ_TW_OK);
    gz_tw_engine_set_tip(e, 153, NULL);
    gz_tw_engine_expire(e);
    CHECK_EQ(gz_tw_engine_sessions(e), 2);    /* 143 blocks: still there */
    gz_tw_engine_set_tip(e, 154, NULL);
    gz_tw_engine_expire(e);
    CHECK_EQ(gz_tw_engine_sessions(e), 1);    /* a's empty session is forgotten; b's is kept */
    CHECK_EQ(store_s(e, &a, 2, (const uint8_t *)"a-blob-locator-1", 1000, blob, sizeof blob, NULL),
             GZ_TW_R_UNKNOWN_SESSION);
    /* max_blobs_per_session */
    for (i = 1; i < 20; i++) {
        memset(loc, (int)i, 16);
        CHECK_EQ(store_s(e, &b, 2, loc, 1000, blob, sizeof blob, NULL), GZ_TW_OK);
    }
    memset(loc, 0xf0, 16);
    CHECK_EQ(store_s(e, &b, 2, loc, 1000, blob, sizeof blob, NULL), GZ_TW_R_QUOTA_FULL);
    tws_engine_free(e);
    /* mainnet terms: no engine */
    t.network = 0;
    CHECK(tws_engine_new(tower_sk, &t, NULL, NULL) == NULL);
    /* WT-8: the engine takes only a signer key of the tower's role. A
     * member's session key (same secret, the other role) gives no engine,
     * and neither does no key. */
    t.network = 3;
    {
        gz_sg_tw_key *as_session = gz_sg_tw_key_import(GZ_SG_TW_ROLE_SESSION, tower_sk);
        CHECK(as_session != NULL);
        CHECK(gz_tw_engine_new(as_session, &t, NULL, NULL) == NULL);
        gz_sg_tw_key_free(as_session);
    }
    CHECK(gz_tw_engine_new(NULL, &t, NULL, NULL) == NULL);
    e = tws_engine_new(tower_sk, &t, NULL, NULL);
    CHECK(e != NULL);
    {
        /* its key is the signer key's, and its acks verify under it */
        uint8_t k[33], want[33], loc2[16], ack_blob[64];
        gz_tw_ack ack;
        uint8_t d[32];
        member c;
        CHECK(tws_pubkeys(tower_sk, NULL, want) == 0);
        gz_tw_engine_tower_key(e, k);
        CHECK(memcmp(k, want, 33) == 0);
        member_of(77, &c);
        CHECK_EQ(open_s(e, &c, 1024, 77), GZ_TW_OK);
        memset(loc2, 0x5a, 16);
        memset(ack_blob, 0x33, sizeof ack_blob);
        CHECK_EQ(store_s(e, &c, 2, loc2, 1000, ack_blob, sizeof ack_blob, &ack), GZ_TW_OK);
        gz_tw_digest_ack(c.pk, loc2, 2, ack.retain_until, ack.start_height, ack.blob_hash, d);
        CHECK(gz_tw_verify_tower(ctx, want, d, ack.sig) == 0);
        ack.sig[0] ^= 1;
        CHECK(gz_tw_verify_tower(ctx, want, d, ack.sig) != 0);
    }
    tws_engine_free(e);
}

/* Deleting a locator's only blob never hides another locator (a map slot
 * emptied in place would break the probe of keys stored past it). */
static void test_delete_keeps_others(void)
{
    gz_tw_terms t = terms();
    gz_tw_engine *e;
    member a;
    uint8_t blob[64], loc[16], sig[64], chal[32], ans[32];
    static const uint8_t z[32];
    unsigned i;
    t.max_blobs_per_session = 1000;
    e = tws_engine_new(tower_sk, &t, NULL, NULL);
    member_of(1, &a);
    gz_tw_engine_set_tip(e, 10, NULL);
    open_s(e, &a, 1024, 1);
    memset(blob, 9, sizeof blob);
    for (i = 0; i < 400; i++) {
        memset(loc, 0, 16);
        loc[0] = (uint8_t)i;
        loc[1] = (uint8_t)(i >> 8);
        CHECK_EQ(store_s(e, &a, 2, loc, 500, blob, sizeof blob, NULL), GZ_TW_OK);
    }
    for (i = 0; i < 400; i += 2) {
        memset(loc, 0, 16);
        loc[0] = (uint8_t)i;
        loc[1] = (uint8_t)(i >> 8);
        tws_delete(a.sk, tower_key, a.pk, loc, sig);
        CHECK_EQ(gz_tw_delete(e, a.pk, loc, sig), GZ_TW_OK);
    }
    memset(chal, 1, 32);
    for (i = 0; i < 400; i++) {
        memset(loc, 0, 16);
        loc[0] = (uint8_t)i;
        loc[1] = (uint8_t)(i >> 8);
        CHECK_EQ(check_s(e, &a, loc, chal, ans), GZ_TW_OK);
        CHECK_EQ(memcmp(ans, z, 32) != 0, i % 2);
        CHECK_EQ(gz_tw_backup_read(e, loc, NULL, NULL), i % 2);
    }
    tws_engine_free(e);
}

/* ---------------------------------------------- factory backup sequence */

typedef struct fb_tower {
    gz_tw_engine *e;
    uint8_t key[33];
    const uint8_t *root;
} fb_tower;

static int fb_found;
static const uint8_t *fb_key;
static void fb_try(void *c, const uint8_t *blob, size_t len)
{
    uint8_t pt[512];
    (void)c;
    if (len <= 40 || len - 40 > sizeof pt) return;
    if (gz_tw_fb_open(fb_key, blob, len, pt) == 0) fb_found = 1;
}

static int fb_present(void *c, uint64_t j)
{
    fb_tower *t = c;
    uint8_t loc[16], key[32];
    gz_tw_fb_locator(t->root, t->key, j, loc);
    gz_tw_fb_key(t->root, t->key, j, key);
    fb_found = 0;
    fb_key = key;
    gz_tw_backup_read(t->e, loc, fb_try, NULL);
    return fb_found;
}

static size_t fb_blob(const uint8_t root[32], const uint8_t tk[33], uint64_t j, uint8_t status, uint8_t *out)
{
    uint8_t key[32], nonce[24], pt[64];
    memset(pt, 0, sizeof pt);
    pt[0] = 1;
    pt[8] = (uint8_t)j;
    pt[9] = status;
    gz_tw_fb_key(root, tk, j, key);
    randombytes_buf(nonce, sizeof nonce);
    gz_tw_fb_seal(key, nonce, pt, sizeof pt, out);
    return 24 + sizeof pt + 16;
}

/* RD2-13b at the library level: ten ended factories and an eleventh live;
 * every j kept under one shared retain_until (WTB-28); the seed-only scan
 * finds j = 10; with the ended blobs let expire (mutant 34) it finds nothing;
 * after a lapse the found blobs are re-stored byte for byte under a new
 * session and the twelfth factory counts (WTB-29, mutant 36). */
static void test_factory_sequence(void)
{
    gz_tw_terms t = terms();
    gz_tw_engine *e = tws_engine_new(tower_sk, &t, NULL, NULL);
    uint8_t root[32], blobs[12][104], have[12], kept[12], act[12];
    size_t len[12];
    uint64_t found[16], next;
    member old_s, new_s;
    fb_tower tw;
    unsigned j;
    memset(root, 0x42, 32);
    tw.e = e;
    tw.root = root;
    memcpy(tw.key, tower_key, 33);
    member_of(1, &old_s);
    gz_tw_engine_set_tip(e, 100, NULL);
    open_s(e, &old_s, 1024, 1);
    for (j = 0; j <= 10; j++) {
        uint8_t loc[16];
        len[j] = fb_blob(root, tower_key, j, j < 10 ? 2 : 1, blobs[j]);
        gz_tw_fb_locator(root, tower_key, j, loc);
        CHECK_EQ(store_s(e, &old_s, 2, loc, 1000, blobs[j], len[j], NULL), GZ_TW_OK);
    }
    CHECK_EQ(gz_tw_fb_scan(fb_present, &tw, found, 16, &next), 11);
    CHECK_EQ(found[10], 10);
    CHECK_EQ(next, 11);
    /* the counting rule: the 11th factory counts with j = 0 .. 10 all held */
    for (j = 0; j <= 10; j++) have[j] = GZ_TW_FB_ACKED;
    CHECK(gz_tw_fb_counts(10, have));
    have[3] = GZ_TW_FB_MISSING;
    CHECK(!gz_tw_fb_counts(10, have));   /* a hole below: not counted (mutant 23/35) */
    /* switched off: the ended factories' blobs let expire with their channels */
    {
        gz_tw_engine *e2 = tws_engine_new(tower_sk, &t, NULL, NULL);
        fb_tower tw2 = tw;
        tw2.e = e2;
        gz_tw_engine_set_tip(e2, 100, NULL);
        open_s(e2, &old_s, 1024, 1);
        for (j = 0; j <= 10; j++) {
            uint8_t loc[16];
            gz_tw_fb_locator(root, tower_key, j, loc);
            CHECK_EQ(store_s(e2, &old_s, 2, loc, j < 10 ? 200 : 1000, blobs[j], len[j], NULL), GZ_TW_OK);
        }
        gz_tw_engine_set_tip(e2, 300, NULL);
        gz_tw_engine_expire(e2);
        CHECK_EQ(gz_tw_fb_scan(fb_present, &tw2, found, 16, &next), 0);   /* the scan stops at j = 7 */
        CHECK_EQ(next, 0);
        tws_engine_free(e2);
    }
    /* a lapse past the shared retain_until: the tower holds none; a restored
     * wallet read them back earlier (kept) and re-stores them byte for byte
     * under a new session, then the 12th factory counts */
    gz_tw_engine_set_tip(e, 1001, NULL);
    gz_tw_engine_expire(e);
    CHECK_EQ(gz_tw_fb_scan(fb_present, &tw, found, 16, &next), 0);
    for (j = 0; j <= 11; j++) {
        have[j] = GZ_TW_FB_MISSING;
        kept[j] = j <= 10;
    }
    len[11] = fb_blob(root, tower_key, 11, 1, blobs[11]);
    gz_tw_fb_plan(10, have, kept, act);
    member_of(2, &new_s);
    CHECK_EQ(open_s(e, &new_s, 1024, 2), GZ_TW_OK);
    for (j = 0; j <= 10; j++) {
        uint8_t loc[16];
        CHECK_EQ(act[j], GZ_TW_FB_RESTORE);
        gz_tw_fb_locator(root, tower_key, j, loc);
        if (store_s(e, &new_s, 2, loc, 2000, blobs[j], len[j], NULL) == GZ_TW_OK) have[j] = GZ_TW_FB_ACKED;
    }
    {
        uint8_t loc[16];
        gz_tw_fb_locator(root, tower_key, 11, loc);
        if (store_s(e, &new_s, 2, loc, 2000, blobs[11], len[11], NULL) == GZ_TW_OK) have[11] = GZ_TW_FB_ACKED;
    }
    CHECK(gz_tw_fb_counts(11, have));
    CHECK_EQ(gz_tw_fb_scan(fb_present, &tw, found, 16, &next), 12);
    CHECK_EQ(next, 12);
    /* without the re-store (mutant 36) the 12th never counts */
    for (j = 0; j <= 10; j++) have[j] = GZ_TW_FB_MISSING;
    CHECK(!gz_tw_fb_counts(11, have));
    /* a tower added after three factories ended and their ciphertexts are
     * gone: three tombstones and the live blob, counted only with all four */
    {
        uint8_t h4[4] = {0, 0, 0, 0}, k4[4] = {0, 0, 0, 1}, a4[4];
        gz_tw_fb_plan(3, h4, k4, a4);
        CHECK_EQ(a4[0], GZ_TW_FB_TOMBSTONE);
        CHECK_EQ(a4[1], GZ_TW_FB_TOMBSTONE);
        CHECK_EQ(a4[2], GZ_TW_FB_TOMBSTONE);
        CHECK_EQ(a4[3], GZ_TW_FB_RESTORE);
        h4[3] = GZ_TW_FB_ACKED;
        CHECK(!gz_tw_fb_counts(3, h4));
        h4[0] = h4[1] = h4[2] = GZ_TW_FB_ACKED;
        CHECK(gz_tw_fb_counts(3, h4));
        gz_tw_fb_plan(3, h4, k4, a4);
        CHECK_EQ(a4[0], GZ_TW_FB_EXTEND);
    }
    tws_engine_free(e);
}

/* The scan's gap rule at its edge: 7 missing then a blob is found; 8 stop. */
static int pat7(void *c, uint64_t j)
{
    (void)c;
    return j == 0 || j == 8;
}
static int pat8(void *c, uint64_t j)
{
    (void)c;
    return j == 0 || j == 9;
}

static void test_scan_edges(void)
{
    uint64_t f[4], next;
    CHECK_EQ(gz_tw_fb_scan(pat7, NULL, f, 4, &next), 2);
    CHECK_EQ(next, 9);
    CHECK_EQ(gz_tw_fb_scan(pat8, NULL, f, 4, &next), 1);
    CHECK_EQ(next, 1);
}

int main(void)
{
    if (sodium_init() < 0) return 2;
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    secret_of(7, tower_sk);
    if (tws_pubkeys(tower_sk, NULL, tower_key)) return 2;
    test_store_rules();
    test_backup_read();
    test_delete_keeps_others();
    test_no_locator_cap();
    test_admission();
    test_empty_session_expiry_and_quota();
    test_factory_sequence();
    test_scan_edges();
    secp256k1_context_destroy(ctx);
    return tw_done("tower_engine");
}

/* The tower's listener (TB-P3; watchtower.md 3.4 "Limits at the tower", 11)
 * over real BOLT 8 connections on loopback: two members and a stranger; the
 * stranger is refused check and status; a burst above the rate limit gets
 * rate_limited while an acknowledged blob is untouched and its check still
 * matches; too many sessions on one connection, too many connections from one
 * address; init naming another chain closes; the rate limiter alone. */
#include <pthread.h>
#include <secp256k1.h>
#include <sodium.h>
#include <unistd.h>

#include "tw_test.h"
#include "gazpacho/tower_member.h"
#include "twlink.h"
#include "twserve.h"

static secp256k1_context *ctx;
static uint8_t tower_sk[32], tower_key[33];
static pthread_mutex_t elock = PTHREAD_MUTEX_INITIALIZER;

static void rnd(void *c, uint8_t *out, size_t n)
{
    (void)c;
    randombytes_buf(out, n);
}

static void quiet(const char *line)
{
    (void)line;
}

static int conn(gz_twl *l, uint16_t port, uint8_t network)
{
    if (gz_twl_init(l)) return -1;
    return gz_twl_connect(l, ctx, "127.0.0.1", port, tower_key, network, 5000);
}

static int open_session(gz_twl *l, gz_twm_session *s)
{
    gz_tww_msg q, a;
    gz_twm_req_open(ctx, s, 3, &q);
    return gz_twl_ask(l, &q, &a) == 0 && a.kind == GZ_TWW_K_SESSION_OPENED ? 0 : -1;
}

static void test_rate_limiter(void)
{
    gz_twrl *r = gz_twrl_new(3);
    uint8_t a[16] = {1}, b[16] = {2};
    CHECK(gz_twrl_allow(r, a, 1000) && gz_twrl_allow(r, a, 1001) && gz_twrl_allow(r, a, 1002));
    CHECK(!gz_twrl_allow(r, a, 1003));              /* a fourth in the window */
    CHECK(gz_twrl_allow(r, b, 1003));               /* another address is not held back */
    CHECK(!gz_twrl_allow(r, a, 60999));
    CHECK(gz_twrl_allow(r, a, 61000));              /* the next window */
    gz_twrl_free(r);
}

int main(void)
{
    gz_tw_terms t;
    gz_tw_engine *e;
    gz_twsrv *srv;
    gz_twsrv_limits lim;
    uint16_t port;
    uint8_t tip[32] = {7}, loc[16], blob[1040], ch[32];
    gz_twm_session alice, bob, stranger;
    gz_twl la, lb, ls;
    gz_tww_msg q, a;
    gz_twm_ack ack;
    uint16_t reason = 0;
    if (sodium_init() < 0) return 1;
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    gz_tw_sha256((const uint8_t *)"serve tower", 11, tower_sk);
    if (tws_pubkeys(tower_sk, NULL, tower_key)) return 1;
    test_rate_limiter();
    memset(&t, 0, sizeof t);
    t.network = 3;
    t.max_blob = 131072;
    t.max_blobs_per_session = 100;
    t.max_retention = 1000;
    t.max_sessions_per_connection = 2;
    t.storage_budget = 64u << 20;
    t.storage_reserve = 1u << 20;
    t.max_sessions_per_addr = 100;
    t.max_sessions_per_prefix = 100;
    t.empty_session_expiry = 144;
    e = tws_engine_new(tower_sk, &t, NULL, NULL);
    gz_tw_engine_set_tip(e, 100, tip);
    gz_twsrv_default_limits(&lim);
    lim.per_addr_per_minute = 12;
    lim.max_conns_per_addr = 3;
    lim.idle_ms = 3000;
    srv = gz_twsrv_start("127.0.0.1", 0, tower_sk, 3, e, &elock, &lim, quiet);
    CHECK(srv != NULL);
    if (!srv) return tw_done("tower_serve");
    port = gz_twsrv_port(srv);
    gz_twm_session_new(ctx, &alice, tower_key, 1024, rnd, NULL);
    gz_twm_session_new(ctx, &bob, tower_key, 1024, rnd, NULL);
    gz_twm_session_new(ctx, &stranger, tower_key, 1024, rnd, NULL);
    /* the terms, then alice stores a state blob larger than one Lightning message would allow (parts) */
    CHECK_EQ(conn(&la, port, 3), 0);
    memset(&q, 0, sizeof q);
    q.kind = GZ_TWW_K_TERMS_REQUEST;
    CHECK(gz_twl_ask(&la, &q, &a) == 0 && a.kind == GZ_TWW_K_TERMS && gz_twm_terms_ok(&a, 3, 1024) == 0);   /* 1 */
    CHECK_EQ(open_session(&la, &alice), 0);                                                                 /* 2 */
    randombytes_buf(loc, 16);
    randombytes_buf(blob, sizeof blob);
    gz_twm_req_store(ctx, &alice, 1, loc, 150, blob, sizeof blob, &q);
    CHECK(gz_twl_ask(&la, &q, &a) == 0);                                                                    /* 3 */
    CHECK_EQ(gz_twm_check_stored(ctx, &alice, 1, loc, 150, blob, sizeof blob, &a, &ack, &reason), GZ_TWM_OK);
    {
        static uint8_t big[98304 + 16];
        uint8_t l2[16];
        gz_twm_session big_s;
        randombytes_buf(l2, 16);
        randombytes_buf(big, sizeof big);
        gz_twm_session_new(ctx, &big_s, tower_key, 98304, rnd, NULL);
        CHECK_EQ(open_session(&la, &big_s), 0);                                                             /* 4 */
        gz_twm_req_store(ctx, &big_s, 1, l2, 150, big, sizeof big, &q);
        CHECK(gz_twl_ask(&la, &q, &a) == 0);                                                                /* 5 */
        CHECK_EQ(gz_twm_check_stored(ctx, &big_s, 1, l2, 150, big, sizeof big, &a, &ack, &reason), GZ_TWM_OK);
        /* a third session on one connection: over max_sessions_per_connection (2) */
        gz_twm_req_open(ctx, &bob, 3, &q);
        CHECK(gz_twl_ask(&la, &q, &a) == 0 && a.kind == GZ_TWW_K_REJECT && a.reason == GZ_TW_R_RATE_LIMITED); /* 6 */
        gz_twm_session_wipe(&big_s);
    }
    /* bob on his own connection; the stranger is refused check and status with alice's session key */
    CHECK_EQ(conn(&lb, port, 3), 0);
    CHECK_EQ(open_session(&lb, &bob), 0);                                                                   /* 7 */
    CHECK_EQ(conn(&ls, port, 3), 0);
    randombytes_buf(ch, 32);
    gz_twm_req_check(ctx, &stranger, loc, ch, &q);
    memcpy(q.session, alice.pub, 32);
    CHECK(gz_twl_ask(&ls, &q, &a) == 0 && a.kind == GZ_TWW_K_REJECT && a.reason == GZ_TW_R_BAD_SIGNATURE);   /* 8 */
    gz_twm_req_status(ctx, &stranger, ch, &q);
    memcpy(q.session, alice.pub, 32);
    CHECK(gz_twl_ask(&ls, &q, &a) == 0 && a.kind == GZ_TWW_K_REJECT && a.reason == GZ_TW_R_BAD_SIGNATURE);   /* 9 */
    /* a fourth connection from this address: refused (3 at once) */
    {
        gz_twl l4;
        gz_tww_msg tq;
        unsigned long refused = 0;
        int ok = conn(&l4, port, 3) == 0;
        memset(&tq, 0, sizeof tq);
        tq.kind = GZ_TWW_K_TERMS_REQUEST;
        if (ok) ok = gz_twl_ask(&l4, &tq, &a) == 0;
        CHECK(!ok);
        gz_twl_close(&l4);
        gz_twsrv_counts(srv, NULL, NULL, &refused);
        CHECK(refused >= 1);
    }
    /* the burst: the address's 12 per minute run out; every further request is rate_limited */
    {
        int i, limited = 0, served = 0;
        for (i = 0; i < 6; i++) {
            gz_twm_req_status(ctx, &bob, ch, &q);
            if (gz_twl_ask(&lb, &q, &a)) break;
            if (a.kind == GZ_TWW_K_REJECT && a.reason == GZ_TW_R_RATE_LIMITED) limited++;
            else if (a.kind == GZ_TWW_K_STATUS) served++;
        }
        CHECK(served == 3 && limited == 3);
        /* a store in the burst is refused with the reason, never silently dropped */
        {
            uint8_t l3[16];
            randombytes_buf(l3, 16);
            gz_twm_req_store(ctx, &bob, 1, l3, 150, blob, sizeof blob, &q);
            CHECK(gz_twl_ask(&lb, &q, &a) == 0);
            CHECK_EQ(gz_twm_check_stored(ctx, &bob, 1, l3, 150, blob, sizeof blob, &a, &ack, &reason), GZ_TWM_REFUSED);
            CHECK_EQ(reason, GZ_TW_R_RATE_LIMITED);
        }
    }
    /* alice's acknowledged blob is untouched: the engine still holds it and a check matches */
    {
        uint32_t c;
        pthread_mutex_lock(&elock);
        c = (uint32_t)gz_tw_engine_blobs(e);
        pthread_mutex_unlock(&elock);
        CHECK_EQ(c, 2);
        {
            uint8_t ans[32], tsig[64], pre[GZ_SG_TW_PRE_MAX], sig[64];
            pthread_mutex_lock(&elock);
            CHECK(gz_sg_tw_sign(alice.key, GZ_SG_TW_QUERY, pre, gz_tw_pre_query(tower_key, alice.pub, ch, loc, pre), sig) ==
                  0);
            CHECK_EQ(gz_tw_check_blob(e, alice.pub, loc, ch, sig, ans, tsig), GZ_TW_OK);
            pthread_mutex_unlock(&elock);
            {
                uint8_t want[32];
                crypto_hash_sha256_state st;
                crypto_hash_sha256_init(&st);
                crypto_hash_sha256_update(&st, ch, 32);
                crypto_hash_sha256_update(&st, blob, sizeof blob);
                crypto_hash_sha256_final(&st, want);
                CHECK(!memcmp(want, ans, 32));
            }
        }
    }
    gz_twl_close(&la);
    gz_twl_close(&lb);
    gz_twl_close(&ls);
    /* a member set up for another chain: init refused, the connection closed */
    {
        gz_twl lw;
        CHECK(conn(&lw, port, 1) != 0);
        gz_twl_close(&lw);
    }
    /* a peer with another pinned key cannot complete the handshake */
    {
        gz_twl lk;
        uint8_t other[33];
        memcpy(other, tower_key, 33);
        other[5] ^= 1;
        CHECK(gz_twl_init(&lk) == 0);
        CHECK(gz_twl_connect(&lk, ctx, "127.0.0.1", port, other, 3, 3000) != 0);
        gz_twl_close(&lk);
    }
    gz_twsrv_stop(srv);
    gz_twm_session_wipe(&alice);
    gz_twm_session_wipe(&bob);
    gz_twm_session_wipe(&stranger);
    tws_engine_free(e);
    secp256k1_context_destroy(ctx);
    return tw_done("tower_serve");
}

/* The tower's listener (TB-P3; watchtower.md 3.4 "Limits at the tower", 11)
 * over real BOLT 8 connections on loopback: two members and a stranger; the
 * stranger is refused check and status; a burst above the rate limit gets
 * rate_limited while an acknowledged blob is untouched and its check still
 * matches; too many sessions on one connection, too many connections from one
 * address; init naming another chain closes; the rate limiter alone. */
#include <pthread.h>
#include <secp256k1.h>
#include <sodium.h>
#include <time.h>
#include <unistd.h>

#include "tw_test.h"
#include "tw_member_sg.h"
#include "gazpacho/tower_member.h"
#include "lnmsg.h"
#include "twlink.h"
#include "twserve.h"

static secp256k1_context *ctx;
static uint8_t tower_sk[32], tower_key[33];
static pthread_mutex_t elock = PTHREAD_MUTEX_INITIALIZER;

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

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/* Hostile (ctest hostile_tower_slow_peer; mutants r04 and r05): a stranger
 * holds one of the listener's connections without ever completing a
 * request. 3.4: pings are no keep-alive, and a whole message must arrive
 * within the idle time of its first part. A peer that pings every 200 ms for
 * 3.6 s, then asks, is closed at the idle time (1.2 s) and never served; a
 * three-part message with 800 ms between parts (each part within the idle
 * time, the whole beyond it) is closed and never answered. The same message
 * sent at once is answered, and a plain request is served. */
static void test_hostile_slow_peer(void)
{
    gz_tw_terms t;
    gz_tw_engine *e;
    gz_twsrv *srv;
    gz_twsrv_limits lim;
    gz_twl l;
    gz_tww_msg q, a;
    uint8_t tip[32] = {7}, ping[16];
    static uint8_t wbuf[GZ_TWW_HDR + 200000], part[GZ_TWW_LN_MAX], big[140000];
    size_t pl, wl;
    unsigned k, i, nparts;
    uint64_t t0;
    int ok;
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
    lim.per_addr_per_minute = 1000;
    lim.max_conns_per_addr = 10;
    lim.idle_ms = 1200;
    srv = gz_twsrv_start("127.0.0.1", 0, tower_sk, 3, e, &elock, &lim, quiet);
    CHECK(srv != NULL);
    if (!srv) {
        tws_engine_free(e);
        return;
    }
    memset(&q, 0, sizeof q);
    q.kind = GZ_TWW_K_TERMS_REQUEST;
    /* pings only, for three times the idle time, then a request: closed, never served (r05) */
    CHECK_EQ(conn(&l, gz_twsrv_port(srv), 3), 0);
    CHECK(gz_ln_ping_write(4, 0, ping, sizeof ping, &pl) == 0);
    t0 = now_ms();
    for (i = 0; i < 18; i++) {
        gz_conn_send(&l.c, ping, pl);
        usleep(200000);
    }
    ok = gz_twl_ask(&l, &q, &a) == 0 && a.kind == GZ_TWW_K_TERMS;
    CHECK(!ok);
    CHECK(now_ms() - t0 >= 3600);
    gz_twl_close(&l);
    /* a store in three parts: 800 ms apart, closed (r04); at once, answered */
    memset(&a, 0, sizeof a);
    {
        gz_tww_msg st;
        memset(&st, 0, sizeof st);
        st.kind = GZ_TWW_K_STORE;
        st.blob_kind = GZ_TW_BLOB_STATE;
        st.retain_until = 500;
        st.blob = big;
        st.blob_len = sizeof big;
        gz_tww_set(&st, GZ_TWW_R_SESSION);
        gz_tww_set(&st, GZ_TWW_R_LOCATOR);
        gz_tww_set(&st, GZ_TWW_R_SIGNATURE);
        gz_tww_set(&st, GZ_TWW_R_RETAIN_UNTIL);
        gz_tww_set(&st, GZ_TWW_R_BLOB_KIND);
        gz_tww_set(&st, GZ_TWW_R_BLOB);
        CHECK(gz_tww_encode(&st, wbuf, sizeof wbuf, &wl) == GZ_TWW_OK);
    }
    nparts = gz_tww_part_count(wl);
    CHECK_EQ(nparts, 3);
    for (k = 0; k < 2; k++) {
        int answered;
        CHECK_EQ(conn(&l, gz_twsrv_port(srv), 3), 0);
        for (i = 0; i < nparts; i++) {
            CHECK(gz_tww_part(wbuf, wl, i, part, sizeof part, &pl) == GZ_TWW_OK);
            gz_conn_send(&l.c, part, pl);
            if (k == 0 && i + 1 < nparts) usleep(800000);
        }
        answered = gz_twl_recv(&l, &a) == 0;
        if (k == 0) CHECK(!answered);
        else CHECK(answered && a.kind == GZ_TWW_K_REJECT && a.reason == GZ_TW_R_UNKNOWN_SESSION);
        gz_twl_close(&l);
    }
    /* the control: a plain request is served */
    CHECK_EQ(conn(&l, gz_twsrv_port(srv), 3), 0);
    CHECK(gz_twl_ask(&l, &q, &a) == 0 && a.kind == GZ_TWW_K_TERMS);
    gz_twl_close(&l);
    gz_twsrv_stop(srv);
    tws_engine_free(e);
}

/* Reviews rev381a M1 and rev381b M1 (hostile, ctest hostile_tower_slow_peer):
 * a stranger that keeps a listener connection with one small request inside
 * every idle time would hold a slot for ever, since past per_conn_requests it
 * was refused but kept connected. Here per_conn_requests is 20 and an address
 * may hold one connection. An honest member's long session (20 requests,
 * 150 ms apart, 3 s in all) is served throughout. The stranger's requests 1
 * to 20 are served; request 21 is refused rate_limited and the connection is
 * closed at once (within 600 ms, a fifth of the idle time), so nothing it
 * sends later is answered, and its slot is free: a new connection from the
 * same address is served. */
/* Kills p19-spent-conn-kept, p20-spent-one-early. */
static void test_hostile_request_cap(void)
{
    gz_tw_terms t;
    gz_tw_engine *e;
    gz_twsrv *srv;
    gz_twsrv_limits lim;
    gz_twl l;
    gz_tww_msg q, a;
    uint8_t tip[32] = {7};
    unsigned i, served = 0, later = 0;
    uint64_t t0;
    int closed = 0;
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
    lim.per_addr_per_minute = 1000;
    lim.per_conn_requests = 20;
    lim.max_conns_per_addr = 1;
    lim.idle_ms = 3000;
    srv = gz_twsrv_start("127.0.0.1", 0, tower_sk, 3, e, &elock, &lim, quiet);
    CHECK(srv != NULL);
    if (!srv) {
        tws_engine_free(e);
        return;
    }
    memset(&q, 0, sizeof q);
    q.kind = GZ_TWW_K_TERMS_REQUEST;
    /* the honest member's long session: every request at the bound served */
    CHECK_EQ(conn(&l, gz_twsrv_port(srv), 3), 0);
    for (i = 0; i < 20; i++) {
        if (gz_twl_ask(&l, &q, &a) == 0 && a.kind == GZ_TWW_K_TERMS) served++;
        usleep(150000);
    }
    CHECK_EQ(served, 20);
    gz_twl_close(&l);
    usleep(200000);
    /* the stranger: 20 served, the 21st refused, then closed */
    served = 0;
    CHECK_EQ(conn(&l, gz_twsrv_port(srv), 3), 0);
    for (i = 0; i < 20; i++)
        if (gz_twl_ask(&l, &q, &a) == 0 && a.kind == GZ_TWW_K_TERMS) served++;
    CHECK_EQ(served, 20);
    CHECK(gz_twl_ask(&l, &q, &a) == 0 && a.kind == GZ_TWW_K_REJECT && a.reason == GZ_TW_R_RATE_LIMITED);
    /* the next request, 150 ms later, finds the connection closed, and well before the idle time */
    t0 = now_ms();
    usleep(150000);
    if (gz_twl_ask(&l, &q, &a) == 0) later++;
    else closed = 1;
    CHECK(closed);
    CHECK_EQ(later, 0);
    CHECK(now_ms() - t0 < 600);
    /* its slot is free again, though the stranger never closed its own end: the same
     * address (one connection at most) is served on a new connection */
    {
        gz_twl l2;
        CHECK_EQ(conn(&l2, gz_twsrv_port(srv), 3), 0);
        CHECK(gz_twl_ask(&l2, &q, &a) == 0 && a.kind == GZ_TWW_K_TERMS);
        gz_twl_close(&l2);
    }
    gz_twl_close(&l);
    gz_twsrv_stop(srv);
    tws_engine_free(e);
}

int main(int argc, char **argv)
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
    if (argc > 1) {
        /* "hostile": the hostile case alone (ctest hostile_tower_slow_peer) */
        if (argc != 2 || strcmp(argv[1], "hostile") != 0) {
            fprintf(stderr, "usage: test_tower_serve [hostile]\n");
            return 2;
        }
        test_hostile_slow_peer();
        test_hostile_request_cap();
        secp256k1_context_destroy(ctx);
        return tw_done("tower_serve hostile");
    }
    test_rate_limiter();
    test_hostile_slow_peer();
    test_hostile_request_cap();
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
    twms_open(&alice, tower_key, 1024);
    twms_open(&bob, tower_key, 1024);
    twms_open(&stranger, tower_key, 1024);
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
        twms_open(&big_s, tower_key, 98304);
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
            CHECK(gz_sg_tw_session_sign(alice.sg, alice.t, GZ_SG_TW_QUERY, pre, gz_tw_pre_query(tower_key, alice.pub, ch, loc, pre), sig) ==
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

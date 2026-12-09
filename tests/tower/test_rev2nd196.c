/* rev2nd196 (scratch, review only): failing tests for the second review of
 * PR #196, kept as the fix round's tests (the scan's F2 part follows the
 * three-way scan of the fix).
 *
 * F1  the listener runs every BOLT 8 handshake inline in its one acceptor
 *     thread, before any per-address cap: a few silent TCP connections from
 *     one stranger keep every member out for handshake_ms each.
 * F2  the seed-only scan cannot tell "missing" from "not answered": with the
 *     tower's own rate limit a wallet with more factory blobs than the
 *     per-minute allowance gets a truncated scan that looks complete, and
 *     `next` lands on a j that is already used.
 * F4  gz_twm_watch_by: a retain_until at or below 144 yields 0 ("none"),
 *     which the next element then replaces with a later date. */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <secp256k1.h>
#include <sodium.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "tw_test.h"
#include "gazpacho/tower_member.h"
#include "lnmsg.h"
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

static gz_tw_engine *engine(void)
{
    gz_tw_terms t;
    uint8_t tip[32] = {7};
    gz_tw_engine *e;
    memset(&t, 0, sizeof t);
    t.network = 3;
    t.max_blob = 131072;
    t.max_blobs_per_session = 1000;
    t.max_retention = 100000;
    t.max_sessions_per_connection = 4;
    t.storage_budget = 64u << 20;
    t.storage_reserve = 1u << 20;
    t.max_sessions_per_addr = 100;
    t.max_sessions_per_prefix = 100;
    t.empty_session_expiry = 144;
    e = gz_tw_engine_new(tower_sk, &t, NULL, NULL);
    gz_tw_engine_set_tip(e, 100, tip);
    return e;
}

static uint64_t ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static int silent(uint16_t port)
{
    struct sockaddr_in a;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (fd < 0 || connect(fd, (struct sockaddr *)&a, sizeof a)) return -1;
    return fd;   /* never sends act one */
}

/* F1: a member reaches the tower while a stranger holds three silent TCP connections. */
static void f1_handshake_stall(void)
{
    gz_tw_engine *e = engine();
    gz_twsrv_limits lim;
    gz_twsrv *srv;
    gz_twl l;
    gz_tww_msg q, a;
    int fds[3], i, ok;
    uint64_t t0, took;
    gz_twsrv_default_limits(&lim);   /* the spec's defaults: handshake 10 s */
    srv = gz_twsrv_start("127.0.0.1", 0, tower_sk, 3, e, &elock, &lim, quiet);
    CHECK(srv != NULL);
    if (!srv) return;
    for (i = 0; i < 3; i++) fds[i] = silent(gz_twsrv_port(srv));
    usleep(100000);
    t0 = ms();
    ok = gz_twl_init(&l) == 0 && gz_twl_connect(&l, ctx, "127.0.0.1", gz_twsrv_port(srv), tower_key, 3, 5000) == 0;
    if (ok) {
        memset(&q, 0, sizeof q);
        q.kind = GZ_TWW_K_TERMS_REQUEST;
        ok = gz_twl_ask(&l, &q, &a) == 0 && a.kind == GZ_TWW_K_TERMS;
    }
    took = ms() - t0;
    printf("F1: member connect+terms with 3 silent strangers: %s after %llu ms\n", ok ? "ok" : "FAILED",
           (unsigned long long)took);
    CHECK(ok);              /* the member is served ... */
    CHECK(took < 2000);     /* ... promptly: a stranger's silence must not hold the acceptor */
    gz_twl_close(&l);
    for (i = 0; i < 3; i++)
        if (fds[i] >= 0) close(fds[i]);
    gz_twsrv_stop(srv);
    /* silent sockets hold their slots only for the handshake time: four of them fill this
       address's cap; once handshake_ms has passed they are closed and a member gets in */
    {
        int f4[4];
        lim.handshake_ms = 1000;
        srv = gz_twsrv_start("127.0.0.1", 0, tower_sk, 3, e, &elock, &lim, quiet);
        CHECK(srv != NULL);
        if (!srv) return;
        for (i = 0; i < 4; i++) f4[i] = silent(gz_twsrv_port(srv));
        usleep(200000);
        ok = gz_twl_init(&l) == 0 && gz_twl_connect(&l, ctx, "127.0.0.1", gz_twsrv_port(srv), tower_key, 3, 500) == 0;
        CHECK(!ok);   /* the cap is full: refused before any handshake */
        gz_twl_close(&l);
        usleep(1500000);
        ok = gz_twl_init(&l) == 0 && gz_twl_connect(&l, ctx, "127.0.0.1", gz_twsrv_port(srv), tower_key, 3, 2000) == 0;
        printf("F1: after the silent sockets' handshake time, a member %s\n", ok ? "gets in" : "is still refused");
        CHECK(ok);
        gz_twl_close(&l);
        for (i = 0; i < 4; i++)
            if (f4[i] >= 0) close(f4[i]);
        gz_twsrv_stop(srv);
    }
    gz_tw_engine_free(e);
}

/* ---------------------------------------------------------------- F2 */

typedef struct scanw {
    gz_twl *l;
    const uint8_t *root;
    unsigned asked;
} scanw;

/* As client.c's scan_one: 1 when a blob under locator_j decrypts. */
static int present_wire(void *c, uint64_t j)
{
    scanw *s = c;
    gz_tww_msg q, a;
    size_t off = 2;
    unsigned n, i;
    int ok = 0;
    memset(&q, 0, sizeof q);
    q.kind = GZ_TWW_K_BACKUP_READ;
    gz_tw_fb_locator(s->root, tower_key, j, q.locator);
    gz_tww_set(&q, GZ_TWW_R_LOCATOR);
    s->asked++;
    if (gz_twl_ask(s->l, &q, &a) || a.kind != GZ_TWW_K_BACKUP_BLOB ||
        gz_tww_blobs_each(a.blobs, a.blobs_len, NULL, NULL) < 0)
        return -1;   /* not answered (after the fix: the three-way present of 2.4.1's scan) */
    n = (unsigned)(a.blobs[0] << 8 | a.blobs[1]);
    for (i = 0; i < n; i++) {
        size_t len = (size_t)a.blobs[off] << 24 | (size_t)a.blobs[off + 1] << 16 | (size_t)a.blobs[off + 2] << 8 |
                     a.blobs[off + 3];
        gz_twm_fb fb;
        uint8_t *pt;
        if (gz_twm_fb_open(s->root, tower_key, j, a.blobs + off + 4, len, &fb, &pt) == 0) {
            ok = 1;
            free(pt);
        }
        off += 4 + len;
    }
    return ok;
}

static void f2_scan_rate_limited(void)
{
    enum { N = 12 };
    gz_tw_engine *e = engine();
    gz_twsrv_limits lim;
    gz_twsrv *srv;
    gz_twm_session s;
    gz_twl l;
    gz_tww_msg q, a;
    uint8_t root[32], addr[16] = {0}, prefix[16] = {0}, buf[4096];
    uint64_t found[64], next = 0, j;
    size_t n;
    scanw sw;
    randombytes_buf(root, 32);
    CHECK(gz_twm_session_new(ctx, &s, tower_key, 1024, rnd, NULL) == 0);
    gz_twm_req_open(ctx, &s, 3, &q);
    gz_tw_serve(e, &q, addr, prefix, &a, buf, sizeof buf);
    CHECK(a.kind == GZ_TWW_K_SESSION_OPENED);
    /* a wallet that has made N factories: blobs j = 0 .. N-1, every one acknowledged */
    for (j = 0; j < N; j++) {
        gz_twm_fb fb;
        uint8_t nonce[24], loc[16], *blob;
        size_t len;
        memset(&fb, 0, sizeof fb);
        fb.j = j;
        fb.status = GZ_TWM_FB_ENDED;
        randombytes_buf(nonce, 24);
        CHECK(gz_twm_fb_seal(root, tower_key, nonce, &fb, &blob, &len, loc) == 0);
        gz_twm_req_store(ctx, &s, GZ_TW_BLOB_BACKUP, loc, 5000, blob, len, &q);
        gz_tw_serve(e, &q, addr, prefix, &a, buf, sizeof buf);
        CHECK(a.kind == GZ_TWW_K_STORED);
        free(blob);
    }
    /* the seed-only read over the wire, at a tower whose per-address allowance is N requests a minute */
    gz_twsrv_default_limits(&lim);
    lim.per_addr_per_minute = N;
    srv = gz_twsrv_start("127.0.0.1", 0, tower_sk, 3, e, &elock, &lim, quiet);
    CHECK(srv != NULL);
    if (!srv) return;
    CHECK(gz_twl_init(&l) == 0 && gz_twl_connect(&l, ctx, "127.0.0.1", gz_twsrv_port(srv), tower_key, 3, 5000) == 0);
    memset(&q, 0, sizeof q);
    q.kind = GZ_TWW_K_TERMS_REQUEST;
    CHECK(gz_twl_ask(&l, &q, &a) == 0 && a.kind == GZ_TWW_K_TERMS);   /* the client asks the terms first */
    sw.l = &l;
    sw.root = root;
    sw.asked = 0;
    {
        gz_twm_scan_state st;
        int rc, rounds = 0;
        memset(&st, 0, sizeof st);
        rc = gz_twm_scan(&st, present_wire, &sw, found, 64);
        /* the allowance runs out before the end: the scan says it is not finished */
        CHECK_EQ(rc, GZ_TWM_SCAN_RETRY);
        CHECK(st.n < N);
        /* resumed from the same j once the tower allows it again */
        while (rc == GZ_TWM_SCAN_RETRY && rounds++ < 20) {
            sleep(5);
            rc = gz_twm_scan(&st, present_wire, &sw, found, 64);
        }
        n = st.n;
        next = st.next;
        printf("F2: %d factory blobs held; scan %s, found %zu, next=%llu after %u reads\n", N,
               rc == GZ_TWM_SCAN_DONE ? "done" : "incomplete", n, (unsigned long long)next, sw.asked);
        CHECK_EQ(rc, GZ_TWM_SCAN_DONE);
    }
    /* the outcome a restore needs: every factory found, or no answer at all; never a short list taken as whole */
    CHECK_EQ(n, N);
    CHECK_EQ(next, N);
    gz_twl_close(&l);
    gz_twsrv_stop(srv);
    gz_twm_session_wipe(&s);
    gz_tw_engine_free(e);
}

/* F4: watch_by is the earliest retain_until less 144, whatever the order */
static void f4_watch_by(void)
{
    uint32_t a[2] = {100, 50000}, b[2] = {50000, 100};
    printf("F4: watch_by({100,50000}) = %u, watch_by({50000,100}) = %u\n", gz_twm_watch_by(0, a, 2),
           gz_twm_watch_by(0, b, 2));
    CHECK_EQ(gz_twm_watch_by(0, a, 2), gz_twm_watch_by(0, b, 2));
    CHECK(gz_twm_watch_by(0, a, 2) <= 50000 - 144);
}

/* F5: pings are no keep-alive (3.4): a connection that only pings is closed after the idle time, and
   the pings count against the connection's request budget */
static void f5_ping_keepalive(void)
{
    gz_tw_engine *e = engine();
    gz_twsrv_limits lim;
    gz_twsrv *srv;
    gz_twl l;
    gz_tww_msg q, a;
    uint8_t ping[16];
    size_t pl;
    int i, ok;
    uint64_t t0;
    gz_twsrv_default_limits(&lim);
    lim.idle_ms = 2000;
    srv = gz_twsrv_start("127.0.0.1", 0, tower_sk, 3, e, &elock, &lim, quiet);
    CHECK(srv != NULL);
    if (!srv) return;
    CHECK(gz_twl_init(&l) == 0 && gz_twl_connect(&l, ctx, "127.0.0.1", gz_twsrv_port(srv), tower_key, 3, 5000) == 0);
    CHECK(gz_ln_ping_write(4, 0, ping, sizeof ping, &pl) == 0);
    t0 = ms();
    for (i = 0; i < 10; i++) {   /* a ping every 500 ms for 5 s, never a request */
        gz_conn_send(&l.c, ping, pl);
        usleep(500000);
    }
    memset(&q, 0, sizeof q);
    q.kind = GZ_TWW_K_TERMS_REQUEST;
    ok = gz_twl_ask(&l, &q, &a) == 0 && a.kind == GZ_TWW_K_TERMS;
    printf("F5: after %llu ms of pings only, a request is %s\n", (unsigned long long)(ms() - t0),
           ok ? "served (kept alive)" : "refused (closed at the idle time)");
    CHECK(!ok);
    gz_twl_close(&l);
    /* a message in parts, each part within the idle time but the whole beyond it: closed (3.4: a whole
       message within 30 s of its first byte) */
    {
        static uint8_t wbuf[GZ_TWW_HDR + 200000], part[GZ_TWW_LN_MAX];
        static uint8_t big[140000];
        gz_tww_msg st;
        size_t wl, pl2;
        unsigned k, nparts;
        int served;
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
        nparts = gz_tww_part_count(wl);
        CHECK_EQ(nparts, 3);
        for (k = 0; k < 2; k++) {   /* the slow sender: 1.5 s between parts, 3 s for the whole */
            CHECK(gz_twl_init(&l) == 0 &&
                  gz_twl_connect(&l, ctx, "127.0.0.1", gz_twsrv_port(srv), tower_key, 3, 5000) == 0);
            for (i = 0; i < (int)nparts; i++) {
                CHECK(gz_tww_part(wbuf, wl, (unsigned)i, part, sizeof part, &pl2) == GZ_TWW_OK);
                gz_conn_send(&l.c, part, pl2);
                if (k == 0 && i + 1 < (int)nparts) usleep(1500000);
            }
            served = gz_twl_recv(&l, &a) == 0;
            printf("F5: a 3-part message sent %s: %s\n", k == 0 ? "over 3 s" : "at once",
                   served ? "answered" : "closed");
            CHECK(served == (k == 1));   /* over the idle time: closed; at once: answered (refused, unknown session) */
            gz_twl_close(&l);
        }
    }
    /* the control: a request within the idle time is served */
    CHECK(gz_twl_init(&l) == 0 && gz_twl_connect(&l, ctx, "127.0.0.1", gz_twsrv_port(srv), tower_key, 3, 5000) == 0);
    usleep(500000);
    CHECK(gz_twl_ask(&l, &q, &a) == 0 && a.kind == GZ_TWW_K_TERMS);
    gz_twl_close(&l);
    gz_twsrv_stop(srv);
    gz_tw_engine_free(e);
}

int main(void)
{
    if (sodium_init() < 0) return 1;
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    gz_tw_sha256((const uint8_t *)"rev2nd196 tower", 15, tower_sk);
    if (gz_tw_pubkeys(ctx, tower_sk, NULL, tower_key)) return 1;
    f4_watch_by();
    f2_scan_rate_limited();
    f1_handshake_stall();
    f5_ping_keepalive();
    secp256k1_context_destroy(ctx);
    return tw_done("rev2nd196");
}

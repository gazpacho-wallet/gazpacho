/* Kind 32767, test traffic (contract v2, section 7), in a build with
 * GZ_TEST_KINDS: scope all zero, any valid records, either direction, never
 * split. The release library ignores it (test_envelope checks that). */
#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../check.h"
#include "envelope.h"
#include "frame.h"
#include "peers.h"

#ifndef GZ_TEST_KINDS
#error "test_testkind.c is built with GZ_TEST_KINDS"
#endif

static secp256k1_context *secp;

static void counter_fill(void *ctx, uint8_t *out, size_t len)
{
    static uint8_t n = 1;
    (void)ctx;
    memset(out, 0x40, len);
    out[len - 1] = n++;
}

static int64_t ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static gz_peers_t *mk(uint8_t fillbyte)
{
    gz_peers_config_t c;
    gz_peers_default_config(&c);
    c.secp = secp;
    memset(c.static_key, fillbyte, 32);
    c.random.fill = counter_fill;
    c.random.ctx = NULL;
    c.is_member = gz_conn_any_member;
    return gz_peers_new(&c);
}

/* A small event log for the two sides, so polling one never loses the
 * other's events. */
static gz_peers_t *side[2];
static struct {
    gz_peer_event_t ev;
    uint8_t body[100];
    int used;
} lg[2][64];
static int nlg[2];

static int wait_ev(int who, gz_peer_ev_type_t type, gz_peer_event_t *out, uint8_t *body)
{
    int64_t end = ms() + 5000;
    for (;;) {
        int s2, i;
        for (i = 0; i < nlg[who]; i++)
            if (!lg[who][i].used && lg[who][i].ev.type == type) {
                lg[who][i].used = 1;
                *out = lg[who][i].ev;
                if (body) memcpy(body, lg[who][i].body, sizeof lg[who][i].body);
                return 1;
            }
        if (ms() >= end) return 0;
        for (s2 = 0; s2 < 2; s2++) {
            gz_peer_event_t ev;
            while (gz_peers_poll(side[s2], 2, &ev) && nlg[s2] < 64) {
                lg[s2][nlg[s2]].ev = ev;
                lg[s2][nlg[s2]].used = 0;
                if (ev.records_len && ev.records_len <= sizeof lg[s2][0].body) memcpy(lg[s2][nlg[s2]].body, ev.records, ev.records_len);
                nlg[s2]++;
            }
        }
    }
}

int main(void)
{
    static const uint8_t zero[32];
    uint8_t scope[32], rec[64], body[100];
    (void)0;
    static uint8_t big[70000];
    gz_tlv_writer_t w;
    gz_peer_event_t ev;
    gz_peers_t *host, *mem;
    uint64_t mc, hc;
    uint16_t port;
    secp = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    memset(scope, 0x33, 32);
    gz_tlv_writer_init(&w, rec, sizeof rec);
    gz_tlv_put(&w, 1, (const uint8_t *)"GZPI", 4);

    /* The envelope: zero scope, either side; any odd record; no scope, no even record. */
    CHECK(GZ_ENV_KIND_TEST == 32767);
    CHECK(gz_env_check(GZ_ENV_KIND_TEST, zero, rec, w.len, GZ_ENV_AT_HOST, NULL) == GZ_ENV_DELIVER);
    CHECK(gz_env_check(GZ_ENV_KIND_TEST, zero, rec, w.len, GZ_ENV_AT_MEMBER, NULL) == GZ_ENV_DELIVER);
    CHECK(gz_env_check(GZ_ENV_KIND_TEST, zero, NULL, 0, GZ_ENV_AT_HOST, NULL) == GZ_ENV_DELIVER);
    CHECK(gz_env_check(GZ_ENV_KIND_TEST, scope, rec, w.len, GZ_ENV_AT_HOST, NULL) == GZ_ENV_REFUSE);
    rec[0] = 2;
    CHECK(gz_env_check(GZ_ENV_KIND_TEST, zero, rec, w.len, GZ_ENV_AT_HOST, NULL) == GZ_ENV_REFUSE);
    rec[0] = 1;

    /* B9-2: a design-2 round_propose (records 44 and 64, between the creation set's), delivered in a test
     * build only (test_envelope.c: the release library refuses each); their sizes still checked. */
    {
        static uint8_t pb[32768], v[12000];
        static const uint16_t cre[] = {18, 24, 28, 30, 32, 34, 36, 38, 40, 42};
        static const size_t cre_len[] = {60, 4, 1, 8, 4, 36, 1, 1, 2, 2};
        /* B0-3: record 52 (spare rule, one byte) after 50: delivered at length 1, refused at 0 or 2 (l52: length + 1) */
        /* solo-1: record 54 (leaf_form, one byte) and 56 (slot_kinds, one byte per member, 1 to 1000) after 52:
         * l54 and l56 likewise length + 1, 0 absent */
        static const struct { size_t d44, n64, l52, l54, l56; gz_env_verdict_t want; } cs[] = {
            {13, 3, 0, 0, 0, GZ_ENV_DELIVER}, {4 + 255 * 43, 230, 0, 0, 0, GZ_ENV_DELIVER}, {0, 0, 0, 0, 0, GZ_ENV_DELIVER},
            {12, 3, 0, 0, 0, GZ_ENV_REFUSE}, {4 + 255 * 43 + 1, 3, 0, 0, 0, GZ_ENV_REFUSE}, {13, 231, 0, 0, 0, GZ_ENV_REFUSE},
            {13, 3, 2, 0, 0, GZ_ENV_DELIVER}, {13, 3, 1, 0, 0, GZ_ENV_REFUSE}, {13, 3, 3, 0, 0, GZ_ENV_REFUSE},
            {13, 3, 0, 2, 0, GZ_ENV_DELIVER}, {13, 3, 0, 1, 0, GZ_ENV_REFUSE}, {13, 3, 0, 3, 0, GZ_ENV_REFUSE},
            {13, 3, 2, 2, 4, GZ_ENV_DELIVER}, {13, 3, 0, 2, 1001, GZ_ENV_DELIVER}, {13, 3, 0, 2, 1, GZ_ENV_REFUSE},
            {13, 3, 0, 2, 1002, GZ_ENV_REFUSE}};
        uint8_t one = 1;
        gz_tlv_writer_t pw;
        memset(v, 'A', sizeof v);
        for (size_t c = 0; c < sizeof cs / sizeof cs[0]; c++) {
            gz_tlv_writer_init(&pw, pb, sizeof pb);
            gz_tlv_put(&pw, 2, v, 32); gz_tlv_put(&pw, 4, v, 32); gz_tlv_put(&pw, 6, &one, 1); gz_tlv_put(&pw, 8, v, 4);
            gz_tlv_put(&pw, 10, v, 32); gz_tlv_put(&pw, 12, v, 36); gz_tlv_put(&pw, 14, v, 8); gz_tlv_put(&pw, 16, v, 34);
            gz_tlv_put(&pw, cre[0], v, cre_len[0]);
            gz_tlv_put(&pw, 20, v, 260); gz_tlv_put(&pw, 22, v, 4);
            for (int i = 1; i < 10; i++) gz_tlv_put(&pw, cre[i], v, cre_len[i]);
            if (cs[c].d44) gz_tlv_put(&pw, 44, v, cs[c].d44);
            gz_tlv_put(&pw, 46, v, 32); gz_tlv_put(&pw, 48, v, 4); gz_tlv_put(&pw, 50, v, 4);
            if (cs[c].l52) gz_tlv_put(&pw, 52, v, cs[c].l52 - 1);   /* l52 - 1 bytes; 0: absent */
            if (cs[c].l54) gz_tlv_put(&pw, 54, v, cs[c].l54 - 1);
            if (cs[c].l56) gz_tlv_put(&pw, 56, v, cs[c].l56 - 1);
            if (cs[c].n64) gz_tlv_put(&pw, 64, v, 34 * cs[c].n64);
            gz_tlv_put(&pw, 240, v, 64);
            CHECK(pw.err == GZ_FRAME_OK);
            CHECK(gz_env_check(64, scope, pb, pw.len, GZ_ENV_AT_MEMBER, NULL) == cs[c].want);
        }
    }

    /* force_notice (messages.md 15.1): host to member, records 2, 4 and 6 each required and of one size. Their
     * values are the node's to check. */
    {
        static const uint8_t v[5] = {0, 5, 9, 16, 1};
        static const struct { int n2, n4, n6; gz_env_verdict_t want; } cs[] = {   /* -1: absent */
            {4, 4, 1, GZ_ENV_DELIVER},                                   /* kills notice-env-row */
            {-1, 4, 1, GZ_ENV_REFUSE},                                   /* kills notice-env-need-from */
            {4, -1, 1, GZ_ENV_REFUSE},                                   /* kills notice-env-need-by */
            {4, 4, -1, GZ_ENV_REFUSE},                                   /* kills notice-env-need-why */
            {3, 4, 1, GZ_ENV_REFUSE}, {5, 4, 1, GZ_ENV_REFUSE},          /* kills notice-env-size-from */
            {4, 3, 1, GZ_ENV_REFUSE}, {4, 5, 1, GZ_ENV_REFUSE},          /* kills notice-env-size-by */
            {4, 4, 0, GZ_ENV_REFUSE}, {4, 4, 2, GZ_ENV_REFUSE}};         /* kills notice-env-size-why */
        uint8_t nb[64];
        gz_tlv_writer_t nw;
        CHECK(GZ_ENV_KIND_FORCE_NOTICE == 257);
        for (size_t c = 0; c < sizeof cs / sizeof cs[0]; c++) {
            gz_tlv_writer_init(&nw, nb, sizeof nb);
            if (cs[c].n2 >= 0) gz_tlv_put(&nw, 2, v, (size_t)cs[c].n2);
            if (cs[c].n4 >= 0) gz_tlv_put(&nw, 4, v, (size_t)cs[c].n4);
            if (cs[c].n6 >= 0) gz_tlv_put(&nw, 6, v, (size_t)cs[c].n6);
            CHECK(nw.err == GZ_FRAME_OK);
            CHECK(gz_env_check(GZ_ENV_KIND_FORCE_NOTICE, scope, nb, nw.len, GZ_ENV_AT_MEMBER, NULL) == cs[c].want);
            CHECK(gz_env_check(GZ_ENV_KIND_FORCE_NOTICE, scope, nb, nw.len, GZ_ENV_AT_HOST, NULL) == GZ_ENV_REFUSE);   /* kills notice-env-way */
        }
        /* An unknown odd record after them is passed on, an unknown even one refused. */
        for (int t = 7; t <= 8; t++) {
            gz_tlv_writer_init(&nw, nb, sizeof nb);
            gz_tlv_put(&nw, 2, v, 4); gz_tlv_put(&nw, 4, v, 4); gz_tlv_put(&nw, 6, v, 1); gz_tlv_put(&nw, (uint64_t)t, v, 2);
            CHECK(gz_env_check(GZ_ENV_KIND_FORCE_NOTICE, scope, nb, nw.len, GZ_ENV_AT_MEMBER, NULL) ==
                  (t & 1 ? GZ_ENV_DELIVER : GZ_ENV_REFUSE));
        }
    }

    /* Through the transport, both ways, kind and scope intact. */
    host = mk(0x21);
    mem = mk(0x11);
    CHECK(host && mem);
    side[0] = host;
    side[1] = mem;
    CHECK(gz_peers_listen(host, "127.0.0.1", 0, &port) == GZ_PEERS_OK);
    {
        secp256k1_pubkey pk;
        uint8_t pin[33], k[32];
        size_t n = 33;
        memset(k, 0x21, 32);
        CHECK(secp256k1_ec_pubkey_create(secp, &pk, k) &&
              secp256k1_ec_pubkey_serialize(secp, pin, &n, &pk, SECP256K1_EC_COMPRESSED));
        CHECK(gz_peers_connect(mem, "127.0.0.1", port, pin, NULL, &mc) == GZ_PEERS_OK);
    }
    CHECK(wait_ev(0, GZ_PEER_EV_CONNECTED, &ev, NULL));
    hc = ev.conn;
    CHECK(wait_ev(1, GZ_PEER_EV_CONNECTED, &ev, NULL));
    CHECK(gz_peers_send(mem, mc, GZ_ENV_KIND_TEST, zero, rec, w.len) == GZ_PEERS_OK);
    CHECK(wait_ev(0, GZ_PEER_EV_MESSAGE, &ev, body));
    CHECK(ev.kind == GZ_ENV_KIND_TEST && memcmp(ev.scope, zero, 32) == 0 && ev.records_len == w.len &&
          memcmp(body, rec, w.len) == 0);
    CHECK(gz_peers_send(host, hc, GZ_ENV_KIND_TEST, zero, rec, w.len) == GZ_PEERS_OK);
    CHECK(wait_ev(1, GZ_PEER_EV_MESSAGE, &ev, body));
    CHECK(ev.kind == GZ_ENV_KIND_TEST && ev.records_len == w.len);
    /* Never split: 70,000 bytes from the host are refused, and the refusal
     * closes the connection (contract v2, section 1). */
    CHECK(gz_peers_send(host, hc, GZ_ENV_KIND_TEST, zero, big, sizeof big) == GZ_PEERS_ERR_TOO_BIG);
    CHECK(wait_ev(0, GZ_PEER_EV_CLOSED, &ev, NULL));
    CHECK(ev.conn == hc && ev.why == GZ_PEER_WHY_SEND_REFUSED);
    CHECK(wait_ev(1, GZ_PEER_EV_CLOSED, &ev, NULL));
    CHECK(ev.why == GZ_PEER_WHY_LOST);
    gz_peers_free(host);
    gz_peers_free(mem);
    secp256k1_context_destroy(secp);
    return check_done();
}

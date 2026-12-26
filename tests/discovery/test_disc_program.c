/* Discovery in the program (program/disc.c) and its coin desk
 * (program/disc_coins.c), review of #404: no coin check waits on the loop.
 *
 * disc.c is compiled in here with stand-ins for the transport (gzp_net_*), the
 * chain adapter (gzp_chain_coin) and the clock (gzp_mono_ms): every chain
 * request is recorded and never answered unless the test answers it, and the
 * clock moves only when the test moves it. Signatures are not this file's
 * business (the stand-in verifier accepts any signature but one whose first
 * byte is 0xee; the vectors and the real checks are test_listing.c's).
 *
 * Each "Kills NAME" names a mutant of tests/discovery/listing_mutants.d/program.txt. */
#define _POSIX_C_SOURCE 200809L
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* disc.c itself, so that a test can look into its desk (its mutants are applied to that file). */
#include "../../program/disc.c"

static int FAILS, CHECKS;
#define CHECK(c)                                                                \
    do {                                                                        \
        CHECKS++;                                                               \
        if (!(c)) {                                                             \
            FAILS++;                                                            \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);        \
        }                                                                       \
    } while (0)

/* ------------------------------------------------------------ the stand-ins */

static uint64_t NOW_MS = 1000000;
static char LOG[1 << 16];
static size_t LOGN;

void gzp_log(const char *fmt, ...)
{
    va_list ap;
    int n;
    if (LOGN + 512 >= sizeof LOG) LOGN = 0;
    va_start(ap, fmt);
    n = vsnprintf(LOG + LOGN, sizeof LOG - LOGN - 1, fmt, ap);
    va_end(ap);
    if (n > 0) LOGN += (size_t)n < sizeof LOG - LOGN - 2 ? (size_t)n : 0;
    LOG[LOGN++] = '\n';
    LOG[LOGN] = 0;
}
uint64_t gzp_mono_ms(void) { return NOW_MS; }
/* The wall clock, set by the test: WALL_S seconds and WALL_SUB_MS ms past them. Deadlines are set from WALL_S. */
static uint64_t WALL_S = 1900000000u;
static uint64_t WALL_SUB_MS;
uint64_t gzp_wall_ms(void) { return WALL_S * 1000u + WALL_SUB_MS; }
void gzp_hex(const uint8_t *p, size_t n, char *out)
{
    static const char d[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[2 * i] = d[p[i] >> 4];
        out[2 * i + 1] = d[p[i] & 15];
    }
    out[2 * n] = 0;
}
int gzp_unhex(const char *s, size_t slen, uint8_t *out, size_t n)
{
    (void)s; (void)slen; (void)out; (void)n;
    return 0;
}

static gzp_net_disc_t HOOKS;
static int CONNECTS, SENDS[256], CLOSES;
static uint8_t LAST_REQ[512];
static size_t LAST_REQ_N;

int gzp_net_verify(const gzp_net_t *n, const uint8_t pub[33], const uint8_t msg[32], const uint8_t sig[64])
{
    (void)n; (void)pub; (void)msg;
    return sig[0] != 0xee;
}
int gzp_net_point_ok(const gzp_net_t *n, const uint8_t pub[33])
{
    (void)n;
    return pub[0] == 2 || pub[0] == 3;
}
int gzp_net_disc_enable(gzp_net_t *n, const gzp_net_disc_t *hooks, const uint8_t *features, size_t flen)
{
    (void)n; (void)features; (void)flen;
    HOOKS = *hooks;
    return 0;
}
int gzp_net_disc_connect(gzp_net_t *n, const uint8_t key[33], const char *address)
{
    (void)n; (void)key; (void)address;
    CONNECTS++;
    return 0;
}
int gzp_net_disc_send(gzp_net_t *n, const uint8_t key[33], int outbound, uint16_t kind, const uint8_t *records,
                      size_t len)
{
    (void)n; (void)key; (void)outbound;
    SENDS[kind & 255]++;
    if (len <= sizeof LAST_REQ) {
        memcpy(LAST_REQ, records, len);
        LAST_REQ_N = len;
    }
    return 0;
}
void gzp_net_disc_close(gzp_net_t *n, const uint8_t key[33])
{
    (void)n;
    CLOSES++;
    if (HOOKS.down) HOOKS.down(HOOKS.ctx, key, 1);   /* as the transport tells a closed asker connection */
}

/* The chain adapter: lookups recorded, refused while REFUSE is set. */
static struct {
    uint64_t id;
    uint8_t txid[32];
    uint32_t vout;
} ASKED[64];
static size_t N_ASKED;
static int REFUSE;
int gzp_chain_coin(gzp_chain_t *c, uint64_t id, const uint8_t txid[32], uint32_t vout)
{
    (void)c;
    if (REFUSE) return -1;
    if (N_ASKED < 64) {
        ASKED[N_ASKED].id = id;
        memcpy(ASKED[N_ASKED].txid, txid, 32);
        ASKED[N_ASKED].vout = vout;
    }
    N_ASKED++;
    return 0;
}

/* ------------------------------------------------------------ records */

static const char *T1_OUTER =
    "0220f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e97398810800"
    "0000042102b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e"
    "34733491560610c31b4b333d598e176bb883203548a5e60801020a0200080c02"
    "00030e08000000006af501801001001204000075301404000927c016040000ea"
    "6018090004000300100104031a04000000901c04000000241e08000000000001"
    "86a02004000000642201004010000000000000000000000000000007d0421000"
    "0000000000000000000000000003e84410000000000000006400000000000009"
    "c4";

static size_t unhex(const char *h, uint8_t *out, size_t cap)
{
    size_t n = strlen(h) / 2;
    if (n > cap) abort();
    for (size_t i = 0; i < n; i++) {
        unsigned v;
        if (sscanf(h + 2 * i, "%2x", &v) != 1) abort();
        out[i] = (uint8_t)v;
    }
    return n;
}

#define TIP 1000u

static int s_point(void *ctx, const uint8_t pub[33]) { (void)ctx; return pub[0] == 2 || pub[0] == 3; }
static int s_verify(void *ctx, const uint8_t msg[32], const uint8_t pub[33], const uint8_t sig[64])
{
    (void)ctx; (void)msg; (void)pub;
    return sig[0] != 0xee;
}
static gz_tree_crypto_t STUB_CRYPTO = {.ctx = NULL, .point_valid = s_point, .verify = s_verify};

/* Host i's key: T1's key with the last byte changed (the stand-in takes any 02/03 point). */
static void host_key(int i, uint8_t k[33])
{
    uint8_t t1[512];
    gz_terms_outer_t o;
    if (gz_terms_parse_outer(t1, unhex(T1_OUTER, t1, sizeof t1), &o) != GZ_TERMS_OK) abort();
    memcpy(k, o.host_key, 33);
    k[32] = (uint8_t)(k[32] + i);
}

/* A listing of host i, salt s, its deadline an hour away, anchored to
 * outpoint (txid byte 0 = c, vout v) when c is not 0. */
static size_t mk_listing(int i, int s, int c, uint32_t v, uint8_t *out, size_t cap, uint8_t outpoint[36])
{
    uint8_t t1[512], outer[600], anchor[110], dg[32], sig[64];
    gz_terms_outer_t o;
    gz_disc_listing_in_t in;
    size_t on, bl = 0, n = 0;
    if (gz_terms_parse_outer(t1, unhex(T1_OUTER, t1, sizeof t1), &o) != GZ_TERMS_OK) abort();
    host_key(i, o.host_key);
    o.lobby_salt[0] = (uint8_t)s;
    o.lobby_salt[1] = (uint8_t)i;
    o.deadline = WALL_S + 3600;
    on = gz_terms_encode_outer(&o, outer, sizeof outer);
    memset(&in, 0, sizeof in);
    in.outer = outer;
    in.outer_len = on;
    in.start_height = TIP;
    in.expiry_height = TIP + 144;
    if (c) {
        memset(outpoint, 0, 36);
        outpoint[0] = (uint8_t)c;
        outpoint[1] = (uint8_t)i;
        outpoint[35] = (uint8_t)v;
        anchor[0] = 4;
        anchor[1] = 36;
        memcpy(anchor + 2, outpoint, 36);
        anchor[38] = 6;
        anchor[39] = 4;
        anchor[40] = 0; anchor[41] = 0; anchor[42] = 0x0b; anchor[43] = 0xb8;   /* valid until 3000 */
        anchor[44] = 8;
        anchor[45] = 64;
        memset(anchor + 46, 0x55, 64);
        in.anchor = anchor;
        in.anchor_len = 110;
    }
    if (gz_disc_listing_prepare(&in, out, cap, &bl, dg) != GZ_DISC_OK) abort();
    memset(sig, 0x11, sizeof sig);
    if (gz_disc_listing_seal(out, cap, bl, sig, &STUB_CRYPTO, &n) != GZ_DISC_OK) abort();
    return n;
}


static const uint8_t ZERO_SCOPE[32];

/* The host's index naming its listings (outer digests ids[0..n)). */
static void send_index(gzp_disc_t *d, int i, const uint8_t ids[][32], size_t n)
{
    gz_disc_entry_hint_t h[4];
    uint8_t key[33], b[1024], m[1100], sig[64];
    size_t bl = 0, len = 0, ml = 0;
    uint8_t dg[32];
    (void)d;
    host_key(i, key);
    memset(h, 0, sizeof h);
    for (size_t k = 0; k < n; k++) {
        memcpy(h[k].outer_digest, ids[k], 32);
        h[k].deadline = WALL_S + 3600;
        h[k].profile = 2;
        h[k].channel_sat = 100000;
    }
    if (gz_disc_index_prepare(gz_terms_signet(), key, TIP, h, n, b, sizeof b, &bl, dg) != GZ_DISC_OK) abort();
    memset(sig, 0x22, sizeof sig);
    if (gz_disc_index_seal(b, sizeof b, bl, sig, &STUB_CRYPTO, &len) != GZ_DISC_OK) abort();
    if (gz_disc_index_msg_build(b, len, m, sizeof m, &ml) != GZ_DISC_OK) abort();
    HOOKS.message(HOOKS.ctx, key, 1, (const uint8_t *)"\x7f\x00", 2, GZ_DISC_KIND_INDEX, ZERO_SCOPE, m, ml);
}

static void send_listing(int i, const uint8_t *l, size_t n)
{
    uint8_t key[33], m[GZ_DISC_ANSWER_MAX];
    size_t ml = 0;
    host_key(i, key);
    if (gz_disc_answer_build(GZ_DISC_ANS_LISTING, l, n, m, sizeof m, &ml) != GZ_DISC_OK) abort();
    HOOKS.message(HOOKS.ctx, key, 1, (const uint8_t *)"\x7f\x00", 2, GZ_DISC_KIND_LISTING, ZERO_SCOPE, m, ml);
}

static size_t count(const char *needle)
{
    size_t n = 0;
    for (const char *p = LOG; (p = strstr(p, needle)) != NULL; p++) n++;
    return n;
}

static size_t shown_items(gzp_disc_t *d)
{
    gz_jw w;
    size_t n = 0;
    gz_jw_init(&w);
    gz_jw_arr(&w);
    gzp_disc_items(d, &w);
    gz_jw_end_arr(&w);
    for (const char *p = w.buf; p && (p = strstr(p, "\"lob_listing_")) != NULL; p++) n++;
    gz_jw_free(&w);
    return n;
}

static void coin_answer(gzp_chain_t *ch, uint64_t id, int known, int spent)
{
    gz_chainw_event ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_CHAINW_COIN;
    ev.coin.id = id;
    ev.coin.known = known != 0;
    ev.coin.spent = spent != 0;
    ev.coin.confirmations = 10;
    ev.coin.value = 1000000;
    ev.coin.script[0] = 0x51;
    ev.coin.script[1] = 0x20;
    memset(ev.coin.script + 2, 0x33, 32);
    ev.coin.script_len = 34;
    ch->coin_answer(ch->coin_ctx, &ev);
}

/* A member, host 1 polled (permanent), its index asked and answered with the given listings. */
static gzp_disc_t *member_with(gzp_net_t *net, gzp_chain_t *ch, int hosts)
{
    gzp_disc_t *d = gzp_disc_new(0, net, ch, NULL);
    if (!d) abort();
    gzp_disc_tip(d, TIP);
    for (int i = 1; i <= hosts; i++) {
        uint8_t k[33];
        host_key(i, k);
        if (gzp_disc_add_host(d, k, "127.0.0.1:9", 0, 1) != 0) abort();
    }
    return d;
}

static void connect_and_index(gzp_disc_t *d, int i, const uint8_t ids[][32], size_t n)
{
    uint8_t k[33];
    host_key(i, k);
    gzp_disc_turn(d, NULL, NULL, NULL);
    HOOKS.up(HOOKS.ctx, k);
    send_index(d, i, ids, n);
}

/* ------------------------------------------------------------ disc.c */

/* A coin-backed listing: never a chain call while the message is handled;
 * the lookup goes out at a later turn, the answer comes back as an event,
 * and the listing parked meanwhile is then shown. */
static void test_coin_never_on_the_message(void)
{
    gzp_net_t net;
    gzp_chain_t ch;
    uint8_t l[GZ_DISC_LISTING_MAX], op[36], ids[1][32];
    gz_disc_listing_t pl;
    size_t n;
    gzp_disc_t *d;
    memset(&net, 0, sizeof net);
    memset(&ch, 0, sizeof ch);
    ch.active = 1;
    N_ASKED = 0;
    LOGN = 0;
    d = member_with(&net, &ch, 1);
    CHECK(ch.coin_answer != NULL && ch.coin_ctx == d);   /* Kills disc-hook. */
    n = mk_listing(1, 1, 0xa1, 3, l, sizeof l, op);
    if (gz_disc_listing_parse(l, n, &pl) != GZ_DISC_OK) abort();
    memcpy(ids[0], pl.listing_id, 32);
    connect_and_index(d, 1, ids, 1);
    CHECK(SENDS[GZ_DISC_KIND_LISTING_REQ & 255] >= 1);
    send_listing(1, l, n);
    CHECK(N_ASKED == 0);                                  /* nothing asked of the chain while the message is handled */
    CHECK(count("disc-parked peer=") == 1 && count("result=0\ndisc-parked") == 0); /* Kills disc-park. */
    CHECK(shown_items(d) == 0);
    gzp_disc_turn(d, NULL, NULL, NULL);
    CHECK(N_ASKED == 1);                                  /* Kills disc-coin-turn. */
    CHECK(N_ASKED >= 1 && memcmp(ASKED[0].txid, op, 32) == 0); /* Kills disc-coin-txid. */
    CHECK(N_ASKED >= 1 && ASKED[0].vout == 3);            /* Kills disc-coin-vout. */
    gzp_disc_turn(d, NULL, NULL, NULL);
    CHECK(N_ASKED == 1);                                  /* one lookup per coin in flight */
    CHECK(gzp_disc_timeout(d) == 1000);                   /* the connection closed, a lookup out: Kills disc-timeout-coins. */
    coin_answer(&ch, ASKED[0].id, 1, 0);
    CHECK(count("disc-coin-answer id=1 known=1 spent=0 conf=10 taken=1") == 1);
    gzp_disc_turn(d, NULL, NULL, NULL);
    CHECK(count("result=0 reoffer=1") == 1);              /* Kills disc-reoffer, disc-answer-known. */
    CHECK(shown_items(d) == 1);                           /* Kills disc-reoffer-keep. */
    /* the reader's second look (A2) at a later tip, the desk having forgotten
     * the coin meanwhile: asked again through the worker, for its holder */
    for (size_t i = 0; i < GZP_DISC_COINS; i++)
        if (!memcmp(d->coins->c[i].outpoint, op, 36)) memset(&d->coins->c[i], 0, sizeof d->coins->c[i]);
    gzp_disc_tip(d, TIP + 7);
    CHECK(shown_items(d) == 0);                           /* hidden until the new answer */
    CHECK(N_ASKED == 1);
    {
        const gzp_coin_t *c = NULL;
        uint8_t k1[33];
        host_key(1, k1);
        for (size_t i = 0; i < GZP_DISC_COINS; i++)
            if (d->coins->c[i].state != GZP_COIN_FREE && !memcmp(d->coins->c[i].outpoint, op, 36)) c = &d->coins->c[i];
        CHECK(c != NULL && memcmp(c->host, k1, 33) == 0);   /* Kills disc-holder. */
    }
    gzp_disc_turn(d, NULL, NULL, NULL);
    CHECK(N_ASKED == 2);
    coin_answer(&ch, ASKED[1].id, 1, 1);                  /* now spent */
    CHECK(shown_items(d) == 0);
    CHECK(count("spent=1") == 1);                         /* Kills disc-answer-spent. */
    gzp_disc_free(d);
    CHECK(ch.coin_answer == NULL && ch.coin_ctx == NULL); /* Kills disc-free-hook. */
}

/* A coin the chain does not know: asked again after 30 s, 60 s, ...; given
 * up after five failures, its parked listing dropped. */
static void test_coin_backoff_in_the_program(void)
{
    gzp_net_t net;
    gzp_chain_t ch;
    uint8_t l[GZ_DISC_LISTING_MAX], op[36], ids[1][32];
    gz_disc_listing_t pl;
    size_t n, k;
    gzp_disc_t *d;
    static const uint64_t waits[] = {30000, 60000, 120000, 240000};
    memset(&net, 0, sizeof net);
    memset(&ch, 0, sizeof ch);
    ch.active = 1;
    N_ASKED = 0;
    LOGN = 0;
    d = member_with(&net, &ch, 1);
    n = mk_listing(1, 2, 0xb1, 0, l, sizeof l, op);
    if (gz_disc_listing_parse(l, n, &pl) != GZ_DISC_OK) abort();
    memcpy(ids[0], pl.listing_id, 32);
    connect_and_index(d, 1, ids, 1);
    send_listing(1, l, n);
    gzp_disc_turn(d, NULL, NULL, NULL);
    CHECK(N_ASKED == 1);
    for (k = 0; k < 4; k++) {
        coin_answer(&ch, ASKED[N_ASKED - 1].id, 0, 0);
        NOW_MS += waits[k] - 1;
        gzp_disc_turn(d, NULL, NULL, NULL);
        CHECK(N_ASKED == k + 1);                          /* not before its wait */
        NOW_MS += 1;
        gzp_disc_turn(d, NULL, NULL, NULL);
        CHECK(N_ASKED == k + 2);                          /* Kills disc-answer-unknown. */
    }
    coin_answer(&ch, ASKED[N_ASKED - 1].id, 0, 0);
    gzp_disc_turn(d, NULL, NULL, NULL);
    gzp_disc_turn(d, NULL, NULL, NULL);
    CHECK(count("disc-parked-dropped") == 1);             /* once: Kills disc-drop, disc-unpark. */
    NOW_MS += 3000000;
    gzp_disc_turn(d, NULL, NULL, NULL);
    CHECK(N_ASKED == 5);                                  /* given up: never asked again */
    CHECK(shown_items(d) == 0);
    gzp_disc_free(d);
}

/* The chain worker refuses (its lookups full): asked again 5 s later, no failure counted. */
static void test_refused_and_no_chain(void)
{
    gzp_net_t net;
    gzp_chain_t ch;
    uint8_t l[GZ_DISC_LISTING_MAX], op[36], ids[1][32];
    gz_disc_listing_t pl;
    size_t n;
    gzp_disc_t *d;
    memset(&net, 0, sizeof net);
    memset(&ch, 0, sizeof ch);
    ch.active = 1;
    N_ASKED = 0;
    LOGN = 0;
    d = member_with(&net, &ch, 1);
    n = mk_listing(1, 3, 0xc1, 0, l, sizeof l, op);
    if (gz_disc_listing_parse(l, n, &pl) != GZ_DISC_OK) abort();
    memcpy(ids[0], pl.listing_id, 32);
    connect_and_index(d, 1, ids, 1);
    send_listing(1, l, n);
    REFUSE = 1;
    gzp_disc_turn(d, NULL, NULL, NULL);
    REFUSE = 0;
    CHECK(count("disc-coin-refused") == 1);
    gzp_disc_turn(d, NULL, NULL, NULL);
    CHECK(N_ASKED == 0);
    NOW_MS += GZP_DISC_COIN_REFUSED_MS;
    gzp_disc_turn(d, NULL, NULL, NULL);
    CHECK(N_ASKED == 1 && count("try=1") == 1);           /* no failure counted: Kills disc-refused. */
    gzp_disc_free(d);
    /* no chain source at all: the coin fails closed at once, never asked */
    memset(&ch, 0, sizeof ch);
    N_ASKED = 0;
    LOGN = 0;
    d = gzp_disc_new(0, &net, NULL, NULL);
    gzp_disc_tip(d, TIP);
    {
        uint8_t k[33];
        host_key(1, k);
        (void)gzp_disc_add_host(d, k, "127.0.0.1:9", 0, 1);
    }
    connect_and_index(d, 1, ids, 1);
    send_listing(1, l, n);
    for (int t = 0; t < 6; t++) {
        gzp_disc_turn(d, NULL, NULL, NULL);
        NOW_MS += 300000;
    }
    CHECK(N_ASKED == 0);
    CHECK(count("disc-parked-dropped") == 1);             /* Kills disc-no-chain. */
    gzp_disc_free(d);
}

/* The wall clock reaches the core in whole Unix seconds: a listing is shown
 * until the second before its signed deadline and gone at the deadline. */
static void test_wall_clock_seconds(void)
{
    gzp_net_t net;
    gzp_chain_t ch;
    uint8_t l[GZ_DISC_LISTING_MAX], op[36], ids[1][32];
    gz_disc_listing_t pl;
    size_t n;
    gzp_disc_t *d;
    const uint64_t start = WALL_S, deadline = WALL_S + 3600;
    memset(&net, 0, sizeof net);
    memset(&ch, 0, sizeof ch);
    ch.active = 1;
    N_ASKED = 0;
    LOGN = 0;
    WALL_SUB_MS = 999;
    CHECK(now_s() == start);                              /* ms to s, rounded down: Kills disc-now-scale, disc-now-zero. */
    WALL_S = 1;
    CHECK(now_s() == 1);
    WALL_S = start;
    d = member_with(&net, &ch, 1);
    n = mk_listing(1, 7, 0xd1, 1, l, sizeof l, op);
    if (gz_disc_listing_parse(l, n, &pl) != GZ_DISC_OK) abort();
    memcpy(ids[0], pl.listing_id, 32);
    connect_and_index(d, 1, ids, 1);
    send_listing(1, l, n);
    gzp_disc_turn(d, NULL, NULL, NULL);
    CHECK(N_ASKED == 1);
    if (N_ASKED == 1) coin_answer(&ch, ASKED[0].id, 1, 0);
    gzp_disc_turn(d, NULL, NULL, NULL);
    CHECK(shown_items(d) == 1);                           /* Kills disc-now-ms. */
    WALL_S = deadline - 1;                                /* 1 ms before the deadline */
    CHECK(shown_items(d) == 1);
    WALL_S = deadline;
    WALL_SUB_MS = 0;
    CHECK(shown_items(d) == 0);                           /* Kills disc-now-scale, disc-now-zero. */
    gzp_disc_free(d);
    /* a listing arriving at its deadline is not taken */
    N_ASKED = 0;
    LOGN = 0;
    d = member_with(&net, &ch, 1);
    connect_and_index(d, 1, ids, 1);
    WALL_S = deadline;
    WALL_SUB_MS = 0;
    send_listing(1, l, n);
    gzp_disc_turn(d, NULL, NULL, NULL);
    if (N_ASKED == 1) coin_answer(&ch, ASKED[0].id, 1, 0);
    gzp_disc_turn(d, NULL, NULL, NULL);
    WALL_S = deadline - 1;
    CHECK(shown_items(d) == 0);                           /* Kills disc-now-scale, disc-now-zero. */
    gzp_disc_free(d);
    WALL_S = start;
}

/* A host the person queried is forgotten a day after the last query; one of
 * the list stays. */
static void test_queried_host_expires(void)
{
    gzp_net_t net;
    gzp_chain_t ch;
    uint8_t k[33], kp[33];
    gzp_disc_t *d;
    memset(&net, 0, sizeof net);
    memset(&ch, 0, sizeof ch);
    LOGN = 0;
    d = gzp_disc_new(0, &net, &ch, NULL);
    gzp_disc_tip(d, TIP);
    host_key(5, k);
    host_key(6, kp);
    CHECK(gzp_disc_add_host(d, k, "127.0.0.1:9", 1, 0) == 0);
    CHECK(gzp_disc_add_host(d, kp, "127.0.0.1:8", 1, 1) == 0);
    NOW_MS += (uint64_t)GZP_DISC_QUERIED_S * 1000u - 1;
    gzp_disc_turn(d, NULL, NULL, NULL);
    CHECK(count("disc-host-expired") == 0);               /* Kills disc-expiry-edge. */
    HOOKS.down(HOOKS.ctx, k, 1);
    HOOKS.down(HOOKS.ctx, kp, 1);
    /* asked again by the person: a day more */
    CHECK(gzp_disc_add_host(d, k, "127.0.0.1:9", 1, 0) == 0);
    NOW_MS += 2;
    gzp_disc_turn(d, NULL, NULL, NULL);
    CHECK(count("disc-host-expired") == 0);               /* Kills disc-expiry-renew. */
    HOOKS.down(HOOKS.ctx, k, 1);
    HOOKS.down(HOOKS.ctx, kp, 1);
    NOW_MS += (uint64_t)GZP_DISC_QUERIED_S * 1000u;
    gzp_disc_turn(d, NULL, NULL, NULL);
    CHECK(count("disc-host-expired") == 1);               /* Kills disc-expiry. */
    CHECK(count("disc-host-expired peer=") == 1);         /* only the queried one: Kills disc-expiry-permanent. */
    gzp_disc_free(d);
}

/* ------------------------------------------------------------ disc_coins.c */

static void op_of(int c, int h, uint8_t op[36])
{
    memset(op, 0, 36);
    op[0] = (uint8_t)c;
    op[1] = (uint8_t)h;
}

static void hk(int h, uint8_t k[33])
{
    memset(k, 0, 33);
    k[0] = 2;
    k[1] = (uint8_t)h;
}

static void test_desk_answers_and_tips(void)
{
    static gzp_coins_t k;
    gz_disc_coin_t c, a;
    gzp_coin_t *due[4];
    uint8_t op[36], h1[33];
    uint64_t t = 5000000;
    gzp_coins_init(&k);
    op_of(1, 1, op);
    hk(1, h1);
    CHECK(gzp_coins_get(&k, op, h1, TIP, t, &c) == 0);
    CHECK(gzp_coins_busy(&k));                             /* Kills coins-busy-want. */
    CHECK(gzp_coins_due(&k, t, due, 4) == 1 && due[0]->state == GZP_COIN_ASKED);
    CHECK(gzp_coins_busy(&k));                             /* Kills coins-busy-asked. */
    memset(&a, 0, sizeof a);
    a.confirmations = 7;
    a.value_sat = 5;
    CHECK(gzp_coins_answer(&k, due[0]->id + 1, &a, TIP, t) == 0); /* Kills coins-answer-id. */
    CHECK(gzp_coins_answer(&k, due[0]->id, &a, TIP, t) == 1);
    CHECK(gzp_coins_answer(&k, due[0]->id, &a, TIP, t) == 0); /* answered once: Kills coins-answer-asked. */
    CHECK(!gzp_coins_busy(&k));
    CHECK(gzp_coins_get(&k, op, h1, TIP, t, &c) == 1 && c.confirmations == 7 && c.value_sat == 5); /* Kills coins-get-known. */
    CHECK(gzp_coins_get(&k, op, h1, TIP + 1, t, &c) == 1); /* Kills coins-fresh-up. */
    CHECK(gzp_coins_get(&k, op, h1, TIP - 1, t, &c) == 1); /* Kills coins-fresh-down. */
    CHECK(gzp_coins_get(&k, op, h1, TIP + 2, t, &c) == 0); /* Kills coins-fresh-up-edge. */
    CHECK(gzp_coins_due(&k, t, due, 4) == 1);             /* read at another tip: asked again, Kills coins-stale-want. */
    CHECK(gzp_coins_answer(&k, due[0]->id, &a, TIP + 2, t) == 1);
    CHECK(gzp_coins_get(&k, op, h1, TIP, t, &c) == 0);     /* Kills coins-fresh-down-edge. */
}

static void test_desk_backoff(void)
{
    static gzp_coins_t k;
    gz_disc_coin_t c;
    gzp_coin_t *due[4];
    uint8_t op[36], h1[33];
    uint64_t t = 7000000;
    static const uint64_t waits[] = {30000, 60000, 120000, 240000};
    gzp_coins_init(&k);
    op_of(2, 1, op);
    hk(1, h1);
    (void)gzp_coins_get(&k, op, h1, TIP, t, &c);
    CHECK(gzp_coins_due(&k, t, due, 4) == 1);
    for (int i = 0; i < 4; i++) {
        CHECK(gzp_coins_answer(&k, due[0]->id, NULL, TIP, t) == 1);
        CHECK(!gzp_coins_dead(&k, op, t));                 /* Kills coins-tries. */
        CHECK(gzp_coins_due(&k, t + waits[i] - 1, due, 4) == 0); /* Kills coins-backoff, coins-backoff-double. */
        /* the host waits too from its second failure: 30 s, 60 s, 120 s: within the coin's own wait */
        t += waits[i];
        CHECK(gzp_coins_due(&k, t, due, 4) == 1);          /* Kills coins-backoff-edge. */
    }
    CHECK(gzp_coins_answer(&k, due[0]->id, NULL, TIP, t) == 1);
    CHECK(gzp_coins_dead(&k, op, t));                      /* Kills coins-dead. */
    CHECK(gzp_coins_get(&k, op, h1, TIP, t, &c) == 0 && gzp_coins_due(&k, t + 10000000, due, 4) == 0);
    CHECK(!gzp_coins_dead(&k, op, t + GZP_DISC_COIN_DEAD_MS)); /* Kills coins-dead-until. */
    (void)gzp_coins_get(&k, op, h1, TIP, t + GZP_DISC_COIN_DEAD_MS, &c);
    CHECK(gzp_coins_due(&k, t + GZP_DISC_COIN_DEAD_MS + 3600000, due, 4) == 1); /* Kills coins-dead-again. */
    /* a lookup never answered: failed after 120 s */
    gzp_coins_init(&k);
    t = 9000000;
    (void)gzp_coins_get(&k, op, h1, TIP, t, &c);
    CHECK(gzp_coins_due(&k, t, due, 4) == 1);
    gzp_coins_tick(&k, t + GZP_DISC_COIN_WAIT_MS - 1);
    CHECK(due[0]->state == GZP_COIN_ASKED);                /* Kills coins-wait-edge. */
    gzp_coins_tick(&k, t + GZP_DISC_COIN_WAIT_MS);
    CHECK(due[0]->state == GZP_COIN_WANT && due[0]->tries == 1); /* Kills coins-wait. */
    CHECK(gzp_coins_answer(&k, due[0]->id, NULL, TIP, t) == 0);  /* a late answer is ignored */
    /* the worker refused: again 5 s later, no failure counted */
    CHECK(gzp_coins_due(&k, t + GZP_DISC_COIN_WAIT_MS + 30000, due, 4) == 1);
    gzp_coins_refused(&k, due[0], t + 200000);
    CHECK(due[0]->state == GZP_COIN_WANT && due[0]->tries == 1); /* Kills coins-refused. */
    CHECK(gzp_coins_due(&k, t + 200000 + GZP_DISC_COIN_REFUSED_MS - 1, due, 4) == 0);
    CHECK(gzp_coins_due(&k, t + 200000 + GZP_DISC_COIN_REFUSED_MS, due, 4) == 1); /* Kills coins-refused-wait. */
}

static void test_desk_flight_and_hosts(void)
{
    static gzp_coins_t k;
    gz_disc_coin_t c;
    gzp_coin_t *due[8];
    uint8_t op[36], h[33];
    uint64_t t = 20000000;
    gzp_coins_init(&k);
    /* six hosts, one coin each: two per call, four in flight at most */
    for (int i = 1; i <= 6; i++) {
        op_of(10 + i, i, op);
        hk(i, h);
        (void)gzp_coins_get(&k, op, h, TIP, t, &c);
    }
    CHECK(gzp_coins_due(&k, t, due, 2) == 2);              /* Kills coins-due-max. */
    CHECK(gzp_coins_due(&k, t, due, 8) == 2);              /* Kills coins-flight. */
    /* one host, two coins: one in flight */
    gzp_coins_init(&k);
    hk(1, h);
    op_of(20, 1, op);
    (void)gzp_coins_get(&k, op, h, TIP, t, &c);
    op_of(21, 1, op);
    (void)gzp_coins_get(&k, op, h, TIP, t, &c);
    CHECK(gzp_coins_due(&k, t, due, 8) == 1);              /* Kills coins-host-flight. */
    /* a failing host goes after the others, and waits from its second failure */
    gzp_coins_init(&k);
    hk(1, h);
    for (int i = 0; i < 3; i++) {
        op_of(30 + i, 1, op);
        (void)gzp_coins_get(&k, op, h, TIP, t, &c);
    }
    CHECK(gzp_coins_due(&k, t, due, 1) == 1);
    CHECK(gzp_coins_answer(&k, due[0]->id, NULL, TIP, t) == 1);
    CHECK(gzp_coins_due(&k, t, due, 1) == 1);              /* one failure: no host wait yet, Kills coins-host-two. */
    CHECK(gzp_coins_answer(&k, due[0]->id, NULL, TIP, t) == 1);
    CHECK(gzp_coins_due(&k, t + GZP_DISC_HOST_BACKOFF_MS - 1, due, 1) == 0); /* Kills coins-host-wait. */
    {
        uint8_t h2[33], op2[36];
        hk(2, h2);
        op_of(40, 2, op2);
        (void)gzp_coins_get(&k, op2, h2, TIP, t, &c);
        CHECK(gzp_coins_due(&k, t + GZP_DISC_HOST_BACKOFF_MS, due, 1) == 1 && due[0]->outpoint[0] == 40); /* Kills coins-prefer. */
        CHECK(gzp_coins_due(&k, t + GZP_DISC_HOST_BACKOFF_MS, due, 1) == 1 && due[0]->outpoint[0] == 32);
        CHECK(gzp_coins_answer(&k, due[0]->id, &c, TIP, t) == 1);   /* known: the host's count goes */
        for (size_t i = 0; i < GZP_DISC_COIN_HOSTS; i++)
            if (k.h[i].used && !memcmp(k.h[i].key, h, 33)) CHECK(k.h[i].fails == 0 && k.h[i].next_ms == 0); /* Kills coins-host-reset. */
    }
    /* one host fills a quarter of the desk at most */
    gzp_coins_init(&k);
    hk(3, h);
    for (int i = 0; i < 9; i++) {
        op_of(50 + i, 3, op);
        (void)gzp_coins_get(&k, op, h, TIP, t, &c);
    }
    {
        size_t n = 0;
        for (size_t i = 0; i < GZP_DISC_COINS; i++)
            if (k.c[i].state != GZP_COIN_FREE) n++;
        CHECK(n == GZP_DISC_COINS / 4);                    /* Kills coins-host-quarter. */
    }
}

static void test_desk_parking(void)
{
    static gzp_coins_t k;
    gz_disc_coin_t c, a;
    gzp_coin_t *due[4];
    gzp_parked_t *p;
    uint8_t op[36], h[33], b[8] = {1, 2, 3};
    uint64_t t = 30000000;
    int drop = 9;
    gzp_coins_init(&k);
    hk(1, h);
    op_of(60, 1, op);
    CHECK(gzp_coins_park(&k, h, 1, op, b, 3, t) == -1);    /* no coin wanted: Kills coins-park-wanted. */
    (void)gzp_coins_get(&k, op, h, TIP, t, &c);
    CHECK(gzp_coins_park(&k, h, 1, op, b, 3, t) == 0);
    CHECK(gzp_coins_park(&k, h, 1, op, b, 3, t) == 0);     /* the same bytes: one place */
    for (int i = 1; i < 4; i++) {
        b[0] = (uint8_t)(10 + i);
        CHECK(gzp_coins_park(&k, h, 1, op, b, 3, t) == 0);
    }
    b[0] = 99;
    CHECK(gzp_coins_park(&k, h, 1, op, b, 3, t) == -1);    /* Kills coins-park-host. */
    CHECK(gzp_coins_ready(&k, TIP, t, &drop) == NULL);      /* coin not known yet */
    CHECK(gzp_coins_due(&k, t, due, 1) == 1);
    memset(&a, 0, sizeof a);
    CHECK(gzp_coins_answer(&k, due[0]->id, &a, TIP, t) == 1);
    CHECK(gzp_coins_busy(&k));                              /* the coin known, listings parked: Kills coins-busy-parked. */
    p = gzp_coins_ready(&k, TIP, t, &drop);
    CHECK(p != NULL && drop == 0 && p->carrier == 1);       /* Kills coins-ready-known. */
    CHECK(gzp_coins_ready(&k, TIP + 3, t, &drop) == NULL); /* known at another tip: Kills coins-ready-fresh. */
    p = gzp_coins_ready(&k, TIP, t + GZP_DISC_PARKED_MS, &drop);
    CHECK(p != NULL && drop == 1);                          /* parked too long: Kills coins-park-age. */
    gzp_coins_unpark(p);
    CHECK(!p->used);                                        /* Kills coins-unpark. */
    /* a coin given up: its parked listings dropped, none parked again */
    gzp_coins_init(&k);
    (void)gzp_coins_get(&k, op, h, TIP, t, &c);
    CHECK(gzp_coins_park(&k, h, 1, op, b, 3, t) == 0);
    for (int i = 0; i < (int)GZP_DISC_COIN_TRIES; i++) {
        static const uint64_t waits[] = {0, 30000, 60000, 120000, 240000};
        t += waits[i];   /* 450 s in all: within the parked listing's 900 s */
        CHECK(gzp_coins_due(&k, t, due, 1) == 1);
        (void)gzp_coins_answer(&k, due[0]->id, NULL, TIP, t);
    }
    p = gzp_coins_ready(&k, TIP, t, &drop);
    CHECK(p != NULL && drop == 1);                          /* Kills coins-ready-dead. */
    gzp_coins_unpark(p);
    CHECK(gzp_coins_park(&k, h, 1, op, b, 3, t) == -1);    /* Kills coins-park-dead. */
    CHECK(!gzp_coins_busy(&k));
}

int main(void)
{
    test_desk_answers_and_tips();
    test_desk_backoff();
    test_desk_flight_and_hosts();
    test_desk_parking();
    test_coin_never_on_the_message();
    test_coin_backoff_in_the_program();
    test_refused_and_no_chain();
    test_queried_host_expires();
    test_wall_clock_seconds();
    printf("%s: %d checks, %d failed\n", FAILS ? "FAIL" : "PASS", CHECKS, FAILS);
    return FAILS ? 1 : 0;
}

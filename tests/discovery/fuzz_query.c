/* Fuzz target: the records of the direct queries and both sides of them
 * (spec/discovery.md 6.1, 6.4, 6.5; section 21: decoders fuzzed). The first
 * byte picks what the rest is:
 *   0  lobby_index_request      3  listing_request
 *   1  an index record          4  a listing answer
 *   2  lobby_index              5  a host fed a stream of requests
 *   6+ an asker fed a stream of answers
 * Signatures are accepted by a stand-in provider (one beginning ff fails) so
 * the bytes reach every rule after the signature. Aborts on any broken
 * invariant: a decoder that reads outside its input or accepts what 6.1
 * forbids, a decoded record that does not build back, a host answer out of
 * its bounds or over H2's budgets, an asker over DQ2's. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "gazpacho/query.h"

#define REQUIRE(c) do { if (!(c)) abort(); } while (0)

static int any_point(void *ctx, const uint8_t pub[33]) { (void)ctx; return pub[0] == 2 || pub[0] == 3; }
static int any_sig(void *ctx, const uint8_t msg[32], const uint8_t pub[33], const uint8_t sig[64])
{
    (void)ctx; (void)msg; (void)pub;
    return sig[0] != 0xff;
}
static int coin(void *ctx, const uint8_t op[36], gz_disc_coin_t *out)
{
    (void)ctx;
    memset(out, 0, sizeof *out);
    out->script[0] = 0x51; out->script[1] = 0x20;
    memcpy(out->script + 2, op, 32);
    out->script_len = 34;
    out->value_sat = 100000;
    out->confirmations = 10;
    return 1;
}

static const gz_tree_crypto_t CRYPTO = {NULL, any_point, any_sig, NULL};
static const gz_disc_chain_t CHAINV = {NULL, coin};
static gz_disc_host_t HS;
static gz_disc_asker_t AS;
static gz_disc_reader_t RD;
static uint8_t OUT[GZ_DISC_ANSWER_MAX + 64];

static const uint8_t HOST_KEY[33] = {
    0x02, 0xb8, 0xdd, 0x73, 0x9a, 0x5d, 0x2b, 0x07, 0x09, 0xfe, 0xc5, 0xce, 0xa4, 0xe8, 0x4e, 0xb7, 0x81,
    0x1b, 0x90, 0x4c, 0xcf, 0x87, 0x1c, 0x77, 0xa1, 0xa7, 0x8b, 0x1e, 0x34, 0x73, 0x34, 0x91, 0x56};

static void check_index(const uint8_t *d, size_t n)
{
    gz_disc_index_t ix;
    size_t i;
    if (gz_disc_index_parse(d, n, &ix) != GZ_DISC_OK) return;
    REQUIRE(n <= GZ_DISC_INDEX_MAX && ix.n_entries <= GZ_DISC_ENTRIES_MAX);
    for (i = 1; i < ix.n_entries; i++)
        REQUIRE(memcmp(ix.entries[i - 1].outer_digest, ix.entries[i].outer_digest, 32) < 0);
}

static void check_answer(const uint8_t *d, size_t n)
{
    gz_disc_answer_t a;
    if (gz_disc_answer_parse(d, n, &a) != GZ_DISC_OK) return;
    REQUIRE(n <= GZ_DISC_ANSWER_MAX);
    if (a.kind == GZ_DISC_ANS_LISTING || a.kind == GZ_DISC_ANS_WITHDRAWN) {
        REQUIRE(a.rec >= d && a.rec + a.rec_len <= d + n && a.rec_len >= 1);
        REQUIRE(a.kind != GZ_DISC_ANS_WITHDRAWN || a.rec_len <= GZ_DISC_WITHDRAWAL_MAX);
    } else REQUIRE(a.kind == GZ_DISC_ANS_UNKNOWN || a.kind == GZ_DISC_ANS_TOO_LARGE);
}

static gz_disc_ctx_t ctx(void)
{
    gz_disc_ctx_t c;
    memset(&c, 0, sizeof c);
    memcpy(c.chain, gz_terms_signet(), 32);
    c.policy.slice1 = 1;
    c.crypto = &CRYPTO;
    c.chain_view = &CHAINV;
    return c;
}

/* A host with whatever listings the input brings, fed requests from sources
 * the input picks; every answer is within its bounds and the per-second
 * total holds. */
static void run_host(const uint8_t *d, size_t n)
{
    gz_disc_ctx_t c = ctx();
    uint64_t t = 0, second = UINT64_MAX;
    uint32_t tip = 290000, in_second = 0;
    size_t at = 0;
    REQUIRE(gz_disc_host_init(&HS, &c, HOST_KEY) == GZ_DISC_OK);
    while (at + 4 <= n) {
        uint8_t op = d[at], who = d[at + 1];
        size_t len = (size_t)d[at + 2] << 8 | d[at + 3];
        gz_disc_source_t s;
        at += 4;
        if (len > n - at) len = n - at;
        memset(&s, 0, sizeof s);
        s.conn[0] = 2; s.conn[1] = who; s.group[0] = (uint8_t)(who >> 3);
        s.tor = (uint8_t)(who >> 7); s.resource = (uint8_t)((who >> 6) & s.tor);
        switch (op & 7u) {
        case 0: (void)gz_disc_host_list(&HS, d + at, len); break;
        case 1: (void)gz_disc_host_withdraw(&HS, d + at, len, tip); break;
        case 2: {
            uint8_t b[GZ_DISC_INDEX_MAX], dg[32], sig[64];
            size_t bl, il;
            memset(sig, 0, sizeof sig);
            if (gz_disc_host_index_prepare(&HS, tip, 1790000000ull, b, sizeof b, &bl, dg) == GZ_DISC_OK)
                REQUIRE(gz_disc_host_index_seal(&HS, b, sizeof b, bl, sig, &il) == GZ_DISC_OK && il <= GZ_DISC_INDEX_MAX);
            break;
        }
        case 3: if (len >= 32) gz_disc_host_unlist(&HS, d + at); break;
        case 4: gz_disc_host_gone(&HS, s.conn); break;
        default:
            (void)gz_disc_host_receive(&HS, &s, (op & 8u) ? GZ_DISC_KIND_LISTING_REQ : GZ_DISC_KIND_INDEX_REQ,
                                       d + at, len, t);
        }
        REQUIRE(HS.n_lobbies <= GZ_DISC_HOST_LOBBIES && HS.n_wd <= GZ_DISC_HOST_WD && HS.index_len <= GZ_DISC_INDEX_MAX);
        t += (uint64_t)(op >> 4) * 700u;
        tip += (op >> 6) & 1u;
        for (;;) {
            uint8_t conn[33];
            uint16_t kind;
            size_t on;
            if (gz_disc_host_next(&HS, t, tip, 1790000000ull, conn, &kind, OUT, sizeof OUT, &on) != GZ_DISC_OK) break;
            if (t / 1000u != second) { second = t / 1000u; in_second = 0; }
            REQUIRE(++in_second <= GZ_DISC_PER_SECOND);
            REQUIRE(kind == GZ_DISC_KIND_INDEX || kind == GZ_DISC_KIND_LISTING);
            if (kind == GZ_DISC_KIND_INDEX) {
                const uint8_t *ix;
                size_t il;
                REQUIRE(gz_disc_index_msg_parse(OUT, on, &ix, &il) == GZ_DISC_OK);
                check_index(ix, il);
            } else {
                gz_disc_answer_t a;
                REQUIRE(gz_disc_answer_parse(OUT, on, &a) == GZ_DISC_OK && a.kind != GZ_DISC_ANS_TOO_LARGE);
            }
        }
        at += len;
    }
}

/* An asker that asks the host and is answered with the input's bytes; the
 * reader never holds a listing of another host. */
static void run_asker(const uint8_t *d, size_t n)
{
    gz_disc_ctx_t c = ctx();
    uint64_t t = 0;
    size_t at = 0, i;
    REQUIRE(gz_disc_asker_init(&AS, &c) == GZ_DISC_OK);
    REQUIRE(gz_disc_reader_init(&RD, &c) == GZ_DISC_OK);
    while (at + 3 <= n) {
        uint8_t op = d[at];
        size_t len = (size_t)d[at + 1] << 8 | d[at + 2], rl;
        uint8_t req[GZ_DISC_LISTING_REQ_MAX];
        at += 3;
        if (len > n - at) len = n - at;
        t += (uint64_t)(op >> 3) * 1000u;
        switch (op & 7u) {
        case 0: (void)gz_disc_ask_index(&AS, HOST_KEY, 0, t, req, sizeof req, &rl); break;
        case 1: if (len >= 32) (void)gz_disc_ask_listing(&AS, HOST_KEY, d + at, t, req, sizeof req, &rl); break;
        case 2: {
            gz_disc_entry_hint_t h[GZ_DISC_ENTRIES_MAX];
            size_t nh = 0;
            if (gz_disc_on_index(&AS, HOST_KEY, d + at, len, 290000, t, h, &nh) == GZ_DISC_OK) REQUIRE(nh <= 4);
            break;
        }
        case 3: gz_disc_asker_tick(&AS, t); break;
        default: {
            gz_disc_ans_kind_t k;
            (void)gz_disc_on_listing(&AS, &RD, HOST_KEY, d + at, len, 290000, 1790000000ull, t, &k);
        }
        }
        at += len;
    }
    for (i = 0; i < RD.n_listings; i++) REQUIRE(memcmp(RD.listings[i].host_key, HOST_KEY, 33) == 0);
    for (i = 0; i < RD.n_tombs; i++) REQUIRE(memcmp(RD.tombs[i].host_key, HOST_KEY, 33) == 0);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    const uint8_t *d;
    size_t n;
    if (size < 1) return 0;
    d = data + 1;
    n = size - 1;
    switch (data[0]) {
    case 0: {
        gz_disc_index_req_t q, r;
        size_t bl;
        if (gz_disc_index_req_parse(d, n, &q) == GZ_DISC_OK) {
            REQUIRE(n <= GZ_DISC_INDEX_REQ_MAX && (q.profiles & 0xf8) == 0);
            REQUIRE(gz_disc_index_req_build(&q, OUT, sizeof OUT, &bl) == GZ_DISC_OK);
            REQUIRE(gz_disc_index_req_parse(OUT, bl, &r) == GZ_DISC_OK && memcmp(&q, &r, sizeof q) == 0);
        }
        break;
    }
    case 1: check_index(d, n); break;
    case 2: {
        const uint8_t *ix;
        size_t il;
        if (gz_disc_index_msg_parse(d, n, &ix, &il) == GZ_DISC_OK) {
            REQUIRE(ix >= d && ix + il <= d + n && il >= 1 && il <= GZ_DISC_INDEX_MAX);
            check_index(ix, il);
        }
        break;
    }
    case 3: {
        gz_disc_listing_req_t q, r;
        size_t bl;
        if (gz_disc_listing_req_parse(d, n, &q) == GZ_DISC_OK) {
            REQUIRE(n <= GZ_DISC_LISTING_REQ_MAX);
            REQUIRE(gz_disc_listing_req_build(&q, OUT, sizeof OUT, &bl) == GZ_DISC_OK);
            REQUIRE(gz_disc_listing_req_parse(OUT, bl, &r) == GZ_DISC_OK && memcmp(&q, &r, sizeof q) == 0);
        }
        break;
    }
    case 4: check_answer(d, n); break;
    case 5: run_host(d, n); break;
    default: run_asker(d, n);
    }
    return 0;
}

/* Seeds: the D5 records, a host stream (list D4, index, ask), an asker
 * stream (ask, answered with D4). */
static const char *SEED_IREQ = "0220f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e973988108000000";
static const char *SEED_INDEX =
    "0220f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e97398810800"
    "0000042102b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e"
    "3473349156060400046cd0083175e970b6d95c7de97bf35f67033e2c9f55de1e"
    "a54beecb8431419659f0a424f2000000006af501800200000000000186a0f040"
    "46d41d6a629e2a116e39aca95c56c399a743baed5ef2b5b94f468b610acf3daf"
    "e70ba57689efa21ced4ec72d2008a2feb01eeb085bb2c5c9d93dc930c6c34ae8";
static const char *SEED_LREQ =
    "0220f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e97398810800"
    "0000042075e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659"
    "f0a424f2";
static const char *SEED_D4 =
    "022102b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e347334915604e1"
    "0220f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e97398810800"
    "0000042102b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e"
    "34733491560610c31b4b333d598e176bb883203548a5e60801020a0200080c02"
    "00030e08000000006af501801001001204000075301404000927c016040000ea"
    "6018090004000300100104031a04000000901c04000000241e08000000000001"
    "86a02004000000642201004010000000000000000000000000000007d0421000"
    "0000000000000000000000000003e84410000000000000006400000000000009"
    "c4060400046cd0080400046d600a6e"
    "0424151f73e48f9bc78a94686e9aeb373dcba70e326588a4262b993cb40de4c7"
    "11c1000000000604000470c00840dc45f44c60d5a3e849471f1f02d487ac13d1"
    "1351876ee006a9c17741f0dd4442b69da472d6c32638fa51ab16679102e72788"
    "4f0d961f21a8669695d95e5a555f"
    "f04011f57a568a04f5ad16628447aff60954aedc6be72c005fb57a44612609cf"
    "b248ef5cd0ee86a5962c49c84707af3d86b85b6f31f4255b40c20229d7074a78ba9d";

static size_t unhex(const char *h, uint8_t *out)
{
    size_t n = strlen(h) / 2, i;
    for (i = 0; i < n; i++) {
        int hi = h[2 * i] <= '9' ? h[2 * i] - '0' : h[2 * i] - 'a' + 10;
        int lo = h[2 * i + 1] <= '9' ? h[2 * i + 1] - '0' : h[2 * i + 1] - 'a' + 10;
        out[i] = (uint8_t)(hi << 4 | lo);
    }
    return n;
}

static size_t step(uint8_t *b, size_t k, uint8_t op, uint8_t who, const uint8_t *v, size_t n, int host)
{
    b[k++] = op;
    if (host) b[k++] = who;
    b[k++] = (uint8_t)(n >> 8); b[k++] = (uint8_t)n;
    memcpy(b + k, v, n);
    return k + n;
}

void disc_fuzz_seeds(void (*add)(const uint8_t *b, size_t n));
void disc_fuzz_seeds(void (*add)(const uint8_t *b, size_t n))
{
    static uint8_t q[64], ix[256], lq[128], l[600], b[4000];
    size_t qn = unhex(SEED_IREQ, q), xn = unhex(SEED_INDEX, ix), lqn = unhex(SEED_LREQ, lq), ln = unhex(SEED_D4, l), k;
    b[0] = 0; memcpy(b + 1, q, qn); add(b, qn + 1);
    b[0] = 1; memcpy(b + 1, ix, xn); add(b, xn + 1);
    b[0] = 2; b[1] = 2; b[2] = (uint8_t)xn; memcpy(b + 3, ix, xn); add(b, xn + 3);   /* xn < 0xfd */
    b[0] = 3; memcpy(b + 1, lq, lqn); add(b, lqn + 1);
    b[0] = 4; b[1] = 2; b[2] = 0xfd; b[3] = (uint8_t)(ln >> 8); b[4] = (uint8_t)ln; memcpy(b + 5, l, ln); add(b, ln + 5);
    /* host: list D4, sign an index, two askers ask for it and for D4, one over Tor */
    b[0] = 5; k = 1;
    k = step(b, k, 0, 0, l, ln, 1);
    k = step(b, k, 2, 0, l, 0, 1);
    k = step(b, k, 5, 1, q, qn, 1);
    k = step(b, k, 13, 0x81, lq, lqn, 1);
    k = step(b, k, 0x15, 1, q, qn, 1);
    add(b, k);
    /* asker: ask the index, ask D4, answered with D4 */
    b[0] = 6; k = 1;
    k = step(b, k, 0, 0, l, 0, 0);
    k = step(b, k, 1, 0, lq + 36, 32, 0);
    b[k++] = 4; b[k++] = (uint8_t)((ln + 4) >> 8); b[k++] = (uint8_t)(ln + 4);
    b[k++] = 2; b[k++] = 0xfd; b[k++] = (uint8_t)(ln >> 8); b[k++] = (uint8_t)ln;
    memcpy(b + k, l, ln); k += ln;
    add(b, k);
}

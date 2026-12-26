/* Fuzz target: the discovery records and the reader (spec/discovery.md 5, 9;
 * section 21: decoders fuzzed). The first byte picks what the rest is:
 *   0  one listing, checked and given to a reader (each carrier)
 *   1  one withdrawal, checked and given to a reader
 *   2  one anchor value
 *   3  content told apart (17, N12)
 *   4+ a sequence: [u16 length || record] repeated, each a listing or a
 *      withdrawal by its content, at tips taken from the input, then the
 *      shown list
 * Signatures are accepted by a stand-in provider so the bytes reach every
 * rule after L3; the chain view answers every coin from the input. Aborts on
 * any broken invariant: a decoder that reads outside its input or accepts
 * what L1 forbids, a reader over its bounds, a shown list with a withdrawn,
 * dead or over-cap listing, or out of order. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "gazpacho/listing.h"

#define REQUIRE(c) do { if (!(c)) abort(); } while (0)

static int any_point(void *ctx, const uint8_t pub[33]) { (void)ctx; return pub[0] == 2 || pub[0] == 3; }
static int any_sig(void *ctx, const uint8_t msg[32], const uint8_t pub[33], const uint8_t sig[64])
{
    (void)ctx; (void)msg; (void)pub;
    return sig[0] != 0xff;   /* a signature beginning ff "fails" */
}

static uint8_t COIN_BYTE;
static int coin(void *ctx, const uint8_t op[36], gz_disc_coin_t *out)
{
    (void)ctx;
    if (op[35] == 0xff) return 0;
    memset(out, 0, sizeof *out);
    out->script[0] = 0x51; out->script[1] = 0x20;
    memcpy(out->script + 2, op, 32);
    out->script_len = 34;
    out->value_sat = (uint64_t)(op[0] ^ COIN_BYTE) * 1000u;
    out->confirmations = (uint32_t)(op[1] ^ COIN_BYTE) % 12u;
    out->spent = (op[2] ^ COIN_BYTE) == 0;
    return 1;
}

static const gz_tree_crypto_t CRYPTO = {NULL, any_point, any_sig, NULL};
static const gz_disc_chain_t CHAINV = {NULL, coin};
static gz_disc_reader_t RD;

static void check_listing_parse(const uint8_t *d, size_t n)
{
    gz_disc_listing_t l;
    if (gz_disc_listing_parse(d, n, &l) != GZ_DISC_OK) return;
    REQUIRE(n <= GZ_DISC_LISTING_MAX);
    REQUIRE(l.outer >= d && l.outer + l.outer_len <= d + n && l.outer_len >= 1 && l.outer_len <= GZ_TERMS_OUTER_MAX);
    REQUIRE(l.anchor.kind != GZ_DISC_ANCHOR_CHANNEL ||
            (l.anchor.channel >= d && l.anchor.channel + l.anchor.channel_len <= d + n));
}

static void check_shown(uint32_t tip, uint64_t now)
{
    gz_disc_entry_t out[GZ_DISC_READER_LISTINGS];
    size_t total = 0, n = gz_disc_reader_shown(&RD, tip, now, out, GZ_DISC_READER_LISTINGS, &total), i, j;
    REQUIRE(n == total && n <= RD.n_listings);
    REQUIRE(RD.n_listings <= GZ_DISC_READER_LISTINGS && RD.n_tombs <= GZ_DISC_READER_WITHDRAWALS);
    for (i = 0; i < n; i++) {
        size_t same = 0;
        REQUIRE(tip < out[i].expiry_height && now < out[i].deadline);
        for (j = 0; j < RD.n_tombs; j++)
            REQUIRE(!(memcmp(RD.tombs[j].host_key, out[i].host_key, 33) == 0 &&
                      memcmp(RD.tombs[j].listing_id, out[i].listing_id, 32) == 0));
        for (j = 0; j < n; j++) if (memcmp(out[j].host_key, out[i].host_key, 33) == 0) same++;
        REQUIRE(same <= GZ_DISC_HOST_CAP);
        if (i) REQUIRE(memcmp(out[i - 1].host_key, out[i].host_key, 33) <= 0);
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    gz_disc_ctx_t c;
    gz_disc_checked_t ck;
    gz_disc_withdrawal_t w;
    gz_disc_anchor_t a;
    uint32_t tip = 290000;
    uint64_t now = 1790000000ull;
    const uint8_t *d;
    size_t n;
    if (size < 2) return 0;
    memset(&c, 0, sizeof c);
    memcpy(c.chain, gz_terms_signet(), 32);
    c.policy.slice1 = 1;
    c.crypto = &CRYPTO;
    c.chain_view = &CHAINV;
    COIN_BYTE = data[1];
    d = data + 2;
    n = size - 2;
    if (gz_disc_reader_init(&RD, &c) != GZ_DISC_OK) abort();
    switch (data[0]) {
    case 0: {
        gz_disc_carrier_t car[3] = {GZ_DISC_DIRECT, GZ_DISC_NOSTR, GZ_DISC_STORE};
        int k;
        check_listing_parse(d, n);
        for (k = 0; k < 3; k++) {
            gz_disc_err_t e = gz_disc_listing_check(d, n, &c, car[k], tip, now, &ck);
            if (e == GZ_DISC_OK) REQUIRE(ck.l.start_height <= tip + 6 && tip < ck.l.expiry_height && ck.profile != 4);
            (void)gz_disc_reader_add_listing(&RD, d, n, car[k], tip, now);
        }
        check_shown(tip, now);
        check_shown(tip + 7, now);
        break;
    }
    case 1:
        if (gz_disc_withdrawal_check(d, n, &c, tip, &w) == GZ_DISC_OK) REQUIRE(w.withdrawn_height <= tip + 6);
        (void)gz_disc_reader_add_withdrawal(&RD, d, n, tip);
        REQUIRE(RD.n_tombs <= 1);
        break;
    case 2:
        if (gz_disc_anchor_parse(d, n, &a) == GZ_DISC_OK) REQUIRE(a.kind == GZ_DISC_ANCHOR_COIN || a.kind == GZ_DISC_ANCHOR_CHANNEL);
        break;
    case 3: {
        gz_disc_rec_t r = gz_disc_classify(d, n);
        if (r == GZ_DISC_REC_WITHDRAWAL) REQUIRE(gz_disc_withdrawal_parse(d, n, &w) == GZ_DISC_OK);
        if (r == GZ_DISC_REC_LISTING) check_listing_parse(d, n);
        break;
    }
    default: {
        size_t at = 0;
        while (at + 3 <= n) {
            size_t len = (size_t)d[at] << 8 | d[at + 1];
            uint8_t step = d[at + 2];
            at += 3;
            if (len > n - at) len = n - at;
            tip += step % 16u;
            if (step & 0x80) now += 3600;
            if (gz_disc_classify(d + at, len) == GZ_DISC_REC_WITHDRAWAL)
                (void)gz_disc_reader_add_withdrawal(&RD, d + at, len, tip);
            else
                (void)gz_disc_reader_add_listing(&RD, d + at, len, (gz_disc_carrier_t)(1u << (step % 3u)), tip, now);
            if (step & 0x40) check_shown(tip, now);
            at += len;
        }
        check_shown(tip, now);
        check_shown(tip + 1014, now);
    }
    }
    return 0;
}

/* Seeds for the plain driver (and, written out, the libFuzzer corpus):
 * vector D4's listing and D4w's withdrawal, in each mode. */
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
static const char *SEED_D4W =
    "022102b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e3473"
    "349156042075e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb84314196"
    "59f0a424f2060400046cdaf0405d1c793658586b9d9cf4e046fa7ebcf16652ff"
    "ead9b4b1f6686ccdf26c067f663c6988f3cc01e2c036a633791760ebcb794379"
    "1d345d6edcb4d620203a9f147e";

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

void disc_fuzz_seeds(void (*add)(const uint8_t *b, size_t n));
void disc_fuzz_seeds(void (*add)(const uint8_t *b, size_t n))
{
    static uint8_t l[600], w[200], b[4000];
    size_t ln = unhex(SEED_D4, l), wn = unhex(SEED_D4W, w), k;
    b[0] = 0; b[1] = 0x5a; memcpy(b + 2, l, ln); add(b, ln + 2);
    b[0] = 1; memcpy(b + 2, w, wn); add(b, wn + 2);
    b[0] = 2; memcpy(b + 2, l + 51 + 225, 110); add(b, 112);
    b[0] = 3; memcpy(b + 2, l, ln); add(b, ln + 2);
    /* a sequence: the listing, the withdrawal, the listing again */
    b[0] = 4; k = 2;
    b[k++] = (uint8_t)(ln >> 8); b[k++] = (uint8_t)ln; b[k++] = 0x40; memcpy(b + k, l, ln); k += ln;
    b[k++] = (uint8_t)(wn >> 8); b[k++] = (uint8_t)wn; b[k++] = 0x4a; memcpy(b + k, w, wn); k += wn;
    add(b, k);
    /* a busier sequence: five lobbies of one host (salt byte 108 changed),
     * a second version of the first (expiry byte 273 lower), a withdrawal */
    b[0] = 5; k = 2;
    {
        int i;
        for (i = 0; i < 6; i++) {
            b[k++] = (uint8_t)(ln >> 8); b[k++] = (uint8_t)ln; b[k++] = (uint8_t)(i == 5 ? 0x41 : 0x01);
            memcpy(b + k, l, ln);
            if (i < 5) b[k + 108] = (uint8_t)(b[k + 108] + i);
            else b[k + 273] = 0x50;
            k += ln;
        }
    }
    b[k++] = (uint8_t)(wn >> 8); b[k++] = (uint8_t)wn; b[k++] = 0x40; memcpy(b + k, w, wn); k += wn;
    add(b, k);
}

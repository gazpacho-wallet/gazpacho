/* The tower library's blob crypto, transaction parser, plaintext and record
 * checks (TB-L1, TB-L2, TB-L3; spec/watchtower.md 2.1, 2.2, 2.4, 2.4.1, 4.2,
 * 11 E8). Reference values were computed independently with Python's hashlib
 * and the `cryptography` package's ChaCha20Poly1305 (provisional vectors until
 * TB-S5 freezes W1 to W3). */
#include "tw_test.h"

#include <sodium.h>

static void test_state_crypto(void)
{
    uint8_t T[32], loc[16], key[32], ct[14 + 16], pt[14], other[32];
    size_t i;
    for (i = 0; i < 32; i++) T[i] = (uint8_t)i;
    gz_tw_state_locator(T, loc);
    CHECK(tw_hexeq(loc, 16, "000102030405060708090a0b0c0d0e0f"));   /* internal order, first half */
    gz_tw_state_key(T, key);
    CHECK(tw_hexeq(key, 32, "630dcd2966c4336691125448bbb25b4ff412a49c732db2c8abc1b8581bd710dd"));
    gz_tw_state_seal(T, (const uint8_t *)"gazpacho tower", 14, ct);
    CHECK(tw_hexeq(ct, sizeof ct, "2536677b3652de74817d66fa34dd9743bfa0d1082a841dc63615661a2dd8"));
    CHECK(gz_tw_state_open(T, ct, sizeof ct, pt) == 0);
    CHECK(memcmp(pt, "gazpacho tower", 14) == 0);
    /* a blob opened under another txid's key fails authentication */
    memcpy(other, T, 32);
    other[31] ^= 1;
    CHECK(gz_tw_state_open(other, ct, sizeof ct, pt) == -1);
    ct[3] ^= 1;
    CHECK(gz_tw_state_open(T, ct, sizeof ct, pt) == -1);
}

static void test_backup_crypto(void)
{
    uint8_t root[32], tk1[33], tk2[33], ref[8] = {0, 0, 0, 1, 0, 0, 0, 2}, loc[16], key[32], key2[32];
    memset(root, 0x11, 32);
    tk1[0] = 2;
    memset(tk1 + 1, 0x22, 32);
    tk2[0] = 3;
    memset(tk2 + 1, 0x44, 32);
    gz_tw_backup_locator(root, tk1, ref, 5, loc);
    CHECK(tw_hexeq(loc, 16, "29269d7b06144d7dd9dd959571048484"));
    gz_tw_backup_key(root, tk1, ref, 5, key);
    CHECK(tw_hexeq(key, 32, "79e0470ef234bca07cc79b13847ca1db9b6ff926c0ae3cb2588b4dcafa5c5776"));
    gz_tw_backup_locator(root, tk2, ref, 5, loc);
    CHECK(tw_hexeq(loc, 16, "35651334cafc2944221ea65986bf9b30"));
    gz_tw_backup_key(root, tk2, ref, 5, key2);
    CHECK(tw_hexeq(key2, 32, "bc4fc3c29b7fa181de3da600d8855f63659f7f9a6b1a456d59f0dcfccd122998"));
    /* two towers' keys for the same channel and counter differ (mutant 3) */
    CHECK(memcmp(key, key2, 32) != 0);
}

static void test_factory_crypto(void)
{
    uint8_t root[32], tk1[33], tk2[33], loc[16], key[32], n1[24], n2[24], b1[24 + 7 + 16], b2[24 + 7 + 16], pt[7];
    memset(root, 0x11, 32);
    tk1[0] = 2;
    memset(tk1 + 1, 0x22, 32);
    tk2[0] = 3;
    memset(tk2 + 1, 0x44, 32);
    gz_tw_fb_locator(root, tk1, 0, loc);
    CHECK(tw_hexeq(loc, 16, "f15eda10721c6ada716c89ae789f1619"));
    gz_tw_fb_key(root, tk1, 0, key);
    CHECK(tw_hexeq(key, 32, "326b09fcab4c1524f0f0caaa138a3c9d508c859aabd1b14dd9200107334f7e65"));
    gz_tw_fb_locator(root, tk1, 1, loc);
    CHECK(tw_hexeq(loc, 16, "01a0454fc606627ec8bf12b7a3d74aee"));
    gz_tw_fb_key(root, tk1, 1, key);
    CHECK(tw_hexeq(key, 32, "bd757223fac99e28fbff710aa01ba84f123675cf80220ccfeba7d470a4a6990e"));
    gz_tw_fb_locator(root, tk2, 0, loc);
    CHECK(tw_hexeq(loc, 16, "01fdd52e7b50f0e229a63c0974b1bb1f"));
    gz_tw_fb_locator(root, tk2, 1, loc);
    CHECK(tw_hexeq(loc, 16, "a0443d882d265ae24d7543270c28acff"));
    gz_tw_fb_key(root, tk2, 1, key);
    CHECK(tw_hexeq(key, 32, "747a63391b42667af6e2941b8f3a5c7aab2dff145113bdf20a88e3497f40d677"));
    /* two factory blobs under the same j (a stale restore) carry different
     * nonces, and both decrypt */
    gz_tw_fb_key(root, tk1, 0, key);
    randombytes_buf(n1, sizeof n1);
    randombytes_buf(n2, sizeof n2);
    gz_tw_fb_seal(key, n1, (const uint8_t *)"factory", 7, b1);
    gz_tw_fb_seal(key, n2, (const uint8_t *)"tombstn", 7, b2);
    CHECK(memcmp(b1, b2, 24) != 0);
    CHECK(gz_tw_fb_open(key, b1, sizeof b1, pt) == 0 && memcmp(pt, "factory", 7) == 0);
    CHECK(gz_tw_fb_open(key, b2, sizeof b2, pt) == 0 && memcmp(pt, "tombstn", 7) == 0);
    b1[30] ^= 1;
    CHECK(gz_tw_fb_open(key, b1, sizeof b1, pt) == -1);
    gz_tw_fb_key(root, tk2, 0, key);
    CHECK(gz_tw_fb_open(key, b2, sizeof b2, pt) == -1);   /* another tower's key */
}

static void test_tx(void)
{
    uint8_t raw[512], txid[32], h[32], legacy[512];
    tw_in in;
    uint64_t v[2] = {50000, 1234};
    size_t n, ln = 0;
    gz_tw_tx t;
    memset(in.txid, 0x5a, 32);
    in.vout = 7;
    in.seq = 0xfffffffd;
    n = tw_tx(2, &in, 1, v, 2, 1, raw);
    CHECK(gz_tw_tx_parse(raw, n, &t) == 0);
    CHECK_EQ(t.n_in, 1);
    CHECK_EQ(t.n_out, 2);
    CHECK_EQ(t.out[0].value, 50000);
    CHECK_EQ(t.out[1].value, 1234);
    CHECK_EQ(t.in[0].prev_vout, 7);
    /* the txid hashes the serialization without marker, flag and witness */
    memcpy(legacy, raw, 4);
    ln = 4;
    memcpy(legacy + ln, raw + 6, n - 6 - 4 - 3);
    ln += n - 6 - 4 - 3;
    memcpy(legacy + ln, raw + n - 4, 4);
    ln += 4;
    gz_tw_sha256(legacy, ln, h);
    gz_tw_sha256(h, 32, txid);
    CHECK(memcmp(txid, t.txid, 32) == 0);
    /* weight: base * 4 + witness (marker, flag and one 1-byte item) */
    CHECK_EQ(t.weight, (uint64_t)ln * 4 + 2 + 3);
    gz_tw_tx_free(&t);
    CHECK(gz_tw_tx_parse(raw, n - 1, &t) == -1);   /* truncated */
    raw[n] = 0;
    CHECK(gz_tw_tx_parse(raw, n + 1, &t) == -1);   /* trailing byte */
    CHECK_EQ(gz_tw_seq_blocks(10, 2), 10);
    CHECK_EQ(gz_tw_seq_blocks(10, 1), 0);
    CHECK_EQ(gz_tw_seq_blocks(0x80000000u | 10, 2), 0);
    CHECK_EQ(gz_tw_seq_blocks(0x00400000u | 10, 2), -1);
}

/* A ladder of n rungs spending txid:vout of value `value`, fees rising. */
static uint8_t rungbuf[64][256];
static void make_ladder(gz_tw_ladder *l, uint8_t target, const uint8_t txid[32], uint32_t vout, uint64_t value,
                        unsigned n, uint32_t sbd, uint32_t rush, int slot)
{
    unsigned k;
    memset(l, 0, sizeof *l);
    l->target = target;
    memcpy(l->spent_txid, txid, 32);
    l->spent_vout = vout;
    l->n_rungs = (uint8_t)n;
    for (k = 0; k < n; k++) {
        uint32_t lock = gz_tw_lock(k, n, sbd, rush);
        uint64_t fee = 200 + 300ull * k;
        size_t len = tw_rung(txid, vout, k == 0 ? 0xfffffffd : lock, value - fee, rungbuf[slot + k]);
        l->rung[k] = rungbuf[slot + k];
        l->rung_len[k] = (uint32_t)len;
    }
}

/* Review rev2nd184 H1: a transaction from the chain parses within consensus
 * bounds only (any size, any number of outputs the bytes hold), so no valid
 * transaction stops the tower reading a block; a rung keeps the tower's
 * limits. */
static void test_tx_bounds(void)
{
    enum { OUTS = 5000 };
    uint8_t *raw = malloc(400000), *p;
    size_t n, off;
    unsigned i;
    gz_tw_tx t;
    gz_tw_ladder l;
    uint8_t spent[32];
    /* one input, 5,000 outputs */
    p = raw;
    memcpy(p, "\x02\x00\x00\x00\x01", 5);
    p += 5;
    memset(p, 7, 32);
    memcpy(spent, p, 32);
    p += 32;
    memcpy(p, "\x00\x00\x00\x00\x00\xfd\xff\xff\xff", 9);   /* vout 0, empty script, sequence */
    p += 9;
    *p++ = 0xfd;
    *p++ = (uint8_t)(OUTS & 0xff);
    *p++ = (uint8_t)(OUTS >> 8);
    for (i = 0; i < OUTS; i++) {
        memcpy(p, "\x4a\x01\x00\x00\x00\x00\x00\x00\x16\x00\x14", 11);   /* 330 sat, P2WPKH */
        memset(p + 11, 0xbb, 20);
        p += 31;
    }
    memset(p, 0, 4);
    p += 4;
    n = (size_t)(p - raw);
    CHECK(gz_tw_tx_parse(raw, n, &t) == 0);
    CHECK_EQ(t.n_out, OUTS);
    CHECK_EQ(t.out[OUTS - 1].value, 330);
    gz_tw_tx_free(&t);
    off = 0;
    CHECK(gz_tw_tx_parse_at(raw, n, &off, &t) == 0 && off == n);
    gz_tw_tx_free(&t);
    CHECK(gz_tw_tx_parse_rung(raw, n, &t) == -1);   /* the tower's limit: 4,096 outputs */
    /* as a rung, the ladder is refused for the parse, not for its shape */
    memset(&l, 0, sizeof l);
    memcpy(l.spent_txid, spent, 32);
    l.n_rungs = 1;
    l.rung[0] = raw;
    l.rung_len[0] = (uint32_t)n;
    CHECK(gz_tw_check_structure(&l, spent) == GZ_TW_CHECK_RUNG_PARSE);
    /* one input whose witness holds one 120,000-byte item, one output: over 100,000 bytes */
    p = raw;
    memcpy(p, "\x02\x00\x00\x00\x00\x01\x01", 7);
    p += 7;
    memset(p, 7, 32);
    p += 32;
    memcpy(p, "\x00\x00\x00\x00\x00\xfd\xff\xff\xff\x01", 10);
    p += 10;
    memcpy(p, "\x4a\x01\x00\x00\x00\x00\x00\x00\x16\x00\x14", 11);
    memset(p + 11, 0xbb, 20);
    p += 31;
    *p++ = 1;   /* one witness item */
    *p++ = 0xfe;
    *p++ = (uint8_t)(120000 & 0xff);
    *p++ = (uint8_t)((120000 >> 8) & 0xff);
    *p++ = (uint8_t)(120000 >> 16);
    *p++ = 0;
    memset(p, 0x5a, 120000);
    p += 120000;
    memset(p, 0, 4);
    p += 4;
    n = (size_t)(p - raw);
    CHECK(n > 100000);
    CHECK(gz_tw_tx_parse(raw, n, &t) == 0);
    CHECK_EQ(t.weight, (uint64_t)(n - 2 - 1 - 5 - 120000) * 4 + 2 + 1 + 5 + 120000);
    gz_tw_tx_free(&t);
    CHECK(gz_tw_tx_parse_rung(raw, n, &t) == -1);   /* the tower's limit: 100,000 bytes */
    /* a count the bytes cannot hold is refused at once, both ways */
    p = raw;
    memcpy(p, "\x02\x00\x00\x00\xfe\xff\xff\xff\x7f", 9);
    memset(p + 9, 0, 100);
    CHECK(gz_tw_tx_parse(raw, 109, &t) == -1);
    CHECK(gz_tw_tx_parse_rung(raw, 109, &t) == -1);
    free(raw);
}

static void test_locks(void)
{
    /* E5: lock_0 = 0 and R = 1 is rung 0 alone */
    CHECK_EQ(gz_tw_lock(0, 1, 121, 6), 0);
    CHECK_EQ(gz_tw_lock(0, 8, 121, 6), 0);
    /* L = 115: k * 115 / 7 */
    CHECK_EQ(gz_tw_lock(1, 8, 121, 6), 16);
    CHECK_EQ(gz_tw_lock(7, 8, 121, 6), 115);
    CHECK_EQ(gz_tw_lock(1, 2, 121, 6), 115);
    CHECK_EQ(gz_tw_lock(31, 32, 121, 6), 115);
    CHECK_EQ(gz_tw_lock(16, 32, 121, 6), 59);
}

static void test_blob_codec(void)
{
    uint8_t T[32], pt[4096];
    gz_tw_header h = {1, 121, 6};
    gz_tw_record_in recs[3];
    gz_tw_parsed *p = malloc(sizeof *p);
    unsigned k;
    memset(T, 0x31, 32);
    make_ladder(&recs[0].ladder, 0, T, 0, 100000, 1, 121, 6, 0);
    make_ladder(&recs[1].ladder, 1, T, 1, 20000, 2, 121, 6, 1);
    make_ladder(&recs[2].ladder, 2, T, 0, 19000, 3, 121, 6, 3);
    recs[0].kind = recs[1].kind = recs[2].kind = GZ_TW_KIND_LADDER;
    CHECK(gz_tw_blob_build(&h, recs, 3, 2048, pt) == 0);
    CHECK(gz_tw_blob_parse(pt, 2048, p) == GZ_TW_PARSE_OK);
    CHECK_EQ(p->n_ladders, 3);
    CHECK_EQ(p->header.send_by_delta, 121);
    CHECK_EQ(p->header.rush, 6);
    /* build then parse gives the ladders back byte for byte */
    for (k = 0; k < 3; k++) {
        unsigned r;
        CHECK(p->ladder_ok[k]);
        CHECK_EQ(p->ladder[k].target, recs[k].ladder.target);
        CHECK_EQ(p->ladder[k].n_rungs, recs[k].ladder.n_rungs);
        for (r = 0; r < p->ladder[k].n_rungs; r++)
            CHECK(p->ladder[k].rung_len[r] == recs[k].ladder.rung_len[r] &&
                  memcmp(p->ladder[k].rung[r], recs[k].ladder.rung[r], recs[k].ladder.rung_len[r]) == 0);
    }
    /* a plaintext one byte over state_blob_size is refused */
    {
        size_t exact = 5 + 7;
        for (k = 0; k < 3; k++) {
            unsigned r;
            exact += 5 + 38;
            for (r = 0; r < recs[k].ladder.n_rungs; r++) exact += 4 + recs[k].ladder.rung_len[r];
        }
        CHECK(gz_tw_blob_build(&h, recs, 3, exact, pt) == 0);       /* exactly full: no padding */
        CHECK(gz_tw_blob_parse(pt, exact, p) == GZ_TW_PARSE_OK && p->n_ladders == 3);
        CHECK(gz_tw_blob_build(&h, recs, 3, exact - 1, pt) == -1);  /* one byte over */
        CHECK(gz_tw_blob_build(&h, recs, 3, exact + 2, pt) == -1);  /* no room for a padding header */
    }
    /* a 1.0.0 builder refuses kind 3 */
    recs[2].kind = GZ_TW_KIND_OLD_STATE;
    CHECK(gz_tw_blob_build(&h, recs, 3, 2048, pt) == -1);
    recs[2].kind = GZ_TW_KIND_LADDER;
    /* the tower ignores kind 3 and unknown kinds, and keeps the rest */
    CHECK(gz_tw_blob_build(&h, recs, 2, 2048, pt) == 0);
    {
        size_t off = 5 + 7, r;
        for (r = 0; r < 2; r++) {
            uint32_t bl = (uint32_t)pt[off + 1] << 24 | (uint32_t)pt[off + 2] << 16 | (uint32_t)pt[off + 3] << 8 |
                          pt[off + 4];
            off += 5 + bl;
        }
        pt[off] = 3;   /* the padding record becomes a kind-3 record */
        CHECK(gz_tw_blob_parse(pt, 2048, p) == GZ_TW_PARSE_OK);
        CHECK_EQ(p->n_ladders, 2);
        CHECK_EQ(p->n_ignored, 1);
        pt[off] = 200;
        CHECK(gz_tw_blob_parse(pt, 2048, p) == GZ_TW_PARSE_OK && p->n_ignored == 1);
    }
    /* header missing, not first, or another version: nothing usable */
    CHECK(gz_tw_blob_build(&h, recs, 1, 2048, pt) == 0);
    pt[5] = 2;
    CHECK(gz_tw_blob_parse(pt, 2048, p) == GZ_TW_PARSE_NO_HEADER);
    pt[5] = 1;
    pt[0] = 2;
    CHECK(gz_tw_blob_parse(pt, 2048, p) == GZ_TW_PARSE_NO_HEADER);
    free(p);
}

/* E8: 49 ladders pass, 50 are refused whole; 24 target-2 pass, 25 refused. */
static void test_blob_bounds(void)
{
    static uint8_t pt[200000];
    gz_tw_header h = {1, 121, 6};
    static gz_tw_record_in recs[50];
    gz_tw_parsed *p = malloc(sizeof *p);
    uint8_t T[32], one[256];
    size_t i, rl;
    memset(T, 0x41, 32);
    rl = tw_rung(T, 0, 0xfffffffd, 1000, one);
    for (i = 0; i < 50; i++) {
        memset(&recs[i], 0, sizeof recs[i]);
        recs[i].kind = GZ_TW_KIND_LADDER;
        recs[i].ladder.target = i < 25 ? 2 : 1;
        memcpy(recs[i].ladder.spent_txid, T, 32);
        recs[i].ladder.n_rungs = 1;
        recs[i].ladder.rung[0] = one;
        recs[i].ladder.rung_len[0] = (uint32_t)rl;
    }
    /* 24 target-2 and 25 target-1: 49 ladders */
    CHECK(gz_tw_blob_build(&h, recs + 1, 49, 65536, pt) == 0);
    CHECK(gz_tw_blob_parse(pt, 65536, p) == GZ_TW_PARSE_OK && p->n_ladders == 49);
    /* 25 target-2 */
    CHECK(gz_tw_blob_build(&h, recs, 25, 65536, pt) == 0);
    CHECK(gz_tw_blob_parse(pt, 65536, p) == GZ_TW_PARSE_TOO_MANY);
    CHECK(gz_tw_blob_build(&h, recs + 1, 24, 65536, pt) == 0);
    CHECK(gz_tw_blob_parse(pt, 65536, p) == GZ_TW_PARSE_OK);
    /* 50 ladders */
    for (i = 0; i < 50; i++) recs[i].ladder.target = 1;
    CHECK(gz_tw_blob_build(&h, recs, 50, 65536, pt) == 0);
    CHECK(gz_tw_blob_parse(pt, 65536, p) == GZ_TW_PARSE_TOO_MANY);
    free(p);
}

static void test_checks(void)
{
    uint8_t T_raw[512], T_txid[32], other[32];
    uint64_t vals[2] = {100000, 20000};
    tw_in in;
    size_t tl;
    gz_tw_tx T;
    gz_tw_ladder l;
    uint8_t r0[256], r1[256], r2[256];
    memset(in.txid, 0x99, 32);
    in.vout = 0;
    in.seq = 0xffffffff;
    tl = tw_tx(3, &in, 1, vals, 2, 1, T_raw);
    CHECK(gz_tw_tx_parse(T_raw, tl, &T) == 0);
    memcpy(T_txid, T.txid, 32);

    make_ladder(&l, 0, T_txid, 0, 100000, 8, 121, 6, 10);
    CHECK(gz_tw_check_ladder(&l, &T, 1000) == GZ_TW_CHECK_OK);
    /* spent_txid is not T for a target-0 ladder */
    memset(other, 7, 32);
    make_ladder(&l, 0, other, 0, 100000, 1, 121, 6, 10);
    CHECK(gz_tw_check_ladder(&l, &T, 1000) == GZ_TW_CHECK_SPENT_TXID);
    /* the output does not exist in T */
    make_ladder(&l, 1, T_txid, 2, 100000, 1, 121, 6, 10);
    CHECK(gz_tw_check_ladder(&l, &T, 1000) == GZ_TW_CHECK_NO_OUTPUT);
    /* a rung spending another outpoint (mutant 11) */
    make_ladder(&l, 1, T_txid, 1, 20000, 2, 121, 6, 10);
    l.rung_len[1] = (uint32_t)tw_rung(T_txid, 0, 115, 19000, r1);
    l.rung[1] = r1;
    CHECK(gz_tw_check_ladder(&l, &T, 1000) == GZ_TW_CHECK_OUTPOINT);
    /* locks: equal is allowed, decreasing is not (mutant 12's boundary) */
    l.n_rungs = 3;
    l.rung_len[0] = (uint32_t)tw_rung(T_txid, 1, 0xfffffffd, 19800, r0);
    l.rung[0] = r0;
    l.rung_len[1] = (uint32_t)tw_rung(T_txid, 1, 50, 19400, r1);
    l.rung[1] = r1;
    l.rung_len[2] = (uint32_t)tw_rung(T_txid, 1, 50, 19000, r2);
    l.rung[2] = r2;
    CHECK(gz_tw_check_ladder(&l, &T, 1000) == GZ_TW_CHECK_OK);
    l.rung_len[2] = (uint32_t)tw_rung(T_txid, 1, 49, 19000, r2);
    CHECK(gz_tw_check_ladder(&l, &T, 1000) == GZ_TW_CHECK_LOCK);
    /* a relative lock on rung 0: lock_0 = 0 (2.2; review rev2nd184 nit) */
    l.n_rungs = 2;
    l.rung_len[0] = (uint32_t)tw_rung(T_txid, 1, 5, 19800, r0);
    l.rung_len[1] = (uint32_t)tw_rung(T_txid, 1, 50, 19400, r1);
    CHECK(gz_tw_check_ladder(&l, &T, 1000) == GZ_TW_CHECK_LOCK);
    l.rung_len[0] = (uint32_t)tw_rung(T_txid, 1, 0, 19800, r0);   /* sequence 0: a lock of 0 blocks */
    CHECK(gz_tw_check_ladder(&l, &T, 1000) == GZ_TW_CHECK_OK);
    /* a rung after rung 0 with no lock, or a time-based lock */
    l.rung_len[0] = (uint32_t)tw_rung(T_txid, 1, 0xfffffffd, 19800, r0);
    l.rung_len[1] = (uint32_t)tw_rung(T_txid, 1, 0xfffffffd, 19400, r1);
    CHECK(gz_tw_check_ladder(&l, &T, 1000) == GZ_TW_CHECK_LOCK);
    l.rung_len[1] = (uint32_t)tw_rung(T_txid, 1, 0x00400000u | 5, 19400, r1);
    CHECK(gz_tw_check_ladder(&l, &T, 1000) == GZ_TW_CHECK_LOCK);
    /* fees to the satoshi: rung 0 pays 200 sat (vsize v); rung 1 must pay at
     * least 200 + ceil(incr * v / 1000) and a higher rate */
    {
        gz_tw_tx t1;
        uint64_t v, step;
        l.rung_len[0] = (uint32_t)tw_rung(T_txid, 1, 0xfffffffd, 20000 - 200, r0);
        l.rung_len[1] = (uint32_t)tw_rung(T_txid, 1, 115, 20000 - 300, r1);
        CHECK(gz_tw_tx_parse(r1, l.rung_len[1], &t1) == 0);
        v = t1.vsize;
        gz_tw_tx_free(&t1);
        step = (1000 * v + 999) / 1000;   /* 1 sat/vB incremental relay fee */
        l.rung_len[1] = (uint32_t)tw_rung(T_txid, 1, 115, 20000 - 200 - step, r1);
        CHECK(gz_tw_check_ladder(&l, &T, 1000) == GZ_TW_CHECK_OK);
        l.rung_len[1] = (uint32_t)tw_rung(T_txid, 1, 115, 20000 - 200 - step + 1, r1);
        CHECK(gz_tw_check_ladder(&l, &T, 1000) == GZ_TW_CHECK_FEE);
        /* at 0.1 sat/vB (100 sat/kvB) one more sat is enough when it is a higher rate */
        l.rung_len[1] = (uint32_t)tw_rung(T_txid, 1, 115, 20000 - 200 - (100 * v + 999) / 1000, r1);
        CHECK(gz_tw_check_ladder(&l, &T, 100) == GZ_TW_CHECK_OK);
        /* the same fee is no rise */
        l.rung_len[1] = (uint32_t)tw_rung(T_txid, 1, 115, 20000 - 200, r1);
        CHECK(gz_tw_check_ladder(&l, &T, 0) == GZ_TW_CHECK_FEE);
        /* a rung paying out all of the spent value or more */
        l.n_rungs = 1;
        l.rung_len[0] = (uint32_t)tw_rung(T_txid, 1, 0xfffffffd, 20000, r0);
        CHECK(gz_tw_check_ladder(&l, &T, 0) == GZ_TW_CHECK_FEE);
    }
    /* two inputs */
    {
        tw_in two[2];
        uint64_t val = 1000;
        memcpy(two[0].txid, T_txid, 32);
        two[0].vout = 1;
        two[0].seq = 0;
        two[1] = two[0];
        two[1].vout = 0;
        l.n_rungs = 1;
        l.rung_len[0] = (uint32_t)tw_tx(3, two, 2, &val, 1, 0x77, r0);
        l.rung[0] = r0;
        CHECK(gz_tw_check_ladder(&l, &T, 0) == GZ_TW_CHECK_SHAPE);
    }
    gz_tw_tx_free(&T);
}

int main(void)
{
    if (sodium_init() < 0) return 2;
    test_state_crypto();
    test_backup_crypto();
    test_factory_crypto();
    test_tx();
    test_tx_bounds();
    test_locks();
    test_blob_codec();
    test_blob_bounds();
    test_checks();
    return tw_done("tower_lib");
}

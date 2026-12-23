/* J-1, the release journaled (spec/journal.md 9.2a): the record
 * release_ladder (0x00050020) as the node writes and reads it
 * (gz_chp_j1_put, gz_chp_j1_get): spec vector J7 byte for byte, the round
 * trip of a full ladder, and every malformed record refused, corrupt, or
 * version_mismatch for an unknown kind or even field. Its checks against the
 * channel's snapshot and the batch's order run in the program test
 * program_j1_release (tests/program/j1_release.py, step 4). */
#include "node_test.h"
#include "internal.h"

#include <stdio.h>
#include <string.h>

/* J7 (tools/spec-vectors.py): channel 0x11 x 32, kind 1, payment 3, hash
 * 0x33 x 32, n 5, txid 0x44 x 32, index 0, one rung of 4 bytes de ad be ef. */
static const char J7[] =
    "0220" "1111111111111111111111111111111111111111111111111111111111111111"
    "0401" "01"
    "0608" "0000000000000003"
    "0820" "3333333333333333333333333333333333333333333333333333333333333333"
    "0a08" "0000000000000005"
    "0c20" "4444444444444444444444444444444444444444444444444444444444444444"
    "0e01" "00"
    "1007" "01" "0004" "deadbeef";

static size_t unhex(const char *s, uint8_t *out)
{
    size_t n = 0;
    while (s[0] && s[1]) {
        unsigned v;
        sscanf(s, "%2x", &v);
        out[n++] = (uint8_t)v;
        s += 2;
    }
    return n;
}

static gz_che_ladder_t L, M;
static uint8_t buf[CHP_J1_MAX + 64], rec[CHP_J1_MAX + 64];

static void j7(void)
{
    uint8_t want[256], ch[32], ch2[32];
    size_t wl = unhex(J7, want), len = 0;
    memset(&L, 0, sizeof L);
    memset(ch, 0x11, 32);
    L.id = 3;
    memset(L.hash, 0x33, 32);
    L.n = 5;
    memset(L.txid, 0x44, 32);
    L.htlc = 0;
    L.count = 1;
    L.rung[0].len = 4;
    memcpy(L.rung[0].raw, "\xde\xad\xbe\xef", 4);
    CHECK(wl == 137);
    CHECK(gz_chp_j1_put(ch, &L, buf, sizeof buf, &len) == GZ_OK);
    CHECK(len == wl && memcmp(buf, want, wl) == 0);   /* Kills j1-put-kind */
    CHECK(gz_chp_j1_get((gz_bytes_t){want, wl}, ch2, &M) == GZ_OK);
    CHECK(memcmp(ch2, ch, 32) == 0 && M.id == 3 && M.n == 5 && M.htlc == 0 && M.count == 1 &&
          M.rung[0].len == 4 && memcmp(M.rung[0].raw, "\xde\xad\xbe\xef", 4) == 0 &&
          memcmp(M.hash, L.hash, 32) == 0 && memcmp(M.txid, L.txid, 32) == 0);
    /* too small a buffer: no space, never a short record */
    CHECK(gz_chp_j1_put(ch, &L, buf, wl - 1, &len) == GZ_ERR_NO_SPACE && len == 0);
}

/* The largest ladder (80 rungs of 384 bytes) fits CHP_J1_MAX and comes back whole. */
static void full(void)
{
    uint8_t ch[32], ch2[32];
    size_t len = 0;
    uint32_t i;
    memset(ch, 0x5c, 32);
    memset(&L, 0, sizeof L);
    L.id = 0x0102030405060708ull;
    L.n = 0x1112131415161718ull;
    L.htlc = GZ_CH_MAX_HTLC - 1;
    L.count = GZ_CH_CLAIM_MAX_RUNGS;
    for (i = 0; i < L.count; i++) {
        L.rung[i].len = GZ_CHE_RUNG_RAW;
        memset(L.rung[i].raw, (int)(i + 1), GZ_CHE_RUNG_RAW);
    }
    CHECK(gz_chp_j1_put(ch, &L, buf, CHP_J1_MAX, &len) == GZ_OK && len <= CHP_J1_MAX);
    CHECK(gz_chp_j1_get((gz_bytes_t){buf, len}, ch2, &M) == GZ_OK);
    CHECK(M.count == L.count && M.id == L.id && M.n == L.n && M.htlc == L.htlc &&
          memcmp(M.rung[L.count - 1].raw, L.rung[L.count - 1].raw, GZ_CHE_RUNG_RAW) == 0);
    /* the writer refuses what the reader would */
    L.count = GZ_CH_CLAIM_MAX_RUNGS + 1;
    CHECK(gz_chp_j1_put(ch, &L, buf, sizeof buf, &len) == GZ_ERR_ARGUMENT);
    L.count = 0;
    CHECK(gz_chp_j1_put(ch, &L, buf, sizeof buf, &len) == GZ_ERR_ARGUMENT);
    L.count = 1;
    L.rung[0].len = 0;
    CHECK(gz_chp_j1_put(ch, &L, buf, sizeof buf, &len) == GZ_ERR_ARGUMENT);
    L.rung[0].len = GZ_CHE_RUNG_RAW + 1;
    CHECK(gz_chp_j1_put(ch, &L, buf, sizeof buf, &len) == GZ_ERR_ARGUMENT);
    L.rung[0].len = 1;
    L.htlc = GZ_CH_MAX_HTLC;
    CHECK(gz_chp_j1_put(ch, &L, buf, sizeof buf, &len) == GZ_ERR_ARGUMENT);
}

/* J7 with one change, read back. */
static gz_status_t get_hex(const char *h)
{
    uint8_t ch[32];
    size_t n = unhex(h, rec);
    return gz_chp_j1_get((gz_bytes_t){rec, n}, ch, &M);
}

static void malformed(void)
{
    static const char *const HEAD = "0220" "1111111111111111111111111111111111111111111111111111111111111111";
    static const char *const MID = "0608" "0000000000000003"
                                   "0820" "3333333333333333333333333333333333333333333333333333333333333333"
                                   "0a08" "0000000000000005"
                                   "0c20" "4444444444444444444444444444444444444444444444444444444444444444";
    char h[1024];
#define REC(kind, idx, rungs) (snprintf(h, sizeof h, "%s%s%s%s%s", HEAD, kind, MID, idx, rungs), h)
    CHECK(get_hex(REC("0401" "01", "0e01" "00", "1007" "01" "0004" "deadbeef")) == GZ_OK);   /* the control */
    /* an unknown kind, an unknown even field: another version's */
    CHECK(get_hex(REC("0401" "02", "0e01" "00", "1007" "01" "0004" "deadbeef")) == GZ_ERR_VERSION);   /* Kills j1-kind-any */
    CHECK(get_hex(REC("0401" "03", "0e01" "00", "1007" "01" "0004" "deadbeef")) == GZ_ERR_VERSION);
    CHECK(get_hex(REC("0401" "00", "0e01" "00", "1007" "01" "0004" "deadbeef")) == GZ_ERR_VERSION);
    CHECK(get_hex(REC("0401" "01", "0e01" "00", "1007" "01" "0004" "deadbeef" "1201" "00")) ==
          GZ_ERR_VERSION);   /* Kills j1-even-skipped */
    /* an unknown odd field: skipped */
    CHECK(get_hex(REC("0401" "01", "0e01" "00", "1007" "01" "0004" "deadbeef" "1301" "00")) == GZ_OK);
    /* the kind's size, the index's, an index past GZ_CH_MAX_HTLC */
    CHECK(get_hex(REC("0402" "0100", "0e01" "00", "1007" "01" "0004" "deadbeef")) == GZ_ERR_CORRUPT);
    CHECK(get_hex(REC("0401" "01", "0e02" "0000", "1007" "01" "0004" "deadbeef")) == GZ_ERR_CORRUPT);
    snprintf(h, sizeof h, "%s0401" "01" "%s0e01" "%02x" "1007" "01" "0004" "deadbeef", HEAD, MID, GZ_CH_MAX_HTLC);
    CHECK(get_hex(h) == GZ_ERR_CORRUPT);
    /* the rungs: none, a count of 0 or 81, a length of 0 or 385, one byte short or over */
    CHECK(get_hex(REC("0401" "01", "0e01" "00", "")) == GZ_ERR_CORRUPT);
    CHECK(get_hex(REC("0401" "01", "0e01" "00", "1000")) == GZ_ERR_CORRUPT);
    CHECK(get_hex(REC("0401" "01", "0e01" "00", "1007" "00" "0004" "deadbeef")) == GZ_ERR_CORRUPT);
    CHECK(get_hex(REC("0401" "01", "0e01" "00", "1007" "51" "0004" "deadbeef")) == GZ_ERR_CORRUPT);
    CHECK(get_hex(REC("0401" "01", "0e01" "00", "1003" "01" "0000")) == GZ_ERR_CORRUPT);
    CHECK(get_hex(REC("0401" "01", "0e01" "00", "1006" "01" "0004" "deadbe")) == GZ_ERR_CORRUPT);
    CHECK(get_hex(REC("0401" "01", "0e01" "00", "1008" "01" "0004" "deadbeef" "00")) ==
          GZ_ERR_CORRUPT);   /* Kills j1-rungs-trailing */
    CHECK(get_hex(REC("0401" "01", "0e01" "00", "100c" "02" "0004" "deadbeef" "0004" "dead")) == GZ_ERR_CORRUPT);
    /* 81 rungs, each present: one over GZ_CH_CLAIM_MAX_RUNGS */
    {
        uint8_t ch[32];
        size_t n = unhex(REC("0401" "01", "0e01" "00", ""), rec);
        uint32_t i;
        rec[n++] = 0x10;
        rec[n++] = 1u + 81u * 3u;   /* 244: one BigSize byte */
        rec[n++] = 81;
        for (i = 0; i < 81; i++) {
            rec[n++] = 0x00;
            rec[n++] = 0x01;
            rec[n++] = (uint8_t)i;
        }
        CHECK(gz_chp_j1_get((gz_bytes_t){rec, n}, ch, &M) == GZ_ERR_CORRUPT);   /* Kills j1-count-over */
        rec[n - 3 * 81 - 1] = 80;   /* 80 of them, the field one rung shorter: the bound itself is read */
        rec[n - 3 * 81 - 2] = (uint8_t)(1u + 80u * 3u);
        CHECK(gz_chp_j1_get((gz_bytes_t){rec, n - 3}, ch, &M) == GZ_OK && M.count == 80 && M.rung[79].raw[0] == 79);
    }
    /* a missing field */
    snprintf(h, sizeof h, "%s0401" "01" "0820" "3333333333333333333333333333333333333333333333333333333333333333"
                          "0a08" "0000000000000005"
                          "0c20" "4444444444444444444444444444444444444444444444444444444444444444"
                          "0e01" "00" "1007" "01" "0004" "deadbeef", HEAD);
    CHECK(get_hex(h) == GZ_ERR_CORRUPT);
    /* a length of 385 (one over GZ_CHE_RUNG_RAW): refused before it is read */
    {
        uint8_t ch[32];
        size_t n = unhex(REC("0401" "01", "0e01" "00", ""), rec), at;
        rec[n++] = 0x10;
        rec[n++] = 0xfd;   /* BigSize 3 + 385 */
        rec[n++] = 0x01;
        rec[n++] = 0x84;
        at = n;
        rec[n++] = 0x01;
        rec[n++] = 0x01;
        rec[n++] = 0x81;
        memset(rec + n, 0xab, 385);
        n += 385;
        CHECK(n - at == 388);
        CHECK(gz_chp_j1_get((gz_bytes_t){rec, n}, ch, &M) == GZ_ERR_CORRUPT);   /* Kills j1-rung-over */
        rec[at + 2] = 0x80;   /* 384: the bound itself is read, the record now one byte long */
        CHECK(gz_chp_j1_get((gz_bytes_t){rec, n}, ch, &M) == GZ_ERR_CORRUPT);
        rec[at - 2] = 0x01;
        rec[at - 1] = 0x83;   /* 3 + 384 */
        CHECK(gz_chp_j1_get((gz_bytes_t){rec, n - 1}, ch, &M) == GZ_OK && M.rung[0].len == 384);
    }
#undef REC
}

int main(void)
{
    j7();
    full();
    malformed();
    return check_done();
}

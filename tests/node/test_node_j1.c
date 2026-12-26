/* J-1, the release journaled (spec/journal.md 9.2a): the record
 * release_ladder (0x00050020) as the node writes and reads it
 * (gz_chp_j1_put, gz_chp_j1_get): spec vector J7 byte for byte, the round
 * trip of a full ladder, and every malformed record refused, corrupt, or
 * version_mismatch for an unknown kind or even field. Its checks against the
 * channel's snapshot and the batch's order run in the program test
 * program_j1_release (tests/program/j1_release.py, step 4).
 *
 * replay_family (spec/safety-rule.md 3b, AX-R4; audit M-388-1): the record is
 * the claim ladder's family, AX-2, and its replay asks the register first.
 * Run with the full register (node_j1) and with the register compiled without
 * AX-2 (ax_drop_node_j1_2, GZ_AX_TEST_DROP=2, a test build only): there the
 * start's read-only pass and the load both answer version_mismatch before a
 * byte of the record is read, and nothing is written. */
#include "node_test.h"
#include "internal.h"
#include "gazpacho/autospend.h"
#include "gazpacho/chan_port.h"

#include <secp256k1.h>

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
    CHECK(get_hex(REC("0401" "01", "0e01" "00", "1007" "01" "0004" "deadbeef" "1401" "00")) ==
          GZ_ERR_VERSION);   /* Kills j1-even-skipped (field 20: 18 is CE-2's) */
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

/* CE-2 (journal.md 9.2a field 18): a covered payment's host rung signatures, the cover key, the count (equal
 * to the ladder's), each 64 bytes; written only with them, read back whole, every malformed field corrupt. */
static void host_sigs(void)
{
    char h[2048], k[65], sg[129];
    uint8_t ch[32], ch2[32];
    size_t len = 0;
    uint32_t i;
    memset(k, '5', 64), k[64] = 0;
    memset(sg, '6', 128), sg[128] = 0;
    /* J7 with one host signature: the round trip, and the bytes */
    memset(&L, 0, sizeof L);
    memset(ch, 0x11, 32);
    L.id = 3;
    memset(L.hash, 0x33, 32);
    L.n = 5;
    memset(L.txid, 0x44, 32);
    L.count = 1;
    L.rung[0].len = 4;
    memcpy(L.rung[0].raw, "\xde\xad\xbe\xef", 4);
    L.n_host = 1;
    memset(L.host_key, 0x55, 32);
    memset(L.host_sig[0], 0x66, 64);
    CHECK(gz_chp_j1_put(ch, &L, buf, sizeof buf, &len) == GZ_OK && len == 137 + 2 + 97);
    snprintf(h, sizeof h, "%s" "1261" "%s" "01" "%s", J7, k, sg);
    {
        size_t wl = unhex(h, rec);
        CHECK(wl == len && memcmp(buf, rec, wl) == 0);   /* Kills ce2-j1-host-unwritten */
    }
    CHECK(gz_chp_j1_get((gz_bytes_t){buf, len}, ch2, &M) == GZ_OK && M.n_host == 1 &&
          memcmp(M.host_key, L.host_key, 32) == 0 && memcmp(M.host_sig[0], L.host_sig[0], 64) == 0);
    /* none: n_host 0, no field 18 (J7 itself) */
    L.n_host = 0;
    CHECK(gz_chp_j1_put(ch, &L, buf, sizeof buf, &len) == GZ_OK && len == 137);
    CHECK(gz_chp_j1_get((gz_bytes_t){buf, len}, ch2, &M) == GZ_OK && M.n_host == 0);
    /* the writer refuses a count other than the ladder's */
    L.n_host = 2;
    CHECK(gz_chp_j1_put(ch, &L, buf, sizeof buf, &len) == GZ_ERR_ARGUMENT);
    /* malformed: a count of 0, 2 (the ladder has 1), 41; one byte short or over */
    snprintf(h, sizeof h, "%s" "1261" "%s" "00" "%s", J7, k, sg);
    CHECK(get_hex(h) == GZ_ERR_CORRUPT);
    snprintf(h, sizeof h, "%s" "12a1" "%s" "02" "%s%s", J7, k, sg, sg);
    CHECK(get_hex(h) == GZ_ERR_CORRUPT);   /* Kills ce2-j1-host-count */
    snprintf(h, sizeof h, "%s" "1260" "%s" "01" "%.126s", J7, k, sg);
    CHECK(get_hex(h) == GZ_ERR_CORRUPT);
    snprintf(h, sizeof h, "%s" "1262" "%s" "01" "%s" "00", J7, k, sg);
    CHECK(get_hex(h) == GZ_ERR_CORRUPT);
    snprintf(h, sizeof h, "%s" "1221" "%s" "29", J7, k);
    CHECK(get_hex(h) == GZ_ERR_CORRUPT);
    snprintf(h, sizeof h, "%s" "1220" "%s", J7, k);
    CHECK(get_hex(h) == GZ_ERR_CORRUPT);
    /* the largest: 40 rungs, 40 host signatures, within CHP_J1_MAX */
    memset(&L, 0, sizeof L);
    L.count = L.n_host = GZ_CH_RUNG_SIGS_MAX;
    for (i = 0; i < L.count; i++) {
        L.rung[i].len = GZ_CHE_RUNG_RAW;
        memset(L.host_sig[i], (int)i, 64);
    }
    CHECK(gz_chp_j1_put(ch, &L, buf, CHP_J1_MAX, &len) == GZ_OK && len <= CHP_J1_MAX);
    CHECK(gz_chp_j1_get((gz_bytes_t){buf, len}, ch2, &M) == GZ_OK && M.n_host == GZ_CH_RUNG_SIGS_MAX &&
          M.host_sig[39][0] == 39);
}

/* A channel port no load of these journals reaches: it only switches the channel part on (gz_chp_init). */
static int rf_keys(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c, uint8_t factory[33],
                   gz_ch_basepoints_t *bp, uint8_t member_K[33], uint8_t payout[34])
{
    (void)ctx, (void)scope, (void)epoch, (void)index, (void)c, (void)factory, (void)bp, (void)member_K, (void)payout;
    return 1;
}
static int rf_bind(void *ctx, const gz_chan_bind_t *b, gz_che_signer_t *signer, uint8_t funding_txid[32],
                   uint64_t *amount)
{
    (void)ctx, (void)b, (void)signer, (void)funding_txid, (void)amount;
    return 1;
}
static void rf_unbind(void *ctx, gz_che_signer_t *signer) { (void)ctx, (void)signer; }
static int rf_index(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c)
{
    (void)ctx, (void)scope, (void)epoch, (void)index, (void)c;
    return 1;
}
static const gz_chan_port_t RF_PORT = {.ctx = NULL, .keys = rf_keys, .bind = rf_bind, .unbind = rf_unbind,
                                       .index = rf_index};

/* A member's journal holding one batch, one record of type 0x00050020 with `bytes`: the start's read-only
 * pass (*scan) and the start itself (the return), with what the pass noted (*type, *field; *noted 0: nothing)
 * and the batches storage holds afterwards (*stored). */
static gz_status_t rf_run(const uint8_t *bytes, size_t len, gz_status_t *scan, int *noted, uint32_t *type,
                          uint64_t *field, size_t *stored)
{
    static secp256k1_context *ctx;
    gz_storage_reader_t rd;
    gz_status_t st;
    void *mem = malloc(gz_node_sign_size());
    h_t h;
    if (!ctx) ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    h_init(&h, 0, 0);
    h.cfg.secp = ctx;
    h.cfg.sign_mem = mem;
    h.cfg.sign_mem_size = gz_node_sign_size();
    h.cfg.chan = &RF_PORT;
    h_add_batch(&h, 1, 1, 0x00050020u, bytes, len);
    h_new_node(&h);
    memset(&rd, 0, sizeof rd);
    rd.next = h_next;
    rd.rewind = h_rewind;
    rd.ctx = &h;
    rd.incarnation = h.incarnation;
    *scan = gz_node_version_scan(h.n, &rd);
    *type = 0;
    *field = 77;
    *noted = gz_node_version_mismatch(h.n, type, field, NULL, NULL, NULL, NULL);
    st = h_start(&h);
    *stored = h.n_batches;
    h_free(&h);
    free(mem);
    return st;
}

static void replay_family(void)
{
    static const uint8_t junk[3] = {0xff, 0xff, 0xff};
    uint8_t want[256];
    size_t wl = unhex(J7, want), stored = 0;
    gz_status_t scan = GZ_OK, st;
    uint32_t type = 0;
    uint64_t field = 0;
    int noted = 0;
#ifdef GZ_AX_TEST_DROP
    /* the register without AX-2: a well-formed ladder is another version's record, in the read-only pass
     * (so the program writes nothing) and at the load; reported by its type, field 0 */
    CHECK(GZ_AX_TEST_DROP == GZ_AX_CLAIM && gz_ax_admit(GZ_AX_CLAIM) == GZ_AX_E_UNREGISTERED);
    st = rf_run(want, wl, &scan, &noted, &type, &field, &stored);
    CHECK(scan == GZ_ERR_VERSION);   /* Kills j1-ax-scan */
    CHECK(noted == 1 && type == 0x00050020u && field == 0);   /* Kills j1-ax-scan-field */
    CHECK(st == GZ_ERR_VERSION);     /* Kills j1-ax-replay; with the line above, j1-ax-admit-any */
    CHECK(stored == 1);              /* nothing written: the journal holds what it held */
    /* first on the path: a record that does not even parse is never read, so it is not "corrupt" either */
    st = rf_run(junk, sizeof junk, &scan, &noted, &type, &field, &stored);
    CHECK(scan == GZ_ERR_VERSION && noted == 1 && type == 0x00050020u && field == 0);
    CHECK(st == GZ_ERR_VERSION && stored == 1);
#else
    /* the full register: the same journal passes the family check and is judged by the record's own rules:
     * no channel_open of its channel (rule 2), corrupt; the pass notes nothing */
    CHECK(gz_ax_admit(GZ_AX_CLAIM) == GZ_AX_OK);
    st = rf_run(want, wl, &scan, &noted, &type, &field, &stored);
    CHECK(scan == GZ_OK && noted == 0);
    CHECK(st == GZ_ERR_CORRUPT && stored == 1);
    st = rf_run(junk, sizeof junk, &scan, &noted, &type, &field, &stored);
    CHECK(scan == GZ_OK && noted == 0);
    CHECK(st == GZ_ERR_CORRUPT && stored == 1);
    /* field 18, the host's rung signatures, is the covered claim's family, AX-6, planned and not signed (audit
     * L-409-1): a ladder that carries it is another version's record in every build today, in the pass (field
     * 18 named, nothing written) and at the load */
    {
        char h[1024], k[65], sg[129];
        uint8_t cov[512];
        size_t cl;
        memset(k, '5', 64), k[64] = 0;
        memset(sg, '6', 128), sg[128] = 0;
        snprintf(h, sizeof h, "%s" "1261" "%s" "01" "%s", J7, k, sg);
        cl = unhex(h, cov);
        CHECK(gz_ax_admit(GZ_AX_COVER) != GZ_AX_OK);
        st = rf_run(cov, cl, &scan, &noted, &type, &field, &stored);
        CHECK(scan == GZ_ERR_VERSION && noted == 1 && type == 0x00050020u && field == 18);   /* Kills j1-cover-scan, j1-cover-any */
        CHECK(st == GZ_ERR_VERSION && stored == 1);   /* Kills j1-cover-replay */
    }
#endif
}

int main(void)
{
    j7();
    full();
    malformed();
    host_sigs();
    replay_family();
    return check_done();
}

/* SPDX-License-Identifier: MIT */
/* Exports and the chain lookup (spec/diagnostics.md 12.4; local-api 20.5),
 * below the API, with the program's diagnostic state:
 *   keep      an export is kept exactly 10 minutes, then gone; one download,
 *             then gone; a second while one is kept is busy
 *   lock      a lock wipes the kept export; a stop does too
 *   cap       413 by the segments' size before work, and by the file's size
 *             while building; neither keeps anything
 *   redacted  inside a redacted export's file: the amount bucketed to two
 *             significant digits, the fee dropped, no absolute time
 *   chain     the lookup gives at most max entries, then truncated, in seq
 *             order, all of the one correlation */
#include "diag.h"
#include "diag_prog.h"
#include "diag_types.h"
#include "gz_storage_crypto.h"
#include "gzp.h"

#include "../check.h"

#include <stdlib.h>
#include <string.h>

static uint8_t CHAIN[32], VID[16];
static char ROOT[256];

static gzd_ref_t counters(uint64_t v, gzd_ref_t cause)
{
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_PROGRAM_COUNTERS, cause))
        return (gzd_ref_t){0, 0};
    gzd_u64(&e, v);
    gzd_u64(&e, v + 1);
    gzd_u64(&e, v + 2);
    return gzd_end(&e);
}

/* A program.counters entry about a factory, lobby and channel (-1: none). */
static void ided(uint64_t v, int64_t f, int64_t l, int64_t ch)
{
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_PROGRAM_COUNTERS, (gzd_ref_t){0, 0}))
        return;
    gzd_ids(&e, f, l, ch);
    gzd_u64(&e, v);
    gzd_u64(&e, v + 1);
    gzd_u64(&e, v + 2);
    gzd_end(&e);
}

/* 20.5's filters: how many program.counters entries match, each line checked for `want` (NULL: none). */
static size_t filtered(const gz_sc_vault_t *v, int64_t f, int64_t l, int64_t ch, uint64_t from_ms, uint64_t to_ms,
                       const char *want)
{
    gzpd_filter_t flt;
    gzpd_filter_any(&flt);
    flt.type = "program.counters";
    flt.factory = f;
    flt.lobby = l;
    flt.channel = ch;
    flt.from_ms = from_ms;
    flt.to_ms = to_ms;
    char **lines = NULL;
    size_t n = 0;
    int more = 0;
    gzd_read_stats_t st;
    memset(&st, 0, sizeof st);
    if (gzpd_read_lines(v, 1, &flt, 0, 500, &lines, &n, &more, &st) != 0)
        return (size_t)-1;
    for (size_t i = 0; want && i < n; i++)
        if (!strstr(lines[i], want)) {
            printf("  %s not in %s\n", want, lines[i]);
            n = (size_t)-2;
            break;
        }
    gzpd_free_lines(lines, n == (size_t)-2 ? 0 : n);
    return n;
}

static void wallet_call(uint64_t amount, uint64_t fee)
{
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_WALLET_CALL, (gzd_ref_t){0, 0}))
        return;
    gzd_u64(&e, 4); /* spend_back */
    gzd_u64(&e, amount);
    gzd_skip(&e);
    gzd_skip(&e);
    gzd_u64(&e, 1);
    gzd_u64(&e, fee);
    gzd_skip(&e);
    gzd_skip(&e);
    gzd_i64(&e, 1);
    gzd_skip(&e);
    gzd_skip(&e);
    gzd_u64(&e, 5);
    gzd_end(&e);
}

/* The export's file: gzip of stored deflate blocks (diag_export.c), unpacked
 * here without a compression library. */
static char *file_text;
static size_t file_n;
static void take(void *ctx, const uint8_t *d, size_t len, const char *name)
{
    (void)ctx, (void)name;
    free(file_text);
    file_text = calloc(1, len + 1);
    file_n = 0;
    if (!file_text || len < 18 || d[0] != 0x1f || d[1] != 0x8b)
        return;
    size_t p = 10;
    for (;;) {
        if (p + 5 > len)
            return;
        int final = d[p] & 1, type = (d[p] >> 1) & 3;
        size_t n = (size_t)d[p + 1] | ((size_t)d[p + 2] << 8);
        size_t nn = (size_t)d[p + 3] | ((size_t)d[p + 4] << 8);
        if (type != 0 || (n ^ 0xffff) != nn || p + 5 + n > len)
            return;
        memcpy(file_text + file_n, d + p + 5, n);
        file_n += n;
        p += 5 + n;
        if (final)
            break;
    }
}

int main(void)
{
    if (gz_sc_init() != GZ_SC_OK)
        return 1;
    const char *tmp = getenv("TMPDIR");
    snprintf(ROOT, sizeof ROOT, "%s/gz-diagexport-XXXXXX", tmp ? tmp : "/tmp");
    if (!mkdtemp(ROOT))
        return 1;
    uint8_t msk[32], seed[64] = {0};
    for (int i = 0; i < 32; i++) {
        msk[i] = (uint8_t)(i * 7 + 1);
        CHAIN[i] = (uint8_t)(0xf0 ^ i);
    }
    memset(VID, 0x11, 16);
    gz_sc_vault_t *v = NULL;
    if (gz_sc_vault_new(CHAIN, VID, msk, seed, &v) != GZ_SC_OK)
        return 1;

    uint64_t T = 5000;
    CHECK(gzpd_program_start(GZPD_FLAG_ON, "regtest", ROOT, CHAIN, 1, gzp_wall_ms(), T) == 0);
    gzpd_program_settings(2, 0);
    gzpd_program_unlocked(v, 1);
    gzd_ref_t root = counters(100, (gzd_ref_t){0, 0});
    for (int i = 0; i < 10; i++)
        counters(200 + (uint64_t)i * 10, root);
    for (int i = 0; i < 5; i++)
        counters(900 + (uint64_t)i * 10, (gzd_ref_t){0, 0});
    wallet_call(182400, 210);
    gzd_test_flush();

    char id[24], id2[24];
    int full;
    uint64_t entries, bytes;

    /* keep: 10 minutes exactly, then gone; busy while kept */
    CHECK(gzpd_export_make(v, 0, NULL, T, id) == GZPD_EXPORT_OK);
    CHECK(gzpd_export_info(id, T, &full, &entries, &bytes) == 0 && !full && entries >= 17 && bytes > 0);
    CHECK(gzpd_export_make(v, 0, NULL, T + 1, id2) == GZPD_EXPORT_BUSY);
    CHECK(gzpd_export_info(id, T + GZPD_EXPORT_KEEP_MS - 1, &full, &entries, &bytes) == 0);
    CHECK(gzpd_export_info(id, T + GZPD_EXPORT_KEEP_MS, &full, &entries, &bytes) == -1);
    CHECK(gzpd_export_take(id, T + GZPD_EXPORT_KEEP_MS, take, NULL) == -1);

    /* one download, then gone; the redacted file's contents */
    T += GZPD_EXPORT_KEEP_MS + 1;
    CHECK(gzpd_export_make(v, 0, NULL, T, id) == GZPD_EXPORT_OK);
    CHECK(gzpd_export_take(id, T, take, NULL) == 0);
    CHECK(file_text && file_n > 0);
    CHECK(gzpd_export_take(id, T, take, NULL) == -1);
    CHECK(gzpd_export_info(id, T, &full, &entries, &bytes) == -1);
    if (file_text) {
        const char *w = strstr(file_text, "\"type\":\"wallet.call\"");
        CHECK(w != NULL);
        if (w) {
            const char *end = strchr(w, '\n');
            size_t n = end ? (size_t)(end - w) : strlen(w);
            char line[2048];
            snprintf(line, sizeof line, "%.*s", (int)(n < sizeof line ? n : sizeof line - 1), w);
            CHECK(strstr(line, "\"amount_sat\":180000") != NULL); /* 182,400 bucketed */
            CHECK(strstr(line, "182400") == NULL);
            CHECK(strstr(line, "fee_sat") == NULL && strstr(line, "210") == NULL); /* the fee dropped */
        }
        CHECK(strstr(file_text, "\"level\":\"redacted\"") != NULL);
        /* 12.3: the manifest, the first line: commit, build, network, role, settings (counts and modes) */
        const char *nl = strchr(file_text, '\n');
        char man[2048];
        snprintf(man, sizeof man, "%.*s", nl ? (int)(nl - file_text) : 0, file_text);
        CHECK(strstr(man, "\"manifest\":1") == man + 1);
        const char *c = strstr(man, "\"commit\":\"");
        int commit_ok = 0;
        if (c) {
            c += 10;
            size_t k = 0;
            while (c[k] && c[k] != '"')
                k++;
            commit_ok = (k == 7 && !strncmp(c, "unknown", 7)) || k == 12 || (k == 18 && !strncmp(c + 12, "-dirty", 6));
            for (size_t i = 0; commit_ok && k != 7 && i < 12; i++)
                commit_ok = (c[i] >= '0' && c[i] <= '9') || (c[i] >= 'a' && c[i] <= 'f');
        }
        CHECK(commit_ok);
#ifdef NDEBUG
        CHECK(strstr(man, "\"build_type\":\"release\"") != NULL);
#else
        CHECK(strstr(man, "\"build_type\":\"debug\"") != NULL);
#endif
        CHECK(strstr(man, "\"test_build\":true") != NULL);
        CHECK(strstr(man, "\"network\":\"regtest\"") && strstr(man, "\"role\":\"host\""));
        CHECK(strstr(man, "\"settings\":{\"diagnostics\":\"on\",\"source\":\"command_line\",\"timed\":false,"
                          "\"chain_servers\":2,\"interface\":false}") != NULL);
        CHECK(strstr(man, "127.0.0.1") == NULL && strstr(man, "http") == NULL && strstr(man, ROOT) == NULL);
    }

    /* 20.5's filters: factory, lobby, channel and the wall-time range, each alone and together */
    {
        ided(1, 7, -1, -1);
        ided(2, 7, -1, -1);
        ided(3, 7, 3, -1);
        ided(4, -1, 3, 9);
        gzd_test_flush();
        /* the next whole second, so that from/to in seconds split the two groups exactly */
        uint64_t now = gzp_wall_ms();
        uint64_t next = (now / 1000u + 1u) * 1000u;
        while (gzp_wall_ms() < next)
            ;
        ided(5, 8, -1, -1);
        ided(6, 8, -1, -1);
        gzd_test_flush();
        CHECK(filtered(v, 7, -1, -1, 0, 0, "\"factory\":7,") == 3);
        CHECK(filtered(v, -1, 3, -1, 0, 0, "\"lobby\":3,") == 2);
        CHECK(filtered(v, -1, -1, 9, 0, 0, "\"channel\":9") == 1);
        CHECK(filtered(v, 7, 3, -1, 0, 0, "\"factory\":7,\"lobby\":3,") == 1);
        CHECK(filtered(v, 8, -1, -1, 0, 0, NULL) == 2);
        CHECK(filtered(v, 99, -1, -1, 0, 0, NULL) == 0);
        /* from the split second: only the later two of the six; to the second before it: none of them */
        size_t all = filtered(v, -1, -1, -1, 0, 0, NULL);
        CHECK(filtered(v, -1, -1, -1, next, 0, "\"factory\":8,") == 2);
        CHECK(filtered(v, 8, -1, -1, 0, next - 1, NULL) == 0);
        CHECK(filtered(v, -1, -1, -1, 0, next - 1, NULL) == all - 2);
        CHECK(filtered(v, -1, -1, -1, next, next + 999, NULL) == 2);

        /* the export takes the same id filters: factory 7 gives its three entries and nothing
         * else, and the manifest names the filter */
        gzpd_filter_t ef;
        gzpd_filter_any(&ef);
        ef.factory = 7;
        CHECK(gzpd_export_make(v, 0, &ef, T, id) == GZPD_EXPORT_OK);
        CHECK(gzpd_export_info(id, T, &full, &entries, &bytes) == 0 && entries == 3);
        CHECK(gzpd_export_take(id, T, take, NULL) == 0);
        size_t lines = 0, f7 = 0;
        for (char *p = file_text; p && *p;) {
            char *e = strchr(p, '\n');
            if (e)
                *e = 0;
            if (lines == 0)
                CHECK(strstr(p, "\"filters\":{\"component\":null,\"factory\":7,\"lobby\":null,\"channel\":null}") != NULL);
            else if (strstr(p, "\"factory\":7,") && strstr(p, "\"type\":\"program.counters\""))
                f7++;
            lines++;
            p = e ? e + 1 : p + strlen(p);
        }
        CHECK(lines == 4 && f7 == 3);
        /* lobby 3 and channel 9 together: entry 4 alone */
        gzpd_filter_any(&ef);
        ef.lobby = 3;
        ef.channel = 9;
        CHECK(gzpd_export_make(v, 0, &ef, T, id) == GZPD_EXPORT_OK);
        CHECK(gzpd_export_info(id, T, &full, &entries, &bytes) == 0 && entries == 1);
        CHECK(gzpd_export_take(id, T, take, NULL) == 0);
        CHECK(file_text && strstr(file_text, "\"factory\":null,\"lobby\":3,\"channel\":9}") != NULL);
    }

    /* lock: the kept export wiped; a stop too (at the end) */
    CHECK(gzpd_export_make(v, 0, NULL, T, id) == GZPD_EXPORT_OK);
    gzpd_program_locked();
    CHECK(gzpd_export_info(id, T, &full, &entries, &bytes) == -1);
    gzpd_program_unlocked(v, 1);
    gzd_test_flush();

    /* cap: before work by the segments' size, and while building by the
     * file's; nothing kept either way */
    gzpd_test_export_cap(1, 0);
    CHECK(gzpd_export_make(v, 0, NULL, T, id) == GZPD_EXPORT_TOO_LARGE);
    gzpd_test_export_cap(UINT64_C(1) << 40, 64);
    CHECK(gzpd_export_make(v, 0, NULL, T, id) == GZPD_EXPORT_TOO_LARGE);
    gzpd_test_export_cap(0, 0);
    CHECK(gzpd_export_make(v, 0, NULL, T, id) == GZPD_EXPORT_OK); /* nothing was kept by the refusals */

    /* chain: max, then truncated; one correlation, in seq order */
    char **lines = NULL, run[33];
    size_t n = 0;
    int truncated = -1;
    CHECK(gzpd_read_chain(v, root.corr, NULL, 1, 3, &lines, &n, &truncated, run) == 0);
    CHECK(n == 3 && truncated == 1);
    gzpd_free_lines(lines, n);
    lines = NULL;
    CHECK(gzpd_read_chain(v, root.corr, NULL, 1, 100, &lines, &n, &truncated, run) == 0);
    CHECK(n == 11 && truncated == 0);
    {
        uint64_t last = 0;
        int ordered = 1, same = 1;
        char want[48];
        snprintf(want, sizeof want, "\"corr\":%llu", (unsigned long long)root.corr);
        for (size_t i = 0; i < n; i++) {
            const char *s = strstr(lines[i], "\"seq\":");
            uint64_t q = s ? strtoull(s + 6, NULL, 10) : 0;
            if (q <= last) ordered = 0;
            last = q;
            if (!strstr(lines[i], want)) same = 0;
        }
        CHECK(ordered && same);
    }
    gzpd_free_lines(lines, n);

    gzpd_program_stop(0, T + 1);
    CHECK(gzpd_export_info(id, T + 1, &full, &entries, &bytes) == -1);

    free(file_text);
    gz_sc_vault_free(v);
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", ROOT);
    if (system(cmd) != 0)
        return 1;
    return check_done();
}

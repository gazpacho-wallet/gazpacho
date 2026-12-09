/* SPDX-License-Identifier: MIT */
/* The diagnostic trace in the program (spec/diagnostics.md 3, 5.9, 9.4):
 * what is in force at start, the writer started and stopped, the key given
 * at each unlock, the segment closed at each lock, the time limit. */
#include "diag_prog.h"
#include "diag_file.h"

#include "diag.h"
#include "gz_storage_crypto.h"

#include <stdio.h>
#include <string.h>

static struct {
    int on;
    int source;           /* GZD_SRC_* */
    uint64_t until_mono;  /* timed: the monotonic end; 0 until restart */
    uint64_t until_wall;
    const char *data_dir;
    uint8_t chain[32];
    uint64_t start_mono;
} P;

#ifdef GZP_TEST_BUILD
static uint64_t test_limit_ms;
void gzpd_test_limit_ms(uint64_t ms) { test_limit_ms = ms; }
#endif

static int network_index(const char *n)
{
    int i = gzd_enum_index(GZD_E_NETWORK, n ? n : "", n ? strlen(n) : 0);
    return i < 0 ? 3 : i;
}

static void mode_entry(int on, int why)
{
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_DIAG_MODE, (gzd_ref_t){0, 0}))
        return;
    gzd_u64(&e, on ? 1 : 0);
    gzd_u64(&e, (uint64_t)P.source);
    gzd_u64(&e, (uint64_t)why);
    if (P.until_wall)
        gzd_u64(&e, P.until_wall);
    else
        gzd_skip(&e);
    gzd_end(&e);
}

int gzpd_mode_resolve(int flag, const char *network)
{
    /* 3.1's one rule: a flag given at start decides for its run, off
     * included; otherwise (a timed choice from the journal, DG-4) the build
     * default, never on mainnet. */
    if (flag >= 0)
        return flag != GZPD_FLAG_OFF;
    return gzp_diag_default_on(network);
}

int gzpd_program_start(int flag, const char *network, const char *data_dir, const uint8_t chain[32], int role,
                       uint64_t now_wall, uint64_t now_mono)
{
    P.on = gzpd_mode_resolve(flag, network);
    P.source = flag >= 0 ? GZD_SRC_COMMAND_LINE : GZD_SRC_BUILD_DEFAULT;
    P.data_dir = data_dir;
    memcpy(P.chain, chain, 32);
    P.start_mono = now_mono;
    P.until_mono = P.until_wall = 0;
    if (flag == GZPD_FLAG_1H || flag == GZPD_FLAG_24H) {
        uint64_t d = flag == GZPD_FLAG_1H ? 3600000u : 86400000u;
#ifdef GZP_TEST_BUILD
        if (test_limit_ms) d = test_limit_ms;
#endif
        P.until_mono = now_mono + d;
        P.until_wall = now_wall + d;
    }
    if (!P.on)
        return 0; /* off means off: nothing created (DG-R2) */
    gzd_config_t c;
    memset(&c, 0, sizeof c);
    c.data_dir = data_dir;
    memcpy(c.chain, chain, 32);
    gzd_previous_t prev;
    if (gzd_start(&c, &prev) != 0) {
        P.on = 0;
        return -1;
    }
#ifdef GZP_TEST_BUILD
    gzpf_test_posix_base();
#endif
    gzd_entry_t e;
    if (gzd_begin(&e, GZD_T_PROGRAM_START, (gzd_ref_t){0, 0})) {
        uint8_t fid[8] = {0};
#ifdef NDEBUG
        gzd_u64(&e, 0);
#else
        gzd_u64(&e, 1);
#endif
#ifdef GZP_TEST_BUILD
        gzd_bool(&e, 1);
#else
        gzd_bool(&e, 0);
#endif
#if defined(__SANITIZE_ADDRESS__)
        gzd_bool(&e, 1);
#else
        gzd_bool(&e, 0);
#endif
        gzd_bool(&e, gzp_diag_build_default());
        gzd_u64(&e, (uint64_t)network_index(network));
        gzd_u64(&e, (uint64_t)role);
        gzd_data_folder_id(fid);
        gzd_id8(&e, fid);
        gzd_end(&e);
    }
    mode_entry(1, P.source == GZD_SRC_COMMAND_LINE ? GZD_WHY_COMMAND_LINE : GZD_WHY_START);
    if (prev.found && gzd_begin(&e, GZD_T_PROGRAM_PREVIOUS_RUN, (gzd_ref_t){0, 0})) {
        gzd_u64(&e, prev.unlocked ? 1 : 2);
        gzd_id8(&e, prev.run);
        gzd_end(&e);
    }
    printf("Diagnostic mode is on: a detailed record is kept on this device (%s).\n",
           P.until_mono ? "for a limited time" : "until it restarts");
    fflush(stdout);
    return 0;
}

void gzpd_program_unlocked(const gz_sc_vault_t *v, int ok)
{
    gzd_entry_t e;
    if (gzd_begin(&e, GZD_T_PROGRAM_UNLOCK, (gzd_ref_t){0, 0})) {
        gzd_u64(&e, ok ? 0 : 1);
        gzd_skip(&e);
        gzd_end(&e);
    }
    if (!ok || !v || !gzd_on())
        return;
    /* The key from this unlock (9.4, rule 1): dsk is wiped at once; only
     * the public dpk goes to the writer. */
    uint8_t *dsk = gz_sc_salloc(32), dpk[32], chain[32], vault_id[16];
    if (!dsk)
        return;
    if (gz_sc_diag_keypair(v, dsk, dpk) == GZ_SC_OK) {
        gz_sc_vault_ids(v, chain, vault_id);
        gzd_set_key(vault_id, dpk);
    }
    gz_sc_sfree(dsk);
}

void gzpd_program_locked(void)
{
    gzd_entry_t e;
    if (gzd_begin(&e, GZD_T_PROGRAM_LOCK, (gzd_ref_t){0, 0})) {
        gzd_u64(&e, 0);
        gzd_skip(&e);
        gzd_end(&e);
    }
    gzd_new_segment(); /* 9.2: the key held while locked covers only what is written locked */
}

int gzpd_program_tick(uint64_t now_mono, uint64_t now_wall)
{
    /* The time limit, fail toward off (3.1): at the earlier of the wall
     * clock's until and the chosen monotonic duration. */
    if (!P.on || !P.until_mono || (now_mono < P.until_mono && now_wall < P.until_wall))
        return 0;
    mode_entry(0, GZD_WHY_TIME_LIMIT); /* the last entry */
    gzd_stop();
    P.on = 0;
    printf("Diagnostic mode is off: its time limit was reached.\n");
    fflush(stdout);
    return 1;
}

int gzpd_program_timed(void) { return P.on && P.until_mono != 0; }

int gzpd_program_timed_wait(uint64_t now_mono)
{
    uint64_t left = P.until_mono > now_mono ? P.until_mono - now_mono : 0;
    return left < 60000 ? (int)left : 60000;
}

int gzpd_status(int *on, const char **source, uint64_t *until_wall, const char **state)
{
    static const char *const SRC[] = {"build_default", "person", "command_line"};
    gzd_state_t st = gzd_state();
    int failed = st == GZD_STATE_FAILED;
    if (!P.on && !failed)
        return 0;
    *on = P.on && !failed;
    *source = P.source >= 0 && P.source < 3 ? SRC[P.source] : "build_default";
    *until_wall = P.until_wall;
    *state = failed ? "failed" : st == GZD_STATE_HOLDING ? "waiting_for_unlock" : "writing";
    return 1;
}

void gzpd_program_stop(int why, uint64_t now_mono)
{
    if (!P.on)
        return;
#ifdef GZP_TEST_BUILD
    gzpf_test_posix_print();
#endif
    gzd_entry_t e;
    if (gzd_begin(&e, GZD_T_PROGRAM_STOP, (gzd_ref_t){0, 0})) {
        gzd_u64(&e, (uint64_t)why);
        gzd_u64(&e, now_mono - P.start_mono);
        gzd_end(&e);
    }
    gzd_stop();
    P.on = 0;
}

int gzpd_program_on(void) { return P.on && gzd_on(); }

#ifdef GZP_TEST_BUILD
static int print_entry(void *ctx, const gzd_entry_t *e)
{
    (void)ctx;
    char line[GZD_ENTRY_MAX + 1];
    size_t n = gzd_format(e, NULL, line, sizeof line - 1);
    if (n) {
        line[n] = 0;
        printf("diag-entry %s\n", line);
    }
    return 0;
}

int gzpd_test_dump(const gz_sc_vault_t *v, const char *data_dir)
{
    uint8_t *dsk = gz_sc_salloc(32), dpk[32], chain[32], vault_id[16];
    gzd_read_stats_t st;
    if (!dsk || !v || gz_sc_diag_keypair(v, dsk, dpk) != GZ_SC_OK) {
        gz_sc_sfree(dsk);
        return -1;
    }
    gz_sc_vault_ids(v, chain, vault_id);
    int rc = gzd_read(data_dir, chain, vault_id, dsk, print_entry, NULL, &st);
    gz_sc_sfree(dsk);
    printf("diag-stats segments=%llu unreadable=%llu entries=%llu invalid=%llu\n", (unsigned long long)st.segments,
           (unsigned long long)st.segments_unreadable, (unsigned long long)st.entries,
           (unsigned long long)st.entries_invalid);
    fflush(stdout);
    return rc;
}
#endif

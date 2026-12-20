/* SPDX-License-Identifier: MIT */
/* The diagnostic trace in the program (spec/diagnostics.md 3, 5.9, 9.4):
 * what is in force at start, the writer started and stopped, the key given
 * at each unlock, the segment closed at each lock, the time limit. */
#include "diag_prog.h"
#include "gzp_build_commit.h"
#include "diag_file.h"

#include "diag.h"
#include "gzp.h"
#include "gz_storage_crypto.h"

#include <openssl/crypto.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct {
    int on;
    int source;           /* GZD_SRC_* */
    uint64_t until_mono;  /* timed: the monotonic end; 0 until restart */
    uint64_t until_wall;
    uint64_t set_at_wall; /* a person's timed on: when chosen (wall), and for how long (diag_mode) */
    uint64_t duration;
    int flag;             /* --diagnostics given at start (GZPD_FLAG_*), or -1 */
    int journal_done;     /* the journal's timed choice was looked at in this run (10.3) */
    const char *data_dir;
    uint8_t chain[32];
    uint64_t start_mono;
    const char *network;
    int role;
    int have_key;         /* the public key of the last unlock, for an on turned on later */
    uint8_t vault_id[16], dpk[32];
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

/* Starts the writer and makes the run's first entries; P is set. */
static int writer_start(int why)
{
    gzd_config_t c;
    memset(&c, 0, sizeof c);
    c.data_dir = P.data_dir;
    memcpy(c.chain, P.chain, 32);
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
        gzd_u64(&e, (uint64_t)network_index(P.network));
        gzd_u64(&e, (uint64_t)P.role);
        gzd_data_folder_id(fid);
        gzd_id8(&e, fid);
        gzd_end(&e);
    }
    mode_entry(1, why);
    if (prev.found && gzd_begin(&e, GZD_T_PROGRAM_PREVIOUS_RUN, (gzd_ref_t){0, 0})) {
        gzd_u64(&e, prev.unlocked ? 1 : 2);
        gzd_id8(&e, prev.run);
        gzd_end(&e);
    }
    return 0;
}

int gzpd_program_start(int flag, const char *network, const char *data_dir, const uint8_t chain[32], int role,
                       uint64_t now_wall, uint64_t now_mono)
{
    P.on = gzpd_mode_resolve(flag, network);
    P.flag = flag;
    P.journal_done = 0;
    P.set_at_wall = P.duration = 0;
    P.source = flag >= 0 ? GZD_SRC_COMMAND_LINE : GZD_SRC_BUILD_DEFAULT;
    P.data_dir = data_dir;
    memcpy(P.chain, chain, 32);
    P.start_mono = now_mono;
    P.network = network;
    P.role = role;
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
    if (writer_start(P.source == GZD_SRC_COMMAND_LINE ? GZD_WHY_COMMAND_LINE : GZD_WHY_START) != 0)
        return -1;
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
    if (!ok || !v)
        return;
    /* The key from this unlock (9.4, rule 1): dsk is wiped at once; only
     * the public dpk goes to the writer, and is kept for a mode turned on
     * later in the run (20.5). */
    uint8_t *dsk = gz_sc_salloc(32), dpk[32], chain[32], vault_id[16];
    if (!dsk)
        return;
    if (gz_sc_diag_keypair(v, dsk, dpk) == GZ_SC_OK) {
        GZP_SECRET("dsk", dsk, 32);
        gz_sc_vault_ids(v, chain, vault_id);
        memcpy(P.vault_id, vault_id, 16);
        memcpy(P.dpk, dpk, 32);
        P.have_key = 1;
        if (gzd_on())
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
    gzpd_export_wipe_all(); /* 12.4: a lock wipes every export */
}

const char *gzpd_data_dir(void) { return P.data_dir; }

static size_t chain_servers;
static int interface_on;
void gzpd_program_settings(size_t n_chain_servers, int interface)
{
    chain_servers = n_chain_servers;
    interface_on = interface ? 1 : 0;
}

/* The manifest's build, network and settings summary (12.3): counts and
 * modes only, never an address or a key. */
int gzpd_manifest_common(char *out, size_t cap)
{
    static const char *const SRC[] = {"build_default", "person", "command_line"};
    const char *build =
#ifdef NDEBUG
        "release";
#else
        "debug";
#endif
    int test_build =
#ifdef GZP_TEST_BUILD
        1;
#else
        0;
#endif
    int sanitizer =
#if defined(__SANITIZE_ADDRESS__)
        1;
#else
        0;
#endif
    const char *net = P.network && (!strcmp(P.network, "signet") || !strcmp(P.network, "testnet4") ||
                                    !strcmp(P.network, "regtest"))
                          ? P.network
                          : "other";
    int n = snprintf(out, cap,
                     "\"commit\":\"%s\",\"build_type\":\"%s\",\"test_build\":%s,\"sanitizer\":%s,\"network\":\"%s\","
                     "\"role\":\"%s\",\"settings\":{\"diagnostics\":\"%s\",\"source\":\"%s\",\"timed\":%s,"
                     "\"chain_servers\":%zu,\"interface\":%s}",
                     GZP_BUILD_COMMIT, build, test_build ? "true" : "false", sanitizer ? "true" : "false", net,
                     P.role == GZP_ROLE_HOST ? "host" : "member", P.on ? "on" : "off",
                     P.source >= 0 && P.source <= 2 ? SRC[P.source] : "build_default", P.until_mono ? "true" : "false",
                     chain_servers, interface_on ? "true" : "false");
    return n > 0 && (size_t)n < cap ? n : -1;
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

int gzpd_program_set(int mode, uint64_t now_wall, uint64_t now_mono)
{
    /* 20.5's PATCH: off and until_restart last until the next start; a
     * timed on until its until, across a restart too (the caller saves the
     * diag_mode record from gzpd_mode_record; diag-explain 10.2). */
    P.set_at_wall = P.duration = 0;
    if (mode == GZPD_SET_OFF) {
        if (!P.on)
            return 0;
        P.source = GZD_SRC_PERSON;
        P.until_mono = P.until_wall = 0;
        mode_entry(0, GZD_WHY_PERSON); /* the last entry */
        gzd_stop();
        P.on = 0;
        printf("Diagnostic mode is off.\n");
        fflush(stdout);
        return 0;
    }
    uint64_t d = mode == GZPD_SET_1H ? 3600000u : mode == GZPD_SET_24H ? 86400000u : 0;
#ifdef GZP_TEST_BUILD
    if (d && test_limit_ms) d = test_limit_ms;
#endif
    P.source = GZD_SRC_PERSON;
    P.until_mono = d ? now_mono + d : 0;
    P.until_wall = d ? now_wall + d : 0;
    P.set_at_wall = d ? now_wall : 0;
    P.duration = d;
    if (P.on) {
        mode_entry(1, GZD_WHY_PERSON);
        return 0;
    }
    if (!P.data_dir)
        return -1;
    P.on = 1;
    if (writer_start(GZD_WHY_PERSON) != 0)
        return -1;
    if (P.have_key)
        gzd_set_key(P.vault_id, P.dpk);
    printf("Diagnostic mode is on: a detailed record is kept on this device (%s).\n",
           P.until_mono ? "for a limited time" : "until it restarts");
    fflush(stdout);
    return 0;
}

void gzpd_settings(gzpd_settings_t *o)
{
    static const char *const SRC[] = {"build_default", "person", "command_line"};
    gzd_state_t st = gzd_state();
    memset(o, 0, sizeof *o);
    o->on = P.on && st != GZD_STATE_FAILED;
    o->source = o->on && P.source >= 0 && P.source < 3 ? SRC[P.source] : NULL;
    o->until_wall = o->on ? P.until_wall : 0;
    o->build_default = gzp_diag_build_default();
    o->state = st == GZD_STATE_FAILED ? "failed" : !o->on ? "off"
             : st == GZD_STATE_HOLDING ? "holding_until_unlock" : "writing";
    o->used_bytes = P.data_dir ? gzd_space_used(P.data_dir, NULL) : 0;
    o->dropped = gzd_dropped();
}

void gzpd_filter_any(gzpd_filter_t *f)
{
    memset(f, 0, sizeof *f);
    f->factory = f->lobby = f->channel = -1;
}

typedef struct {
    int comp, type;       /* -1: any */
    int64_t ids[3];       /* -1: any */
    uint64_t from_ms, to_ms;
    size_t keep, n, head; /* a ring of the newest `keep` matching entries */
    gzd_entry_t *ring;
    uint64_t matched;
} collect_t;

static int collect_cb(void *ctx, const gzd_entry_t *e)
{
    collect_t *c = ctx;
    if (c->type >= 0 && e->type != c->type)
        return 0;
    if (c->comp >= 0 && (e->type >= GZD_T__COUNT || gzd_types[e->type].component != c->comp))
        return 0;
    for (int i = 0; i < 3; i++)
        if (c->ids[i] >= 0 && e->ids[i] != c->ids[i])
            return 0;
    if ((c->from_ms && e->t_ms < c->from_ms) || (c->to_ms && e->t_ms > c->to_ms))
        return 0;
    c->matched++;
    c->ring[c->head] = *e;
    c->head = (c->head + 1) % c->keep;
    if (c->n < c->keep)
        c->n++;
    return 0;
}

int gzpd_read_lines(const gz_sc_vault_t *v, int full, const gzpd_filter_t *f, size_t skip, size_t limit,
                    char ***lines, size_t *n, int *more, gzd_read_stats_t *st)
{
    collect_t c;
    gzpd_filter_t any;
    if (!f) {
        gzpd_filter_any(&any);
        f = &any;
    }
    const char *component = f->component, *type = f->type;
    memset(&c, 0, sizeof c);
    c.ids[0] = f->factory;
    c.ids[1] = f->lobby;
    c.ids[2] = f->channel;
    c.from_ms = f->from_ms;
    c.to_ms = f->to_ms;
    *lines = NULL;
    *n = 0;
    *more = 0;
    c.comp = c.type = -1;
    if (component && (c.comp = gzd_enum_index(gzd_component_names, component, strlen(component))) < 0)
        return 0; /* nothing matches an unknown name */
    if (type) {
        int t;
        for (t = 0; t < GZD_T__COUNT && strcmp(gzd_types[t].name, type); t++)
            ;
        if (t == GZD_T__COUNT)
            return 0;
        c.type = t;
    }
    if (!v || !P.data_dir || !limit)
        return -1;
    c.keep = skip + limit;
    c.ring = calloc(c.keep, sizeof *c.ring);
    uint8_t *dsk = gz_sc_salloc(32), dpk[32], chain[32], vault_id[16];
    if (!c.ring || !dsk || gz_sc_diag_keypair(v, dsk, dpk) != GZ_SC_OK) {
        free(c.ring);
        gz_sc_sfree(dsk);
        return -1;
    }
    gz_sc_vault_ids(v, chain, vault_id);
    GZP_SECRET("dsk", dsk, 32);
    int rc = gzd_read(P.data_dir, chain, vault_id, dsk, collect_cb, &c, st);
    gz_sc_sfree(dsk);
    if (rc != 0) {
        free(c.ring);
        return -1;
    }
    gzd_redact_t r, *rp = NULL;
    if (!full) {
        memset(&r, 0, sizeof r);
        gz_sc_random(r.key, sizeof r.key); /* one export key per answer: pseudonyms differ across answers */
        GZP_SECRET("export_key", r.key, sizeof r.key);
        if (c.n) {
            r.have_time = 1;
            r.first_t_ms = c.ring[(c.head + c.keep - c.n) % c.keep].t_ms; /* the oldest kept */
        }
        rp = &r;
    }
    size_t avail = c.n > skip ? c.n - skip : 0, out = 0;
    char **ls = calloc(avail ? avail : 1, sizeof *ls);
    char *buf = malloc(GZD_ENTRY_MAX * 4 + 1);
    if (!ls || !buf) {
        free(ls);
        free(buf);
        free(c.ring);
        return -1;
    }
    /* Newest first: the entry `skip` places before the newest, going back. */
    for (size_t i = 0; i < avail; i++) {
        size_t idx = (c.head + c.keep - 1 - skip - i) % c.keep;
        size_t len = gzd_format(&c.ring[idx], rp, buf, GZD_ENTRY_MAX * 4);
        if (!len || !(ls[out] = malloc(len + 1)))
            continue;
        memcpy(ls[out], buf, len);
        ls[out][len] = 0;
        out++;
    }
    if (rp)
        OPENSSL_cleanse(r.key, sizeof r.key);
    free(buf);
    free(c.ring);
    *lines = ls;
    *n = out;
    *more = c.matched > (uint64_t)(skip + limit);
    return 0;
}

int gzpd_erase(uint64_t *segments_deleted, uint64_t *bytes_freed)
{
    uint64_t seg0 = 0, seg1 = 0, b0, b1;
    *segments_deleted = *bytes_freed = 0;
    if (!P.data_dir)
        return -1;
    b0 = gzd_space_used(P.data_dir, &seg0);
    int rc = gzd_erase(P.data_dir);
    b1 = gzd_space_used(P.data_dir, &seg1);
    *segments_deleted = seg0 > seg1 ? seg0 - seg1 : 0;
    *bytes_freed = b0 > b1 ? b0 - b1 : 0;
    return rc;
}

void gzpd_free_lines(char **lines, size_t n)
{
    for (size_t i = 0; lines && i < n; i++)
        free(lines[i]);
    free(lines);
}

int gzpd_program_timed(void) { return P.on && P.until_mono != 0; }

int gzpd_mode_record(uint64_t *set_at, uint64_t *until, uint64_t *duration)
{
    /* Only a person's timed on stands across a restart (3.1 rule 2); a
     * command line's is for its run (diag-explain 10.3, U4). */
    int timed = P.on && P.source == GZD_SRC_PERSON && P.until_wall && P.duration && gzd_state() != GZD_STATE_FAILED;
    *set_at = timed ? P.set_at_wall : 0;
    *until = timed ? P.until_wall : 0;
    *duration = timed ? P.duration : 0;
    return timed;
}

int gzpd_program_journal(int have, int state, uint64_t set_at, uint64_t until, uint64_t duration, uint64_t rec_inc,
                         uint64_t incarnation, uint64_t now_wall, uint64_t now_mono)
{
    /* diag-explain 10.3, once per run, at the first start after an unlock;
     * every doubt falls toward off (the build default, or off). */
    if (P.journal_done)
        return GZPD_JOURNAL_NONE;
    P.journal_done = 1;
    if (P.flag >= 0)
        return GZPD_JOURNAL_NONE; /* rule 1: the command line decides for its run */
    if (!have || state != 1 || now_wall >= until)
        return GZPD_JOURNAL_NONE; /* step 1: the build default decides */
    if (incarnation == 0 || rec_inc != incarnation - 1) {
        gzp_log("diag-mode journal=ignored record_incarnation=%llu incarnation=%llu", (unsigned long long)rec_inc,
                (unsigned long long)incarnation);
        return GZPD_JOURNAL_IGNORED; /* step 2: not the start just before */
    }
    if (now_wall < set_at) {
        /* step 3: the clock is behind the choice: it cannot bound the time left */
        gzp_log("diag-mode journal=clock_behind");
        if (P.on) {
            P.until_mono = P.until_wall = 0;
            mode_entry(0, GZD_WHY_TIME_LIMIT); /* the last entry */
            gzd_stop();
            P.on = 0;
            printf("Diagnostic mode is off: its time limit cannot be checked.\n");
            fflush(stdout);
        }
        return GZPD_JOURNAL_OFF;
    }
    /* step 4: on, a person's, until the earlier of until (wall) and what is
     * left of it, at most the duration, of monotonic time from now */
    uint64_t left = until - now_wall;
    if (left > duration)
        left = duration;
    P.source = GZD_SRC_PERSON;
    P.until_wall = until;
    P.until_mono = now_mono + left;
    P.set_at_wall = set_at;
    P.duration = duration;
    gzp_log("diag-mode journal=kept left_ms=%llu", (unsigned long long)left);
    if (P.on) {
        mode_entry(1, GZD_WHY_UNLOCK);
        return GZPD_JOURNAL_ON;
    }
    if (!P.data_dir)
        return GZPD_JOURNAL_NONE;
    P.on = 1;
    if (writer_start(GZD_WHY_UNLOCK) != 0)
        return GZPD_JOURNAL_NONE;
    if (P.have_key)
        gzd_set_key(P.vault_id, P.dpk);
    printf("Diagnostic mode is on: a detailed record is kept on this device (%s).\n", "for a limited time");
    fflush(stdout);
    return GZPD_JOURNAL_ON;
}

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
    *state = failed ? "failed" : st == GZD_STATE_HOLDING ? "holding_until_unlock" : "writing";
    return 1;
}

#ifdef GZP_TEST_BUILD
static uint64_t key_secrets;
void gzpd_test_key_secret_count(void)
{
    key_secrets++;
}
#endif

void gzpd_program_stop(int why, uint64_t now_mono)
{
    gzpd_export_wipe_all(); /* 12.4: a stop wipes every export */
    if (!P.on)
        return;
    gzpf_summary_release((gzd_ref_t){0, 0}); /* a start's scan never decided: written as it is */
#ifdef GZP_TEST_BUILD
    gzpf_test_posix_print();
    printf("diag-keyport secret=%llu\n", (unsigned long long)key_secrets);
    fflush(stdout);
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

void gzpd_test_plant(void)
{
    /* The secret scan's planted controls (8.3): a fake secret, noted as a
     * secret, written once whole as a 32-byte kind and once 8 bytes of it as
     * a decimal u64. The scan must find both. */
    uint8_t fake[32];
    gzd_entry_t e;
    gz_sc_random(fake, sizeof fake);
    GZP_SECRET("planted", fake, sizeof fake);
    if (gzd_begin(&e, GZD_T_TEST_PLANTED, (gzd_ref_t){0, 0})) {
        uint64_t u = 0;
        for (int i = 0; i < 8; i++)
            u = u << 8 | fake[8 + i];
        gzd_hash(&e, fake);
        gzd_u64(&e, u);
        gzd_end(&e);
    }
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
    GZP_SECRET("dsk", dsk, 32);
    int rc = gzd_read(data_dir, chain, vault_id, dsk, print_entry, NULL, &st);
    gz_sc_sfree(dsk);
    printf("diag-stats segments=%llu unreadable=%llu entries=%llu invalid=%llu\n", (unsigned long long)st.segments,
           (unsigned long long)st.segments_unreadable, (unsigned long long)st.entries,
           (unsigned long long)st.entries_invalid);
    fflush(stdout);
    return rc;
}
#endif

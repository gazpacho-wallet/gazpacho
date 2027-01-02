/* SPDX-License-Identifier: MIT */
/* TEST ONLY: the fake backend. See fake_backend.h. Every answer has the shape
 * spec/local-api.md draft 4 gives; the numbers are invented but consistent
 * (the funding a draft needs, the digest of its terms, the fit of a lobby
 * against the conditions), so the interface can be wired against it. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <openssl/crypto.h>
#include <openssl/sha.h>

#include "fake_backend.h"
#include "fake_chain.h"
#include "gazpacho/api_exit.h"

#define LOBBY_ID "lob_7k2q"
#define LOBBY2_ID "lob_b19d"
#define HOST_LOBBY_ID "lob_4c08"
#define FACTORY_ID "fac_2d91"
#define SEAT_ID "a19c3b5e7d2f4c11"
#define HOST_KEY "02c7e1b2a4d6f8091a2b3c4d5e6f708192a3b4c5d6e7f8091a2b3c4d5e6f708192"
#define TIP 330437
#define HOST_FACTORY_ID "fac_h001"

/* the story's stages (member: m_stage; host: h_stage) and the member's outcome */
enum { MS_OPEN = 0, MS_READY_CHECK, MS_SIGNING, MS_FUNDING, MS_ACTIVE, MS_CANCELLED };
enum { MO_NONE = 0, MO_REFUSED, MO_UNFINISHED, MO_CANCELLED, MO_STARTED };

static int64_t free_sat(const gz_fake *f)
{
    return 42000000 - f->set_aside_sat - f->h_funded_sat;
}
/* change from a funding, not deep enough to use (18) */
static int64_t waiting_sat(const gz_fake *f) { return f->wallet_shows >= 4 ? 90000 : 0; }

/* anything to watch (11.2): the fixed picture's factory, or the story's */
static int watching(const gz_fake *f)
{
    if (!f->story) return f->has_factory;
    return f->m_stage == MS_FUNDING || f->m_stage == MS_ACTIVE || f->m_outcome == MO_UNFINISHED ||
           f->h_stage == MS_FUNDING || f->h_stage == MS_ACTIVE;
}

static const char *const TEST_WORDS[24] = {
    "abandon", "abandon", "abandon", "abandon", "abandon", "abandon", "abandon", "abandon",
    "abandon", "abandon", "abandon", "abandon", "abandon", "abandon", "abandon", "abandon",
    "abandon", "abandon", "abandon", "abandon", "abandon", "abandon", "abandon", "art"};

static int64_t now_s(gz_fake *f)
{
    return f->now_override ? f->now_override : (int64_t)time(NULL);
}

void gz_fake_init(gz_fake *f, int scenario)
{
    int i;
    memset(f, 0, sizeof *f);
    pthread_mutex_init(&f->mu, NULL);
    f->wallet = GZ_API_WALLET_NONE;
    f->chain_state = GZ_API_CHAIN_AGREE;
    f->cond_version = 7;
    f->fw_handle = 1;                    /* Slice 1.5: the funding has change to speed it up (15.7) */
    snprintf(f->setup_speed_up, sizeof f->setup_speed_up, "%s", "auto");
    f->setup_version = 1;
    f->cond_max_joining_fee_sat = 2000;
    f->cond_min_members = 20;
    f->cond_min_confirmations = 3;
    f->cond_max_fee_ppm = 1000;
    snprintf(f->cond_preset, sizeof f->cond_preset, "everyday");
    f->has_factory = 1;
    f->signing_pending = -1;
    f->signing_version = 2;
    if (scenario == GZ_FAKE_LOCKED) {
        f->wallet = GZ_API_WALLET_LOCKED;
        f->setup_ready = 1;
        f->pass_len = strlen(GZ_FAKE_PASSPHRASE);
        memcpy(f->pass, GZ_FAKE_PASSPHRASE, f->pass_len);
        for (i = 0; i < 24; i++) snprintf(f->words[i], sizeof f->words[i], "%s", TEST_WORDS[i]);
    }
}

static void engine_free(gz_fake *f);

void gz_fake_free(gz_fake *f)
{
    engine_free(f);
    pthread_mutex_destroy(&f->mu);
    OPENSSL_cleanse(f, sizeof *f);
}

static int pass_ok(gz_fake *f, const gz_api_pp_job *j)
{
    /* TEST ONLY: no key derivation, a constant-time comparison */
    return f->pass_len && j->passphrase_len == f->pass_len && CRYPTO_memcmp(j->passphrase, f->pass, f->pass_len) == 0;
}

/* storage 4.1's refusals, approximately (no NFC here: test-only) */
static const char *weak(const gz_api_pp_job *j, int64_t *len)
{
    size_t i, cps = 0;
    char low[1100];
    for (i = 0; i < j->passphrase_len; i++)
        if ((j->passphrase[i] & 0xc0) != 0x80) cps++;
    *len = (int64_t)cps;
    if (j->passphrase_len > 1024) return "too_long";
    if (cps < 15) return "too_short";
    for (i = 0; i < j->passphrase_len && i < sizeof low - 1; i++)
        low[i] = (char)(j->passphrase[i] >= 'A' && j->passphrase[i] <= 'Z' ? j->passphrase[i] + 32 : j->passphrase[i]);
    low[i] = 0;
    if (strcmp(low, "passwordpassword") == 0 || strcmp(low, "123456789012345") == 0) return "too_common";
    if (strncmp(low, "gazpacho", 8) == 0 && strspn(low + 8, "0123456789") == strlen(low + 8)) return "names_the_wallet";
    if (strstr(low, "abandon abandon abandon")) return "uses_the_words";
    return NULL;
}

/* Derivation thread: only derives (contract-v2 section 4). It reads what it
 * compares against and writes nothing but the job: every change of state is
 * made by pp_done on the loop thread, which the server skips for a job of an
 * older generation. */
static void pp_op(void *be, gz_api_pp_job *j)
{
    gz_fake *f = be;
    int i, delay;
    pthread_mutex_lock(&f->mu);
    delay = f->pp_delay_ms;                          /* a test switch, set from other threads */
    f->inside++;
    if (f->inside > f->max_inside) f->max_inside = f->inside;
    f->derivations++;
    pthread_mutex_unlock(&f->mu);
    if (delay) {
        struct timespec ts = {delay / 1000, (long)(delay % 1000) * 1000000L};
        nanosleep(&ts, NULL);
    }
    pthread_mutex_lock(&f->mu);
    j->result = GZ_API_PPR_OK;
    if (f->derivation_fails_next) {
        f->derivation_fails_next = 0;                    /* a test switch, not wallet state */
        j->result = GZ_API_PPR_NOT_CHECKED;
        goto out;
    }
    switch (j->op) {
    case GZ_API_PP_UNLOCK:
    case GZ_API_PP_CHECK:
        if (f->wallet == GZ_API_WALLET_NONE) { j->result = GZ_API_PPR_NO_WALLET; break; }
        if (!pass_ok(f, j)) { j->result = GZ_API_PPR_WRONG; break; }
        if (j->op == GZ_API_PP_UNLOCK && (f->files_behind_next || f->wallet == GZ_API_WALLET_FILES_BEHIND)) {
            j->result = GZ_API_PPR_FILES_BEHIND;
            j->reason = "behind";
        }
        break;
    case GZ_API_PP_CREATE:
    case GZ_API_PP_RESTORE: {
        int64_t len;
        const char *w;
        if (f->wallet != GZ_API_WALLET_NONE) { j->result = GZ_API_PPR_EXISTS; break; }
        w = weak(j, &len);
        if (w) {
            j->result = GZ_API_PPR_WEAK;
            j->reason = w;
            j->a = len;
            j->b = 15;
            break;
        }
        if (j->op == GZ_API_PP_RESTORE) {
            int bad = 0;
            for (i = 0; i < 24 && !bad; i++) {
                size_t k, n = strlen(j->words[i]);
                if (n < 3 || n > 8) bad = i + 1;
                for (k = 0; k < n && !bad; k++)
                    if (j->words[i][k] < 'a' || j->words[i][k] > 'z') bad = i + 1;
            }
            if (bad) { j->result = GZ_API_PPR_BAD_WORDS; j->reason = "position"; j->a = bad; break; }
            for (i = 0; i < 24; i++)
                if (strcmp(j->words[i], TEST_WORDS[i]) != 0) { j->result = GZ_API_PPR_BAD_WORDS; j->reason = "checksum"; }
            if (j->result != GZ_API_PPR_OK) break;
        }
        if (j->op == GZ_API_PP_CREATE)                   /* the new words, out (the "derived" product) */
            for (i = 0; i < 24; i++) snprintf(j->words[i], sizeof j->words[i], "%s", TEST_WORDS[i]);
        j->nwords = j->op == GZ_API_PP_CREATE ? 24 : 0;
        break;
    }
    case GZ_API_PP_REVEAL:
        if (!pass_ok(f, j)) { j->result = GZ_API_PPR_WRONG; break; }
        for (i = 0; i < 24; i++) snprintf(j->words[i], sizeof j->words[i], "%s", f->words[i]);
        j->nwords = 24;
        break;
    case GZ_API_PP_WORDS_CHECK:
        if (!pass_ok(f, j)) { j->result = GZ_API_PPR_WRONG; break; }
        for (i = 0; i < 3; i++) {
            int p = j->positions[i];
            if (p < 1 || p > 24 || strcmp(j->words[i], f->words[p - 1]) != 0) j->result = GZ_API_PPR_WORDS_DIFFER;
        }
        break;
    case GZ_API_PP_START_AS_RESTORE:
        if (f->wallet != GZ_API_WALLET_FILES_BEHIND) { j->result = GZ_API_PPR_NOT_FILES_BEHIND; break; }
        if (!pass_ok(f, j)) { j->result = GZ_API_PPR_WRONG; break; }
        break;
    default:
        j->result = GZ_API_PPR_NOT_CHECKED;
    }
    if (j->result == GZ_API_PPR_OK && f->fault_next &&
        (j->op == GZ_API_PP_CREATE || j->op == GZ_API_PP_RESTORE || j->op == GZ_API_PP_START_AS_RESTORE)) {
        j->result = GZ_API_PPR_DONE_WITH_FAULT;          /* storage GZ_SC_DONE_WITH_FAULT: in force */
        j->reason = "mark_file";
    }
out:
    f->inside--;
    pthread_mutex_unlock(&f->mu);
}

/* Loop thread: install what pp_op produced (the program writes its files and
 * starts the node here). */
static void pp_install(gz_fake *f, gz_api_pp_job *j);
static void pp_done(void *be, gz_api_pp_job *j)
{
    gz_fake *f = be;
    pthread_mutex_lock(&f->mu);
    f->installs++;
    if (j->result == GZ_API_PPR_DONE_WITH_FAULT) f->fault_next = 0;
    {
        int ok_like = j->result == GZ_API_PPR_DONE_WITH_FAULT;
        if (ok_like) j->result = GZ_API_PPR_OK;          /* installed as done ... */
        pp_install(f, j);
        if (ok_like) j->result = GZ_API_PPR_DONE_WITH_FAULT;   /* ... and reported with its warning */
    }
    pthread_mutex_unlock(&f->mu);
}

static void pp_install(gz_fake *f, gz_api_pp_job *j)
{
    int i;
    switch (j->op) {
    case GZ_API_PP_UNLOCK:
        if (j->result == GZ_API_PPR_FILES_BEHIND) {
            f->files_behind_next = 0;
            f->wallet = GZ_API_WALLET_FILES_BEHIND;
        } else if (j->result == GZ_API_PPR_OK) {
            f->wallet = GZ_API_WALLET_UNLOCKED;
        }
        break;
    case GZ_API_PP_CREATE:
    case GZ_API_PP_RESTORE:
        if (j->result != GZ_API_PPR_OK) break;
        if (j->passphrase_len > sizeof f->pass) break;
        memcpy(f->pass, j->passphrase, j->passphrase_len);
        f->pass_len = j->passphrase_len;
        for (i = 0; i < 24; i++) snprintf(f->words[i], sizeof f->words[i], "%s", TEST_WORDS[i]);
        if (j->op == GZ_API_PP_RESTORE) f->restoring = 1;
        f->wallet = GZ_API_WALLET_UNLOCKED;
        break;
    case GZ_API_PP_WORDS_CHECK:
        if (j->result == GZ_API_PPR_OK || j->result == GZ_API_PPR_WORDS_DIFFER) {
            int64_t t = now_s(f);
            int oldest = 0;
            /* the attempt is saved with the answer (12.3, 7.5) */
            for (i = 1; i < 3; i++)
                if (f->check_times[i] < f->check_times[oldest]) oldest = i;
            f->check_times[oldest] = t;
            if (j->result == GZ_API_PPR_OK) f->words_checked_at = t;
        }
        break;
    case GZ_API_PP_START_AS_RESTORE:
        if (j->result == GZ_API_PPR_OK) {
            f->wallet = GZ_API_WALLET_UNLOCKED;
            f->restoring = 1;
        }
        break;
    default:
        break;
    }
}

static int wallet_state(void *be)
{
    gz_fake *f = be;
    int w;
    pthread_mutex_lock(&f->mu);
    w = f->wallet;
    pthread_mutex_unlock(&f->mu);
    return w;
}

static int words_checks_left(void *be, int64_t now, int64_t *retry)
{
    gz_fake *f = be;
    int i, left = 3;
    int64_t oldest = 0;
    pthread_mutex_lock(&f->mu);
    for (i = 0; i < 3; i++)
        if (f->check_times[i] && now - f->check_times[i] < 86400) {
            left--;
            if (!oldest || f->check_times[i] < oldest) oldest = f->check_times[i];
        }
    pthread_mutex_unlock(&f->mu);
    *retry = left > 0 ? 0 : oldest + 86400 - now;
    return left;
}

/* ---- shapes ------------------------------------------------------------------------ */
static void date(gz_jw *w, const char *kind, int64_t height, const char *at_zero, const char *source,
                 const char *prov)
{
    int64_t left = height - TIP;
    gz_jw_obj(w);
    gz_jw_kstr(w, "kind", kind);
    gz_jw_kint(w, "due_height", height);
    gz_jw_kint(w, "blocks_left", left);
    gz_jw_kint(w, "due_at_estimate", 1794434400 + left * 600);
    gz_jw_key(w, "at_zero");
    gz_jw_obj(w);
    gz_jw_kstr(w, "code", at_zero);
    gz_jw_key(w, "needs");
    gz_jw_arr(w);
    gz_jw_end_arr(w);
    gz_jw_end_obj(w);
    gz_jw_kstr(w, "source", source);
    gz_jw_key(w, "provenance");
    gz_jw_obj(w);
    gz_jw_kstr(w, "code", prov);
    gz_jw_key(w, "inputs");
    gz_jw_obj(w);
    gz_jw_end_obj(w);
    gz_jw_end_obj(w);
    gz_jw_kstr(w, "state", left < 0 ? "passed" : left < 144 ? "soon" : "ok");
    gz_jw_end_obj(w);
}

static void hex_of(const char *seed, char out[65])
{
    unsigned char h[32];
    SHA256((const unsigned char *)seed, strlen(seed), h);
    {
        static const char x[] = "0123456789abcdef";
        int i;
        for (i = 0; i < 32; i++) { out[2 * i] = x[h[i] >> 4]; out[2 * i + 1] = x[h[i] & 15]; }
        out[64] = 0;
    }
}

static void range(gz_jw *w, const char *k, int64_t lo, int64_t hi)
{
    gz_jw_key(w, k);
    gz_jw_obj(w);
    gz_jw_kint(w, "min", lo);
    gz_jw_kint(w, "max", hi);
    gz_jw_end_obj(w);
}

/* 13.3, the host's terms */
static void terms(gz_jw *w, const char *seed, int64_t fee_lo, int64_t fee_now, int64_t fee_hi, int sealed,
                  int64_t target, int64_t minimum, int64_t chan)
{
    char fp[65], dg[65], shortfp[16];
    hex_of(seed, fp);
    snprintf(dg, sizeof dg, "%s", fp);
    dg[0] = 'd';
    snprintf(shortfp, sizeof shortfp, "%.4s\xe2\x80\xa6%.4s", fp, fp + 60);
    gz_jw_obj(w);
    if (sealed) gz_jw_kstr(w, "fingerprint", fp);
    else gz_jw_knull(w, "fingerprint");
    if (sealed) gz_jw_kstr(w, "fingerprint_short", shortfp);
    else gz_jw_knull(w, "fingerprint_short");
    gz_jw_key(w, "host");
    gz_jw_obj(w);
    gz_jw_kstr(w, "key", HOST_KEY);
    /* text by another party, with format characters the writer removes (5.6) */
    gz_jw_text(w, "alias", "Tomato\xe2\x80\xae Garden\xe2\x80\x8b", "host", 64);
    gz_jw_end_obj(w);
    gz_jw_kbool(w, "signatures_checked", sealed);
    gz_jw_key(w, "outer");
    gz_jw_obj(w);
    gz_jw_kstr(w, "chain", "signet");
    gz_jw_kstr(w, "profile", "standard");
    gz_jw_kint(w, "target", target);
    gz_jw_kint(w, "minimum", minimum);
    gz_jw_kint(w, "deadline_at", 1794441600);
    gz_jw_kstr(w, "on_shortfall", "cancel");
    gz_jw_kint(w, "ready_window_ms", 60000);
    gz_jw_kint(w, "signing_budget_ms", 600000);
    gz_jw_kint(w, "step_timeout_ms", 60000);
    gz_jw_kint(w, "lifetime_blocks", 4752);
    gz_jw_kint(w, "winddown_blocks", 432);
    gz_jw_knull(w, "claim_delay_blocks");
    gz_jw_kint(w, "channel_sat", chan);
    gz_jw_kint(w, "tree_feerate_sat_per_kvb", 100);
    gz_jw_kraw(w, "switches", "{\"names\":false,\"chat\":false,\"rule_requests\":false}");
    gz_jw_kraw(w, "shape", "[{\"max_members\":4,\"interior\":[],\"leaf\":\"one_member\"},"
                           "{\"max_members\":16,\"interior\":[4],\"leaf\":\"one_member\"}]");
    gz_jw_text(w, "description", "Weekdays only.\nSigned terms; <b>no</b> markup is ever rendered.", "host", 1000);
    gz_jw_end_obj(w);
    gz_jw_key(w, "ranges");
    gz_jw_obj(w);
    range(w, "joining_fee_sat", fee_lo, fee_hi);
    range(w, "fee_base_msat", 1000, 1000);
    range(w, "fee_ppm", 300, 800);
    gz_jw_end_obj(w);
    gz_jw_key(w, "current");
    gz_jw_obj(w);
    gz_jw_kint(w, "version", 3);
    gz_jw_kstr(w, "digest", dg);
    gz_jw_key(w, "values");
    gz_jw_obj(w);
    gz_jw_kint(w, "joining_fee_sat", fee_now);
    gz_jw_kint(w, "fee_base_msat", 1000);
    gz_jw_kint(w, "fee_ppm", 500);
    gz_jw_end_obj(w);
    gz_jw_end_obj(w);
    gz_jw_knull(w, "frozen");
    gz_jw_key(w, "derived");
    gz_jw_obj(w);
    gz_jw_kint(w, "exit_blocks", 864);
    gz_jw_kint(w, "depth", 2);
    gz_jw_kint(w, "funding_at_minimum_sat", minimum * chan * 3 / 2);
    gz_jw_kint(w, "funding_at_target_sat", target * chan * 3 / 2);
    gz_jw_end_obj(w);
    gz_jw_kraw(w, "reserved", "{\"receiving_room_fee_ppm\":null,\"joining_fee_chain_share\":null,"
                              "\"newcomer_seats_pct\":null,\"invitation_only\":null}");
    gz_jw_end_obj(w);
}

static const char *digest_of(const char *seed, char out[65])
{
    hex_of(seed, out);
    out[0] = 'd';
    return out;
}

/* 13.4 against the fake's conditions */
#define FAKE_EXIT_COST 10626   /* exit_cost's worst_sat: exit.md 5.10's T1-4 C_leave at 10 sat/vB */
#define FAKE_RESERVE 2337      /* the host reserve at the fake's planning rate: C_leaf at 10 sat/vB */
/* terms.md 4.2a ("reserve-refuse N"): the lobbies' terms hold a reserve of at most N (0: their factories carry
 * none), so a wallet that requires one does not fit; a seat already taken keeps its join's (the story's lob_7k2q). */
static int reserve_refused(const gz_fake *f)
{
    return f->cond_reserve && f->reserve_refuse && (f->reserve_zero ? 0 : FAKE_RESERVE) > f->reserve_most &&
           !(f->joined && !f->left);
}

/* How many of the two lobbies fit, for the conditions' summary: `reserve` is the setting asked about, `fee` the
 * joining-fee limit. A required reserve the lobbies cannot hold leaves only a seat already taken. */
static int fit_count(const gz_fake *f, int reserve, int64_t fee)
{
    if (reserve && f->reserve_refuse && (f->reserve_zero ? 0 : FAKE_RESERVE) > f->reserve_most)
        return f->joined && !f->left && fee >= 1500 ? 1 : 0;
    return fee >= 5000 ? 2 : fee >= 1500 ? 1 : 0;
}

static int fits(gz_fake *f, int64_t fee_hi)
{
    return fee_hi <= f->cond_max_joining_fee_sat && (!f->cond_max_exit_cost || FAKE_EXIT_COST <= f->cond_max_exit_cost) &&
           !reserve_refused(f);
}

static void fit(gz_jw *w, gz_fake *f, int64_t fee_lo, int64_t fee_now, int64_t fee_hi)
{
    int ok = fits(f, fee_hi);
    gz_jw_obj(w);
    gz_jw_kstr(w, "class", ok ? "fits" : "does_not_fit");
    gz_jw_kstr(w, "compared_with", "whole_range");
    gz_jw_kint(w, "conditions_version", f->cond_version);
    gz_jw_key(w, "rows");
    gz_jw_arr(w);
    gz_jw_obj(w);
    gz_jw_kstr(w, "term", "profile");
    gz_jw_kstr(w, "offered", "standard");
    gz_jw_kraw(w, "yours", "[\"safety\",\"standard\"]");
    gz_jw_kstr(w, "result", "fits");
    gz_jw_end_obj(w);
    gz_jw_obj(w);
    gz_jw_kstr(w, "term", "members");
    gz_jw_kraw(w, "offered", "{\"minimum\":30,\"target\":50}");
    gz_jw_kint(w, "yours", f->cond_min_members);
    gz_jw_kstr(w, "result", f->cond_min_members <= 30 ? "fits" : "fails");
    gz_jw_end_obj(w);
    gz_jw_obj(w);
    gz_jw_kstr(w, "term", "joining_fee_sat");
    gz_jw_key(w, "offered");
    gz_jw_obj(w);
    gz_jw_kint(w, "min", fee_lo);
    gz_jw_kint(w, "max", fee_hi);
    gz_jw_kint(w, "now", fee_now);
    gz_jw_end_obj(w);
    gz_jw_kint(w, "yours", f->cond_max_joining_fee_sat);
    gz_jw_kstr(w, "result", fee_hi <= f->cond_max_joining_fee_sat ? "fits" : "fails");
    gz_jw_end_obj(w);
    if (f->cond_max_exit_cost) {
        gz_jw_obj(w);
        gz_jw_kstr(w, "term", "max_exit_cost_sat");
        gz_jw_kint(w, "offered", FAKE_EXIT_COST);
        gz_jw_kint(w, "yours", f->cond_max_exit_cost);
        gz_jw_kstr(w, "result", FAKE_EXIT_COST <= f->cond_max_exit_cost ? "fits" : "fails");
        gz_jw_end_obj(w);
    }
    if (reserve_refused(f)) {      /* the program's row and its words (program/api_lobby.c) */
        gz_jw_obj(w);
        gz_jw_kstr(w, "term", "host_reserve_sat");
        gz_jw_kint(w, "offered", f->reserve_most);
        gz_jw_kint(w, "yours", FAKE_RESERVE);
        gz_jw_kstr(w, "result", "fails");
        gz_jw_kstr(w, "plain", f->reserve_most ? "the host reserve you require would take more than half your receiving room at "
                                                 "your planning rate"
                                               : "the host reserve you require cannot be kept in this lobby's factories");
        gz_jw_end_obj(w);
    }
    gz_jw_end_arr(w);
    gz_jw_kint(w, "counted_from", f->cond_min_members > 30 ? f->cond_min_members : 30);
    gz_jw_end_obj(w);
}

/* member_signing as the engine holds it: the story's, or auto in the fixed picture */
static int ms_auto(const gz_fake *f)
{
    return !f->story || f->member_signing == 1;
}

static const char *seat_name(gz_fake *f, const char *id);

/* The terms' seed of a lobby: a moved fee gives lob_7k2q a new digest (version 4). */
static const char *terms_seed(const gz_fake *f, const char *id)
{
    return f->story && f->m_terms_bump && strcmp(id, LOBBY_ID) == 0 ? LOBBY_ID "~v4" : id;
}

/* 14.1 terms_change: the host moved a value while Open */
static void terms_change(gz_jw *w, gz_fake *f, const char *id)
{
    if (!(f->story && f->m_terms_bump && strcmp(id, LOBBY_ID) == 0)) { gz_jw_knull(w, "terms_change"); return; }
    gz_jw_kraw(w, "terms_change", "{\"from_version\":3,\"to_version\":4,\"at\":1794434500,"
                                  "\"changes\":[{\"term\":\"joining_fee_sat\",\"from\":1000,\"to\":1400}],\"effect\":\"unreadied\"}");
}

/* 14.1 exit_cost (exit.md 5.10, S3): the worst-case exit cost the program
 * computes from the terms (core/tree gz_exit_cost). The fake shows exit.md
 * 5.10's T1-4 figures at R = 100 and r = 10,000 sat/kvB, and OD-16 (b)'s
 * display (terms.md 4.2a "The display"; core/tree gz_exit_cost_rates, the
 * figures of tests/program/test_exit_cost_json.c) with this fake's 500,000-sat
 * channel. A member's live factory (16.1, `live`) also has the figures at the
 * current rate, 2 sat/vB here; the program has no fee estimate yet (null). */
#define FAKE_EXIT_COST_RATES "\"by_rate\":[" \
    "{\"feerate\":1000,\"end_date_own_leaf_sat\":0,\"end_date_own_leaf_pinned_sat\":1221,\"end_date_shared_sat\":0,\"leave_now_sat\":137,\"leave_now_pinned_sat\":5138}," \
    "{\"feerate\":10000,\"end_date_own_leaf_sat\":2337,\"end_date_own_leaf_pinned_sat\":11680,\"end_date_shared_sat\":2337,\"leave_now_sat\":15306,\"leave_now_pinned_sat\":51306}," \
    "{\"feerate\":50000,\"end_date_own_leaf_sat\":11737,\"end_date_own_leaf_pinned_sat\":58360,\"end_date_shared_sat\":11737,\"leave_now_sat\":78186,\"leave_now_pinned_sat\":256426}]"
/* reserve: 0 none required; 1 required, 2,337 sat; 2 required and 0 at the planning rate ("reserve-zero",
 * D-hostres-3: the room is whole); -1 none, and required since this seat's join */
static void exit_cost_live(gz_jw *w, int live, int reserve)
{
    char buf[3072];
    snprintf(buf, sizeof buf,
             "{\"capacity_sat\":500000,\"exit_fee_rate\":100,\"host_prepaid_sat\":64,"
             "\"planning_feerate\":10000,\"depth\":2,\"at_end_date_sat\":5100,"
             "\"at_end_date_pinned_sat\":23100,\"leave_alone_sat\":10626,"
             "\"leave_alone_pinned_sat\":46626,\"worst_sat\":10626,\"commitment_included\":false,"
             "\"end_date_own_leaf_sat\":2337,\"end_date_own_leaf_pinned_sat\":11680,\"end_date_shared_sat\":2337,"
             "\"shared_members\":4,\"leave_now_sat\":15306,\"leave_now_pinned_sat\":51306,\"receiving_room_sat\":500000,"
             "\"receiving_room_with_reserve_sat\":%d,\"host_reserve_sat\":%d,\"host_reserve_required\":%s,\"host_reserve_after_join\":%s,\"fee_paid_from\":\"member\","
             "\"fees_can_change\":true," FAKE_EXIT_COST_RATES ",%s,\"plain\":[]}",
             reserve == 2 ? 500000 : 497663, reserve == 1 ? 2337 : 0, reserve > 0 ? "true" : "false",
             reserve < 0 ? "true" : "false",
             live ? "\"now\":{\"feerate\":2000,\"end_date_own_leaf_sat\":457,\"end_date_own_leaf_pinned_sat\":2345,"
                    "\"end_date_shared_sat\":457,\"leave_now_sat\":2730,\"leave_now_pinned_sat\":10282}"
                  : "\"now\":null,\"now_missing\":\"no_fee_estimate\"");
    gz_jw_kraw(w, "exit_cost", buf);
}

static int seat_reserve(const gz_fake *f) { return f->seat_reserve ? f->seat_reserve : f->cond_reserve ? -1 : 0; }

/* a joined seat's reserve is its join's; a lobby not joined shows the setting's (terms.md 4.2a) */
static void exit_cost(gz_jw *w, const gz_fake *f, const char *id)
{
    int seated = strcmp(id, LOBBY_ID) == 0 && f->joined && !f->left;
    exit_cost_live(w, 0, seated ? seat_reserve(f) : f->cond_reserve ? 1 + f->reserve_zero : 0);
}

/* 14.1 you.gate: the gate this seat uses (14.3) */
static void gate_json(gz_jw *w, gz_fake *f, const char *id)
{
    int first = strcmp(id, LOBBY_ID) == 0, open = first ? f->gate1 : f->gate2;
    int64_t at = first ? f->gate1_at : f->gate2_at;
    char dg[65];
    if (strcmp(seat_name(f, id), "none") == 0) { gz_jw_knull(w, "gate"); return; }
    gz_jw_key(w, "gate");
    gz_jw_obj(w);
    gz_jw_kstr(w, "kind", ms_auto(f) ? "none" : "per_lobby");
    gz_jw_kstr(w, "state", ms_auto(f) || open ? "open" : "closed");
    if (!ms_auto(f) && open) gz_jw_kstr(w, "opened_for_digest", digest_of(terms_seed(f, id), dg));
    else gz_jw_knull(w, "opened_for_digest");
    if (at) gz_jw_kint(w, "since_at", at);
    else gz_jw_knull(w, "since_at");
    gz_jw_end_obj(w);
}

/* 14.6 in Slice 1: only what this member's own program saw, unsigned */
static void accountability(gz_jw *w, gz_fake *f, const char *id)
{
    gz_jw_key(w, "accountability");
    gz_jw_obj(w);
    gz_jw_kstr(w, "source", "own_view");
    gz_jw_kint(w, "as_of_at", now_s(f));
    gz_jw_kbool(w, "signed", f->acc_counts == 2);
    if (f->acc_counts)                                 /* the test cases of 14.6: unsigned (never shown) and signed */
        gz_jw_kraw(w, "counts", "{\"seats_ever\":41,\"left\":3,\"removed_by_host\":1,\"refused_at_check\":1,"
                                "\"not_answering\":0,\"swapped_in\":0}");
    else
        gz_jw_knull(w, "counts");
    gz_jw_key(w, "removal_reasons");
    gz_jw_arr(w);
    if (strcmp(id, LOBBY_ID) == 0 && f->m_removed) {
        gz_jw_obj(w);
        gz_jw_text(w, "reason", "did not answer for an hour", "host", 200);
        gz_jw_kint(w, "count", 1);
        gz_jw_end_obj(w);
    }
    gz_jw_end_arr(w);
    gz_jw_knull(w, "your_receipt");
    gz_jw_kraw(w, "contradictions", "[]");
    gz_jw_end_obj(w);
}

static const char *seat_name(gz_fake *f, const char *id)
{
    if (strcmp(id, LOBBY_ID) != 0) {
        if (!f->story || strcmp(id, LOBBY2_ID) != 0) return "none";
        if (f->joining_answer == 2) return "joining";
        if (f->left2) return "left";
        if (!f->joined2) return "none";
        return f->ready2 ? "ready" : "joined_not_ready";
    }
    if (f->joining_answer == 1) return "joining";
    if (f->m_removed) return "removed";
    if (f->left) return "left";
    if (!f->joined) return "none";
    if (f->story && f->m_stage >= MS_SIGNING && f->m_stage <= MS_ACTIVE) return "chosen";
    return f->ready ? "ready" : "joined_not_ready";
}

/* ---- the interface's story (TEST ONLY; gz-api-fake --story) ----------------------------------
 * The same shapes as the fixed picture, with the lobbies' stages, the member's
 * round and outcome, the funding and the factories taken from the story's
 * state, which gz_fake_cmd moves on. */
static const char *const M_STAGE[] = {"open", "ready_check", "signing", "funding", "active", "cancelled"};
#define FUNDING_TXID "9f1c2a7e5d3b4c6a8e0f1d2c3b4a59687766554433221100ffeeddccbbaa9988"

static const char *funding_state(int conf)
{
    return conf == 0 ? "broadcast" : conf < 3 ? "confirming" : "buried";
}

/* The failures of the story's refusal: a number; a list and a range (profiles,
 * payment_sizes_sat, 13.1); or none (a safety check). */
#define LIST_FAILURES "[{\"condition\":\"profiles\",\"yours\":[\"safety\",\"standard\"],\"offered\":\"starter\"}," \
                      "{\"condition\":\"payment_sizes_sat\",\"yours\":{\"min\":100,\"max\":200000},\"offered\":{\"min\":1000,\"max\":500000}}]"
static void refusal_failures(const gz_fake *f, char *buf, size_t n)
{
    if (f->m_refuse_kind == 1) snprintf(buf, n, "%s", LIST_FAILURES);
    else if (f->m_refuse_kind == 2) snprintf(buf, n, "[]");
    else snprintf(buf, n, "[{\"condition\":\"min_members\",\"yours\":%lld,\"offered\":18}]", (long long)f->cond_min_members);
}

/* 14.1 round: the member's creation round, with the program's own checks */
static void story_round(gz_jw *w, gz_fake *f)
{
    static const char *const RS[] = {"", "checking", "nonces_sent", "signed", "awaiting_funding", "unfinished",
                                     "aborted", "live"};
    int refused = f->m_outcome == MO_REFUSED;
    int sent = f->m_round >= 3 && f->m_round != 6;
    gz_jw_obj(w);
    gz_jw_kstr(w, "state", RS[f->m_round]);
    gz_jw_kint(w, "attempt", 1);
    gz_jw_key(w, "signatures");
    gz_jw_obj(w);
    gz_jw_kint(w, "done", !sent ? 0 : f->m_round == 3 || f->m_round == 5 ? 11 : 17);
    gz_jw_kint(w, "of", 17);
    gz_jw_end_obj(w);
    if (sent) gz_jw_kint(w, "sent_at", 1794434404);
    else gz_jw_knull(w, "sent_at");
    if (sent) gz_jw_kint(w, "last_heard_at", 1794434404);
    else gz_jw_knull(w, "last_heard_at");
    gz_jw_kint(w, "checked_to_height", TIP);
    if (f->m_round == 5) {
        gz_jw_key(w, "unfinished_deadline");
        date(w, "unfinished_deadline", TIP + 36, "round_abandoned", "worked_out", "signing_budget_from_sent");
    } else {
        gz_jw_knull(w, "unfinished_deadline");
    }
    gz_jw_key(w, "checks");
    gz_jw_arr(w);
    gz_jw_raw(w, "{\"check\":\"fingerprint_same\",\"ok\":true}");
    gz_jw_raw(w, "{\"check\":\"frozen_values_inside_limits\",\"ok\":true}");
    gz_jw_raw(w, refused && f->m_refuse_kind != 2 ? "{\"check\":\"tree_inside_conditions\",\"ok\":false,\"params\":{\"members\":18}}"
                                                   : "{\"check\":\"tree_inside_conditions\",\"ok\":true,\"params\":{\"members\":30}}");
    gz_jw_raw(w, refused && f->m_refuse_kind == 2 ? "{\"check\":\"safety_checks\",\"ok\":false}" : "{\"check\":\"safety_checks\",\"ok\":true}");
    gz_jw_end_arr(w);
    gz_jw_end_obj(w);
}

static void story_funding(gz_jw *w, int conf, int64_t amount)
{
    gz_jw_obj(w);
    gz_jw_kstr(w, "txid", FUNDING_TXID);
    gz_jw_kstr(w, "state", funding_state(conf));
    gz_jw_kint(w, "confirmations", conf);
    gz_jw_kint(w, "needed", 3);
    gz_jw_key(w, "deadline");
    date(w, "funding_deadline", TIP + 36, "round_abandoned", "worked_out", "ack_height_plus_deadline");
    gz_jw_kint(w, "amount_sat", amount);
    gz_jw_end_obj(w);
}

static void s15_waiting(gz_jw *w, gz_fake *f);
static void s15_speed_up(gz_jw *w, gz_fake *f);

static void story_lobby(gz_jw *w, gz_fake *f, const char *id, int row)
{
    int first = strcmp(id, LOBBY_ID) == 0;
    int in = first ? f->joined : f->joined2, rdy = in && (first ? f->ready : f->ready2);
    int gone = first ? f->left : f->left2;
    int started = first && (f->m_stage == MS_FUNDING || f->m_stage == MS_ACTIVE);
    int64_t lo = first ? 500 : 3000, now = first ? 1000 : 4000, hi = first ? 1500 : 5000;
    char fp[65];
    hex_of(id, fp);
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", id);
    gz_jw_kstr(w, "fingerprint", fp);
    gz_jw_text(w, "name", first ? "Tomato Garden, daily factory" : "Basil Corner <script>alert(1)</script>", "host", 120);
    gz_jw_key(w, "host");
    gz_jw_obj(w);
    gz_jw_kstr(w, "key", HOST_KEY);
    gz_jw_text(w, "alias", "Tomato Garden", "host", 64);
    gz_jw_kstr(w, "address", "tomato.example:9735");
    gz_jw_knull(w, "record");
    gz_jw_end_obj(w);
    gz_jw_kstr(w, "source", "direct_query");
    gz_jw_kbool(w, "listed", 1);
    gz_jw_kstr(w, "stage", first ? M_STAGE[f->m_stage] : "open");
    if (!row) {
        gz_jw_key(w, "terms");
        terms(w, terms_seed(f, id), lo, first && f->m_terms_bump ? 1400 : now, hi, 1, 50, 30, 500000);
    }
    gz_jw_key(w, "fit");
    fit(w, f, lo, now, hi);
    gz_jw_key(w, "start_rule");
    gz_jw_obj(w);
    gz_jw_kint(w, "target", 50);
    gz_jw_kint(w, "minimum", 30);
    gz_jw_key(w, "deadline");
    date(w, "lobby_starts_by", TIP + 12, "lobby_applies_start_rule", "signed_term", "term_start_plus_life");
    gz_jw_kstr(w, "on_shortfall", "cancel");
    gz_jw_end_obj(w);
    gz_jw_key(w, "counts");
    gz_jw_obj(w);
    gz_jw_kint(w, "joined", 29 + (in ? 1 : 0));
    gz_jw_kint(w, "ready", 29 + (rdy ? 1 : 0));
    gz_jw_end_obj(w);
    gz_jw_key(w, "you");
    gz_jw_obj(w);
    gz_jw_kstr(w, "seat", seat_name(f, id));
    gate_json(w, f, id);
    if (!row) {
        if (rdy) gz_jw_kint(w, "ready_for_version", 3);
        else gz_jw_knull(w, "ready_for_version");
        gz_jw_kbool(w, "counted", rdy);
        if (in) gz_jw_kint(w, "conditions_copied_at", 1794427320);
        else gz_jw_knull(w, "conditions_copied_at");
        gz_jw_text(w, "appear_as", "Lemon-39", "you", 64);
        gz_jw_knull(w, "standby");
        if (first && f->m_outcome == MO_REFUSED) {
            gz_jw_key(w, "outcome");
            gz_jw_obj(w);
            gz_jw_kstr(w, "code", "refused_at_check");
            char fl[400];
            gz_jw_kstr(w, "which", f->m_refuse_kind == 2 ? "safety_check" : "conditions");
            refusal_failures(f, fl, sizeof fl);
            gz_jw_kraw(w, "failures", fl);
            gz_jw_end_obj(w);
        } else if (first && f->m_outcome == MO_UNFINISHED) {
            gz_jw_kraw(w, "outcome", "{\"code\":\"signing_unfinished\",\"cancel_received\":null}");
        } else if (first && f->m_outcome == MO_CANCELLED) {
            gz_jw_kraw(w, "outcome", "{\"code\":\"cancelled\",\"reason\":\"deadline_below_minimum\",\"not_your_doing\":true}");
        } else if (first && f->m_outcome == MO_STARTED) {
            gz_jw_kraw(w, "outcome", "{\"code\":\"started\"}");
        } else if (first && f->m_removed) {
            gz_jw_kraw(w, "outcome", "{\"code\":\"removed\"}");
        } else if (gone) {
            gz_jw_kraw(w, "outcome", "{\"code\":\"left\",\"reason\":\"user\"}");
        } else {
            gz_jw_knull(w, "outcome");
        }
    }
    gz_jw_end_obj(w);
    if (!row) {
        if (first && f->m_round) {
            gz_jw_key(w, "round");
            story_round(w, f);
        } else {
            gz_jw_knull(w, "round");
        }
        if (started) {
            gz_jw_key(w, "funding");
            story_funding(w, f->m_conf, 22500000);
            gz_jw_kstr(w, "factory_id", FACTORY_ID);
            if (f->m_stage == MS_FUNDING && f->fw_level) {   /* 15.7: the member reads the waiting status */
                gz_jw_key(w, "waiting");
                s15_waiting(w, f);
            }
        } else {
            gz_jw_knull(w, "funding");
            gz_jw_knull(w, "factory_id");
        }
        gz_jw_knull(w, "members");
        terms_change(w, f, id);
        exit_cost(w, f, id);
        accountability(w, f, id);
    } else {
        gz_jw_kint(w, "channel_sat", 500000);
        range(w, "joining_fee_sat", lo, hi);
        gz_jw_kint(w, "exit_blocks", 864);
    }
    gz_jw_end_obj(w);
}

static void story_host_lobby(gz_jw *w, gz_fake *f)
{
    static const char *const HR[] = {"", "collecting_nonces", "collecting_signatures", "complete", "funding", "funded"};
    static const char *const NAMES[] = {"Fig-12", "Plum-3", "Olive-27", "Pear-8", "Lime-41", "Kiwi-5", "Date-19", "Rose-2"};
    char fp[65], sid[24];
    int i, shown = f->h_ready > 8 ? 8 : f->h_ready;
    int open = !f->host_cancelled && f->h_stage == MS_OPEN;
    int can = open && f->h_ready >= f->h_minimum;
    hex_of(HOST_LOBBY_ID, fp);
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", HOST_LOBBY_ID);
    gz_jw_kstr(w, "fingerprint", fp);
    gz_jw_text(w, "name", f->h_name, "you", 120);
    gz_jw_kstr(w, "stage", f->host_cancelled ? "cancelled" : M_STAGE[f->h_stage]);
    gz_jw_key(w, "terms");
    terms(w, HOST_LOBBY_ID, 500, 1000, 1500, 1, f->h_target, f->h_minimum, f->h_channel);
    gz_jw_key(w, "counts");
    gz_jw_obj(w);
    gz_jw_kint(w, "joined", f->h_ready);
    gz_jw_kint(w, "ready", f->h_ready - (open ? f->h_locked : 0));
    gz_jw_kint(w, "locked", open ? f->h_locked : 0);
    gz_jw_end_obj(w);
    gz_jw_kbool(w, "can_start_now", can);
    gz_jw_key(w, "start_blocked_by");
    gz_jw_arr(w);
    if (open && !can) gz_jw_str(w, "below_minimum");
    gz_jw_end_arr(w);
    gz_jw_key(w, "funding");
    gz_jw_obj(w);
    gz_jw_kint(w, "needed_at_minimum_sat", f->h_minimum * f->h_channel * 3 / 2);
    gz_jw_kint(w, "needed_at_target_sat", f->h_target * f->h_channel * 3 / 2);
    gz_jw_kint(w, "set_aside_sat", f->set_aside_sat);
    gz_jw_kint(w, "wallet_free_sat", free_sat(f));
    gz_jw_end_obj(w);
    gz_jw_key(w, "seats");
    gz_jw_arr(w);
    for (i = 0; i < shown; i++) {
        if (i == 0) snprintf(sid, sizeof sid, "%s", SEAT_ID);
        else snprintf(sid, sizeof sid, "b%015d", i);
        gz_jw_obj(w);
        gz_jw_kstr(w, "seat", sid);
        gz_jw_text(w, "name", NAMES[i], "member", 64);
        gz_jw_kstr(w, "state", f->h_stage >= MS_SIGNING ? "chosen" : open && i < f->h_locked ? "locked" : "ready");
        gz_jw_kint(w, "joined_at", 1794427000 + i * 60);
        gz_jw_kbool(w, "can_remove", open);
        gz_jw_end_obj(w);
    }
    if (f->h_left_seen) {                              /* a member that left at its own check, as the host sees it */
        gz_jw_obj(w);
        gz_jw_kstr(w, "seat", "c000000000000001");
        gz_jw_text(w, "name", "Sage-7", "member", 64);
        gz_jw_kstr(w, "state", "left");
        gz_jw_kint(w, "joined_at", 1794427900);
        gz_jw_kbool(w, "can_remove", 0);
        gz_jw_end_obj(w);
    }
    gz_jw_end_arr(w);
    gz_jw_knull(w, "standby");
    if (f->h_round) {
        gz_jw_key(w, "round");
        gz_jw_obj(w);
        gz_jw_kstr(w, "state", HR[f->h_round]);
        gz_jw_kint(w, "attempt", f->h_left_seen ? 2 : 1);
        gz_jw_kint(w, "answered", f->h_round == 1 ? f->h_ready / 2 : f->h_ready);
        gz_jw_kint(w, "of", f->h_ready);
        gz_jw_kint(w, "silent", 0);
        gz_jw_end_obj(w);
    } else {
        gz_jw_knull(w, "round");
    }
    gz_jw_kraw(w, "listing", "{\"published\":[\"direct_query\"],\"renew_by\":null}");
    if (f->h_stage == MS_FUNDING || f->h_stage == MS_ACTIVE) {
        gz_jw_key(w, "funding_tx");
        gz_jw_obj(w);
        gz_jw_kstr(w, "txid", FUNDING_TXID);
        gz_jw_kstr(w, "state", funding_state(f->h_conf));
        gz_jw_kint(w, "confirmations", f->h_conf);
        gz_jw_kint(w, "needed", 3);
        gz_jw_kint(w, "broadcast_at", 1794434410);
        gz_jw_end_obj(w);
        gz_jw_kstr(w, "factory_id", HOST_FACTORY_ID);
        if (f->h_stage == MS_FUNDING && f->fw_level) {   /* 15.7: a stuck funding */
            gz_jw_key(w, "waiting");
            s15_waiting(w, f);
            gz_jw_key(w, "speed_up");
            s15_speed_up(w, f);
        }
    } else {
        gz_jw_knull(w, "funding_tx");
        gz_jw_knull(w, "factory_id");
    }
    gz_jw_end_obj(w);
}

/* 16.1: the member's factory, or (host) the one this program funded */
static void story_factory(gz_jw *w, gz_fake *f, int row, int host)
{
    int live = (host ? f->h_stage : f->m_stage) == MS_ACTIVE, conf = host ? f->h_conf : f->m_conf;
    int64_t members = host ? f->h_ready : 30, chan = host ? f->h_channel : 500000;
    const char *fid = host ? HOST_FACTORY_ID : FACTORY_ID;
    char fp[65];
    hex_of(fid, fp);
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", fid);
    gz_jw_kstr(w, "fingerprint", fp);
    gz_jw_kstr(w, "lobby_id", host ? HOST_LOBBY_ID : LOBBY_ID);
    if (host) gz_jw_text(w, "name", f->h_name, "you", 120);
    else gz_jw_text(w, "name", "Tomato Garden, factory 12", "host", 120);
    gz_jw_kstr(w, "role", host ? "host" : "member");
    gz_jw_kstr(w, "state", live ? "live" : "awaiting_funding");
    gz_jw_kint(w, "members", members);
    if (!row) {
        gz_jw_key(w, "host");
        gz_jw_obj(w);
        gz_jw_kstr(w, "key", HOST_KEY);
        gz_jw_text(w, "alias", host ? f->h_name : "Tomato Garden", host ? "you" : "host", 64);
        gz_jw_kstr(w, "link", "connected");
        gz_jw_kint(w, "last_heard_at", 1794434390);
        gz_jw_end_obj(w);
        gz_jw_key(w, "terms");
        terms(w, fid, 1000, 1000, 1000, 1, host ? f->h_target : 50, host ? f->h_minimum : 30, chan);
        if (host) gz_jw_knull(w, "saved_copy_activity_id");
        else gz_jw_kstr(w, "saved_copy_activity_id", "act_2002");
        gz_jw_key(w, "funding");
        gz_jw_obj(w);
        gz_jw_kstr(w, "txid", FUNDING_TXID);
        gz_jw_kint(w, "vout", 0);
        gz_jw_kint(w, "amount_sat", members * chan * 3 / 2);
        gz_jw_kstr(w, "state", funding_state(conf));
        gz_jw_kint(w, "confirmations", conf);
        gz_jw_kint(w, "needed", 3);
        gz_jw_kint(w, "height", TIP - 1);
        gz_jw_end_obj(w);
        if (host)
            gz_jw_kraw(w, "tree", "{\"depth\":1,\"levels\":[{\"kind\":\"fixed\",\"width\":4}],\"path\":null,\"leaf\":\"one_member\"}");
        else
            gz_jw_kraw(w, "tree", "{\"depth\":2,\"levels\":[{\"kind\":\"fixed\",\"width\":4},{\"kind\":\"fixed\",\"width\":2}],"
                                  "\"path\":[{\"level\":1,\"index\":1,\"of\":4,\"members_below\":13},"
                                  "{\"level\":2,\"index\":0,\"of\":2,\"members_below\":1}],\"leaf\":\"one_member\"}");
        gz_jw_knull(w, "channel");                      /* Slice 1: no channels (16.1) */
        gz_jw_knull(w, "channels");
        gz_jw_key(w, "dates");
        gz_jw_arr(w);
        if (!live) date(w, "funding_deadline", TIP + 144, "round_abandoned", "worked_out", "ack_height_plus_deadline");
        date(w, "factory_ends", TIP + 4752, "factory_end_rule_applies", "signed_term", "term_start_plus_life");
        gz_jw_end_arr(w);
        gz_jw_knull(w, "exit");
        if (!host && live) exit_cost_live(w, 1, seat_reserve(f));        /* OD-16 (b): the member's own figures, with the current rate */
        else gz_jw_knull(w, "exit_cost");
        gz_jw_knull(w, "exit_progress");
        gz_jw_knull(w, "move");
        gz_jw_knull(w, "unfinished_round");
        gz_jw_kraw(w, "trouble", "[]");
        if (host) {
            gz_jw_key(w, "host_view");
            gz_jw_obj(w);
            gz_jw_kint(w, "funded_sat", members * chan * 3 / 2);
            gz_jw_kint(w, "members_online", members);
            gz_jw_kint(w, "members_moved", 0);
            gz_jw_kint(w, "fee_funds_ready_sat", 0);
            gz_jw_kraw(w, "deadlines", "[]");
            gz_jw_key(w, "tree");
            gz_jw_obj(w);
            gz_jw_kint(w, "depth", 1);
            gz_jw_kraw(w, "levels", "[{\"kind\":\"fixed\",\"width\":4}]");
            gz_jw_kint(w, "leaves", members);
            gz_jw_kstr(w, "leaf", "one_member");
            gz_jw_kint(w, "members", members);
            gz_jw_end_obj(w);
            gz_jw_end_obj(w);
        } else {
            gz_jw_knull(w, "host_view");
        }
    }
    gz_jw_end_obj(w);
}

/* 19: what the story has done so far, newest first (before the fixed picture's two entries) */
static void story_activity(gz_jw *w, gz_fake *f)
{
#define ENTRY_C(id, kind, lob, fac, who, rule, params, copy) \
    gz_jw_raw(w, "{\"id\":\"" id "\",\"at\":1794434400,\"kind\":\"" kind "\",\"lobby_id\":" lob ",\"factory_id\":" fac \
                 ",\"who_decided\":\"" who "\",\"rule\":" rule ",\"params\":" params ",\"has_saved_copy\":" copy "}")
#define ENTRY(id, kind, lob, fac, who, rule, params) ENTRY_C(id, kind, lob, fac, who, rule, params, "false")
    if (f->h_stage == MS_ACTIVE)
        ENTRY("act_2106", "factory_live", "\"" HOST_LOBBY_ID "\"", "\"" HOST_FACTORY_ID "\"", "the_chain",
              "{\"code\":\"confirmations_required\",\"params\":{}}", "{}");
    if (f->h_stage == MS_FUNDING || f->h_stage == MS_ACTIVE)
        ENTRY("act_2105", "funded", "\"" HOST_LOBBY_ID "\"", "\"" HOST_FACTORY_ID "\"", "the_app",
              "{\"code\":\"host_funding_auto\",\"params\":{}}", "{}");
    if (f->host_open)
        ENTRY("act_2104", "lobby_opened", "\"" HOST_LOBBY_ID "\"", "null", "you", "null", "{}");
    if (f->m_outcome == MO_STARTED)
        ENTRY("act_2006", "factory_live", "\"" LOBBY_ID "\"", "\"" FACTORY_ID "\"", "the_chain",
              "{\"code\":\"confirmations_required\",\"params\":{}}", "{}");
    if (f->m_stage == MS_FUNDING || f->m_stage == MS_ACTIVE)
        ENTRY("act_2005", "signed", "\"" LOBBY_ID "\"", "\"" FACTORY_ID "\"", "the_app",
              "{\"code\":\"joining_was_consent\",\"params\":{}}", "{}");
    if (f->m_outcome == MO_UNFINISHED)
        ENTRY("act_2004", "signing_unfinished", "\"" LOBBY_ID "\"", "null", "the_app", "null", "{}");
    if (f->m_outcome == MO_CANCELLED)
        ENTRY("act_2003", "lobby_cancelled", "\"" LOBBY_ID "\"", "null", "the_host",
              "{\"code\":\"start_rule\",\"params\":{}}", "{\"reason\":\"deadline_below_minimum\"}");
    if (f->m_outcome == MO_REFUSED) {
        char e[900], fl[400];
        refusal_failures(f, fl, sizeof fl);
        snprintf(e, sizeof e,
                 "{\"id\":\"act_2001\",\"at\":1794434400,\"kind\":\"refused\",\"lobby_id\":\"" LOBBY_ID "\","
                 "\"factory_id\":null,\"who_decided\":\"the_app\","
                 "\"rule\":{\"code\":\"my_conditions\",\"params\":{\"conditions_version\":%lld}},"
                 "\"params\":{\"failures\":%s,"
                 "\"nothing_signed\":true},\"has_saved_copy\":true}",
                 (long long)f->cond_version, fl);
        gz_jw_raw(w, e);
    }
    if (f->joined || f->m_outcome != MO_NONE || f->m_stage != MS_OPEN)
        ENTRY_C("act_2002", "joined", "\"" LOBBY_ID "\"", "null", "you",
                "{\"code\":\"joining_was_consent\",\"params\":{}}", "{}", "true");
#undef ENTRY
#undef ENTRY_C
}

/* An attention item's lobby_role (11.4): the fake hosts HOST_LOBBY_ID and is a member of the others. */
static const char *fake_role_of(const char *lob)
{
    return !lob ? NULL : strcmp(lob, HOST_LOBBY_ID) == 0 ? "hosted" : "joined";
}

/* 11: what the story adds to the status facts. The strings live in f->st_buf. */
static void story_status(gz_fake *f, gz_api_status_facts *s)
{
    gz_jw jw;
    const char *nd = NULL;
    int64_t nd_height = 0;
    int m_in = f->m_stage == MS_FUNDING || f->m_stage == MS_ACTIVE, h_in = f->h_stage == MS_FUNDING || f->h_stage == MS_ACTIVE;
    s->has_something_to_watch = watching(f);
    s->factories_watched = (m_in ? 1 : 0) + (h_in ? 1 : 0);
    s->hosted_factories_sat = f->h_funded_sat;
    s->hosting_json = NULL;
    if (f->host_open && !f->host_cancelled) {
        snprintf(f->st_buf[0], sizeof f->st_buf[0], "{\"lobbies_open\":%d,\"factories\":%d,\"next_date\":null}",
                 h_in ? 0 : 1, h_in ? 1 : 0);
        s->hosting_json = f->st_buf[0];
    }
    s->next_date_json = NULL;
    if (f->wallet != GZ_API_WALLET_UNLOCKED) return;
#define DO(c, lob, pj) do { \
        s->doing[s->ndoing].code = (c); \
        s->doing[s->ndoing].lobby_id = (lob); \
        s->doing[s->ndoing].params_json = (pj); \
        s->ndoing++; \
    } while (0)
#define ATT(i_, c, lob, fac, pj) do { \
        s->attention[s->nattention].id = (i_); \
        s->attention[s->nattention].code = (c); \
        s->attention[s->nattention].lobby_id = (lob); \
        s->attention[s->nattention].lobby_role = fake_role_of(lob); \
        s->attention[s->nattention].factory_id = (fac); \
        s->attention[s->nattention].params_json = (pj); \
        s->nattention++; \
    } while (0)
    if (f->m_stage == MS_FUNDING) {
        snprintf(f->st_buf[1], sizeof f->st_buf[1], "{\"factory_id\":\"" FACTORY_ID "\",\"confirmations\":%d,\"needed\":3}", f->m_conf);
        DO("awaiting_funding", LOBBY_ID, f->st_buf[1]);
        nd = "funding_deadline";
        nd_height = TIP + 144;
    } else if (f->m_stage == MS_ACTIVE) {
        DO("idle_in_factory", NULL, "{\"factory_id\":\"" FACTORY_ID "\"}");
        nd = "factory_ends";
        nd_height = TIP + 4752;
    } else if (f->m_stage == MS_SIGNING && f->m_outcome == MO_NONE) {
        snprintf(f->st_buf[1], sizeof f->st_buf[1], "{\"of\":17,\"done\":%d}", f->m_round >= 3 ? 11 : 0);
        DO("signing", LOBBY_ID, f->st_buf[1]);
    } else if (f->m_stage == MS_READY_CHECK) {
        DO("ready_check", LOBBY_ID, "{}");
    } else if (f->joined && f->m_outcome == MO_NONE) {
        if (f->ready) DO("in_lobby_waiting", LOBBY_ID, "{\"ready\":30,\"target\":50,\"minimum\":30}");
        else DO("in_lobby_not_ready", LOBBY_ID, f->locked1 ? "{\"reasons\":[\"not_unlocked\"]}" : "{\"reasons\":[\"user_choice\"]}");
        nd = "lobby_starts_by";
        nd_height = TIP + 12;
    }
    if (f->m_outcome == MO_REFUSED) {
        char fl[300];
        refusal_failures(f, fl, sizeof fl);
        snprintf(f->st_buf[2], sizeof f->st_buf[2], "{\"failures\":%s}", fl);
        DO("refused", LOBBY_ID, f->st_buf[2]);
        ATT("att_r1", "refused_to_sign", LOBBY_ID, NULL, "{\"lobby_id\":\"" LOBBY_ID "\",\"activity_id\":\"act_2001\"}");
    }
    if (f->m_outcome == MO_UNFINISHED) {
        DO("signing_unfinished", LOBBY_ID, "{\"purpose\":\"start\",\"cancel_received\":null}");
        ATT("att_s1", "signing_unfinished", LOBBY_ID, NULL,
            "{\"lobby_id\":\"" LOBBY_ID "\",\"purpose\":\"start\",\"sent_at\":1794434404,\"last_heard_at\":1794434404,"
            "\"checked_to_height\":330437,\"cancel_received\":null}");
    }
    if (f->m_outcome == MO_CANCELLED) DO("lobby_cancelled", LOBBY_ID, "{\"reason\":\"deadline_below_minimum\"}");
    if (f->joined2) {
        if (f->ready2) DO("in_lobby_waiting", LOBBY2_ID, "{\"ready\":30,\"target\":50,\"minimum\":30}");
        else DO("in_lobby_not_ready", LOBBY2_ID, f->locked2 ? "{\"reasons\":[\"not_unlocked\"]}" : "{\"reasons\":[\"user_choice\"]}");
    }
    if (f->locked1 && f->joined && f->m_outcome == MO_NONE)
        ATT("att_u1", "unlock_to_take_part", LOBBY_ID, NULL,
            "{\"lobby_id\":\"" LOBBY_ID "\",\"lobby_role\":\"joined\",\"reason\":\"restarted\"}");
    if (f->locked2 && f->joined2)
        ATT("att_u2", "unlock_to_take_part", LOBBY2_ID, NULL,
            "{\"lobby_id\":\"" LOBBY2_ID "\",\"lobby_role\":\"joined\",\"reason\":\"restarted\"}");
    if (f->h_stage == MS_FUNDING && !m_in) {
        snprintf(f->st_buf[3], sizeof f->st_buf[3], "{\"factory_id\":\"" HOST_FACTORY_ID "\",\"confirmations\":%d,\"needed\":3}", f->h_conf);
        DO("awaiting_funding", HOST_LOBBY_ID, f->st_buf[3]);
    } else if (f->h_stage == MS_ACTIVE && !m_in) {
        DO("idle_in_factory", NULL, "{\"factory_id\":\"" HOST_FACTORY_ID "\"}");
    }
    if (f->chain_state == GZ_API_CHAIN_DISAGREE) ATT("att_c1", "chain_disagree", NULL, NULL, "{\"since_at\":1794431000,\"servers\":2}");
    if (f->chain_state == GZ_API_CHAIN_ONE_SOURCE) ATT("att_c2", "chain_one_source", NULL, NULL, "{\"since_at\":1794431000}");
    if (f->chain_state == GZ_API_CHAIN_UNREACHABLE) ATT("att_c3", "chain_unreachable", NULL, NULL, "{\"since_at\":1794431000}");
    if (f->chain_state == GZ_API_CHAIN_CATCHING_UP) ATT("att_c4", "chain_catching_up", NULL, NULL, "{\"since_at\":1794431000}");
    if (f->host_open && !f->host_cancelled && f->h_stage == MS_OPEN && f->h_ready >= f->h_minimum)
        ATT("att_h1", "host_can_start", HOST_LOBBY_ID, NULL, "{\"lobby_id\":\"" HOST_LOBBY_ID "\"}");
    if (f->restoring) ATT("att_x1", "restored_factories_unknown", NULL, NULL, "{}");
#undef DO
#undef ATT
    if (nd) {
        gz_jw_init(&jw);
        date(&jw, nd, nd_height, nd[0] == 'l' ? "lobby_applies_start_rule" : nd[1] == 'u' ? "round_abandoned" : "factory_end_rule_applies",
             nd[0] == 'l' || nd[1] == 'a' ? "signed_term" : "worked_out",
             nd[1] == 'u' ? "ack_height_plus_deadline" : "term_start_plus_life");
        if (!jw.err && jw.len < sizeof f->st_buf[4]) {
            memcpy(f->st_buf[4], jw.buf, jw.len);
            f->st_buf[4][jw.len] = 0;
            s->next_date_json = f->st_buf[4];
        }
        gz_jw_free(&jw);
    }
}

static void lobby(gz_jw *w, gz_fake *f, const char *id, int row)
{
    int first = strcmp(id, LOBBY_ID) == 0;
    int64_t lo = first ? 500 : 3000, now = first ? 1000 : 4000, hi = first ? 1500 : 5000;
    char fp[65];
    if (f->story) { story_lobby(w, f, id, row); return; }
    hex_of(id, fp);
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", id);
    gz_jw_kstr(w, "fingerprint", fp);
    gz_jw_text(w, "name", first ? "Tomato Garden, daily factory" : "Basil Corner <script>alert(1)</script>", "host", 120);
    gz_jw_key(w, "host");
    gz_jw_obj(w);
    gz_jw_kstr(w, "key", HOST_KEY);
    gz_jw_text(w, "alias", "Tomato Garden", "host", 64);
    gz_jw_kstr(w, "address", "tomato.example:9735");
    gz_jw_knull(w, "record");
    gz_jw_end_obj(w);
    gz_jw_kstr(w, "source", "direct_query");
    gz_jw_kbool(w, "listed", 1);
    gz_jw_kstr(w, "stage", "open");
    if (!row) {
        gz_jw_key(w, "terms");
        terms(w, id, lo, now, hi, 1, 50, 30, 500000);
    }
    gz_jw_key(w, "fit");
    fit(w, f, lo, now, hi);
    gz_jw_key(w, "start_rule");
    gz_jw_obj(w);
    gz_jw_kint(w, "target", 50);
    gz_jw_kint(w, "minimum", 30);
    gz_jw_key(w, "deadline");
    date(w, "lobby_starts_by", TIP + 12, "lobby_applies_start_rule", "signed_term", "term_start_plus_life");
    gz_jw_kstr(w, "on_shortfall", "cancel");
    gz_jw_end_obj(w);
    gz_jw_kraw(w, "counts", "{\"joined\":38,\"ready\":38}");
    gz_jw_key(w, "you");
    gz_jw_obj(w);
    gz_jw_kstr(w, "seat", seat_name(f, id));
    gate_json(w, f, id);
    if (!row) {
        if (first && f->ready) gz_jw_kint(w, "ready_for_version", 3);
        else gz_jw_knull(w, "ready_for_version");
        gz_jw_kbool(w, "counted", first && f->ready);
        if (first && f->joined) gz_jw_kint(w, "conditions_copied_at", 1794427320);
        else gz_jw_knull(w, "conditions_copied_at");
        gz_jw_text(w, "appear_as", "Lemon-39", "you", 64);
        gz_jw_knull(w, "standby");                     /* provisional: null until standby messages exist */
        if (first && f->left) gz_jw_kraw(w, "outcome", "{\"code\":\"left\",\"reason\":\"user\"}");
        else gz_jw_knull(w, "outcome");
    }
    gz_jw_end_obj(w);
    if (!row) {
        gz_jw_knull(w, "round");
        gz_jw_knull(w, "funding");
        gz_jw_knull(w, "factory_id");
        gz_jw_knull(w, "members");
        terms_change(w, f, id);
        exit_cost(w, f, id);
        accountability(w, f, id);
    } else {
        gz_jw_kint(w, "channel_sat", 500000);
        range(w, "joining_fee_sat", lo, hi);
        gz_jw_kint(w, "exit_blocks", 864);
    }
    gz_jw_end_obj(w);
}

static void host_lobby(gz_jw *w, gz_fake *f)
{
    char fp[65];
    if (f->story) { story_host_lobby(w, f); return; }
    hex_of(HOST_LOBBY_ID, fp);
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", HOST_LOBBY_ID);
    gz_jw_kstr(w, "fingerprint", fp);
    gz_jw_text(w, "name", "My first lobby", "you", 120);
    gz_jw_kstr(w, "stage", f->host_cancelled ? "cancelled" : "open");
    gz_jw_key(w, "terms");
    terms(w, HOST_LOBBY_ID, 500, 1000, 1500, 1, 50, 30, 500000);
    gz_jw_key(w, "counts");
    gz_jw_obj(w);
    gz_jw_kint(w, "joined", f->host_seat_removed ? 0 : 1);
    gz_jw_kint(w, "ready", f->host_seat_removed ? 0 : 1);
    gz_jw_end_obj(w);
    gz_jw_kbool(w, "can_start_now", 0);
    gz_jw_kraw(w, "start_blocked_by", "[\"below_minimum\"]");
    gz_jw_key(w, "funding");
    gz_jw_obj(w);
    gz_jw_kint(w, "needed_at_minimum_sat", 22500000);
    gz_jw_kint(w, "needed_at_target_sat", 37500000);
    gz_jw_kint(w, "set_aside_sat", f->set_aside_sat);
    gz_jw_kint(w, "wallet_free_sat", free_sat(f));
    gz_jw_end_obj(w);
    gz_jw_key(w, "seats");
    gz_jw_arr(w);
    if (!f->host_seat_removed) {
        gz_jw_obj(w);
        gz_jw_kstr(w, "seat", SEAT_ID);
        gz_jw_text(w, "name", "Fig-12", "member", 64);
        gz_jw_kstr(w, "state", "ready");
        gz_jw_kint(w, "joined_at", 1794427000);
        gz_jw_kbool(w, "can_remove", !f->host_cancelled);
        gz_jw_end_obj(w);
    }
    gz_jw_end_arr(w);
    gz_jw_knull(w, "standby");
    gz_jw_knull(w, "round");
    gz_jw_kraw(w, "listing", "{\"published\":[\"direct_query\"],\"renew_by\":null}");
    gz_jw_knull(w, "funding_tx");
    gz_jw_knull(w, "factory_id");
    gz_jw_end_obj(w);
}

static void factory(gz_jw *w, gz_fake *f, int row)
{
    (void)f;
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", FACTORY_ID);
    {
        char fp[65];
        hex_of(FACTORY_ID, fp);
        gz_jw_kstr(w, "fingerprint", fp);
    }
    gz_jw_kstr(w, "lobby_id", "lob_2d91");
    gz_jw_text(w, "name", "Tomato Garden, factory 12", "host", 120);
    gz_jw_kstr(w, "role", "member");
    gz_jw_kstr(w, "state", "awaiting_funding");
    gz_jw_kint(w, "members", 50);
    if (!row) {
        gz_jw_key(w, "host");
        gz_jw_obj(w);
        gz_jw_kstr(w, "key", HOST_KEY);
        gz_jw_text(w, "alias", "Tomato Garden", "host", 64);
        gz_jw_kstr(w, "link", "connected");
        gz_jw_kint(w, "last_heard_at", 1794434390);
        gz_jw_end_obj(w);
        gz_jw_key(w, "terms");
        terms(w, FACTORY_ID, 1000, 1000, 1000, 1, 50, 30, 500000);
        gz_jw_kstr(w, "saved_copy_activity_id", "act_1001");
        gz_jw_kraw(w, "funding", "{\"txid\":\"9f1c2a7e5d3b4c6a8e0f1d2c3b4a59687766554433221100ffeeddccbbaa9988\","
                                 "\"vout\":0,\"amount_sat\":37500000,\"state\":\"confirming\",\"confirmations\":1,"
                                 "\"needed\":3,\"height\":330436}");
        gz_jw_kraw(w, "tree", "{\"depth\":2,\"levels\":[{\"kind\":\"fixed\",\"width\":4},{\"kind\":\"fixed\",\"width\":2}],"
                              "\"path\":[{\"level\":1,\"index\":1,\"of\":4,\"members_below\":13},"
                              "{\"level\":2,\"index\":0,\"of\":2,\"members_below\":1}],\"leaf\":\"one_member\"}");
        gz_jw_knull(w, "channel");                      /* Slice 1: no channels (16.1) */
        gz_jw_knull(w, "channels");
        gz_jw_key(w, "dates");
        gz_jw_arr(w);
        date(w, "funding_deadline", TIP + 144, "round_abandoned", "worked_out", "ack_height_plus_deadline");
        date(w, "factory_ends", TIP + 4752, "factory_end_rule_applies", "signed_term", "term_start_plus_life");
        gz_jw_end_arr(w);
        gz_jw_knull(w, "exit");
        gz_jw_knull(w, "exit_progress");
        gz_jw_knull(w, "move");
        gz_jw_knull(w, "unfinished_round");
        gz_jw_kraw(w, "trouble", "[]");
        gz_jw_knull(w, "host_view");
    }
    gz_jw_end_obj(w);
}

static void conditions(gz_jw *w, gz_fake *f)
{
    gz_jw_obj(w);
    gz_jw_kint(w, "version", f->cond_version);
    gz_jw_kstr(w, "preset", f->cond_preset);
    gz_jw_key(w, "conditions");
    gz_jw_obj(w);
    gz_jw_kraw(w, "profiles", "[\"safety\",\"standard\"]");
    gz_jw_kint(w, "min_members", f->cond_min_members);
    gz_jw_kint(w, "min_channel_sat", 200000);
    gz_jw_kint(w, "max_joining_fee_sat", f->cond_max_joining_fee_sat);
    gz_jw_kint(w, "max_fee_base_msat", 2000);
    gz_jw_kint(w, "max_fee_ppm", f->cond_max_fee_ppm);
    gz_jw_knull(w, "max_receiving_room_fee_ppm");
    gz_jw_kint(w, "min_life_blocks", 1008);
    gz_jw_kint(w, "max_life_blocks", 6480);
    gz_jw_kint(w, "max_exit_blocks", 1008);
    gz_jw_kint(w, "min_confirmations", f->cond_min_confirmations);
    /* terms.md 9 (S3): the floor on R, the planning rate, the exit-cost limit (none) */
    gz_jw_kint(w, "min_tree_feerate", 100);
    gz_jw_kint(w, "planning_feerate", 10000);
    if (f->cond_max_exit_cost) gz_jw_kint(w, "max_exit_cost_sat", f->cond_max_exit_cost);
    else gz_jw_knull(w, "max_exit_cost_sat");
    gz_jw_kbool(w, "require_host_reserve", f->cond_reserve);
    gz_jw_kraw(w, "payment_sizes_sat", "{\"min\":100,\"max\":200000}");
    gz_jw_knull(w, "max_move_fee_sat");
    gz_jw_kstr(w, "seat_cost", "none");
    gz_jw_kstr(w, "compare_with", "whole_range");
    gz_jw_kint(w, "host_min_factories_funded", 0);
    gz_jw_kbool(w, "host_proof_required", 0);
    gz_jw_kraw(w, "hosts_trusted", "[]");
    gz_jw_kraw(w, "hosts_avoided", "[]");
    gz_jw_kraw(w, "people_blocked", "[]");
    gz_jw_kstr(w, "appear_as", "temporary_name");
    gz_jw_kstr(w, "move_to_next", "by_itself_if_fits");
    gz_jw_end_obj(w);
    gz_jw_kraw(w, "limits", "{\"min_members\":[2,512],\"min_confirmations\":[2,100],\"max_exit_blocks\":[144,4320]}");
    gz_jw_kraw(w, "presets", "[{\"id\":\"cautious\",\"conditions\":{\"max_joining_fee_sat\":1000,\"min_members\":30}},"
                             "{\"id\":\"everyday\",\"conditions\":{\"max_joining_fee_sat\":2000,\"min_members\":20}},"
                             "{\"id\":\"wide\",\"conditions\":{\"max_joining_fee_sat\":5000,\"min_members\":10}}]");
    gz_jw_key(w, "fit_summary");
    gz_jw_obj(w);
    gz_jw_kint(w, "listed", 2);
    gz_jw_kint(w, "fit", reserve_refused(f) ? 0 : fits(f, 5000) ? 2 : 1);
    gz_jw_kint(w, "fits_only_now", 0);
    gz_jw_key(w, "excluded_most_by");
    if (fits(f, 5000)) {
        gz_jw_null(w);
    } else {
        gz_jw_obj(w);
        gz_jw_kstr(w, "condition", "max_joining_fee_sat");
        gz_jw_kint(w, "yours", f->cond_max_joining_fee_sat);
        gz_jw_kint(w, "lobbies_excluded", 1);
        gz_jw_end_obj(w);
    }
    gz_jw_end_obj(w);
    gz_jw_key(w, "copied_into");
    gz_jw_arr(w);
    if (f->joined && !f->left) gz_jw_raw(w, "{\"lobby_id\":\"lob_7k2q\",\"copied_at\":1794427320,\"version\":6}");
    gz_jw_end_arr(w);
    gz_jw_kbool(w, "editable", 1);
    gz_jw_end_obj(w);
}

/* ---- conditions: what loosens (13.2) ----------------------------------------------------- */
static const char *const MAX_FIELDS[] = {"max_joining_fee_sat", "max_fee_base_msat", "max_fee_ppm", "max_life_blocks",
                                         "max_exit_blocks"};
static const char *const MIN_FIELDS[] = {"min_members", "min_channel_sat", "min_life_blocks", "min_confirmations"};
static const char *const KNOWN_COND[] = {
    "profiles", "min_members", "min_channel_sat", "max_joining_fee_sat", "max_fee_base_msat", "max_fee_ppm",
    "max_receiving_room_fee_ppm", "min_life_blocks", "max_life_blocks", "max_exit_blocks", "min_confirmations",
    "payment_sizes_sat", "max_move_fee_sat", "seat_cost", "compare_with", "host_min_factories_funded",
    "host_proof_required", "hosts_trusted", "hosts_avoided", "people_blocked", "appear_as", "move_to_next",
    "min_tree_feerate", "planning_feerate", "max_exit_cost_sat", "require_host_reserve"};

static int64_t current_cond(gz_fake *f, const char *k)
{
    if (strcmp(k, "max_joining_fee_sat") == 0) return f->cond_max_joining_fee_sat;
    if (strcmp(k, "min_members") == 0) return f->cond_min_members;
    if (strcmp(k, "min_confirmations") == 0) return f->cond_min_confirmations;
    if (strcmp(k, "max_fee_ppm") == 0) return f->cond_max_fee_ppm;
    if (strcmp(k, "max_fee_base_msat") == 0) return 2000;
    if (strcmp(k, "max_life_blocks") == 0) return 6480;
    if (strcmp(k, "max_exit_blocks") == 0) return 1008;
    if (strcmp(k, "min_channel_sat") == 0) return 200000;
    if (strcmp(k, "min_life_blocks") == 0) return 1008;
    return 0;
}

/* -1 refused (err set), else the number of loosened fields written to names */
static int examine(gz_fake *f, const gz_json *cond, const char *names[12], gz_api_error *err)
{
    const gz_json *m;
    int n = 0;
    size_t i;
    static char field[96];
    for (m = cond->child; m; m = m->next) {
        int known = 0;
        for (i = 0; i < sizeof KNOWN_COND / sizeof KNOWN_COND[0]; i++)
            if (strlen(KNOWN_COND[i]) == m->key_len && memcmp(KNOWN_COND[i], m->key, m->key_len) == 0) known = 1;
        snprintf(field, sizeof field, "/conditions/%.*s", (int)(m->key_len < 60 ? m->key_len : 60), m->key);
        if (!known) { gz_api_err_set(err, "unknown_field", field, NULL); return -1; }
    }
    for (i = 0; i < sizeof MAX_FIELDS / sizeof MAX_FIELDS[0]; i++) {
        const gz_json *v = gz_json_get(cond, MAX_FIELDS[i]);
        if (!v || v->type == GZ_JSON_NULL) continue;     /* null: no limit (13.1) */
        snprintf(field, sizeof field, "/conditions/%s", MAX_FIELDS[i]);
        if (v->type != GZ_JSON_INT || v->i < 0) { gz_api_err_set(err, "bad_value", field, NULL); return -1; }
        if (v->i > current_cond(f, MAX_FIELDS[i])) names[n++] = MAX_FIELDS[i];
    }
    for (i = 0; i < sizeof MIN_FIELDS / sizeof MIN_FIELDS[0]; i++) {
        const gz_json *v = gz_json_get(cond, MIN_FIELDS[i]);
        if (!v || v->type == GZ_JSON_NULL) continue;     /* null: no limit (13.1) */
        snprintf(field, sizeof field, "/conditions/%s", MIN_FIELDS[i]);
        if (v->type != GZ_JSON_INT || v->i < 0) { gz_api_err_set(err, "bad_value", field, NULL); return -1; }
        if (strcmp(MIN_FIELDS[i], "min_members") == 0 && (v->i < 2 || v->i > 512)) {
            gz_api_err_set(err, "bad_value", field, "{\"min\":2,\"max\":512}");
            return -1;
        }
        if (strcmp(MIN_FIELDS[i], "min_confirmations") == 0 && v->i < 3) {
            gz_api_err_set(err, "below_floor", field, "{\"floor\":3,\"yours\":%lld}", (long long)v->i);
            return -1;
        }
        if (v->i < current_cond(f, MIN_FIELDS[i])) names[n++] = MIN_FIELDS[i];
    }
    m = gz_json_get(cond, "compare_with");
    if (m && m->type == GZ_JSON_STR && strcmp(m->s, "current_value") == 0) names[n++] = "compare_with";
    /* the exit-cost limit raised or removed (the program's core: gz_api_loosens) */
    m = gz_json_get(cond, "max_exit_cost_sat");
    if (f->cond_max_exit_cost && (!m || m->type != GZ_JSON_INT || m->i > f->cond_max_exit_cost)) names[n++] = "max_exit_cost_sat";
    /* the host reserve no longer required (the program's core: gz_api_loosens) */
    m = gz_json_get(cond, "require_host_reserve");
    if (m && m->type != GZ_JSON_BOOL && m->type != GZ_JSON_NULL) {
        gz_api_err_set(err, "bad_value", "/conditions/require_host_reserve", NULL);
        return -1;
    }
    if (f->cond_reserve && !(m && m->type == GZ_JSON_BOOL && m->i)) names[n++] = "require_host_reserve";
    return n;
}

static void apply_cond(gz_fake *f, const gz_json *cond)
{
    const gz_json *v;
    if ((v = gz_json_get(cond, "max_joining_fee_sat")) && v->type == GZ_JSON_INT) f->cond_max_joining_fee_sat = v->i;
    if ((v = gz_json_get(cond, "min_members")) && v->type == GZ_JSON_INT) f->cond_min_members = v->i;
    if ((v = gz_json_get(cond, "min_confirmations")) && v->type == GZ_JSON_INT) f->cond_min_confirmations = v->i;
    if ((v = gz_json_get(cond, "max_fee_ppm")) && v->type == GZ_JSON_INT) f->cond_max_fee_ppm = v->i;
    if ((v = gz_json_get(cond, "max_exit_cost_sat"))) f->cond_max_exit_cost = v->type == GZ_JSON_INT && v->i > 0 ? v->i : 0;
    v = gz_json_get(cond, "require_host_reserve");
    f->cond_reserve = v && v->type == GZ_JSON_BOOL && v->i;
}

/* ---- the host's draft (15.1) ------------------------------------------------------------- */
static int64_t jint(const gz_json *o, const char *k, int64_t dflt)
{
    const gz_json *v = gz_json_get(o, k);
    return v && v->type == GZ_JSON_INT ? v->i : dflt;
}

static void draft_digest(const gz_json *draft, char out[65])
{
    gz_jw cw;
    unsigned char h[32];
    static const char x[] = "0123456789abcdef";
    int i;
    gz_jw_init(&cw);
    gz_json_jcs(draft, 0, &cw);
    SHA256((const unsigned char *)(cw.buf ? cw.buf : ""), cw.len, h);
    gz_jw_free(&cw);
    for (i = 0; i < 32; i++) { out[2 * i] = x[h[i] >> 4]; out[2 * i + 1] = x[h[i] & 15]; }
    out[64] = 0;
}

typedef struct {
    int64_t at_min, at_target;
    const char *problems[12][2];
    int nproblems;
    const char *cannot[6];
    int ncannot;
} preview;

static void do_preview(gz_fake *f, const gz_json *d, int64_t now, preview *p)
{
    const gz_json *v;
    int64_t target = jint(d, "target", 0), minimum = jint(d, "minimum", 0), chan = jint(d, "channel_sat", 0);
    int64_t deadline = jint(d, "deadline_at", 0);
    memset(p, 0, sizeof *p);
#define PROBLEM(fl, code) do { if (p->nproblems < 12) { p->problems[p->nproblems][0] = fl; p->problems[p->nproblems++][1] = code; } } while (0)
    v = gz_json_get(d, "name");
    if (!v || v->type != GZ_JSON_STR || v->len == 0) PROBLEM("/name", "name_missing");
    if (!deadline) PROBLEM("/deadline_at", "deadline_missing");
    else if (deadline <= now) PROBLEM("/deadline_at", "deadline_past");
    if (minimum < 2) PROBLEM("/minimum", "minimum_too_small");
    if (target < minimum) PROBLEM("/target", "target_below_minimum");
    if (target > 512) PROBLEM("/target", "target_too_large");
    if (chan < 10000) PROBLEM("/channel_sat", "channel_too_small");
    v = gz_json_get(d, "profile");
    if (v && (v->type != GZ_JSON_STR || strcmp(v->s, "standard") != 0)) PROBLEM("/profile", "profile_not_in_slice");
    v = gz_json_get(d, "on_shortfall");
    if (v && (v->type != GZ_JSON_STR || strcmp(v->s, "cancel") != 0)) PROBLEM("/on_shortfall", "on_shortfall_not_in_slice");
    v = gz_json_get(d, "reserved");
    if (v && v->type == GZ_JSON_OBJ) {
        const gz_json *m;
        for (m = v->child; m; m = m->next)
            if (m->type != GZ_JSON_NULL) { PROBLEM("/reserved", "reserved_term_set"); break; }
    }
    v = gz_json_get(d, "joining_fee_sat");
    if (v && v->type == GZ_JSON_OBJ) {
        int64_t lo = jint(v, "min", 0), hi = jint(v, "max", 0), nw = jint(v, "now", 0);
        if (lo > hi) PROBLEM("/joining_fee_sat", "range_inverted");
        else if (nw < lo || nw > hi) PROBLEM("/joining_fee_sat", "now_outside_range");
    }
#undef PROBLEM
    p->at_min = minimum * chan * 3 / 2;
    p->at_target = target * chan * 3 / 2;
    if (p->nproblems) p->cannot[p->ncannot++] = "problems";
    if (p->at_target > free_sat(f)) p->cannot[p->ncannot++] = "funds_short";
    if (f->host_open && !f->host_cancelled) p->cannot[p->ncannot++] = "already_hosting";
    if (f->chain_state != GZ_API_CHAIN_AGREE && f->chain_state != GZ_API_CHAIN_LAGGING)
        p->cannot[p->ncannot++] = "chain_in_doubt";
}

static void story_host_opened(gz_fake *f, const gz_json *d)
{
    const gz_json *n = gz_json_get(d, "name");
    f->h_stage = MS_OPEN;
    f->h_round = 0;
    f->h_ready = 0;
    f->h_conf = 0;
    f->h_left_seen = 0;
    f->h_funded_sat = 0;
    f->h_target = jint(d, "target", 50);
    f->h_minimum = jint(d, "minimum", 30);
    f->h_channel = jint(d, "channel_sat", 500000);
    snprintf(f->h_name, sizeof f->h_name, "%s", n && n->type == GZ_JSON_STR ? n->s : "My lobby");
}

/* ---- the calls ------------------------------------------------------------------------------- */
static int not_found(gz_api_error *err) { gz_api_err_set(err, "not_found", NULL, NULL); return 404; }

/* 14.3 program rule 2: the passphrase with every ready under at_join, and
 * none otherwise; checked after every other check (14.2). -1: go on (the
 * check phase answers 0: on to the derivation); else the status to answer. */
static int pass_rule(gz_fake *f, const gz_api_call *c, int ready, gz_api_error *err)
{
    int want = ready && !ms_auto(f), has = gz_json_get(c->body, "passphrase") != NULL;
    if (want && !has) { gz_api_err_set(err, "missing_field", "/passphrase", NULL); return 400; }
    if (!want && has) { gz_api_err_set(err, "bad_value", "/passphrase", NULL); return 400; }
    if (c->phase == GZ_API_PHASE_CHECK) return 0;
    return -1;
}

/* The checks of PUT .../ready that need no passphrase (14.2), changing nothing. */
static int ready_refusal(gz_fake *f, const char *id, const char *seen, int ready, gz_api_error *err)
{
    char dg[65];
    int second = f->story && strcmp(id, LOBBY2_ID) == 0;
    if (!second && strcmp(id, LOBBY_ID) != 0) return not_found(err);
    if (!(second ? f->joined2 : f->joined)) { gz_api_err_set(err, "not_joined", NULL, NULL); return 409; }
    if (f->story && !second && f->m_stage >= MS_SIGNING) { gz_api_err_set(err, "too_late", NULL, NULL); return 409; }
    if (f->pause_on && ready) { gz_api_err_set(err, "paused", NULL, NULL); return 409; }
    if (strcmp(seen, digest_of(terms_seed(f, id), dg)) != 0) {
        gz_api_err_set(err, "terms_changed", "/seen_current_digest", "{\"current_version\":3}");
        return 409;
    }
    return 0;
}

/* A ready with the passphrase opens that lobby's gate for its values (14.3 rule 1). */
static void gate_open(gz_fake *f, const char *id, int64_t now)
{
    if (ms_auto(f)) return;
    if (f->story && strcmp(id, LOBBY2_ID) == 0) { f->gate2 = 1; f->gate2_at = now; f->locked2 = 0; }
    else { f->gate1 = 1; f->gate1_at = now; f->locked1 = 0; }
}

static void ready_apply(gz_fake *f, const char *id, int ready, int64_t now)
{
    int second = f->story && strcmp(id, LOBBY2_ID) == 0;
    if (second) { f->ready2 = ready; f->locked2 = 0; }
    else { f->ready = ready; f->locked1 = 0; }
    if (ready) gate_open(f, id, now);
}

/* ---- the Slice 1.5 scene (gz-api-fake --story, line "s15") --------------------------------------
 * TEST ONLY. What the Slice 1.5 screens show (docs/ux/SLICE-1.5-2-UX.md SC-1 to SC-12),
 * in the shapes of spec/local-api.md 15.6 (recover), 15.7 (a stuck funding), 16.1
 * (factories), 16.3 (leaving alone) and the UX plan's proposed fields, marked
 * "(UX-Sn, proposed)" where the spec does not have them yet. The amounts are the
 * spec's example (15.6): 82,811 = 82,528 back + 43 in fees + 240 left in an anchor. */
#define HF15 "fac_h015"          /* hosted, INTERIM, live: recover */
#define MF15 "fac_m015"          /* a member's, INTERIM, live: leave alone */
#define EF15 "fac_e015"          /* a member's, ended at the host's timeout */
#define AW15 "fac_a015"          /* abandoned, still watched */
#define AD15 "fac_b015"          /* abandoned, no longer watched (watch_dropped) */
#define XD15 "fac_x015"          /* can never be funded */
#define RC_TREE_TXID "5d1e0a9c3b7f2e4d6c8a0b1f3e5d7c9a2b4f6e8d0c1a3b5f7e9d2c4a6b8f0e1d"
#define RC_SWEEP_TXID "6e2f1b0d4c8a3f5e7d9b1c2a4f6e8d0b3c5a7f9e1d2b4c6a8f0e2d3c5b7a9f1e"
#define LV_TXID "7f3a2c1e5d9b4a6f8e0c2d3b5a7f9e1c4d6b8a0f2e3c5d7b9a1f3e4d6c8b0a2f"
#define SB_TXID "8a4b3d2f6e0c5b7a9f1d3e4c6b8a0f2d5e7c9b1a3f4d6e8c0b2a4f5e7d9c1b3a"
#define CHILD_TXID "9b5c4e3a7f1d6c8b0a2e4f5d7c9b1a3e6f8d0c2b4a5e7f9d1c3b5a6f8e0d2c4b"
#define T0 1794434400            /* the fake's clock at TIP */
#define RC_AUTO (TIP + 3738)     /* auto_from_height: E - 5 - A */
#define FW_RATE 100              /* the funding's rate, sat/kvB */

/* A date (7.2), with the earlier and the later end of the estimate (UX-S9,
 * proposed: one block per 5 and per 15 minutes). */
static void s15_date(gz_jw *w, const char *kind, int64_t height, const char *at_zero)
{
    int64_t left = height - TIP;
    gz_jw_obj(w);
    gz_jw_kstr(w, "kind", kind);
    gz_jw_kint(w, "due_height", height);
    gz_jw_kint(w, "blocks_left", left);
    gz_jw_kint(w, "due_at_estimate", T0 + left * 600);
    gz_jw_kint(w, "due_at_earliest", T0 + left * 300);
    gz_jw_kint(w, "due_at_latest", T0 + left * 900);
    gz_jw_key(w, "at_zero");
    gz_jw_obj(w);
    gz_jw_kstr(w, "code", at_zero);
    gz_jw_kraw(w, "needs", "[]");
    gz_jw_end_obj(w);
    gz_jw_kstr(w, "source", "worked_out");
    gz_jw_kraw(w, "provenance", "{\"code\":\"term_start_plus_life\",\"inputs\":{}}");
    gz_jw_kstr(w, "state", left < 0 ? "passed" : left < 144 ? "soon" : "ok");
    gz_jw_end_obj(w);
}

static const char *const STEP_STATE[] = {"pending", "waiting", "due", "sent", "confirmed", "buried"};

/* recover_progress (15.6): rc_step 0 the tree sent, 1 confirmed, 2 buried and the
 * sweep waiting for its height, 3 the sweep due, 4 sent, 5 confirmed, 6 buried: done. */
static void s15_recover_progress(gz_jw *w, gz_fake *f)
{
    int s = f->rc_step;
    gz_jw_obj(w);
    gz_jw_kint(w, "started_height", TIP);
    gz_jw_kstr(w, "started_by", f->rc_auto ? "automatic" : "host");
    gz_jw_key(w, "steps");
    gz_jw_arr(w);
    gz_jw_obj(w);
    gz_jw_kstr(w, "kind", "tree");
    gz_jw_kstr(w, "txid", RC_TREE_TXID);
    gz_jw_kstr(w, "state", s == 0 ? "sent" : s == 1 ? "confirmed" : "buried");
    gz_jw_knull(w, "sweep_done");
    gz_jw_knull(w, "wait");
    gz_jw_end_obj(w);
    gz_jw_obj(w);
    gz_jw_kstr(w, "kind", "sweep");
    gz_jw_kstr(w, "txid", RC_SWEEP_TXID);
    gz_jw_kstr(w, "state", s < 2 ? "pending" : STEP_STATE[s - 1 > 5 ? 5 : s - 1]);
    gz_jw_kstr(w, "sweep_done", s >= 6 ? "settled" : NULL);
    gz_jw_key(w, "wait");
    if (s == 2) s15_date(w, "recover_step_due", RC_AUTO, "next_date_takes_over");
    else gz_jw_null(w);
    gz_jw_end_obj(w);
    gz_jw_end_arr(w);
    gz_jw_kint(w, "back_sat_so_far", s >= 5 ? 82528 : 0);
    gz_jw_kint(w, "fees_sat_so_far", s >= 5 ? 43 : s >= 1 ? 17 : 0);
    gz_jw_kraw(w, "held", "[]");
    if (s < 3) gz_jw_kint(w, "first_valid_height", RC_AUTO);
    else gz_jw_knull(w, "first_valid_height");
    gz_jw_kbool(w, "done", s >= 6);
    gz_jw_kstr(w, "ended_how", s >= 6 ? gz_api_exit_ended[GZ_API_XE_HOST_RECOVERED] : NULL);
    gz_jw_end_obj(w);
}

/* exit_progress (16.3), in the shape program/api_lobby.c writes it and with
 * only the exit engine's values (api_exit.h, the program's own list): four
 * steps, each with its txid (the tree is signed before Live); lv_step moves
 * step i through waiting, sent, confirmed and buried, one stride behind the
 * step before. blocks_left counts the steps not yet confirmed, as the engine
 * does; ended_how only once ended; at_risk always. */
#define LV_BURIED_AT 6       /* the last step (3) is buried at lv_step 3 + 3 */
static int s15_leave_state(const gz_fake *f, int i)
{
    int t = f->lv_step - i;
    return t >= 3 ? GZ_API_XS_BURIED : t >= 1 ? GZ_API_XS_CONFIRMED : t == 0 ? GZ_API_XS_SENT
         : t == -1 ? GZ_API_XS_WAITING : GZ_API_XS_PENDING;
}
static void s15_leave_progress(gz_jw *w, gz_fake *f)
{
    static const int KIND[] = {GZ_API_XK_TREE, GZ_API_XK_TREE, GZ_API_XK_LEAF_KICKOFF, GZ_API_XK_LEAF};
    int i, left = 0;
    gz_jw_obj(w);
    gz_jw_kint(w, "started_height", TIP);
    gz_jw_knull(w, "amount_sat");                       /* nothing of the member's inside (Slice 1.5) */
    gz_jw_kint(w, "fee_sat_so_far", 0);
    for (i = 0; i < 4; i++)
        if (s15_leave_state(f, i) != GZ_API_XS_CONFIRMED && s15_leave_state(f, i) != GZ_API_XS_BURIED) left++;
    gz_jw_kint(w, "blocks_left", f->lv_state == 2 ? 0 : left);
    gz_jw_key(w, "steps");
    gz_jw_arr(w);
    for (i = 0; i < 4; i++) {
        char tx[65];
        memcpy(tx, LV_TXID, 65);
        tx[0] = (char)('0' + i);
        gz_jw_obj(w);
        gz_jw_kstr(w, "kind", gz_api_exit_kind[KIND[i]]);
        gz_jw_kstr(w, "state", gz_api_exit_state[s15_leave_state(f, i)]);
        gz_jw_kstr(w, "txid", tx);
        gz_jw_end_obj(w);
    }
    gz_jw_end_arr(w);
    gz_jw_kbool(w, "done", f->lv_state == 2);
    if (f->lv_state == 2) gz_jw_kstr(w, "ended_how", gz_api_exit_name(gz_api_exit_ended, GZ_API_XE_N, f->lv_how, "unknown"));
    gz_jw_kbool(w, "at_risk", f->lv_risk);
    gz_jw_end_obj(w);
}

/* 16.1, for the scene's factories; row: the list's short form */
static void s15_factory(gz_jw *w, gz_fake *f, const char *id, int row)
{
    int host = strcmp(id, HF15) == 0, mine = strcmp(id, MF15) == 0;
    int ended = (host && f->rc_state == 2) || (mine && f->lv_state == 2) || strcmp(id, EF15) == 0;
    const char *state = ended ? "ended" : host || mine ? (mine && f->lv_state == 1 ? "exiting" : "live")
                        : strcmp(id, XD15) == 0 ? "dead" : "abandoned";
    char fp[65];
    hex_of(id, fp);
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", id);
    gz_jw_kstr(w, "fingerprint", fp);
    gz_jw_kstr(w, "lobby_id", host ? "lob_h015" : "lob_m015");
    if (host) gz_jw_text(w, "name", "Plum Street, factory 3", "you", 120);
    else if (mine) gz_jw_text(w, "name", "Tomato Garden, factory 14", "host", 120);
    else if (strcmp(id, EF15) == 0) gz_jw_text(w, "name", "Tomato Garden, factory 9", "host", 120);
    else gz_jw_text(w, "name", "Basil Corner, factory 2", "host", 120);
    gz_jw_kstr(w, "role", host ? "host" : "member");
    gz_jw_kstr(w, "state", state);
    gz_jw_kint(w, "members", host ? 4 : 30);
    if (ended) {
        gz_jw_kstr(w, "ended_how", host ? gz_api_exit_ended[GZ_API_XE_HOST_RECOVERED]
                                   : mine ? gz_api_exit_name(gz_api_exit_ended, GZ_API_XE_N, f->lv_how, "unknown")
                                   : gz_api_exit_ended[GZ_API_XE_HOST_TIMEOUT]);
        gz_jw_kint(w, "ended_at", host || mine ? T0 : T0 - 30 * 86400);   /* UX plan SC-2, proposed */
    }
    if (strcmp(state, "abandoned") == 0) gz_jw_kbool(w, "still_watched", strcmp(id, AW15) == 0);
    gz_jw_key(w, "next_date");                          /* the list's date, first (SC-2) */
    if (ended || strcmp(state, "abandoned") == 0 || strcmp(state, "dead") == 0) gz_jw_null(w);
    else if (host && f->rc_state == 0) s15_date(w, "recover_from", RC_AUTO, "next_date_takes_over");
    else s15_date(w, "factory_ends", TIP + 4752, "factory_end_rule_applies");
    if (!row) {
        gz_jw_key(w, "host");
        gz_jw_obj(w);
        gz_jw_kstr(w, "key", HOST_KEY);
        gz_jw_text(w, "alias", host ? "Plum Street" : "Tomato Garden", host ? "you" : "host", 64);
        gz_jw_kstr(w, "link", "connected");
        gz_jw_kint(w, "last_heard_at", T0 - 10);
        gz_jw_end_obj(w);
        gz_jw_key(w, "terms");
        terms(w, id, 1000, 1000, 1000, 1, 50, 30, 500000);
        gz_jw_knull(w, "saved_copy_activity_id");
        gz_jw_key(w, "funding");
        gz_jw_obj(w);
        gz_jw_kstr(w, "txid", FUNDING_TXID);
        gz_jw_kint(w, "vout", 0);
        gz_jw_kint(w, "amount_sat", host ? 82811 : 750000);
        gz_jw_kstr(w, "state", strcmp(state, "abandoned") == 0 ? "broadcast" : strcmp(state, "dead") == 0 ? "input_spent_elsewhere" : "buried");
        gz_jw_kint(w, "confirmations", strcmp(state, "abandoned") == 0 || strcmp(state, "dead") == 0 ? 0 : 1006);
        gz_jw_kint(w, "needed", 3);
        gz_jw_kint(w, "height", TIP - 1006);
        gz_jw_end_obj(w);
        gz_jw_kraw(w, "tree", host ? "{\"depth\":1,\"levels\":[{\"kind\":\"fixed\",\"width\":4}],\"path\":null,\"leaf\":\"one_member\"}"
                                   : "{\"depth\":2,\"levels\":[{\"kind\":\"fixed\",\"width\":4},{\"kind\":\"fixed\",\"width\":2}],"
                                     "\"path\":[{\"level\":1,\"index\":1,\"of\":4,\"members_below\":13},"
                                     "{\"level\":2,\"index\":0,\"of\":2,\"members_below\":1}],\"leaf\":\"one_member\"}");
        gz_jw_knull(w, "channel");
        gz_jw_knull(w, "channels");
        gz_jw_key(w, "dates");
        gz_jw_arr(w);
        if (!ended && (host || mine)) {
            if (host && f->rc_state == 0) s15_date(w, "recover_from", RC_AUTO, "next_date_takes_over");
            s15_date(w, "factory_ends", TIP + 4752, "factory_end_rule_applies");
        }
        gz_jw_end_arr(w);
        gz_jw_knull(w, "exit");
        /* OD-16 (b): the member's own exit cost in its factory (16.1, proposed), with the current rate while live */
        if (!host && !ended && strcmp(state, "live") == 0) exit_cost_live(w, 1, seat_reserve(f));
        else gz_jw_knull(w, "exit_cost");
        gz_jw_key(w, "exit_progress");
        if (mine && f->lv_state >= 1) s15_leave_progress(w, f);
        else gz_jw_null(w);
        gz_jw_knull(w, "move");
        gz_jw_knull(w, "unfinished_round");
        gz_jw_key(w, "trouble");
        gz_jw_arr(w);
        if (mine && f->lv_neighbour)
            gz_jw_raw(w, "{\"code\":\"branch_partly_on_chain\",\"at\":1794434400,\"params\":{}}");
        gz_jw_end_arr(w);
        if (host) {
            gz_jw_key(w, "host_view");
            gz_jw_obj(w);
            gz_jw_kint(w, "funded_sat", 82811);
            gz_jw_kint(w, "members_online", 4);
            gz_jw_kint(w, "members_moved", 0);
            gz_jw_kint(w, "fee_funds_ready_sat", 0);
            gz_jw_kraw(w, "deadlines", "[]");
            gz_jw_kraw(w, "tree", "{\"depth\":1,\"levels\":[{\"kind\":\"fixed\",\"width\":4}],\"leaves\":4,\"leaf\":\"one_member\",\"members\":4}");
            gz_jw_key(w, "recovery");
            if (f->rc_state < 0) {
                gz_jw_null(w);
            } else {
                gz_jw_obj(w);
                gz_jw_kstr(w, "state", f->rc_state == 0 ? "planned" : f->rc_state == 1 ? "running" : "done");
                gz_jw_kint(w, "auto_from_height", RC_AUTO);
                gz_jw_key(w, "auto_from");                   /* UX-S9, proposed: the height as a date */
                s15_date(w, "recover_from", RC_AUTO, "next_date_takes_over");
                gz_jw_kint(w, "back_sat_estimate", 82528);    /* UX plan SC-3, proposed */
                gz_jw_key(w, "progress");
                if (f->rc_state >= 1) s15_recover_progress(w, f);
                else gz_jw_null(w);
                gz_jw_end_obj(w);
            }
            gz_jw_end_obj(w);
        } else {
            gz_jw_knull(w, "host_view");
        }
    }
    gz_jw_end_obj(w);
}

static int s15_is_factory(const char *id)
{
    return strcmp(id, HF15) == 0 || strcmp(id, MF15) == 0 || strcmp(id, EF15) == 0 || strcmp(id, AW15) == 0 ||
           strcmp(id, AD15) == 0 || strcmp(id, XD15) == 0;
}

static void s15_factories(gz_jw *w, gz_fake *f)
{
    static const char *const IDS[] = {HF15, MF15, AW15, AD15, XD15, EF15};
    size_t i;
    for (i = 0; i < sizeof IDS / sizeof IDS[0]; i++) s15_factory(w, f, IDS[i], 1);
}

/* An error the scene was told to give next, with its status and params (15.6, 16.3). */
static int s15_error(gz_api_error *err, const char *code_in)
{
    /* err keeps the pointer; the caller clears its one-shot copy, so keep our own. */
    static char code[24];
    snprintf(code, sizeof code, "%s", code_in);
    if (strcmp(code, "not_yet") == 0) {
        gz_api_err_set(err, code, NULL, "{\"first_valid_height\":%d}", RC_AUTO);
        return 409;
    }
    if (strcmp(code, "member_owed") == 0) {
        gz_api_err_set(err, code, NULL, "{\"members\":[3]}");
        return 409;
    }
    if (strcmp(code, "not_host_factory") == 0) {
        gz_api_err_set(err, code, NULL, NULL);
        return 404;
    }
    if (strcmp(code, "bad_value") == 0) {
        gz_api_err_set(err, code, "/fee_rate_sat_per_kvb", NULL);
        return 400;
    }
    if (strcmp(code, "preview_expired") == 0) {
        gz_api_err_set(err, code, NULL, NULL);
        return 410;
    }
    gz_api_err_set(err, code, NULL, NULL);
    return 409;
}

static void s15_recover_preview(gz_jw *w, gz_fake *f)
{
    char id[32], addr[80];
    snprintf(id, sizeof id, "pv_r15_%d", f->rc_previews);
    snprintf(addr, sizeof addr, "tb1pfakerecover%049d", 6 + f->rc_previews);
    gz_jw_obj(w);
    gz_jw_kstr(w, "preview_id", id);
    gz_jw_kint(w, "tip", TIP);
    gz_jw_kbool(w, "ends_factory_for_members", 1);
    gz_jw_key(w, "destination");
    gz_jw_obj(w);
    gz_jw_kstr(w, "address", addr);
    gz_jw_kint(w, "wallet_index", 6 + f->rc_previews);
    gz_jw_kbool(w, "reserved", 0);
    gz_jw_end_obj(w);
    gz_jw_kint(w, "fee_rate_sat_per_kvb", 100);
    gz_jw_key(w, "transactions");
    gz_jw_arr(w);
    gz_jw_raw(w, "{\"kind\":\"tree\",\"txid\":\"" RC_TREE_TXID "\",\"spends\":[\"funding:0\"],\"valid_from_tip\":330437,"
                 "\"vsize\":167,\"fee_sat\":17,\"fee_paid\":\"prepaid_in_tree\",\"anchor_sat\":240,\"anchor\":\"left_on_chain\"}");
    gz_jw_obj(w);
    gz_jw_kstr(w, "kind", "sweep");
    gz_jw_kstr(w, "txid", RC_SWEEP_TXID);
    gz_jw_kraw(w, "spends", "[\"kickoff:0\",\"kickoff:1\"]");
    gz_jw_kint(w, "amount_in_sat", 82554);
    gz_jw_kint(w, "valid_from_tip", RC_AUTO);
    gz_jw_kint(w, "mined_from_block", RC_AUTO + 1);
    gz_jw_key(w, "valid_from");                          /* UX-S9, proposed: the height as a date */
    s15_date(w, "recover_from", RC_AUTO, "next_date_takes_over");
    gz_jw_kint(w, "vsize", 260);
    gz_jw_kint(w, "fee_sat", 26);
    gz_jw_kint(w, "out_sat", 82528);
    gz_jw_end_obj(w);
    gz_jw_end_arr(w);
    gz_jw_kraw(w, "held", "[]");
    gz_jw_kraw(w, "releases", "[]");
    gz_jw_kint(w, "factory_amount_sat", 82811);
    gz_jw_kint(w, "back_sat", 82528);
    gz_jw_kint(w, "fees_sat", 43);
    gz_jw_kint(w, "left_on_chain_sat", 240);
    gz_jw_kstr(w, "assumes", "no member publishes a path before these heights, and the program runs unlocked at each height");
    gz_jw_kint(w, "expires_at", T0 + 600);
    gz_jw_end_obj(w);
}

static void s15_leave_preview(gz_jw *w, gz_fake *f)
{
    char id[32];
    snprintf(id, sizeof id, "pv_l15_%d", f->lv_previews);
    gz_jw_obj(w);
    gz_jw_kstr(w, "preview_id", id);
    gz_jw_kint(w, "amount_sat_estimate", 0);
    gz_jw_kint(w, "fee_sat_estimate", f->lv_fee);
    gz_jw_kint(w, "blocks", 4);
    gz_jw_kint(w, "transactions", 4);
    gz_jw_key(w, "done_by");
    s15_date(w, "leave_done_by", TIP + 4, "next_date_takes_over");
    gz_jw_kstr(w, "destination", "this_wallet");
    gz_jw_kraw(w, "stops", "[]");
    gz_jw_kraw(w, "needs", "[\"app_running\"]");
    gz_jw_kint(w, "fee_coins_sat", 0);
    gz_jw_kstr(w, "fee_cover", "enough");
    gz_jw_kstr(w, "fee_paid_from", f->lv_fee ? "wallet" : "anchors");
    gz_jw_kraw(w, "cheaper_ways", "[\"wait_for_end\"]");
    gz_jw_kbool(w, "nothing_inside", 1);                 /* UX-S10, proposed */
    gz_jw_kint(w, "affects_members", 3);                 /* UX-S10, proposed */
    gz_jw_kint(w, "expires_at", T0 + 600);
    gz_jw_end_obj(w);
}

/* 15.7: the waiting status by level (1 normal, 2 amber, 3 red, 4 spend-back sent, 5 spent back) */
static void s15_waiting(gz_jw *w, gz_fake *f)
{
    static const int WAITED[] = {0, 3, 12, 31, 36, 36}, ENDS[] = {0, 33, 24, 5, 0, 0};
    int l = f->fw_level;
    gz_jw_obj(w);
    gz_jw_kint(w, "waited_blocks", WAITED[l]);
    gz_jw_kint(w, "ends_in_blocks", ENDS[l]);
    gz_jw_kstr(w, "level", l == 1 ? "normal" : l == 2 ? "amber" : "red");
    gz_jw_kint(w, "since_at", T0 - WAITED[l] * 600);               /* UX-S11, proposed */
    gz_jw_kint(w, "rate_sat_per_kvb", FW_RATE);                     /* UX-S11, proposed */
    gz_jw_key(w, "deadline");                                       /* UX-S11, proposed */
    s15_date(w, "funding_deadline", TIP + ENDS[l], "lobby_cancelled");
    gz_jw_kstr(w, "spend_back", l == 4 ? "sent" : l == 5 ? "done" : NULL);   /* proposed */
    gz_jw_kstr(w, "spend_back_txid", l >= 4 ? SB_TXID : NULL);
    gz_jw_end_obj(w);
}

static void s15_speed_up(gz_jw *w, gz_fake *f)
{
    gz_jw_obj(w);
    gz_jw_kstr(w, "handle", f->fw_handle ? "change" : "none");
    if (f->fw_handle) {
        gz_jw_knull(w, "warning");
        gz_jw_kint(w, "change_sat", 17173);
    } else {
        gz_jw_kraw(w, "warning", "{\"code\":\"no_speed_up_handle\",\"blocks\":36,\"text\":\"This funding can't be sped up if it gets stuck. "
                                 "If it doesn't confirm within 36 blocks, the lobby ends and the members are released. The coins stay yours.\"}");
    }
    gz_jw_kint(w, "lowest_rate_sat_per_kvb", 1000);              /* UX plan SC-9, proposed: the servers' minimum now */
    gz_jw_kbool(w, "sent", f->fw_sped);
    gz_jw_end_obj(w);
}

/* One item of GET /schedule (UX-S5, proposed): a date and what happens then. */
static void s15_item(gz_jw *w, const char *kind, int64_t height, const char *act, const char *actor, int by_itself,
                     const char *condition, int stops_locked, const char *fac, const char *lob, int64_t amount,
                     const char *params)
{
    int64_t left = height - TIP;
    gz_jw_obj(w);
    gz_jw_kstr(w, "kind", kind);
    gz_jw_kint(w, "due_height", height);
    gz_jw_kint(w, "blocks_left", left);
    gz_jw_kint(w, "due_at_estimate", T0 + left * 600);
    gz_jw_kint(w, "due_at_earliest", T0 + left * 300);
    gz_jw_kint(w, "due_at_latest", T0 + left * 900);
    gz_jw_kstr(w, "act", act);
    gz_jw_kstr(w, "actor", actor);
    gz_jw_kbool(w, "by_itself", by_itself);
    gz_jw_kstr(w, "condition", condition);
    gz_jw_kbool(w, "stops_while_locked", stops_locked);
    gz_jw_kstr(w, "factory_id", fac);
    gz_jw_kstr(w, "lobby_id", lob);
    if (amount >= 0) gz_jw_kint(w, "amount_sat", amount);
    else gz_jw_knull(w, "amount_sat");
    gz_jw_knull(w, "fee_budget_sat");
    gz_jw_kraw(w, "params", params ? params : "{}");
    gz_jw_end_obj(w);
}

static void s15_schedule(gz_jw *w, gz_fake *f)
{
    int n = 0;
    gz_jw_obj(w);
    gz_jw_key(w, "items");
    gz_jw_arr(w);
    if (!f->sched_empty) {
        if (f->joined && f->m_outcome == MO_NONE && (f->m_stage == MS_OPEN || f->m_stage == MS_READY_CHECK)) {
            s15_item(w, "lobby_starts_by", TIP + 12, "sign_at_start", "this_app", 1, "if_terms_fit", 1, NULL, LOBBY_ID, -1, NULL);
            n++;
        }
        if (f->host_open && !f->host_cancelled && f->h_stage == MS_OPEN) {
            char p[64];
            snprintf(p, sizeof p, "{\"minimum\":%lld}", (long long)f->h_minimum);
            s15_item(w, "lobby_starts_by", TIP + 12, "start_lobby", "this_app", 1, "app_running", 1, NULL, HOST_LOBBY_ID,
                     f->h_target * f->h_channel * 3 / 2, p);
            n++;
        }
        if (f->h_stage == MS_FUNDING && f->fw_level >= 1 && f->fw_level <= 3) {
            static const int ENDS[] = {0, 33, 24, 5};
            s15_item(w, "funding_deadline", TIP + ENDS[f->fw_level], "spend_back", "this_app", 1, "while_unlocked", 1, NULL,
                     HOST_LOBBY_ID, -1, NULL);
            n++;
        }
        if (f->s15 && f->lv_state == 1) {
            s15_item(w, "leave_step_due", TIP + 1, "leave_alone", "this_app", 1, "app_running", 0, MF15, NULL, -1, NULL);
            n++;
        }
        if (f->s15 && f->rc_state == 0) {
            s15_item(w, "recover_from", RC_AUTO, "host_recover", "this_app", 1, "while_unlocked", 1, HF15, NULL, 82528, NULL);
            n++;
        }
        if (f->s15 && f->lv_state == 0) {
            s15_item(w, "recover_from", RC_AUTO, "host_recover", "host", 0, "none", 0, MF15, NULL, -1, NULL);
            n++;
        }
    }
    gz_jw_end_arr(w);
    if (n) gz_jw_kint(w, "most_urgent", 0);
    else gz_jw_knull(w, "most_urgent");
    gz_jw_kraw(w, "as_of", "{\"height\":330437,\"at\":1794434400}");
    gz_jw_end_obj(w);
}

/* 19: the scene's entries, newest first */
#define S15_SPEND(txid, in, out, fee, rate, idx) \
    "{\"txids\":[\"" txid "\"],\"in_sat\":" #in ",\"out_sat\":" #out ",\"fee_sat\":" #fee ",\"fee_rate_sat_per_kvb\":" #rate \
    ",\"destination_index\":" #idx "}"
static void s15_activity(gz_jw *w, gz_fake *f)
{
#define E(id, kind, lob, fac, who, rule, params, copy, extra) \
    gz_jw_raw(w, "{\"id\":\"" id "\",\"at\":1794434400,\"kind\":\"" kind "\",\"lobby_id\":" lob ",\"factory_id\":" fac \
                 ",\"who_decided\":\"" who "\",\"rule\":" rule ",\"params\":" params ",\"has_saved_copy\":" copy extra "}")
    if (f->fw_level == 5)
        E("act_1522", "funding_spent_back", "\"" HOST_LOBBY_ID "\"", "null", "the_app",
          "{\"code\":\"funding_deadline\",\"params\":{\"deadline_height\":330473}}", "{\"txid\":\"" SB_TXID "\"}", "true", "");
    if (f->fw_sped)
        E("act_1521", "funding_speed_up", "\"" HOST_LOBBY_ID "\"", "null", "you", "null", "{\"txid\":\"" CHILD_TXID "\"}", "true", "");
    if (!f->s15) return;   /* the funding entries above belong to the funding scene; the rest to s15 */
    if (f->lv_state == 2)
        E("act_1512", "leave_alone_done", "null", "\"" MF15 "\"", "the_app", "{\"code\":\"factory_terms\",\"params\":{}}",
          "{}", "false", "");
    if (f->lv_state >= 1)
        E("act_1511", "leave_alone_started", "null", "\"" MF15 "\"", "you", "null", "{\"started_by\":\"you\"}", "false", "");
    if (f->rc_state == 2)
        E("act_1503", "host_recovery_done", "null", "\"" HF15 "\"", "the_app", "{\"code\":\"interim_timeout\",\"params\":{}}",
          "{\"ended_how\":\"host_timeout_recovered\"}", "false", "");
    if (f->rc_state >= 1 && f->rc_step >= 4)
        E("act_1502", "host_recovery_swept", "null", "\"" HF15 "\"", "the_app",
          "{\"code\":\"interim_timeout\",\"params\":{\"auto_from_height\":334175}}",
          "{\"txid\":\"" RC_SWEEP_TXID "\",\"amount_sat\":82528}", "true", "");
    if (f->rc_state >= 1) {
        if (f->rc_auto)
            E("act_1501", "host_recovery_started", "null", "\"" HF15 "\"", "the_app",
              "{\"code\":\"interim_timeout\",\"params\":{\"auto_from_height\":334175}}", "{\"started_by\":\"automatic\"}", "false", "");
        else
            E("act_1501", "host_recovery_started", "null", "\"" HF15 "\"", "you", "null", "{\"started_by\":\"host\"}", "false", "");
    }
    /* A lobby left to free watch room (S1.5, A5); and, in the shape of Slice 2
     * (UX-S3, UX-S4), an entry the locked watcher wrote, not yet checked on chain. */
    E("act_1532", "old_state_answered", "null", "\"" MF15 "\"", "the_watcher", "{\"code\":\"old_state\",\"params\":{}}",
      "{\"result\":\"sent\"}", "false", ",\"written_while_locked\":true,\"chain_checked_at\":null");
    /* ... and one that claims coins came back, with a saved copy: not fact until checked (Q10, UX-D3 (a)) */
    E("act_1533", "host_recovery_swept", "null", "\"" HF15 "\"", "the_watcher", "{\"code\":\"interim_timeout\",\"params\":{}}",
      "{\"txid\":\"" RC_SWEEP_TXID "\",\"amount_sat\":77777}", "true", ",\"written_while_locked\":true,\"chain_checked_at\":null");
    E("act_1531", "lobby_dropped_for_room", "\"lob_b015\"", "\"" AD15 "\"", "the_app", "{\"code\":\"watch_budget\",\"params\":{}}",
      "{}", "false", "");
#undef E
}

/* GET /activity/{id} for the scene's entries with a saved copy; 0 when it is not one */
static int s15_activity_one(gz_jw *w, gz_fake *f, const char *id)
{
    const char *kind, *who, *rule, *params, *spend, *lob = NULL, *fac = NULL;
    if (strcmp(id, "act_1502") == 0 && f->rc_state >= 1 && f->rc_step >= 4) {
        kind = "host_recovery_swept"; who = "the_app"; fac = HF15;
        rule = "{\"code\":\"interim_timeout\",\"params\":{\"auto_from_height\":334175}}";
        params = "{\"txid\":\"" RC_SWEEP_TXID "\",\"amount_sat\":82528}";
        spend = S15_SPEND(RC_SWEEP_TXID, 82554, 82528, 26, 100, 7);
    } else if (strcmp(id, "act_1533") == 0 && f->s15) {
        kind = "host_recovery_swept"; who = "the_watcher"; fac = HF15;
        rule = "{\"code\":\"interim_timeout\",\"params\":{}}";
        params = "{\"txid\":\"" RC_SWEEP_TXID "\",\"amount_sat\":77777}";
        spend = S15_SPEND(RC_SWEEP_TXID, 77803, 77777, 26, 100, 9);
    } else if (strcmp(id, "act_1521") == 0 && f->fw_sped) {
        kind = "funding_speed_up"; who = "you"; lob = HOST_LOBBY_ID; rule = "null";
        params = "{\"txid\":\"" CHILD_TXID "\"}";
        spend = S15_SPEND(CHILD_TXID, 17173, 16792, 381, 1000, 12);
    } else if (strcmp(id, "act_1522") == 0 && f->fw_level == 5) {
        kind = "funding_spent_back"; who = "the_app"; lob = HOST_LOBBY_ID;
        rule = "{\"code\":\"funding_deadline\",\"params\":{\"deadline_height\":330473}}";
        params = "{\"txid\":\"" SB_TXID "\"}";
        spend = S15_SPEND(SB_TXID, 1131000, 1130950, 50, 100, 13);
    } else {
        return 0;
    }
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", id);
    gz_jw_kint(w, "at", T0);
    gz_jw_kstr(w, "kind", kind);
    gz_jw_kstr(w, "lobby_id", lob);
    gz_jw_kstr(w, "factory_id", fac);
    gz_jw_kstr(w, "who_decided", who);
    gz_jw_kraw(w, "rule", rule);
    gz_jw_kraw(w, "params", params);
    gz_jw_kbool(w, "has_saved_copy", 1);
    if (strcmp(id, "act_1533") == 0) {                  /* the watcher's report, written while locked */
        gz_jw_kbool(w, "written_while_locked", 1);
        gz_jw_knull(w, "chain_checked_at");
    }
    gz_jw_key(w, "saved_copy");
    gz_jw_obj(w);
    gz_jw_kint(w, "saved_at", T0);
    gz_jw_kraw(w, "spend", spend);
    gz_jw_end_obj(w);
    gz_jw_end_obj(w);
    return 1;
}

/* The scene's calls; -1 when the call is not the scene's. Under f->mu. */
static int s15_call(gz_fake *f, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    const gz_json *b = c->body;
    switch (c->id) {
    case GZ_API_C_SCHEDULE:
        if (f->sched_empty == 2) {
            gz_api_err_set(err, "not_in_this_release", NULL, "{\"release\":\"1.5\"}");
            return 501;
        }
        s15_schedule(w, f);
        return 200;
    case GZ_API_C_HOST_SETUP_GET:
        gz_jw_obj(w);
        gz_jw_kint(w, "version", f->setup_version);
        gz_jw_kstr(w, "speed_up_output", f->setup_speed_up);
        gz_jw_end_obj(w);
        return 200;
    case GZ_API_C_HOST_SETUP_PUT: {
        const char *v = gz_json_get(b, "speed_up_output") ? gz_json_get(b, "speed_up_output")->s : NULL;
        if (jint(b, "based_on_version", -1) != f->setup_version) {
            gz_api_err_set(err, "changed_elsewhere", "/based_on_version", NULL);
            return 409;
        }
        if (!v || (strcmp(v, "auto") && strcmp(v, "always") && strcmp(v, "never"))) {
            gz_api_err_set(err, "bad_value", "/speed_up_output", NULL);
            return 400;
        }
        snprintf(f->setup_speed_up, sizeof f->setup_speed_up, "%s", v);
        f->setup_version++;
        gz_jw_obj(w);
        gz_jw_kint(w, "version", f->setup_version);
        gz_jw_kstr(w, "speed_up_output", f->setup_speed_up);
        gz_jw_end_obj(w);
        return 200;
    }
    case GZ_API_C_SPEED_UP_PREVIEW:
    case GZ_API_C_SPEED_UP: {
        int64_t rate = jint(b, "fee_rate_sat_per_kvb", 0);
        char id[32];
        if (strcmp(c->path_id, HOST_LOBBY_ID) != 0) return not_found(err);
        if (f->h_stage != MS_FUNDING || f->fw_level < 1 || f->fw_level > 3) {
            gz_api_err_set(err, "not_waiting", NULL, NULL);
            return 409;
        }
        if (!f->fw_handle) {
            gz_api_err_set(err, "no_speed_up_handle", NULL, NULL);
            return 409;
        }
        if (c->id == GZ_API_C_SPEED_UP_PREVIEW) {
            /* the funding (300 vB, 30 sat) and the child (111 vB) together at the rate asked */
            if (rate <= FW_RATE || rate > 10 * FW_RATE * 10) {
                gz_api_err_set(err, "bad_value", "/fee_rate_sat_per_kvb", NULL);
                return 400;
            }
            snprintf(id, sizeof id, "pv_s15_%lld", (long long)rate);
            gz_jw_obj(w);
            gz_jw_kstr(w, "preview_id", id);
            gz_jw_kstr(w, "spends", "change");
            gz_jw_kint(w, "change_sat", 17173);
            gz_jw_kint(w, "child_vsize", 111);
            gz_jw_kint(w, "child_fee_sat", (rate * 411 + 999) / 1000 - 30);
            gz_jw_kint(w, "package_rate_sat_per_kvb", rate);
            gz_jw_kint(w, "expires_at", T0 + 600);
            gz_jw_end_obj(w);
            return 200;
        } else {
            const gz_json *pid = gz_json_get(b, "preview_id");
            long long r = 0;
            if (!pid || pid->type != GZ_JSON_STR || sscanf(pid->s, "pv_s15_%lld", &r) != 1 || r <= FW_RATE) {
                gz_api_err_set(err, "preview_expired", NULL, NULL);
                return 410;
            }
            if (jint(b, "confirm_fee_sat", -1) != (r * 411 + 999) / 1000 - 30) {
                gz_api_err_set(err, "confirm_mismatch", "/confirm_fee_sat", NULL);
                return 409;
            }
            f->fw_sped = 1;
            gz_jw_obj(w);
            gz_jw_kstr(w, "txid", CHILD_TXID);
            gz_jw_kint(w, "child_fee_sat", (r * 411 + 999) / 1000 - 30);
            gz_jw_end_obj(w);
            return 202;
        }
    }
    case GZ_API_C_RECOVER_PREVIEW:
    case GZ_API_C_RECOVER:
    case GZ_API_C_RECOVER_GET: {
        if (!f->s15 || strcmp(c->path_id, HF15) != 0) {
            gz_api_err_set(err, "not_host_factory", NULL, NULL);
            return 404;
        }
        if (c->id == GZ_API_C_RECOVER_GET) {
            if (f->rc_state < 1) {
                gz_api_err_set(err, "not_recovering", NULL, NULL);
                return 409;
            }
            s15_recover_progress(w, f);
            return 200;
        }
        if (c->id == GZ_API_C_RECOVER_PREVIEW) {
            if (f->rc_next[0] && strcmp(f->rc_next, "preview_expired") != 0) {
                int st = s15_error(err, f->rc_next);
                f->rc_next[0] = 0;
                return st;
            }
            if (f->rc_state < 0) return s15_error(err, "no_recovery_plan");
            if (f->rc_state == 2) return s15_error(err, "nothing_to_recover");
            if (f->rc_state == 1) return s15_error(err, "not_yet");
            f->rc_previews++;
            s15_recover_preview(w, f);
            return 200;
        } else {
            const gz_json *pid = gz_json_get(b, "preview_id");
            char want[32];
            const char *cf = gz_json_get(b, "confirm") ? gz_json_get(b, "confirm")->s : NULL;
            snprintf(want, sizeof want, "pv_r15_%d", f->rc_previews);
            if (strcmp(f->rc_next, "preview_expired") == 0) {     /* an address was handed out since */
                f->rc_next[0] = 0;
                return s15_error(err, "preview_expired");
            }
            if (f->rc_state != 0 || !pid || pid->type != GZ_JSON_STR || strcmp(pid->s, want) != 0)
                return s15_error(err, "preview_expired");
            if (!cf || strcmp(cf, "recover") != 0) {
                gz_api_err_set(err, "confirm_mismatch", "/confirm", NULL);
                return 409;
            }
            if (jint(b, "confirm_back_sat", -1) != 82528) {
                gz_api_err_set(err, "confirm_mismatch", "/confirm_back_sat", "{\"expected\":82528}");
                return 409;
            }
            if (c->phase == GZ_API_PHASE_CHECK) return 0;     /* on to the passphrase */
            f->rc_state = 1;
            f->rc_step = 0;
            f->rc_auto = 0;
            s15_recover_progress(w, f);
            return 202;
        }
    }
    case GZ_API_C_LEAVE_PREVIEW:
    case GZ_API_C_LEAVE_ALONE:
    case GZ_API_C_LEAVE_PROGRESS: {
        if (!f->s15 || !s15_is_factory(c->path_id)) return not_found(err);
        if (strcmp(c->path_id, HF15) == 0) return s15_error(err, "host_factory");
        if (strcmp(c->path_id, MF15) != 0) return s15_error(err, "already_exiting");
        if (c->id == GZ_API_C_LEAVE_PROGRESS) {
            gz_jw_obj(w);
            gz_jw_key(w, "exit_progress");
            if (f->lv_state >= 1) s15_leave_progress(w, f);
            else gz_jw_null(w);
            gz_jw_end_obj(w);
            return 200;
        }
        if (c->id == GZ_API_C_LEAVE_PREVIEW) {
            if (f->lv_next[0]) {
                int st = s15_error(err, f->lv_next);
                f->lv_next[0] = 0;
                return st;
            }
            if (f->lv_state >= 1) return s15_error(err, "already_exiting");
            f->lv_previews++;
            s15_leave_preview(w, f);
            return 200;
        } else {
            const gz_json *pid = gz_json_get(b, "preview_id");
            char want[32];
            const char *cf = gz_json_get(b, "confirm") ? gz_json_get(b, "confirm")->s : NULL;
            snprintf(want, sizeof want, "pv_l15_%d", f->lv_previews);
            if (f->lv_state >= 1) return s15_error(err, "already_exiting");
            if (!pid || pid->type != GZ_JSON_STR || strcmp(pid->s, want) != 0) return s15_error(err, "preview_expired");
            if (!cf || strcmp(cf, "leave_alone") != 0 || jint(b, "confirm_amount_sat_estimate", -1) != 0) {
                gz_api_err_set(err, "confirm_mismatch", NULL, NULL);
                return 409;
            }
            if (c->phase == GZ_API_PHASE_CHECK) return 0;     /* on to the passphrase */
            f->lv_state = 1;
            f->lv_step = 0;
            s15_leave_progress(w, f);
            return 202;
        }
    }
    default:
        return -1;
    }
}

/* The scene's attention items (11.4), in f->attention_extra by the "attention" line. */
static int s15_attention(gz_fake *f, const char *code)
{
    gz_api_attention *a;
    if (f->attention_extra_n >= 8) return -1;
    a = &f->attention_extra[f->attention_extra_n];
    memset(a, 0, sizeof *a);
    a->code = NULL;
    if (strcmp(code, "lobby_starts_soon") == 0) {
        a->id = "att_15a"; a->code = "lobby_starts_soon"; a->lobby_id = LOBBY_ID; a->lobby_role = "joined";
        a->due_json = "{\"kind\":\"lobby_starts_by\",\"due_height\":330439,\"blocks_left\":2,\"due_at_estimate\":1794435600,"
                      "\"due_at_earliest\":1794435000,\"due_at_latest\":1794436200,"
                      "\"at_zero\":{\"code\":\"lobby_applies_start_rule\",\"needs\":[]},\"state\":\"soon\"}";
        a->params_json = "{}";
    } else if (strcmp(code, "watch_dropped") == 0) {
        a->id = "att_15b"; a->code = "watch_dropped"; a->factory_id = AD15; a->params_json = "{\"lobby_id\":\"lob_b015\"}";
    } else if (strcmp(code, "watch_budget_full") == 0) {
        a->id = "att_15c"; a->code = "watch_budget_full"; a->params_json = "{}";
    } else if (strcmp(code, "funding_unwatched") == 0) {
        a->id = "att_15d"; a->code = "funding_unwatched"; a->factory_id = FACTORY_ID; a->params_json = "{}";
    } else if (strcmp(code, "host_sweep_below_floor") == 0) {
        a->id = "att_15e"; a->code = "host_sweep_below_floor"; a->factory_id = HF15; a->params_json = "{\"count\":2,\"fee_rate_sat_per_kvb\":100}";
    } else if (strcmp(code, "host_recovery_held") == 0) {
        a->id = "att_15f"; a->code = "host_recovery_held"; a->factory_id = HF15; a->params_json = "{\"members\":[3],\"count\":1}";
    } else if (strcmp(code, "host_recovery_unplanned") == 0) {
        a->id = "att_15g"; a->code = "host_recovery_unplanned"; a->factory_id = HF15; a->params_json = "{\"reason\":\"bad_tree\"}";
    } else {
        return -1;
    }
    f->attention_extra_n++;
    return 0;
}

/* The scene's lines of the story's script; -1 when the line is not the scene's. Under f->mu. */
static int s15_cmd(gz_fake *f, const char *line, int *n_factory, int *n_host, int *n_lobby, int *n_status)
{
    *n_factory = *n_status = 1;
    if (strcmp(line, "s15") == 0) {
        f->s15 = 1;
    } else if (strncmp(line, "recover-next ", 13) == 0) {
        snprintf(f->rc_next, sizeof f->rc_next, "%s", line + 13);
    } else if (strcmp(line, "recover-step") == 0) {
        if (f->rc_state == 1 && ++f->rc_step >= 6) f->rc_state = 2;
    } else if (strcmp(line, "recover-auto") == 0) {
        if (f->rc_state == 0) { f->rc_state = 1; f->rc_step = 0; f->rc_auto = 1; }
    } else if (strcmp(line, "recover-none") == 0) {
        f->rc_state = -1;
    } else if (strncmp(line, "leave-next ", 11) == 0) {
        snprintf(f->lv_next, sizeof f->lv_next, "%s", line + 11);
    } else if (strcmp(line, "leave-step") == 0) {
        if (f->lv_state == 1 && ++f->lv_step >= LV_BURIED_AT) {
            f->lv_state = 2;
            f->lv_how = GZ_API_XE_TREE_PATH_DONE;
            f->lv_late = f->lv_outbid = 0;
        }
    } else if (strncmp(line, "leave-end ", 10) == 0) {
        /* the exit ends another way the engine knows (exit.md 6.8): by its name in the program's list */
        int k, how = 0;
        for (k = 1; k < GZ_API_XE_N; k++)
            if (strcmp(line + 10, gz_api_exit_ended[k]) == 0) how = k;
        if (!how || f->lv_state != 1) return -1;
        f->lv_state = 2;
        f->lv_how = how;
        f->lv_late = f->lv_outbid = 0;
    } else if (strncmp(line, "leave-fee ", 10) == 0) {
        f->lv_fee = atoi(line + 10);
    } else if (strcmp(line, "leave-expire") == 0) {
        f->lv_previews++;                               /* a new block: the preview on screen is not the plan now */
    } else if (strcmp(line, "leave-at-risk") == 0) {
        f->lv_risk = 1;
    } else if (strcmp(line, "leave-late") == 0) {
        f->lv_late = 1;
    } else if (strcmp(line, "leave-outbid") == 0) {
        f->lv_outbid = 1;
    } else if (strcmp(line, "neighbour-left") == 0) {
        f->lv_neighbour = 1;
    } else if (strcmp(line, "host-funding") == 0) {
        /* a hosted lobby, opened and started, its funding broadcast (the host story's funding stage) */
        f->host_open = 1;
        f->host_cancelled = 0;
        snprintf(f->h_name, sizeof f->h_name, "%s", "Plum Street, daily");
        f->h_target = 30;
        f->h_minimum = 20;
        f->h_channel = 25000;
        f->h_ready = 30;
        f->h_stage = MS_FUNDING;
        f->h_round = 4;
        f->h_conf = 0;
        f->h_funded_sat = f->h_ready * f->h_channel * 3 / 2;
        f->set_aside_sat = 0;
        if (!f->fw_level) f->fw_level = 1;
        *n_host = 1;
    } else if (strcmp(line, "member-funding") == 0) {
        f->joined = f->ready = 1;
        f->m_stage = MS_FUNDING;
        f->m_round = 4;
        f->m_conf = 0;
        if (!f->fw_level) f->fw_level = 1;
        *n_lobby = 1;
    } else if (strncmp(line, "funding-wait ", 13) == 0) {
        static const char *const L[] = {"", "normal", "amber", "red", "spend-back", "spent-back"};
        int i, l = 0;
        for (i = 1; i < 6; i++) if (strcmp(line + 13, L[i]) == 0) l = i;
        if (!l) return -1;
        f->fw_level = l;
        *n_host = *n_lobby = 1;
    } else if (strcmp(line, "speed-up-handle none") == 0) {
        f->fw_handle = 0;
        *n_host = 1;
    } else if (strcmp(line, "speed-up-handle change") == 0) {
        f->fw_handle = 1;
        *n_host = 1;
    } else if (strcmp(line, "schedule-empty") == 0) {
        f->sched_empty = 1;
    } else if (strcmp(line, "schedule-off") == 0) {
        f->sched_empty = 2;                            /* answered as a program without the call does */
    } else if (strcmp(line, "member-joined") == 0) {
        f->joined = f->ready = 1;
        f->m_stage = MS_OPEN;
        *n_lobby = 1;
    } else if (strncmp(line, "attention ", 10) == 0) {
        return s15_attention(f, line + 10);
    } else {
        *n_factory = *n_status = 0;
        return -1;
    }
    return 0;
}

/* The scene's status: the leaving's attention items (11.4) and its doing. Under f->mu. */
static void s15_status(gz_fake *f, gz_api_status_facts *s)
{
#define ATT15(i_, c, fac, pj) do { \
        if (s->nattention < GZ_API_MAX_ATTENTION) { \
            gz_api_attention *a_ = &s->attention[s->nattention++]; \
            memset(a_, 0, sizeof *a_); \
            a_->id = (i_); a_->code = (c); a_->factory_id = (fac); a_->params_json = (pj); \
        } \
    } while (0)
    if (!f->s15 || f->wallet != GZ_API_WALLET_UNLOCKED) return;
    if (f->lv_state == 1 && f->lv_late) ATT15("att_15h", "exit_step_late", MF15, "{\"step\":3}");
    if (f->lv_state == 1 && f->lv_outbid) ATT15("att_15i", "exit_step_held_back", MF15, "{\"step\":2}");
    if (f->lv_risk) ATT15("att_15k", "unexplained_spend", MF15, "{}");   /* the engine's S8 note (exit.md 6.8) */
    if (f->lv_neighbour && f->lv_state == 0) ATT15("att_15j", "branch_partly_on_chain", MF15, "{}");
#undef ATT15
}

static int call_inner(void *be, const gz_api_call *c, gz_jw *w, gz_api_error *err, int *effect)
{
    gz_fake *f = be;
    const gz_json *b = c->body;
    int status = 200, i;
    pthread_mutex_lock(&f->mu);
    status = s15_call(f, c, w, err);
    if (status != -1) {
        pthread_mutex_unlock(&f->mu);
        return status;
    }
    status = 200;
    switch (c->id) {
    case GZ_API_C_SETUP_GET:
        gz_jw_obj(w);
        gz_jw_kstr(w, "state", f->wallet == GZ_API_WALLET_NONE ? "none" : f->restoring ? "restoring"
                               : f->setup_ready ? "ready" : "created_not_finished");
        gz_jw_kstr(w, "network", "signet");
        gz_jw_kraw(w, "networks", "[{\"id\":\"signet\",\"available\":true},"
                                  "{\"id\":\"testnet4\",\"available\":false,\"reason\":\"one_operator\"},"
                                  "{\"id\":\"mainnet\",\"available\":false,\"reason\":\"switched_off_in_release\"}]");
        gz_jw_kint(w, "words", 24);
        gz_jw_end_obj(w);
        break;
    case GZ_API_C_RESTORE_GET:
        gz_jw_obj(w);
        gz_jw_kstr(w, "state", f->restoring ? "scanning_chain" : "done");
        gz_jw_kint(w, "on_chain_found_sat", f->restoring ? 48000 : 0);
        gz_jw_kstr(w, "factories", "need_backup");
        gz_jw_kraw(w, "lost_seats", "[]");
        gz_jw_end_obj(w);
        break;
    case GZ_API_C_FINISH_SETUP: {
        const gz_json *p = gz_json_get(b, "preset"), *fd = gz_json_get(b, "find");
        if (f->wallet == GZ_API_WALLET_NONE) { gz_api_err_set(err, "no_wallet", NULL, NULL); status = 409; break; }
        if (strcmp(p->s, "cautious") != 0 && strcmp(p->s, "everyday") != 0 && strcmp(p->s, "wide") != 0) {
            gz_api_err_set(err, "bad_value", "/preset", NULL);
            status = 400;
            break;
        }
        if (strcmp(fd->s, "browse") != 0) {           /* tell_me and join_for_me are 1.0.0 (12.3) */
            gz_api_err_set(err, "bad_value", "/find", "{\"allowed\":[\"browse\"]}");
            status = 400;
            break;
        }
        f->setup_ready = 1;
        snprintf(f->cond_preset, sizeof f->cond_preset, "%s", p->s);
        gz_jw_obj(w);
        gz_jw_kstr(w, "state", "ready");
        gz_jw_end_obj(w);
        break;
    }
    case GZ_API_C_BACKUP_GET: {
        int left = 3;
        for (i = 0; i < 3; i++)
            if (f->check_times[i] && c->now - f->check_times[i] < 86400) left--;
        gz_jw_obj(w);
        gz_jw_key(w, "words");                          /* S1: the words part only (12.5) */
        gz_jw_obj(w);
        if (f->words_checked_at) gz_jw_kint(w, "checked_at", f->words_checked_at);
        else gz_jw_knull(w, "checked_at");
        gz_jw_kint(w, "checks_left_today", left);
        gz_jw_end_obj(w);
        gz_jw_end_obj(w);
        break;
    }
    case GZ_API_C_CONDITIONS_GET:
        conditions(w, f);
        break;
    case GZ_API_C_CONDITIONS_PREVIEW:
    case GZ_API_C_CONDITIONS_PUT: {
        const char *names[12];
        const gz_json *cond = gz_json_get(b, "conditions");
        int n = examine(f, cond, names, err);
        if (n < 0) { status = strcmp(err->code, "below_floor") == 0 ? 409 : 400; break; }
        if (c->id == GZ_API_C_CONDITIONS_PREVIEW) f->previews++;
        if (n > 0 && n < 12 && f->loosen_extra_after && f->previews >= f->loosen_extra_after) {
            int have = 0;
            for (i = 0; i < n; i++) have |= strcmp(names[i], "max_fee_ppm") == 0;
            if (!have) names[n++] = "max_fee_ppm";
        }
        if (c->id == GZ_API_C_CONDITIONS_PREVIEW) {
            int64_t fee = jint(cond, "max_joining_fee_sat", f->cond_max_joining_fee_sat);
            gz_jw_obj(w);
            gz_jw_key(w, "fit_summary");
            gz_jw_obj(w);
            gz_jw_kint(w, "listed", 2);
            {
                const gz_json *rv = gz_json_get(cond, "require_host_reserve");
                gz_jw_kint(w, "fit", fit_count(f, rv && rv->type == GZ_JSON_BOOL && rv->i, fee));
            }
            gz_jw_kint(w, "fits_only_now", 0);
            gz_jw_knull(w, "excluded_most_by");
            gz_jw_end_obj(w);
            gz_jw_key(w, "would_leave");
            gz_jw_arr(w);
            if (f->joined && !f->left && fee < 1500)
                gz_jw_raw(w, "{\"lobby_id\":\"lob_7k2q\",\"failures\":[{\"condition\":\"max_joining_fee_sat\","
                             "\"yours\":1000,\"offered\":1500}]}");
            gz_jw_end_arr(w);
            gz_jw_key(w, "loosens");
            gz_jw_arr(w);
            for (i = 0; i < n; i++) gz_jw_str(w, names[i]);
            gz_jw_end_arr(w);
            gz_jw_kraw(w, "problems", "[]");
            gz_jw_end_obj(w);
            break;
        }
        if (f->story && f->m_stage == MS_SIGNING) {       /* not during the seconds of signing (13.1) */
            gz_api_err_set(err, "signing_now", NULL, NULL);
            status = 409;
            break;
        }
        if (jint(b, "based_on_version", -1) != f->cond_version) {
            gz_api_err_set(err, "changed_elsewhere", "/based_on_version", "{\"version\":%lld}", (long long)f->cond_version);
            status = 409;
            break;
        }
        if (n > 0) {                                    /* loosening: kind B, with the exact list (4.8) */
            const gz_json *cl = gz_json_get(b, "confirm_loosens"), *e;
            int match = cl != NULL && (int)cl->len == n;
            if (!c->fresh) { gz_api_err_set(err, "fresh_sign_in_needed", NULL, NULL); status = 403; break; }
            for (i = 0; match && i < n; i++) {
                int seen = 0;
                for (e = cl->child; e; e = e->next)
                    if (e->type == GZ_JSON_STR && strcmp(e->s, names[i]) == 0) seen = 1;
                if (!seen) match = 0;
            }
            if (!match) {
                char list[256];
                size_t o = 0;
                list[0] = 0;
                for (i = 0; i < n && o < sizeof list - 40; i++)
                    o += (size_t)snprintf(list + o, sizeof list - o, "%s\"%s\"", i ? "," : "", names[i]);
                gz_api_err_set(err, "confirm_mismatch", "/confirm_loosens", "{\"expected\":[%s]}", list);
                status = 409;
                break;
            }
        }
        {
            int left_now = 0;
            int64_t fee = jint(cond, "max_joining_fee_sat", f->cond_max_joining_fee_sat);
            apply_cond(f, cond);
            f->cond_version++;
            snprintf(f->cond_preset, sizeof f->cond_preset, "custom");
            if (f->joined && !f->left && fee < 1500) {   /* tightening leaves a lobby that no longer fits (13.2) */
                f->left = 1;
                f->joined = 0;
                left_now = 1;
            }
            conditions(w, f);
            /* the GET answer plus left_lobbies: reopen the object */
            if (w->len && w->buf[w->len - 1] == '}') {
                w->len--;
                w->depth = 1;
                w->count[0] = 1;
                gz_jw_key(w, "left_lobbies");
                gz_jw_arr(w);
                if (left_now) gz_jw_str(w, LOBBY_ID);
                gz_jw_end_arr(w);
                gz_jw_end_obj(w);
            }
            if (f->srv) gz_api_notify(f->srv, "conditions", NULL);
        }
        break;
    }
    case GZ_API_C_DISCOVERY_QUERY: {
        const char *h = gz_json_get(b, "host")->s;
        size_t n = strlen(h), k;
        int ok = n >= 66;
        for (k = 0; ok && k < 66; k++)
            if (!((h[k] >= '0' && h[k] <= '9') || (h[k] >= 'a' && h[k] <= 'f'))) ok = 0;
        if (ok && n > 66 && h[66] != '@') ok = 0;
        if (!ok) { gz_api_err_set(err, "bad_host_address", "/host", NULL); status = 400; break; }
        if (f->query_last_at && c->now - f->query_last_at < 10) {   /* once per 10 s per host (21) */
            gz_api_err_set(err, "rate_limited", NULL, "{\"retry_after_s\":%lld}", (long long)(10 - (c->now - f->query_last_at)));
            status = 429;
            break;
        }
        f->query_last_at = c->now;
        f->query_no++;
        gz_jw_obj(w);
        {
            char q[32];
            snprintf(q, sizeof q, "q_%lld", (long long)f->query_no);
            gz_jw_kstr(w, "query_id", q);
            gz_jw_kstr(w, "state", "asking");
            if (f->srv) gz_api_notify(f->srv, "discovery", q);
        }
        gz_jw_end_obj(w);
        status = 202;
        break;
    }
    case GZ_API_C_DISCOVERY_QUERY_GET: {
        char q[32];
        snprintf(q, sizeof q, "q_%lld", (long long)f->query_no);
        if (!f->query_no || strcmp(c->path_id, q) != 0) { status = not_found(err); break; }
        gz_jw_obj(w);
        gz_jw_kstr(w, "query_id", q);
        gz_jw_kstr(w, "state", "answered");
        gz_jw_kraw(w, "lobbies", "[\"lob_7k2q\",\"lob_b19d\"]");
        gz_jw_knull(w, "failed_because");
        gz_jw_kint(w, "asked_at", f->query_last_at);
        gz_jw_kint(w, "answered_at", f->query_last_at);
        gz_jw_end_obj(w);
        break;
    }
    case GZ_API_C_DIAG_EXPORT:
        /* the fake keeps no trace */
        gz_api_err_set(err, "diagnostics_empty", NULL, NULL);
        return 409;
    case GZ_API_C_DIAG_EXPORT_GET:
    case GZ_API_C_DIAG_CHAIN:
        gz_api_err_set(err, "not_found", NULL, NULL);
        return 404;
    case GZ_API_C_DIAG_ERASE:
        gz_jw_obj(w);
        gz_jw_kint(w, "segments_deleted", 0);
        gz_jw_kint(w, "bytes_freed", 0);
        gz_jw_end_obj(w);
        break;
    case GZ_API_C_DIAG_ENTRIES:
        /* the fake keeps no trace */
        gz_jw_obj(w);
        gz_jw_kstr(w, "level", "redacted");
        gz_jw_kraw(w, "entries", "[]");
        gz_jw_knull(w, "next_cursor");
        gz_jw_kint(w, "entries_invalid", 0);
        gz_jw_kint(w, "segments_unreadable", 0);
        gz_jw_end_obj(w);
        break;
    case GZ_API_C_DIAG_SETTINGS_GET:
    case GZ_API_C_DIAG_SETTINGS_PATCH: {
        /* 20.5: the fake keeps the mode only; until restart, never timed. */
        static int diag_on;
        if (c->id == GZ_API_C_DIAG_SETTINGS_PATCH) {
            const gz_json *m = c->body ? gz_json_get(c->body, "mode") : NULL;
            const char *mv = m && m->type == GZ_JSON_STR ? m->s : NULL;
            if (mv && strcmp(mv, "off") && strcmp(mv, "until_restart") && strcmp(mv, "1h") && strcmp(mv, "24h")) {
                gz_api_err_set(err, "bad_value", "/mode", NULL);
                return 400;
            }
            if (mv) diag_on = strcmp(mv, "off") != 0;
        }
        gz_jw_obj(w);
        gz_jw_kint(w, "version", 1);
        gz_jw_kbool(w, "on", diag_on);
        if (diag_on) gz_jw_kstr(w, "source", "person");
        else gz_jw_knull(w, "source");
        gz_jw_knull(w, "until");
        gz_jw_kstr(w, "build_default", "off");
        gz_jw_kstr(w, "state", diag_on ? "writing" : "off");
        gz_jw_kint(w, "cap_bytes", 524288000);
        gz_jw_kint(w, "keep_days", 30);
        gz_jw_kint(w, "used_bytes", 0);
        gz_jw_knull(w, "oldest_at");
        gz_jw_kint(w, "dropped_this_run", 0);
        gz_jw_end_obj(w);
        break;
    }
    case GZ_API_C_CONNECTIONS_GET:
    case GZ_API_C_CONNECTIONS_PATCH:
    case GZ_API_C_CHAIN_KEY_CONFIRM:
    case GZ_API_C_CHAIN_ACCEPT_ONE:
    case GZ_API_C_CHAIN_SWAP_NOW: {
        /* the chain sources (fake_chain.c, local-api.md 20.3.1); every change kind A */
        const char *hosts = f->query_no ? "[{\"key\":\"" HOST_KEY "\",\"address\":\"tomato.example:9735\",\"source\":\"added\"}]" : "[]";
        int chk = c->phase == GZ_API_PHASE_CHECK;
        if (c->id == GZ_API_C_CONNECTIONS_GET) gz_fake_connections_get(w, hosts);
        else if (c->id == GZ_API_C_CONNECTIONS_PATCH) status = gz_fake_connections_patch(c->body, w, err, hosts, chk);
        else if (c->id == GZ_API_C_CHAIN_KEY_CONFIRM) status = gz_fake_chain_key(c->body, w, err, hosts, chk);
        else if (c->id == GZ_API_C_CHAIN_ACCEPT_ONE) status = gz_fake_chain_accept(c->body, w, err, hosts, chk);
        else status = gz_fake_chain_swap_now(c->body, w, err, hosts, chk);
        break;
    }
    case GZ_API_C_LOBBIES: {
        int only_fits = 0;
        for (i = 0; i < c->nquery; i++)
            if (strcmp(c->query_name[i], "show") == 0 && strcmp(c->query_value[i], "fits") == 0) only_fits = 1;
        gz_jw_obj(w);
        gz_jw_key(w, "items");
        gz_jw_arr(w);
        lobby(w, f, LOBBY_ID, 1);
        if (!only_fits || fits(f, 5000)) lobby(w, f, LOBBY2_ID, 1);
        gz_jw_end_arr(w);
        gz_jw_knull(w, "next_cursor");
        gz_jw_kraw(w, "as_of", "{\"height\":330437,\"at\":1794434400}");
        gz_jw_end_obj(w);
        break;
    }
    case GZ_API_C_LOBBY:
        if (strcmp(c->path_id, LOBBY_ID) != 0 && strcmp(c->path_id, LOBBY2_ID) != 0) { status = not_found(err); break; }
        lobby(w, f, c->path_id, 0);
        break;
    case GZ_API_C_JOIN: {
        char dg[65];
        int first = strcmp(c->path_id, LOBBY_ID) == 0;
        if (!first && strcmp(c->path_id, LOBBY2_ID) != 0) { status = not_found(err); break; }
        if (f->pause_on) { gz_api_err_set(err, "paused", NULL, NULL); status = 409; break; }
        if (f->story && first && f->m_stage != MS_OPEN) { gz_api_err_set(err, "not_open", NULL, NULL); status = 409; break; }
        if (f->story ? (first ? f->joined : f->joined2) : f->joined) { gz_api_err_set(err, "already_in_lobby", NULL, "{\"lobby_id\":\"" LOBBY_ID "\"}"); status = 409; break; }
        if (f->chain_state != GZ_API_CHAIN_AGREE && f->chain_state != GZ_API_CHAIN_LAGGING) {
            gz_api_err_set(err, "chain_in_doubt", NULL, NULL);
            status = 409;
            break;
        }
        if (f->story && f->join_list_fail) {             /* a refusal on a list and a range, with both values */
            f->join_list_fail = 0;
            gz_api_err_set(err, "conditions_not_met", NULL, "{\"failures\":%s}", LIST_FAILURES);
            status = 409;
            break;
        }
        if (!fits(f, first ? 1500 : 5000)) {           /* a refusal carries both numbers (8) */
            gz_api_err_set(err, "conditions_not_met", NULL,
                           "{\"failures\":[{\"condition\":\"max_joining_fee_sat\",\"yours\":%lld,\"offered\":%d}]}",
                           (long long)f->cond_max_joining_fee_sat, first ? 1500 : 5000);
            status = 409;
            break;
        }
        if (strcmp(gz_json_get(b, "seen_current_digest")->s, digest_of(terms_seed(f, c->path_id), dg)) != 0) {
            gz_api_err_set(err, "terms_changed", "/seen_current_digest", "{\"current_version\":3}");
            status = 409;
            break;
        }
        {
            const gz_json *rd = gz_json_get(b, "ready");
            int st = pass_rule(f, c, rd && rd->i, err);
            if (st >= 0) { status = st; break; }
            if (f->story && !first) {
                f->joined2 = 1;
                f->left2 = 0;
                f->ready2 = rd && rd->i;
            } else {
                f->m_removed = 0;
                f->joined = 1;
                f->seat_reserve = f->cond_reserve ? 1 + f->reserve_zero : 0;
                f->left = 0;
                f->ready = rd && rd->i;
                f->m_stage = MS_OPEN;
                f->m_round = 0;
                f->m_outcome = MO_NONE;
            }
        }
        if (gz_json_get(b, "ready") && gz_json_get(b, "ready")->i) gate_open(f, c->path_id, c->now);
        f->joining_answer = f->story && !first ? 2 : 1;                          /* the answer says "joining"; the host's answer is an event */
        lobby(w, f, c->path_id, 0);
        f->joining_answer = 0;
        status = 202;
        if (f->srv) gz_api_notify(f->srv, "lobby", c->path_id);
        if (f->srv) gz_api_notify(f->srv, "status", NULL);
        break;
    }
    case GZ_API_C_READY: {
        int rdy = (int)gz_json_get(b, "ready")->i;
        if ((status = ready_refusal(f, c->path_id, gz_json_get(b, "seen_current_digest")->s, rdy, err)) != 0) break;
        if ((status = pass_rule(f, c, rdy, err)) >= 0) break;
        ready_apply(f, c->path_id, rdy, c->now);
        lobby(w, f, c->path_id, 0);
        status = 202;
        if (f->srv) gz_api_notify(f->srv, "lobby", c->path_id);
        if (f->story && f->srv) gz_api_notify(f->srv, "status", NULL);
        break;
    }
    case GZ_API_C_LOBBIES_READY: {
        /* 14.2: the per-lobby checks first, then one passphrase check, then each ready */
        const gz_json *ls = gz_json_get(b, "lobbies"), *e;
        const char *ids[8];
        int st[8], n = 0, passed = 0, bad = 0;
        gz_api_error es[8];
        memset(es, 0, sizeof es);
        if (!ls || ls->len < 1 || ls->len > 8) { gz_api_err_set(err, "bad_value", "/lobbies", "{\"max\":8}"); status = 400; break; }
        for (e = ls->child; e && n < 8; e = e->next, n++) {
            const gz_json *li = gz_json_get(e, "lobby_id"), *sd = gz_json_get(e, "seen_current_digest");
            if (!li || li->type != GZ_JSON_STR || !sd || sd->type != GZ_JSON_STR) { bad = 1; break; }
            ids[n] = li->s;
            st[n] = ready_refusal(f, li->s, sd->s, 1, &es[n]);
            if (!st[n]) passed++;
        }
        if (bad) { gz_api_err_set(err, "bad_value", "/lobbies", NULL); status = 400; break; }
        if (passed) {
            if ((status = pass_rule(f, c, 1, err)) >= 0) break;
            for (i = 0; i < n; i++)
                if (!st[i]) ready_apply(f, ids[i], 1, c->now);
        }
        gz_jw_obj(w);
        gz_jw_key(w, "results");
        gz_jw_arr(w);
        for (i = 0; i < n; i++) {
            gz_jw_obj(w);
            gz_jw_kstr(w, "lobby_id", ids[i]);
            if (!st[i]) {
                gz_jw_kint(w, "status", 202);
                gz_jw_key(w, "lobby");
                lobby(w, f, ids[i], 0);
            } else {
                gz_jw_kint(w, "status", st[i]);
                gz_jw_key(w, "error");
                gz_jw_obj(w);
                gz_jw_kstr(w, "code", es[i].code ? es[i].code : "internal");
                gz_jw_kraw(w, "params", es[i].params[0] ? es[i].params : "{}");
                gz_jw_end_obj(w);
            }
            gz_jw_end_obj(w);
        }
        gz_jw_end_arr(w);
        gz_jw_end_obj(w);
        status = 200;
        if (passed && f->srv) {
            for (i = 0; i < n; i++)
                if (!st[i]) gz_api_notify(f->srv, "lobby", ids[i]);
            gz_api_notify(f->srv, "status", NULL);
        }
        break;
    }
    case GZ_API_C_SIGNING_GET:
    case GZ_API_C_SIGNING_PUT: {
        static const char *const MSV[] = {"at_join", "auto"};
        int put = c->id == GZ_API_C_SIGNING_PUT;
        if (put) {
            const char *v = gz_json_get(b, "member_signing")->s;
            const gz_json *hf = gz_json_get(b, "host_funding");
            int to = strcmp(v, "at_join") == 0 ? 0 : strcmp(v, "auto") == 0 ? 1 : -1;
            if (strcmp(v, "when_unlocked") == 0 || (hf && hf->type == GZ_JSON_STR && strcmp(hf->s, "confirm") == 0)) {
                gz_api_err_set(err, "not_in_this_release", strcmp(v, "when_unlocked") == 0 ? "/member_signing" : "/host_funding",
                               "{\"release\":\"1.0.0\"}");
                status = 501;
                break;
            }
            if (to < 0) { gz_api_err_set(err, "bad_value", "/member_signing", "{\"allowed\":[\"at_join\",\"auto\"]}"); status = 400; break; }
            if (hf && (hf->type != GZ_JSON_STR || strcmp(hf->s, "auto") != 0)) { gz_api_err_set(err, "bad_value", "/host_funding", NULL); status = 400; break; }
            if (jint(b, "based_on_version", -1) != f->signing_version) {
                gz_api_err_set(err, "changed_elsewhere", "/based_on_version", "{\"version\":%lld}", (long long)f->signing_version);
                status = 409;
                break;
            }
            f->signing_pending = to == f->member_signing ? -1 : to;   /* the core reads it at the next start (C1) */
            f->signing_version++;
        }
        gz_jw_obj(w);
        gz_jw_kstr(w, "member_signing", MSV[ms_auto(f)]);
        if (f->signing_pending >= 0) gz_jw_kstr(w, "pending", MSV[f->signing_pending]);
        else gz_jw_knull(w, "pending");
        if (put) gz_jw_kstr(w, "takes_effect", "next_start");
        gz_jw_kraw(w, "available", "[\"at_join\",\"auto\"]");
        gz_jw_knull(w, "node_gate");
        gz_jw_kstr(w, "host_funding", "auto");
        gz_jw_kint(w, "version", f->signing_version);
        gz_jw_end_obj(w);
        break;
    }
    case GZ_API_C_LEAVE: {
        int second = f->story && strcmp(c->path_id, LOBBY2_ID) == 0;
        if (!second && strcmp(c->path_id, LOBBY_ID) != 0) { status = not_found(err); break; }
        if (!(second ? f->joined2 : f->joined)) { gz_api_err_set(err, "not_joined", NULL, NULL); status = 409; break; }
        if (f->partials_out || (f->story && !second && (f->m_round == 3 || f->m_round == 5))) {
            gz_api_err_set(err, "too_late", NULL, "{\"round\":{\"state\":\"signed\"}}");
            status = 409;
            break;
        }
        if (second) {
            f->joined2 = 0;
            f->ready2 = 0;
            f->left2 = 1;
        } else {
            f->joined = 0;
            f->ready = 0;
            f->left = 1;
            f->m_stage = MS_OPEN;
            f->m_round = 0;
            f->m_outcome = MO_NONE;
        }
        lobby(w, f, c->path_id, 0);
        status = 202;
        if (f->srv) gz_api_notify(f->srv, "lobby", c->path_id);
        if (f->story && f->srv) gz_api_notify(f->srv, "status", NULL);
        break;
    }
    case GZ_API_C_HOST_PREVIEW:
    case GZ_API_C_HOST_OPEN: {
        const gz_json *d = c->id == GZ_API_C_HOST_PREVIEW ? b : gz_json_get(b, "draft");
        char dg[65];
        preview p;
        do_preview(f, d, c->now, &p);
        draft_digest(d, dg);
        if (c->id == GZ_API_C_HOST_OPEN) {
            int64_t echo = jint(b, "confirm_funding_sat", -1);
            if (strcmp(gz_json_get(b, "draft_digest")->s, dg) != 0) {
                gz_api_err_set(err, "draft_changed", "/draft_digest", NULL);
                status = 409;
                break;
            }
            if (p.ncannot) {
                gz_api_err_set(err, p.cannot[0], NULL, NULL);
                status = 409;
                break;
            }
            if (echo != p.at_target) {                  /* the echo of what the preview showed (4.8) */
                gz_api_err_set(err, "confirm_mismatch", "/confirm_funding_sat",
                               "{\"expected\":%lld,\"got\":%lld}", (long long)p.at_target, (long long)echo);
                status = 409;
                break;
            }
            if (c->phase == GZ_API_PHASE_CHECK) { status = 0; break; }   /* go on to the passphrase */
            f->host_open = 1;
            f->host_cancelled = 0;
            f->host_seat_removed = 0;
            f->set_aside_sat = p.at_target;
            if (f->story) story_host_opened(f, d);
            host_lobby(w, f);
            status = 201;
            if (f->srv) gz_api_notify(f->srv, "host_lobby", HOST_LOBBY_ID);
            if (f->srv) gz_api_notify(f->srv, "status", NULL);
            break;
        }
        gz_jw_obj(w);
        gz_jw_kstr(w, "draft_digest", dg);
        gz_jw_key(w, "as_members_see_it");
        terms(w, "draft", 500, 1000, 1500, 0, f->story ? jint(d, "target", 50) : 50, f->story ? jint(d, "minimum", 30) : 30,
              f->story ? jint(d, "channel_sat", 500000) : 500000);
        gz_jw_kint(w, "funding_at_minimum_sat", p.at_min);
        gz_jw_kint(w, "funding_at_target_sat", p.at_target);
        gz_jw_kint(w, "chain_fee_estimate_sat", 1000);
        gz_jw_kint(w, "wallet_free_sat", free_sat(f));
        gz_jw_kint(w, "set_aside_elsewhere_sat", f->set_aside_sat);
        gz_jw_key(w, "covers");
        gz_jw_obj(w);
        gz_jw_kbool(w, "minimum", p.at_min <= free_sat(f));
        gz_jw_kbool(w, "target", p.at_target <= free_sat(f));
        gz_jw_end_obj(w);
        gz_jw_key(w, "dates");
        gz_jw_arr(w);
        date(w, "lobby_starts_by", TIP + 15, "lobby_applies_start_rule", "signed_term", "term_start_plus_life");
        date(w, "factory_ends", TIP + 4752, "factory_end_rule_applies", "signed_term", "term_start_plus_life");
        gz_jw_end_arr(w);
        gz_jw_key(w, "host_deadlines");
        gz_jw_arr(w);
        date(w, "host_fund_by", TIP + 30, "lobby_cancelled", "worked_out", "signing_budget_from_sent");
        gz_jw_end_arr(w);
        gz_jw_key(w, "problems");
        gz_jw_arr(w);
        for (i = 0; i < p.nproblems; i++) {
            gz_jw_obj(w);
            gz_jw_kstr(w, "field", p.problems[i][0]);
            gz_jw_kstr(w, "code", p.problems[i][1]);
            gz_jw_end_obj(w);
        }
        gz_jw_end_arr(w);
        gz_jw_kbool(w, "can_open", p.ncannot == 0);
        gz_jw_key(w, "cannot_open_because");
        gz_jw_arr(w);
        for (i = 0; i < p.ncannot; i++) gz_jw_str(w, p.cannot[i]);
        gz_jw_end_arr(w);
        gz_jw_end_obj(w);
        break;
    }
    case GZ_API_C_HOST_LOBBIES:
        gz_jw_obj(w);
        gz_jw_key(w, "items");
        gz_jw_arr(w);
        if (f->host_open) host_lobby(w, f);
        gz_jw_end_arr(w);
        gz_jw_knull(w, "next_cursor");
        gz_jw_kraw(w, "as_of", "{\"height\":330437,\"at\":1794434400}");
        gz_jw_end_obj(w);
        break;
    case GZ_API_C_HOST_LOBBY:
        if (!f->host_open || strcmp(c->path_id, HOST_LOBBY_ID) != 0) {
            if (strcmp(c->path_id, LOBBY_ID) == 0) { gz_api_err_set(err, "not_host", NULL, NULL); status = 403; break; }
            status = not_found(err);
            break;
        }
        host_lobby(w, f);
        break;
    case GZ_API_C_HOST_START:
        if (!f->host_open || strcmp(c->path_id, HOST_LOBBY_ID) != 0) { status = not_found(err); break; }
        if (f->host_cancelled || (f->story && f->h_stage != MS_OPEN)) { gz_api_err_set(err, "not_open", NULL, NULL); status = 409; break; }
        if (jint(b, "confirm_funding_max_sat", -1) != f->set_aside_sat) {
            gz_api_err_set(err, "confirm_mismatch", "/confirm_funding_max_sat", "{\"expected\":%lld,\"got\":%lld}",
                           (long long)f->set_aside_sat, (long long)jint(b, "confirm_funding_max_sat", -1));
            status = 409;
            break;
        }
        if (f->pause_on) { gz_api_err_set(err, "paused", NULL, NULL); status = 409; break; }
        if (f->story && f->h_ready >= f->h_minimum) {     /* an early start (15.2) */
            f->h_stage = MS_READY_CHECK;
            host_lobby(w, f);
            status = 202;
            if (f->srv) gz_api_notify(f->srv, "host_lobby", HOST_LOBBY_ID);
            if (f->srv) gz_api_notify(f->srv, "status", NULL);
            break;
        }
        if (f->story)
            gz_api_err_set(err, "below_minimum", NULL, "{\"ready\":%d,\"minimum\":%lld}", f->h_ready, (long long)f->h_minimum);
        else
            gz_api_err_set(err, "below_minimum", NULL, "{\"ready\":%d,\"minimum\":30}", f->host_seat_removed ? 0 : 1);
        status = 409;
        break;
    case GZ_API_C_HOST_CANCEL:
        if (!f->host_open || strcmp(c->path_id, HOST_LOBBY_ID) != 0) { status = not_found(err); break; }
        if (f->partials_out || (f->story && f->h_stage >= MS_SIGNING)) { gz_api_err_set(err, "too_late", NULL, NULL); status = 409; break; }
        f->host_cancelled = 1;
        f->set_aside_sat = 0;
        host_lobby(w, f);
        status = 202;
        if (f->srv) gz_api_notify(f->srv, "host_lobby", HOST_LOBBY_ID);
        if (f->story && f->srv) gz_api_notify(f->srv, "status", NULL);
        break;
    case GZ_API_C_HOST_SEAT_REMOVE:
        if (f->story) {
            if (!f->host_open || f->host_cancelled || strcmp(c->path_id, HOST_LOBBY_ID) != 0 || f->h_ready < 1) {
                status = not_found(err);
                break;
            }
            if (strcmp(gz_json_get(b, "confirm_seat")->s, c->path_id2) != 0) {
                gz_api_err_set(err, "confirm_mismatch", "/confirm_seat", "{\"expected\":\"%s\"}", c->path_id2);
                status = 409;
                break;
            }
            if (f->h_stage != MS_OPEN) { gz_api_err_set(err, "frozen", NULL, NULL); status = 409; break; }
            f->h_ready--;
            host_lobby(w, f);
            status = 202;
            if (f->srv) gz_api_notify(f->srv, "host_lobby", HOST_LOBBY_ID);
            break;
        }
        if (!f->host_open || strcmp(c->path_id, HOST_LOBBY_ID) != 0 || f->host_seat_removed ||
            strcmp(c->path_id2, SEAT_ID) != 0) {
            status = not_found(err);
            break;
        }
        if (strcmp(gz_json_get(b, "confirm_seat")->s, c->path_id2) != 0) {
            gz_api_err_set(err, "confirm_mismatch", "/confirm_seat", "{\"expected\":\"%s\"}", c->path_id2);
            status = 409;
            break;
        }
        f->host_seat_removed = 1;
        host_lobby(w, f);
        status = 202;
        break;
    case GZ_API_C_FACTORIES:
        /* every scene holds a few factories on one page; `show` (16.1) is taken and not applied: the screens
         * list each factory once whatever the two listings share. The router lets only `all` and `watched`
         * reach here (route.c; tests/api/test_server.c sends every query the screens send) */
        gz_jw_obj(w);
        gz_jw_key(w, "items");
        gz_jw_arr(w);
        if (f->story) {
            if (f->h_stage == MS_FUNDING || f->h_stage == MS_ACTIVE) story_factory(w, f, 1, 1);
            if (f->m_stage == MS_FUNDING || f->m_stage == MS_ACTIVE) story_factory(w, f, 1, 0);
        } else if (f->has_factory) {
            factory(w, f, 1);
        }
        if (f->s15) s15_factories(w, f);
        gz_jw_end_arr(w);
        gz_jw_knull(w, "next_cursor");
        gz_jw_kraw(w, "as_of", "{\"height\":330437,\"at\":1794434400}");
        gz_jw_end_obj(w);
        break;
    case GZ_API_C_FACTORY:
    case GZ_API_C_FACTORY_DATES: {
        if (f->s15 && s15_is_factory(c->path_id)) {
            if (c->id == GZ_API_C_FACTORY) {
                s15_factory(w, f, c->path_id, 0);
            } else {
                gz_jw_obj(w);
                gz_jw_key(w, "dates");
                gz_jw_arr(w);
                if (strcmp(c->path_id, HF15) == 0 && f->rc_state == 0) s15_date(w, "recover_from", RC_AUTO, "next_date_takes_over");
                if ((strcmp(c->path_id, HF15) == 0 && f->rc_state < 2) || (strcmp(c->path_id, MF15) == 0 && f->lv_state < 2))
                    s15_date(w, "factory_ends", TIP + 4752, "factory_end_rule_applies");
                gz_jw_end_arr(w);
                gz_jw_end_obj(w);
            }
            break;
        }
        int host = f->story && strcmp(c->path_id, HOST_FACTORY_ID) == 0 && (f->h_stage == MS_FUNDING || f->h_stage == MS_ACTIVE);
        int mine = strcmp(c->path_id, FACTORY_ID) == 0 &&
                   (f->story ? f->m_stage == MS_FUNDING || f->m_stage == MS_ACTIVE : f->has_factory);
        int live = f->story && (host ? f->h_stage : f->m_stage) == MS_ACTIVE;
        if (!host && !mine) { status = not_found(err); break; }
        if (c->id == GZ_API_C_FACTORY) {
            if (f->story) story_factory(w, f, 0, host);
            else factory(w, f, 0);
            break;
        }
        gz_jw_obj(w);
        gz_jw_key(w, "dates");
        gz_jw_arr(w);
        if (!live) date(w, "funding_deadline", TIP + 144, "round_abandoned", "worked_out", "ack_height_plus_deadline");
        date(w, "factory_ends", TIP + 4752, "factory_end_rule_applies", "signed_term", "term_start_plus_life");
        gz_jw_end_arr(w);
        gz_jw_end_obj(w);
        break;
    }
    case GZ_API_C_WALLET:
        gz_jw_obj(w);
        gz_jw_kstr(w, "state", f->wallet_shows == 1 ? "not_open" : f->wallet_shows == 2 ? "scanning"
                               : f->wallet_shows == 3 ? "incomplete" : f->wallet_shows >= 5 ? "scanning" : "complete");
        if (f->wallet_shows == 1 || f->wallet_shows == 2) {   /* nothing known: every figure null, no coin (18) */
            gz_jw_knull(w, "free_sat");
            gz_jw_knull(w, "unconfirmed_sat");
            gz_jw_knull(w, "set_aside_sat");
            gz_jw_knull(w, "waiting_sat");
            gz_jw_kraw(w, "set_aside_for", "[]");
            gz_jw_kraw(w, "coins", "[]");
            gz_jw_knull(w, "as_of_height");
            gz_jw_kstr(w, "chain_view", "in_doubt");
            gz_jw_end_obj(w);
            break;
        }
        gz_jw_kint(w, "free_sat", free_sat(f) - waiting_sat(f));
        gz_jw_kint(w, "unconfirmed_sat", f->wallet_shows >= 5 ? 7000 : 0);
        gz_jw_kint(w, "set_aside_sat", f->set_aside_sat + waiting_sat(f));
        gz_jw_kint(w, "waiting_sat", waiting_sat(f));
        gz_jw_key(w, "set_aside_for");
        gz_jw_arr(w);
        if (f->set_aside_sat) {
            gz_jw_obj(w);
            gz_jw_kstr(w, "lobby_id", HOST_LOBBY_ID);
            gz_jw_kint(w, "amount_sat", f->set_aside_sat);
            gz_jw_end_obj(w);
        }
        gz_jw_end_arr(w);
        gz_jw_key(w, "coins");
        gz_jw_arr(w);
        gz_jw_obj(w);
        gz_jw_kstr(w, "txid", "4e2a9c1b7d5f3e6a8b0c2d4e6f8a0b1c3d5e7f9a1b3c5d7e9f0a2b4c6d8e0f1a");
        gz_jw_kint(w, "vout", 1);
        gz_jw_kint(w, "amount_sat", f->wallet_shows >= 5 ? 41910000 : 42000000);   /* behind: one coin is not listed */
        gz_jw_kint(w, "confirmations", 12);
        gz_jw_kint(w, "received_at", 1794430000);
        gz_jw_knull(w, "held_for");
        gz_jw_end_obj(w);
        gz_jw_end_arr(w);
        gz_jw_kint(w, "as_of_height", TIP);
        gz_jw_kstr(w, "chain_view", f->chain_state <= GZ_API_CHAIN_LAGGING ? "trusted" : "in_doubt");
        gz_jw_end_obj(w);
        break;
    case GZ_API_C_WALLET_REFRESH:
        /* TEST ONLY: the fake's coins never change; the read is accepted */
        gz_jw_obj(w);
        gz_jw_kbool(w, "reading", 1);
        gz_jw_end_obj(w);
        status = 202;
        break;
    case GZ_API_C_WALLET_ADDRESS: {
        /* TEST ONLY: not a real address (no valid checksum); a new one each time */
        char a[80];
        f->address_no++;
        snprintf(a, sizeof a, "tb1pfake%056lld", (long long)f->address_no);
        gz_jw_obj(w);
        gz_jw_kstr(w, "address", a);
        gz_jw_end_obj(w);
        break;
    }
    case GZ_API_C_ACTIVITY:
        gz_jw_obj(w);
        gz_jw_key(w, "items");
        gz_jw_arr(w);
        if (f->story) story_activity(w, f);
        s15_activity(w, f);
        gz_jw_raw(w, "{\"id\":\"act_1182\",\"at\":1794426000,\"kind\":\"refused\",\"lobby_id\":\"lob_b19d\","
                     "\"factory_id\":null,\"who_decided\":\"the_app\","
                     "\"rule\":{\"code\":\"my_conditions\",\"params\":{\"conditions_version\":7}},"
                     "\"params\":{\"failures\":[{\"condition\":\"max_joining_fee_sat\",\"yours\":2000,\"offered\":5000}],"
                     "\"nothing_signed\":true},\"has_saved_copy\":true}");
        gz_jw_raw(w, "{\"id\":\"act_1001\",\"at\":1794420000,\"kind\":\"wallet_created\",\"lobby_id\":null,"
                     "\"factory_id\":null,\"who_decided\":\"you\",\"rule\":null,\"params\":{},\"has_saved_copy\":false}");
        gz_jw_end_arr(w);
        gz_jw_knull(w, "next_cursor");
        gz_jw_kraw(w, "as_of", "{\"height\":330437,\"at\":1794434400}");
        gz_jw_end_obj(w);
        break;
    case GZ_API_C_ACTIVITY_ONE: {
        if (s15_activity_one(w, f, c->path_id)) break;
        /* the story adds two entries with saved copies: the refusal at the check, and the join */
        int at_check = f->story && strcmp(c->path_id, "act_2001") == 0 && f->m_outcome == MO_REFUSED;
        int join = f->story && strcmp(c->path_id, "act_2002") == 0;
        int now_lobby = at_check || join;
        if (!now_lobby && strcmp(c->path_id, "act_1182") != 0) { status = not_found(err); break; }
        gz_jw_obj(w);
        gz_jw_kstr(w, "id", c->path_id);
        gz_jw_kint(w, "at", now_lobby ? 1794434400 : 1794426000);
        gz_jw_kstr(w, "kind", join ? "joined" : "refused");
        gz_jw_kstr(w, "lobby_id", now_lobby ? LOBBY_ID : LOBBY2_ID);
        gz_jw_knull(w, "factory_id");
        gz_jw_kstr(w, "who_decided", join ? "you" : "the_app");
        if (join) gz_jw_kraw(w, "rule", "{\"code\":\"joining_was_consent\",\"params\":{}}");
        else gz_jw_kraw(w, "rule", "{\"code\":\"my_conditions\",\"params\":{\"conditions_version\":7}}");
        if (join) {
            gz_jw_kraw(w, "params", "{}");
        } else if (at_check) {
            gz_jw_key(w, "params");
            gz_jw_obj(w);
            char fl[400];
            refusal_failures(f, fl, sizeof fl);
            gz_jw_kraw(w, "failures", fl);
            gz_jw_kbool(w, "nothing_signed", 1);
            gz_jw_end_obj(w);
        } else {
            gz_jw_kraw(w, "params", "{\"failures\":[{\"condition\":\"max_joining_fee_sat\",\"yours\":2000,\"offered\":5000}],"
                                    "\"nothing_signed\":true}");
        }
        gz_jw_key(w, "saved_copy");
        gz_jw_obj(w);
        gz_jw_kint(w, "saved_at", now_lobby ? 1794434400 : 1794426000);
        gz_jw_key(w, "terms");
        if (now_lobby) terms(w, LOBBY_ID, 500, 1000, 1500, 1, 50, 30, 500000);
        else terms(w, LOBBY2_ID, 3000, 4000, 5000, 1, 50, 30, 500000);
        gz_jw_key(w, "fit");
        if (now_lobby) fit(w, f, 500, 1000, 1500);
        else fit(w, f, 3000, 4000, 5000);
        gz_jw_kraw(w, "conditions", "{\"max_joining_fee_sat\":2000,\"min_members\":20}");
        gz_jw_end_obj(w);
        gz_jw_end_obj(w);
        break;
    }
    case GZ_API_C_PAUSE: {
        int on = (int)gz_json_get(b, "on")->i;
        int left_lobby = 0;
        if (on && !f->pause_on) {
            f->pause_on = 1;
            f->pause_since = c->now;
            if (f->joined && !f->partials_out && !(f->story && f->m_stage >= MS_SIGNING)) {
                f->joined = 0;
                f->ready = 0;
                f->left = 1;
                left_lobby = 1;
                f->m_stage = MS_OPEN;
            }
            if (f->joined2) { f->joined2 = 0; f->ready2 = 0; f->left2 = 1; }
        } else if (!on) {
            f->pause_on = 0;
            f->pause_since = 0;
        }
        gz_jw_obj(w);
        gz_jw_key(w, "pause");
        gz_jw_obj(w);
        gz_jw_kstr(w, "state", f->pause_on ? (f->partials_out ? "held_for_signing" : "on") : "off");
        if (f->pause_since) gz_jw_kint(w, "since_at", f->pause_since);
        else gz_jw_knull(w, "since_at");
        if (f->pause_on && f->partials_out) gz_jw_kstr(w, "lobby_id", LOBBY_ID);
        else gz_jw_knull(w, "lobby_id");
        gz_jw_end_obj(w);
        gz_jw_key(w, "left_lobbies");
        gz_jw_arr(w);
        if (left_lobby) gz_jw_str(w, LOBBY_ID);
        gz_jw_end_arr(w);
        gz_jw_kraw(w, "aborted_lobbies", "[]");
        if (f->pause_on && f->partials_out) gz_jw_kstr(w, "held_lobby", LOBBY_ID);
        else gz_jw_knull(w, "held_lobby");
        gz_jw_end_obj(w);
        status = f->pause_on && f->partials_out ? 202 : 200;
        if (f->srv) gz_api_notify(f->srv, "status", NULL);
        break;
    }
    case GZ_API_C_LOCK: {
        const char *cf = gz_json_get(b, "confirm")->s;
        const gz_json *cl = gz_json_get(b, "confirm_locked");
        if (strcmp(cf, "lock_wallet") != 0) {
            gz_api_err_set(err, "confirm_mismatch", "/confirm", "{\"expected\":\"lock_wallet\"}");
            status = 409;
            break;
        }
        if (f->host_open && !f->host_cancelled) {    /* cancel it first (4.7, D20) */
            gz_api_err_set(err, "hosting_lobby_open", NULL, "{\"lobby_id\":\"" HOST_LOBBY_ID "\"}");
            status = 409;
            break;
        }
        if (watching(f)) {                            /* something needs watching: like going offline */
            if (!c->fresh) { gz_api_err_set(err, "fresh_sign_in_needed", NULL, NULL); status = 403; break; }
            if (!cl || cl->type != GZ_JSON_STR || strcmp(cl->s, "nobody_watching") != 0) {
                gz_api_err_set(err, "confirm_mismatch", "/confirm_locked", "{\"expected\":\"nobody_watching\"}");
                status = 409;
                break;
            }
            if (gz_json_get(b, "confirm_unlock_by_height")) {   /* unlock_by is null in Slice 1 */
                gz_api_err_set(err, "confirm_mismatch", "/confirm_unlock_by_height", "{\"expected\":null}");
                status = 409;
                break;
            }
        }
        gz_jw_obj(w);
        if (f->partials_out) {                        /* held, not refused; sessions stay valid (4.7) */
            gz_jw_key(w, "lock");
            gz_jw_obj(w);
            gz_jw_kstr(w, "state", "held_for_signing");
            gz_jw_kstr(w, "lobby_id", LOBBY_ID);
            gz_jw_end_obj(w);
        } else {
            gz_jw_kstr(w, "wallet", "locked");
            f->wallet = GZ_API_WALLET_LOCKED;
            *effect = GZ_API_EFFECT_LOCKED;
        }
        gz_jw_end_obj(w);
        status = 202;
        break;
    }
    default:
        gz_api_err_set(err, "internal", NULL, "{\"ref\":\"fake\"}");
        status = 500;
    }
    pthread_mutex_unlock(&f->mu);
    return status;
}

/* ---- the engine's part of acting calls (contract-v2 11) -------------------------------- */
/* TEST ONLY, the shape S11's engine takes: request ids are the engine's (the
 * 409 and the replay, from memory here, from the journal in the program); an
 * acting call is answered once its save is confirmed, so the fake can hold it
 * (f->hold) until gz_fake_release, as a slow storage would. */
struct gz_fake_rid {
    char id[65], method[8], path[1024], pattern[96];
    uint8_t digest[32];
    int status;
    char *answer;                     /* the first answer (a JSON object) */
    int pending;                      /* held: its save not yet confirmed */
    uint64_t handle;                  /* the first call's handle while pending */
    uint64_t waiters[8];              /* retries held for the same outcome */
    int nwait;
};

struct gz_fake_held {
    uint64_t handle;
    int status;
    char *answer;
    struct gz_fake_rid *rid;
};

static struct gz_fake_rid *rid_find(gz_fake *f, const char *id)
{
    int i;
    for (i = 0; i < f->nrids; i++)
        if (strcmp(f->rids[i]->id, id) == 0) return f->rids[i];
    return NULL;
}

/* answer + "replayed": true (7.4) */
static void replayed(gz_jw *w, const char *answer)
{
    size_t n = strlen(answer);
    if (n >= 2 && answer[n - 1] == '}') {
        gz_jw_bytes(w, answer, n - 1);
        if (n > 2) gz_jw_bytes(w, ",", 1);
        gz_jw_bytes(w, "\"replayed\":true}", 16);
    } else {
        gz_jw_bytes(w, "{\"replayed\":true}", 17);
    }
}

static char *replayed_copy(const char *answer)
{
    gz_jw w;
    char *s;
    gz_jw_init(&w);
    replayed(&w, answer);
    s = w.err ? NULL : strdup(w.buf);
    gz_jw_free(&w);
    return s;
}

static int call(void *be, const gz_api_call *c, gz_jw *w, gz_api_error *err, int *effect)
{
    gz_fake *f = be;
    int status;
    if (c->request_id && c->digest) {
        struct gz_fake_rid *e;
        pthread_mutex_lock(&f->mu);
        e = rid_find(f, c->request_id);
        if (e) {
            int same = strcmp(e->method, c->method) == 0 && strcmp(e->path, c->path) == 0 &&
                       CRYPTO_memcmp(e->digest, c->digest, 32) == 0;
            if (!same) {
                gz_api_err_set(err, "request_id_reused", NULL, "{\"first\":{\"method\":\"%s\",\"path\":\"%s\"}}",
                               e->method, e->pattern);
                pthread_mutex_unlock(&f->mu);
                return 409;
            }
            if (e->pending) {
                /* the first is alive and unconfirmed: this retry waits for the same outcome */
                if (c->phase == GZ_API_PHASE_CHECK) { pthread_mutex_unlock(&f->mu); return 0; }
                if (c->handle && e->nwait < 8) {
                    e->waiters[e->nwait++] = c->handle;
                    pthread_mutex_unlock(&f->mu);
                    return GZ_API_HELD;
                }
                pthread_mutex_unlock(&f->mu);
                gz_api_err_set(err, "rate_limited", NULL, "{\"retry_after_s\":1}");
                return 429;
            }
            replayed(w, e->answer);                     /* acts nothing a second time */
            status = e->status;
            pthread_mutex_unlock(&f->mu);
            return status;
        }
        pthread_mutex_unlock(&f->mu);
    }
    status = call_inner(be, c, w, err, effect);
    if (c->phase == GZ_API_PHASE_CHECK || !c->handle || status < 200 || status > 299 || w->err) return status;
    pthread_mutex_lock(&f->mu);
    f->acted++;
    {
        const char *ans = w->len ? w->buf : "{}";
        struct gz_fake_rid *e = NULL;
        int hold = f->hold && *effect == GZ_API_EFFECT_NONE;   /* a lock's effect is the loop's: never held here */
        if (c->request_id && c->digest) {               /* saved in the action's first batch (7.4) */
            struct gz_fake_rid **grown = realloc(f->rids, (size_t)(f->nrids + 1) * sizeof *grown);
            e = calloc(1, sizeof *e);
            if (grown) f->rids = grown;
            if (grown && e && (e->answer = strdup(ans))) {
                snprintf(e->id, sizeof e->id, "%s", c->request_id);
                snprintf(e->method, sizeof e->method, "%s", c->method);
                snprintf(e->path, sizeof e->path, "%s", c->path);
                snprintf(e->pattern, sizeof e->pattern, "%s", c->pattern);
                memcpy(e->digest, c->digest, 32);
                e->status = status;
                f->rids[f->nrids++] = e;
            } else {
                free(e);
                e = NULL;
            }
        }
        if (hold) {
            struct gz_fake_held **grown = realloc(f->held, (size_t)(f->nheld + 1) * sizeof *grown);
            struct gz_fake_held *h = calloc(1, sizeof *h);
            if (grown) f->held = grown;
            if (grown && h && (h->answer = strdup(ans))) {
                h->handle = c->handle;
                h->status = status;
                h->rid = e;
                if (e) { e->pending = 1; e->handle = c->handle; }
                f->held[f->nheld++] = h;
                pthread_mutex_unlock(&f->mu);
                return GZ_API_HELD;
            }
            free(h);
        }
    }
    pthread_mutex_unlock(&f->mu);
    return status;
}

/* The held saves are confirmed: every held call is answered (and every retry
 * waiting for the same outcome, with "replayed": true). Any thread. */
/* TEST ONLY: one line of the story's script (gz-api-fake reads them from its
 * standard input, and --auto-ms sends "step" by itself). It changes the
 * story's state under the lock and tells the server which areas changed
 * afterwards, as the program's engine would. Any thread. */
int gz_fake_cmd(gz_fake *f, const char *line)
{
    static const char *const CHAIN[] = {"agree", "lagging", "catching_up", "one_source", "disagree", "unreachable",
                                        "offline_by_choice"};
    int rc = 0, n_status = 0, n_lobby = 0, n_lobby2 = 0, n_host = 0, n_factory = 0, n_chain = 0, n_wallet = 0, release = 0, i;
    pthread_mutex_lock(&f->mu);
    if (strcmp(line, "step") == 0) {
        /* the lobby this wallet joined */
        if (f->m_outcome == MO_UNFINISHED || f->m_outcome == MO_CANCELLED) {
            /* stays as it is */
        } else if (f->m_stage == MS_OPEN && f->joined && f->ready) {
            f->m_stage = MS_READY_CHECK;                 /* the start rule is met */
            n_lobby = 1;
        } else if (f->m_stage == MS_READY_CHECK) {
            f->m_stage = MS_SIGNING;
            f->m_round = 1;
            if (f->m_refuse_next) {                      /* the app's own check fails: it refuses before any nonce */
                f->m_refuse_next = 0;
                f->m_outcome = MO_REFUSED;
                f->m_round = 6;
                f->m_stage = MS_OPEN;
                f->joined = 0;
                f->ready = 0;
                f->left = 1;
            }
            n_lobby = 1;
        } else if (f->m_stage == MS_SIGNING && f->m_round < 3) {
            f->m_round++;
            n_lobby = 1;
        } else if (f->m_stage == MS_SIGNING) {
            f->m_stage = MS_FUNDING;                     /* complete: waiting for the host's funding */
            f->m_round = 4;
            f->m_conf = 0;
            n_lobby = n_factory = 1;
        } else if (f->m_stage == MS_FUNDING) {
            if (++f->m_conf >= 3) {
                f->m_stage = MS_ACTIVE;
                f->m_round = 7;
                f->m_outcome = MO_STARTED;
            }
            n_lobby = n_factory = 1;
        }
        /* the lobby this wallet hosts */
        if (f->host_open && !f->host_cancelled) {
            if (f->h_stage == MS_OPEN && f->h_ready < f->h_target) {
                int more = (int)(f->h_target / 3);
                f->h_ready += more < 1 ? 1 : more;
                if (f->h_ready >= f->h_target) {         /* the target: the ready check runs at once (15.2) */
                    f->h_ready = (int)f->h_target;
                    f->h_stage = MS_READY_CHECK;
                }
                n_host = 1;
            } else if (f->h_stage == MS_READY_CHECK) {
                f->h_stage = MS_SIGNING;
                f->h_round = 1;
                n_host = 1;
            } else if (f->h_stage == MS_SIGNING && f->h_round < 3) {
                f->h_round++;
                n_host = 1;
            } else if (f->h_stage == MS_SIGNING) {
                f->h_stage = MS_FUNDING;                 /* funding last, by itself (owner decision 16a) */
                f->h_round = 4;
                f->h_conf = 0;
                f->h_funded_sat = f->h_ready * f->h_channel * 3 / 2;
                f->set_aside_sat = 0;
                n_host = n_factory = n_wallet = 1;
            } else if (f->h_stage == MS_FUNDING) {
                if (++f->h_conf >= 3) {
                    f->h_stage = MS_ACTIVE;
                    f->h_round = 5;
                }
                n_host = n_factory = 1;
            }
        }
        n_status = n_lobby || n_host;
    } else if (strcmp(line, "member-refuse") == 0) {
        f->m_refuse_next = 1;
        f->m_refuse_kind = 0;
    } else if (strcmp(line, "member-refuse-list") == 0) {
        f->m_refuse_next = 1;
        f->m_refuse_kind = 1;
    } else if (strcmp(line, "member-refuse-safety") == 0) {
        f->m_refuse_next = 1;
        f->m_refuse_kind = 2;
    } else if (strcmp(line, "join-refuse-list") == 0) {
        f->join_list_fail = 1;
    } else if (strcmp(line, "reserve-zero") == 0) {
        f->reserve_zero = 1;
        n_lobby = 1;
    } else if (strncmp(line, "reserve-refuse ", 15) == 0) {
        f->reserve_refuse = 1;
        f->reserve_most = atoi(line + 15);
        n_lobby = 1;
    } else if (strcmp(line, "member-unfinished") == 0) {
        if (f->m_stage == MS_SIGNING) {
            f->m_round = 5;
            f->m_outcome = MO_UNFINISHED;
            n_lobby = n_status = 1;
        }
    } else if (strcmp(line, "member-cancel") == 0) {
        if (f->joined && f->m_stage <= MS_READY_CHECK) {
            f->m_stage = MS_CANCELLED;
            f->m_outcome = MO_CANCELLED;
            n_lobby = n_status = 1;
        }
    } else if (strncmp(line, "host-seats ", 11) == 0) {
        if (f->host_open && !f->host_cancelled && f->h_stage == MS_OPEN) {
            int n = atoi(line + 11);
            f->h_ready = n < 0 ? 0 : n > f->h_target ? (int)f->h_target : n;
            if (f->h_ready >= f->h_target) f->h_stage = MS_READY_CHECK;
            n_host = n_status = 1;
        }
    } else if (strcmp(line, "host-leave") == 0) {
        /* a member's own check failed: it left before any signature, and the lobby is Open again */
        if (f->h_stage == MS_READY_CHECK || f->h_stage == MS_SIGNING) {
            f->h_left_seen = 1;
            if (f->h_ready > 0) f->h_ready--;
            f->h_stage = MS_OPEN;
            f->h_round = 0;
            n_host = n_status = 1;
        }
    } else if (strncmp(line, "chain ", 6) == 0) {
        rc = -1;
        for (i = 0; i < GZ_API_CHAIN_STATES; i++)
            if (strcmp(line + 6, CHAIN[i]) == 0) {
                f->chain_state = i;
                n_chain = n_status = 1;
                rc = 0;
            }
    } else if (strcmp(line, "hold on") == 0) {
        f->hold = 1;
        f->hold_forever = 0;
    } else if (strcmp(line, "hold forever") == 0) {
        f->hold = 1;
        f->hold_forever = 1;
    } else if (strcmp(line, "hold off") == 0) {
        f->hold = 0;
        f->hold_forever = 0;
        release = 1;
    } else if (strcmp(line, "release") == 0) {
        f->hold_forever = 0;
        release = 1;
    } else if (strcmp(line, "restore-done") == 0) {
        f->restoring = 0;
        n_wallet = n_status = 1;
    } else if (strncmp(line, "wallet-shows ", 13) == 0) {
        static const char *const S[] = {"known", "not-open", "scanning", "incomplete", "waiting", "behind", "no-server", "coin-spent"};
        int k = 0;
        while (k < 7 && strcmp(line + 13, S[k]) != 0) k++;
        if (k < 8) f->wallet_shows = k;
        else rc = -1;
        n_wallet = n_status = 1;
    } else if (strcmp(line, "files-behind") == 0) {
        f->files_behind_next = 1;
    } else if (strncmp(line, "pp-delay ", 9) == 0) {
        f->pp_delay_ms = atoi(line + 9);
    } else if (strcmp(line, "fail-derivation") == 0) {
        f->derivation_fails_next = 1;
    } else if (strcmp(line, "restart") == 0) {
        /* a restart as the lobby sees it (14.3 rules 3 and 6): a saved setting takes
         * effect, every gate is closed, and a Ready seat under at_join is locked */
        if (f->signing_pending >= 0) { f->member_signing = f->signing_pending; f->signing_pending = -1; }
        f->gate1 = f->gate2 = 0;
        f->gate1_at = f->gate2_at = now_s(f);
        if (!ms_auto(f)) {
            if (f->joined && f->ready && f->m_stage == MS_OPEN) { f->ready = 0; f->locked1 = 1; }
            if (f->joined2 && f->ready2) { f->ready2 = 0; f->locked2 = 1; }
        }
        n_lobby = n_lobby2 = n_status = 1;
    } else if (strncmp(line, "host-locked ", 12) == 0) {
        int n = atoi(line + 12);
        f->h_locked = n < 0 ? 0 : n > f->h_ready ? f->h_ready : n;
        n_host = n_status = 1;
    } else if (strcmp(line, "host-moves-fee") == 0) {
        /* the host moves its joining fee inside its range while Open: a new
         * digest; the gate was bound to the old one, so the seat is not ready */
        if (f->joined && f->m_stage == MS_OPEN) {
            f->m_terms_bump = 1;
            f->ready = 0;
            f->gate1 = 0;
            n_lobby = n_status = 1;
        }
    } else if (strcmp(line, "join-second") == 0) {
        /* lob_b19d joined and Ready earlier, under looser conditions */
        f->joined2 = 1;
        f->ready2 = 1;
        f->left2 = 0;
        f->gate2 = !ms_auto(f);
        f->gate2_at = now_s(f);
        n_lobby2 = n_status = 1;
    } else if (strcmp(line, "host-counts-unsigned") == 0) {
        f->acc_counts = 1;
        n_lobby = 1;
    } else if (strcmp(line, "host-counts-signed") == 0) {
        f->acc_counts = 2;
        n_lobby = 1;
    } else if (strcmp(line, "member-removed") == 0) {
        if (f->joined && f->m_stage == MS_OPEN) {
            f->joined = 0;
            f->ready = 0;
            f->locked1 = 0;
            f->m_removed = 1;
            n_lobby = n_status = 1;
        }
    } else if (s15_cmd(f, line, &n_factory, &n_host, &n_lobby, &n_status) == 0) {
        n_host = 1;                                    /* the activity may have changed too */
    } else {
        rc = -1;
    }
    pthread_mutex_unlock(&f->mu);
    if (release) gz_fake_release(f);
    if (f->srv) {
        if (n_lobby) gz_api_notify(f->srv, "lobby", LOBBY_ID);
        if (n_lobby2) gz_api_notify(f->srv, "lobby", LOBBY2_ID);
        if (n_host) gz_api_notify(f->srv, "host_lobby", HOST_LOBBY_ID);
        if (n_factory) gz_api_notify(f->srv, "factory", NULL);
        if (n_chain) gz_api_notify(f->srv, "chain", NULL);
        if (n_wallet) gz_api_notify(f->srv, "wallet", NULL);
        if (n_lobby || n_host) gz_api_notify(f->srv, "activity", NULL);
        if (n_status) gz_api_notify(f->srv, "status", NULL);
    }
    return rc;
}

void gz_fake_release(gz_fake *f)
{
    int i, k, left = 0;
    pthread_mutex_lock(&f->mu);
    for (i = 0; i < f->nheld; i++) {
        struct gz_fake_held *h = f->held[i];
        if (f->hold_forever) { f->held[left++] = h; continue; }
        if (f->srv) gz_api_call_done(f->srv, h->handle, h->status, h->answer, NULL);
        if (h->rid) {
            char *rep = replayed_copy(h->answer);
            h->rid->pending = 0;
            for (k = 0; k < h->rid->nwait; k++)
                if (f->srv) gz_api_call_done(f->srv, h->rid->waiters[k], h->status, rep ? rep : h->answer, NULL);
            h->rid->nwait = 0;
            free(rep);
        }
        free(h->answer);
        free(h);
    }
    f->nheld = left;
    pthread_mutex_unlock(&f->mu);
}

static void engine_free(gz_fake *f)
{
    int i;
    for (i = 0; i < f->nrids; i++) { free(f->rids[i]->answer); free(f->rids[i]); }
    free(f->rids);
    for (i = 0; i < f->nheld; i++) { free(f->held[i]->answer); free(f->held[i]); }
    free(f->held);
    f->rids = NULL;
    f->held = NULL;
    f->nrids = f->nheld = 0;
}

static int status(void *be, gz_api_status_facts *s)
{
    gz_fake *f = be;
    int i;
    pthread_mutex_lock(&f->mu);
    s->network = "signet";
    s->test_coins = 1;
    s->chain_state = f->chain_state;
    s->chain_height = TIP;
    s->servers_agreeing = f->chain_state <= GZ_API_CHAIN_LAGGING ? 2 : 1;
    s->operators = s->servers_agreeing;
    s->chain_since_at = 1794431000;
    s->lag_blocks = 2;
    s->memory_locked = 1;
    s->version = 412;
    switch (f->wallet) {
    case GZ_API_WALLET_NONE: s->wallet = GZ_API_STW_NONE; break;
    case GZ_API_WALLET_LOCKED: s->wallet = GZ_API_STW_LOCKED; break;
    case GZ_API_WALLET_FILES_BEHIND: s->wallet = GZ_API_STW_FILES_BEHIND; s->wallet_reason = "behind"; break;
    default:
        s->wallet = f->restoring ? GZ_API_STW_RESTORING : f->setup_ready ? GZ_API_STW_READY : GZ_API_STW_CREATED_NOT_FINISHED;
    }
    s->pause_state = f->pause_on ? (f->partials_out ? "held_for_signing" : "on") : "off";
    s->pause_since_at = f->pause_since;
    s->pause_lobby_id = f->pause_on && f->partials_out ? LOBBY_ID : NULL;
    s->has_something_to_watch = f->has_factory;
    s->last_check_height = TIP;
    s->last_check_at = 1794434280;
    s->safe_absence_blocks = 2016;
    s->factories_watched = f->has_factory;
    s->open_by_json = NULL;
    s->unlock_by_json = NULL;
    s->on_chain_free_sat = free_sat(f) - waiting_sat(f);
    s->set_aside_sat = f->set_aside_sat + waiting_sat(f);
    if (f->wallet_shows == 1 || f->wallet_shows == 2) s->on_chain_free_sat = s->set_aside_sat = -1;   /* null */
    if (f->wallet_shows == 5) s->coins_json = "{\"state\":\"scanning\",\"reason\":\"funding_plan_live\",\"params\":{},\"attempts\":0}";
    if (f->wallet_shows == 7) s->coins_json = "{\"state\":\"scanning\",\"reason\":\"coin_spent\",\"params\":{},\"attempts\":0}";
    if (f->wallet_shows == 6)
        s->coins_json = "{\"state\":\"scanning\",\"reason\":\"tip\",\"params\":{\"error\":\"unreachable\"},\"attempts\":1}";
    s->as_of_height = TIP;
    s->hosting_json = f->host_open && !f->host_cancelled ? "{\"lobbies_open\":1,\"factories\":0,\"next_date\":null}" : NULL;
    if (f->story) {
        story_status(f, s);
        s15_status(f, s);
    } else {
        if (f->has_factory && f->wallet == GZ_API_WALLET_UNLOCKED) {
            s->doing[s->ndoing].code = "awaiting_funding";
            s->doing[s->ndoing].params_json = "{\"factory_id\":\"" FACTORY_ID "\"}";
            s->ndoing++;
        }
        if (f->joined && f->wallet == GZ_API_WALLET_UNLOCKED) {
            s->doing[s->ndoing].code = f->ready ? "in_lobby_not_counted" : "in_lobby_not_ready";
            s->doing[s->ndoing].lobby_id = LOBBY_ID;
            s->doing[s->ndoing].params_json = f->ready ? "{}" : "{\"reasons\":[\"user_choice\"]}";
            s->ndoing++;
        }
    }
    for (i = 0; i < f->doing_extra_n && s->ndoing < GZ_API_MAX_DOING; i++) s->doing[s->ndoing++] = f->doing_extra[i];
    if (f->wallet == GZ_API_WALLET_UNLOCKED && !f->words_checked_at) {
        s->attention[s->nattention].id = "att_1";
        s->attention[s->nattention].code = "words_not_checked";
        s->nattention++;
    }
    for (i = 0; i < f->attention_extra_n && s->nattention < GZ_API_MAX_ATTENTION; i++)
        s->attention[s->nattention++] = f->attention_extra[i];
    s->lock_since = "start";
    s->locked_since_at = 1794434000;
    s->watcher_runs = 0;                              /* Slice 1 builds no watcher (4.7) */
    s->watching_reason = "no_bundle";
    pthread_mutex_unlock(&f->mu);
    return 0;
}

const gz_api_backend gz_fake_backend = {
    "0.1.0-fake", "signet", wallet_state, pp_op, pp_done, status, call, NULL, words_checks_left, NULL, NULL,
};

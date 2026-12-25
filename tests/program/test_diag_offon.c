/* SPDX-License-Identifier: MIT */
/* The hooks around a step with the mode turned off and on in one run
 * (spec/diagnostics.md 4.3, B3, B4, B13, B14, B18; D-offcost-10, D-offm1-1).
 * With the mode off those hooks keep only the held-action FIFO's
 * bookkeeping: passed[] is never cleared whole (gzpd_submit_end clears the
 * slots it reads) and an append's file summary is never cleared (it is
 * cleared at its first call counted after the mode is turned on). This test
 * turns the mode on, off, on (in the middle of an append) and off again, and
 * checks that every entry is what it was when those hooks cleared their
 * state on every call:
 *   - a file.summary holds only the calls counted since its append began
 *     with the mode on, or since the mode was turned on in it: never the
 *     counts of an append before (no stale bytes);
 *   - an append begun and ended with the mode off writes nothing;
 *   - actions held with the mode off are released with the mode on in
 *     order, each with its kind (no FIFO mismatch), caused by the
 *     confirmation; an action held with the mode on keeps its
 *     engine.action;
 *   - a slot of passed[] set by a step with the mode off is clear at the
 *     next submit (runner.submit's passed and held).
 * Run under valgrind and MemorySanitizer too (no read of a byte never
 * written). */
#include "diag.h"
#include "diag_exec.h"
#include "diag_file.h"
#include "gz_storage_crypto.h"
#include "gzp.h"

#include "../check.h"

#include <stdlib.h>
#include <string.h>

static uint8_t CHAIN[32], VID[16], DPK[32];
static uint8_t *DSK;
static char ROOT[256];

#define MAXE 64
typedef struct {
    int n;
    uint16_t type[MAXE];
    uint64_t seq[MAXE], cause[MAXE];
    char line[MAXE][GZD_ENTRY_MAX + 1];
} got_t;

static int collect(void *ctx, const gzd_entry_t *e)
{
    got_t *g = ctx;
    if (e->type != GZD_T_FILE_SUMMARY && e->type != GZD_T_RUNNER_SUBMIT && e->type != GZD_T_RUNNER_CARRY &&
        e->type != GZD_T_ENGINE_ACTION && e->type != GZD_T_JOURNAL_CONFIRM && e->type != GZD_T_JOURNAL_BATCH &&
        e->type != GZD_T_FILE_OP && e->type != GZD_T_TIMER_SET)
        return 0;
    CHECK(g->n < MAXE);
    if (g->n >= MAXE)
        return 1;
    size_t n = gzd_format(e, NULL, g->line[g->n], GZD_ENTRY_MAX);
    g->line[g->n][n] = 0;
    g->type[g->n] = e->type;
    g->seq[g->n] = e->seq;
    g->cause[g->n] = e->cause;
    g->n++;
    return 0;
}

static void mode_on(void)
{
    gzd_config_t c = {0};
    c.data_dir = ROOT;
    memcpy(c.chain, CHAIN, 32);
    c.flush_ms = 20;
    CHECK(gzd_start(&c, NULL) == 0);
    gzd_set_key(VID, DPK);
    CHECK(gzd_on());
}

static void mode_off(void)
{
    gzd_stop();
    CHECK(!gzd_on());
}

/* One journal append as do_save makes it: the summary around the journal's calls, then journal.batch. */
static void journal_calls(int writes, int syncs, long long bytes)
{
    for (int i = 0; i < writes; i++)
        gzpf_op(GZPF_TABLE_JOURNAL, GZPF_PWRITE, GZPF_JOURNAL, bytes, 1, 0, gzpf_us());
    for (int i = 0; i < syncs; i++)
        gzpf_op(GZPF_TABLE_JOURNAL, GZPF_SYNC, GZPF_JOURNAL, -1, 1, 0, gzpf_us());
}

static gz_action_t slots[4];
static gz_action_list_t list;
static gzpd_exec_t d;

static void step(size_t n, const gz_action_kind_t *kinds)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_STORAGE_CONFIRMED;
    memset(slots, 0, sizeof slots);
    for (size_t i = 0; i < n; i++)
        slots[i].kind = kinds[i];
    list.slots = slots;
    list.n_slots = 4;
    list.count = n;
    gzpd_step_begin(&d, &ev);
    gzpd_step_end(&d, GZ_OK, &list, 0, 0);
}

static int count_type(const got_t *g, uint16_t t)
{
    int k = 0;
    for (int i = 0; i < g->n; i++)
        k += g->type[i] == t;
    return k;
}

static const char *nth(const got_t *g, uint16_t t, int k, int *at)
{
    for (int i = 0; i < g->n; i++)
        if (g->type[i] == t && k-- == 0) {
            if (at)
                *at = i;
            return g->line[i];
        }
    return "";
}

static int has(const char *line, const char *what)
{
    int ok = strstr(line, what) != NULL;
    if (!ok)
        printf("  missing %s in %s\n", what, line);
    return ok;
}

int main(void)
{
    if (gz_sc_init() != GZ_SC_OK)
        return 1;
    const char *tmp = getenv("TMPDIR");
    snprintf(ROOT, sizeof ROOT, "%s/gz-diagoffon-XXXXXX", tmp ? tmp : "/tmp");
    if (!mkdtemp(ROOT))
        return 1;
    uint8_t msk[32], seed[64] = {0};
    for (int i = 0; i < 32; i++) {
        msk[i] = (uint8_t)(i * 5 + 3);
        CHAIN[i] = (uint8_t)(0x0f ^ i);
    }
    memset(VID, 0x22, 16);
    gz_sc_vault_t *v = NULL;
    if (gz_sc_vault_new(CHAIN, VID, msk, seed, &v) != GZ_SC_OK)
        return 1;
    DSK = gz_sc_salloc(32);
    if (gz_sc_diag_keypair(v, DSK, DPK) != GZ_SC_OK)
        return 1;
    gz_sc_vault_free(v);
    gzpd_reset(&d);
    CHECK(!gzd_on());

    /* 1. Mode on: an append of 3 writes and 2 syncs; a step [SEND, SAVE], the SEND handed over at once,
     * the SAVE held (its engine.action into the FIFO). */
    mode_on();
    gzpf_summary_begin();
    journal_calls(3, 2, 100);
    gzpf_summary_end(GZPF_WITHIN_BATCH, (gzd_ref_t){0, 0});
    static const gz_action_kind_t k1[] = {GZ_ACTION_SEND, GZ_ACTION_SAVE};
    step(2, k1);
    gzpd_submit_begin(&d);
    gzpd_carry(&d, &list, &slots[0]);
    d.carry = (gzd_ref_t){0, 0};
    gzpd_submit_end(&d, &list, GZ_OK, 0);
    mode_off();

    /* 2. Mode off: an append (nothing written); a step [SAVE, SEND, SET_TIMER], the SEND (slot 1) handed
     * over at once, the SAVE and the timer held; an append begun with the mode off, the mode turned on in
     * it, then one write of 7 bytes. */
    gzpf_summary_begin();
    journal_calls(2, 1, 50);
    gzpf_summary_end(GZPF_WITHIN_BATCH, gzpd_batch(&d, &slots[0], 1, 0));
    static const gz_action_kind_t k2[] = {GZ_ACTION_SAVE, GZ_ACTION_SEND, GZ_ACTION_SET_TIMER};
    step(3, k2);
    gzpd_submit_begin(&d);
    gzpd_carry(&d, &list, &slots[1]);
    gzpd_timer(&d, 0, 9, 10, 0, 0, 0);
    d.carry = (gzd_ref_t){0, 0};
    gzpd_submit_end(&d, &list, GZ_OK, 0);
    CHECK(d.fn == 3); /* the SAVE of 1, the SAVE and the timer of 2 */
    gzpf_summary_begin();
    mode_on();
    journal_calls(1, 0, 7);
    gzpf_summary_end(GZPF_WITHIN_BATCH, (gzd_ref_t){0, 0});

    /* 3. Mode on: a confirmation releases the three held actions; a step [SEND, SEND, SEND] none handed
     * over at once (slot 1, handed over in 2, must not count as passed), then released. */
    gzpd_confirm(&d, (gz_batch_id_t){1, 1}, 3);
    static const gz_action_kind_t kr[] = {GZ_ACTION_SAVE, GZ_ACTION_SAVE, GZ_ACTION_SET_TIMER};
    for (int i = 0; i < 3; i++) {
        gz_action_t a;
        memset(&a, 0, sizeof a);
        a.kind = kr[i];
        gzpd_carry(&d, &list, &a);
        d.carry = (gzd_ref_t){0, 0};
    }
    static const gz_action_kind_t k3[] = {GZ_ACTION_SEND, GZ_ACTION_SEND, GZ_ACTION_SEND};
    step(3, k3);
    gzpd_submit_begin(&d);
    gzpd_submit_end(&d, &list, GZ_OK, 0);
    for (int i = 0; i < 3; i++) {
        gzpd_carry(&d, &list, &slots[i]);
        d.carry = (gzd_ref_t){0, 0};
    }
    CHECK(d.fn == 0);
    mode_off();

    /* 4. Mode off again: an append and a step write nothing. */
    gzpf_summary_begin();
    journal_calls(4, 4, 9);
    gzpf_summary_end(GZPF_WITHIN_BATCH, (gzd_ref_t){0, 0});
    step(2, k1);
    gzpd_submit_begin(&d);
    gzpd_carry(&d, &list, &slots[0]);
    gzpd_carry(&d, &list, &slots[1]);
    gzpd_submit_end(&d, &list, GZ_OK, 0);

    static got_t g;
    gzd_read_stats_t st;
    CHECK(gzd_read(ROOT, CHAIN, VID, DSK, collect, &g, &st) == 0);
    for (int i = 0; i < g.n; i++)
        printf("  %s\n", g.line[i]);

    /* Two summaries: 1's (3 writes of 100, 2 syncs) and 2's last append, its one write only. */
    CHECK(count_type(&g, GZD_T_FILE_SUMMARY) == 2);
    const char *s1 = nth(&g, GZD_T_FILE_SUMMARY, 0, NULL), *s2 = nth(&g, GZD_T_FILE_SUMMARY, 1, NULL);
    CHECK(has(s1, "\"counts\":[3,2]") && has(s1, "\"bytes\":300"));
    CHECK(has(s2, "\"counts\":[1]") && has(s2, "\"bytes\":7"));
    CHECK(count_type(&g, GZD_T_FILE_OP) == 0);
    CHECK(count_type(&g, GZD_T_JOURNAL_BATCH) == 0);
    CHECK(count_type(&g, GZD_T_TIMER_SET) == 0);
    /* Two submits: 1 (passed 1, held 1) and 3 (passed 0, held 3). */
    CHECK(count_type(&g, GZD_T_RUNNER_SUBMIT) == 2);
    CHECK(has(nth(&g, GZD_T_RUNNER_SUBMIT, 0, NULL), "\"passed\":1") &&
          has(nth(&g, GZD_T_RUNNER_SUBMIT, 0, NULL), "\"held\":1"));
    CHECK(has(nth(&g, GZD_T_RUNNER_SUBMIT, 1, NULL), "\"passed\":0") &&
          has(nth(&g, GZD_T_RUNNER_SUBMIT, 1, NULL), "\"held\":3"));
    /* Carries: 1's SEND, then the three released by the confirmation, then 3's three; none a mismatch. */
    CHECK(count_type(&g, GZD_T_RUNNER_CARRY) == 7);
    for (int i = 0; i < count_type(&g, GZD_T_RUNNER_CARRY); i++)
        CHECK(has(nth(&g, GZD_T_RUNNER_CARRY, i, NULL), "\"outcome\":\"ok\""));
    /* The first released is 1's SAVE: its engine.action (the second engine.action made). */
    int a_save = -1, c_conf = -1, at = -1;
    nth(&g, GZD_T_ENGINE_ACTION, 1, &a_save);
    nth(&g, GZD_T_JOURNAL_CONFIRM, 0, &c_conf);
    CHECK(a_save >= 0 && c_conf >= 0);
    nth(&g, GZD_T_RUNNER_CARRY, 1, &at);
    CHECK(at >= 0 && a_save >= 0 && g.cause[at] == g.seq[a_save]);
    /* The two held with the mode off: no engine.action, caused by the confirmation. */
    for (int k = 2; k <= 3; k++) {
        nth(&g, GZD_T_RUNNER_CARRY, k, &at);
        CHECK(at >= 0 && c_conf >= 0 && g.cause[at] == g.seq[c_conf]);
        CHECK(has(g.line[at], "\"action\":0"));
    }
    CHECK(has(nth(&g, GZD_T_RUNNER_CARRY, 3, NULL), "\"kind\":\"set_timer\""));

    gz_sc_sfree(DSK);
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", ROOT);
    if (system(cmd) != 0)
        return 1;
    return check_done();
}

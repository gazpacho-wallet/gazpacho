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
 *     next submit (runner.submit's passed and held);
 *   - an action held and released with the mode off leaves the FIFO's
 *     head where it was; a confirmation with the mode off clears the cause
 *     an action released next would be given;
 *   - an append begun with the mode off and ended or held with it on, no
 *     call counted since, writes nothing (the summary not cleared then);
 *   - a submit the runner refused, or with storage broken, holds nothing,
 *     with the mode off and with it on (its entry held 0);
 *   - a failed step through deliver()'s step sites names its engine's
 *     error area;
 *   - the FIFO wraps in place, its kinds kept;
 *   - an action released whose kind is not the FIFO head's is written as a
 *     fifo_mismatch (the FIFO keeps each kind as the list gave it).
 * Run under valgrind and MemorySanitizer too (no read of a byte never
 * written). */
#include "diag.h"
#include "diag_exec.h"
#include "diag_file.h"
#include "executor_step.h"
#include "gz_storage_crypto.h"
#include "gzp.h"

#include "../check.h"
#include "../node/node_test.h"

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
        e->type != GZD_T_FILE_OP && e->type != GZD_T_TIMER_SET && e->type != GZD_T_ENGINE_ERROR)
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

    /* 5. Mode off: a step [SAVE, SET_TIMER], both held; a confirmation and the SAVE released with the mode
     * off; a refused submit and one with storage broken hold nothing; an append begun off is ended, and
     * another held and released, after the mode is turned on, nothing counted since. Then, the mode on, the
     * timer released with no confirmation since the mode was turned on: kind set_timer, no stale cause. */
    static const gz_action_kind_t k5[] = {GZ_ACTION_SAVE, GZ_ACTION_SET_TIMER};
    step(2, k5);
    gzpd_submit_begin(&d);
    gzpd_submit_end(&d, &list, GZ_OK, 0);
    CHECK(d.fn == 2);
    gzpd_confirm(&d, (gz_batch_id_t){1, 2}, 2);
    {
        gz_action_t a;
        memset(&a, 0, sizeof a);
        a.kind = GZ_ACTION_SAVE;
        gzpd_carry(&d, &list, &a);
        d.carry = (gzd_ref_t){0, 0};
    }
    CHECK(d.fn == 1);
    step(2, k5);
    gzpd_submit_begin(&d);
    gzpd_submit_end(&d, &list, GZ_ERR_REFUSED, 0);
    gzpd_submit_begin(&d);
    gzpd_submit_end(&d, &list, GZ_OK, 1);
    CHECK(d.fn == 1);
    gzpf_summary_begin();
    mode_on();
    gzpf_summary_end(GZPF_WITHIN_BATCH, (gzd_ref_t){0, 0});
    mode_off();
    gzpf_summary_begin();
    mode_on();
    gzpf_summary_hold(GZPF_WITHIN_BATCH);
    gzpf_summary_release((gzd_ref_t){0, 0});
    {
        gz_action_t a;
        memset(&a, 0, sizeof a);
        a.kind = GZ_ACTION_SET_TIMER;
        gzpd_carry(&d, &list, &a);
        d.carry = (gzd_ref_t){0, 0};
    }
    CHECK(d.fn == 0);
    mode_off();

    /* 6. The FIFO wraps: with the mode off, rounds of held set_timer actions, each released, until its head
     * is the last slot; then, the mode on, three SAVEs held (slots last, 0 and 1) and released, each a SAVE. */
    static const gz_action_kind_t k6[] = {GZ_ACTION_SET_TIMER, GZ_ACTION_SET_TIMER, GZ_ACTION_SET_TIMER,
                                          GZ_ACTION_SET_TIMER};
    static const gz_action_kind_t k6on[] = {GZ_ACTION_SAVE, GZ_ACTION_SAVE, GZ_ACTION_SAVE};
    int rounds = 0;
    while (d.fh != GZPD_FIFO_MAX - 1 && rounds++ < 2 * GZPD_FIFO_MAX) {
        size_t n = (GZPD_FIFO_MAX - 1 - d.fh) % 4 ? 1 : 4;
        step(n, k6);
        gzpd_submit_begin(&d);
        gzpd_submit_end(&d, &list, GZ_OK, 0);
        gzpd_confirm(&d, (gz_batch_id_t){1, 3}, n);
        for (size_t i = 0; i < n; i++) {
            gz_action_t a;
            memset(&a, 0, sizeof a);
            a.kind = GZ_ACTION_SET_TIMER;
            gzpd_carry(&d, &list, &a);
            d.carry = (gzd_ref_t){0, 0};
        }
    }
    CHECK(d.fh == GZPD_FIFO_MAX - 1 && d.fn == 0);
    mode_on();
    step(3, k6on);
    gzpd_submit_begin(&d);
    gzpd_submit_end(&d, &list, GZ_OK, 0);
    gzpd_confirm(&d, (gz_batch_id_t){1, 4}, 3);
    for (int i = 0; i < 3; i++) {
        gz_action_t a;
        memset(&a, 0, sizeof a);
        a.kind = GZ_ACTION_SAVE;
        gzpd_carry(&d, &list, &a);
        d.carry = (gzd_ref_t){0, 0};
    }
    CHECK(d.fn == 0 && d.fh == 2);

    /* 7. Mode on: a step [SAVE], held; a refused submit and one with storage broken hold nothing (their
     * entries held 0, the FIFO as it was); then a step through deliver()'s own step sites
     * (executor_step.h) on a node whose second engine fails with an error area: its engine.error names it. */
    static const gz_action_kind_t k7[] = {GZ_ACTION_SAVE};
    step(1, k7); /* one engine.action, the last made */
    size_t fn7 = d.fn;
    gzpd_submit_begin(&d);
    gzpd_submit_end(&d, &list, GZ_ERR_REFUSED, 0);
    CHECK(d.fn == fn7);
    gzpd_submit_begin(&d);
    gzpd_submit_end(&d, &list, GZ_OK, 1);
    CHECK(d.fn == fn7);
    {
        static h_t h;
        gz_link_t l = h_host_link(3);
        uint8_t after[4], area[2];
        h_init(&h, 1, 2);
        h.mute = 1;
        CHECK(h_start(&h) == GZ_OK);
        gz_put_u32(after, 1);
        gz_put_u16(area, GZ_AREA_TEST2);
        h_arg_t a[2] = {{10, area, 2}, {12, after, 4}};
        CHECK(h_cmd(&h, GZ_TE_CMD_FAIL, a, 2) == GZ_OK);
        gz_action_list_reset(&h.list);
        gz_event_t ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_PEER_CONNECTED;
        ev.u.peer.link = l;
        gzp_exec_step_open(&d, &ev);
        gz_status_t st = gz_node_handle(h.n, &ev, &h.list);
        gzp_exec_step_close(&d, h.n, st, &h.list, 0);
        CHECK(st == GZ_ERR_NO_SPACE && gz_node_error_area(h.n) == GZ_AREA_TEST2);
        h_free(&h);
    }

    /* 8. Mode on: a step [SAVE, SEND], both held; then a SEND released first (the runner never does so):
     * the FIFO's head is the SAVE, a fifo_mismatch; then a SEND again, the head now the SEND, ok. */
    static const gz_action_kind_t k8[] = {GZ_ACTION_SAVE, GZ_ACTION_SEND};
    step(2, k8);
    gzpd_submit_begin(&d);
    gzpd_submit_end(&d, &list, GZ_OK, 0);
    CHECK(d.fn == 2);
    for (int i = 0; i < 2; i++) {
        gz_action_t a;
        memset(&a, 0, sizeof a);
        a.kind = GZ_ACTION_SEND;
        gzpd_carry(&d, &list, &a);
        d.carry = (gzd_ref_t){0, 0};
    }
    CHECK(d.fn == 0);
    mode_off();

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
    /* Six submits: 1 (passed 1, held 1), 3 (passed 0, held 3), 6's (passed 0, held 3), 7's two, refused
     * and with storage broken (held 0), and 8's (passed 0, held 2). */
    CHECK(count_type(&g, GZD_T_RUNNER_SUBMIT) == 6);
    CHECK(has(nth(&g, GZD_T_RUNNER_SUBMIT, 5, NULL), "\"passed\":0") &&
          has(nth(&g, GZD_T_RUNNER_SUBMIT, 5, NULL), "\"held\":2"));
    CHECK(has(nth(&g, GZD_T_RUNNER_SUBMIT, 3, NULL), "\"held\":0") &&
          has(nth(&g, GZD_T_RUNNER_SUBMIT, 4, NULL), "\"held\":0"));
    /* 7's failed step: one engine.error, with its engine's area. */
    {
        char want[32];
        snprintf(want, sizeof want, "\"area\":%u", (unsigned)GZ_AREA_TEST2);
        CHECK(count_type(&g, GZD_T_ENGINE_ERROR) == 1 && has(nth(&g, GZD_T_ENGINE_ERROR, 0, NULL), want));
    }
    CHECK(has(nth(&g, GZD_T_RUNNER_SUBMIT, 2, NULL), "\"passed\":0") &&
          has(nth(&g, GZD_T_RUNNER_SUBMIT, 2, NULL), "\"held\":3"));
    CHECK(has(nth(&g, GZD_T_RUNNER_SUBMIT, 0, NULL), "\"passed\":1") &&
          has(nth(&g, GZD_T_RUNNER_SUBMIT, 0, NULL), "\"held\":1"));
    CHECK(has(nth(&g, GZD_T_RUNNER_SUBMIT, 1, NULL), "\"passed\":0") &&
          has(nth(&g, GZD_T_RUNNER_SUBMIT, 1, NULL), "\"held\":3"));
    /* Carries: 1's SEND, then the three released by the confirmation, then 3's three, 5's timer and 6's
     * three SAVEs, none a mismatch; then 8's two SENDs, the first a mismatch (the head a SAVE), the second
     * not. */
    CHECK(count_type(&g, GZD_T_RUNNER_CARRY) == 13);
    for (int i = 0; i < count_type(&g, GZD_T_RUNNER_CARRY); i++)
        CHECK(has(nth(&g, GZD_T_RUNNER_CARRY, i, NULL), i == 11 ? "\"outcome\":\"fifo_mismatch\""
                                                                 : "\"outcome\":\"ok\""));
    CHECK(has(nth(&g, GZD_T_RUNNER_CARRY, 11, NULL), "\"kind\":\"send\"") &&
          has(nth(&g, GZD_T_RUNNER_CARRY, 12, NULL), "\"kind\":\"send\""));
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
    /* 5's timer: its kind, and not caused by 3's confirmation (5's, made with the mode off, cleared it). */
    nth(&g, GZD_T_RUNNER_CARRY, 7, &at);
    CHECK(at >= 0 && has(g.line[at], "\"kind\":\"set_timer\""));
    CHECK(at >= 0 && c_conf >= 0 && g.cause[at] != g.seq[c_conf]);
    /* 6's three, through the FIFO's wrap: each a SAVE, caused by its own engine.action (6's three, in
     * order, before 7's one and 8's two), released after 6's confirmation. */
    int c6 = -1, na = count_type(&g, GZD_T_ENGINE_ACTION);
    nth(&g, GZD_T_JOURNAL_CONFIRM, 1, &c6);
    CHECK(count_type(&g, GZD_T_JOURNAL_CONFIRM) == 2 && c6 >= 0 && na >= 6);
    for (int k = 8; k <= 10; k++) {
        int ea = -1;
        char after[40];
        nth(&g, GZD_T_RUNNER_CARRY, k, &at);
        nth(&g, GZD_T_ENGINE_ACTION, na - 6 + (k - 8), &ea);
        snprintf(after, sizeof after, "\"after\":%llu", c6 >= 0 ? (unsigned long long)g.seq[c6] : 0ULL);
        CHECK(at >= 0 && ea >= 0 && has(g.line[at], "\"kind\":\"save\"") && has(g.line[at], after) &&
              g.cause[at] == g.seq[ea]);
    }

    gz_sc_sfree(DSK);
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", ROOT);
    if (system(cmd) != 0)
        return 1;
    return check_done();
}

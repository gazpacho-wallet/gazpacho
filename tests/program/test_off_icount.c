/* DG-T6a's merge gate, OFF COSTS NOTHING counted in instructions (spec/diagnostics.md 10.4 rule 1;
 * diag_off_icount.py). Built twice from this one source: against the test build (the trace compiled in,
 * the mode off) and against the build with every hook compiled out (GZP_DIAG_OUT).
 *
 *     test_program_off_icount [ROUNDS]
 *
 * A host and a member node, in one process and one thread, run the ping workload of diag_bench.py with
 * nothing taken from the machine: the core's node test harness (tests/node/node_test.h: storage in memory,
 * its random port a fixed sequence, its clock a number this program steps), the two nodes' messages handed
 * from one to the other in order, their timers fired when this program's clock reaches them. Each side
 * pings the other ROUNDS times (default 200), one ping every 5 ms of that clock, as --test-pings does; the
 * test engines save, reply, acknowledge and answer hellos as in a live run.
 *
 * Every event a node is given (but its start) goes through the functions diag_off_icount.py counts
 * (callgrind, collection toggled on them): gzp_off_icount_step, the step as the executor runs it
 * (deliver(): executor_step.h's gzp_exec_step_open and gzp_exec_step_close, the step's hooks, around
 * gz_node_handle, and the ports' notes inside it), gzp_off_icount_before and _after, the hooks the
 * executor calls around a step (confirm_one, submit, execute_one, timer_set, timer_cancel), called as
 * executor.c calls them, and gzp_off_icount_append, a journal append as do_save makes it (B14, its file
 * calls through the program's own traced table, B18) on the journal tests' file system in memory, so no
 * system call is made (one journal for both nodes' saves). The other actions are carried out by the
 * harness, outside the count. Same inputs, so the two builds run the same core code on the same bytes:
 * what differs is the hooks.
 *
 * Its controls (diag_off_icount.py --control): OFFICOUNT_PLANT_COST puts a loop of $GZP_ICOUNT_PLANT
 * iterations in the step hook's OFF path (GZPD_TEST_STEP_END_WORK); OFFICOUNT_PLANT_HELPER a call to a
 * helper before the step hook's test of the mode, on one step in 64 (GZPD_TEST_STEP_BEGIN_WORK), both in
 * the step sites as this program inlines them; OFFICOUNT_PLANT_BEGIN a loop
 * of $GZP_ICOUNT_PLANT iterations at the entry of gzd_begin (a link-time wrapper, -Wl,--wrap=gzd_begin).
 * The submit control is this driver linked with its own copy of program/diag_exec.c, compiled with
 * GZPD_TEST_SUBMIT_BEGIN_WORK: gzpd_submit_begin clears passed[] again with the mode off (CMake).
 */
#include <alloca.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* In every build, so the programs' data lie alike (a string function's count depends on its operands'
 * alignment): the begin control must count exactly as the OFF build does. */
static unsigned off_icount_plant;
#ifdef OFFICOUNT_PLANT_COST
#define GZPD_TEST_STEP_END_WORK                                                                                   \
    do {                                                                                                          \
        for (unsigned i_ = 0; i_ < off_icount_plant; i_++) __asm__ volatile("" ::: "memory");                     \
    } while (0)
#endif
#ifdef OFFICOUNT_PLANT_HELPER
/* On one step in 64: a function compiled out never runs is caught however rarely it runs, and the
 * control fails on that, not on the step's 1 %. */
static unsigned off_icount_helper_n;
void off_icount_planted_helper(void *d);
#define GZPD_TEST_STEP_BEGIN_WORK                                                                                 \
    do {                                                                                                          \
        if ((++off_icount_helper_n & 63) == 0) off_icount_planted_helper(d);                                      \
    } while (0)
#endif

#include "diag_exec.h"
#include "diag_file.h"
#include "executor_step.h"
#include "gzp.h"
#include "memfs.h"
#include "store.h"

/* The step is program/executor.c's own: deliver() makes its hooks through gzp_exec_step_open and
 * gzp_exec_step_close (executor_step.h, one definition, inlined in both), and so does this driver
 * (executor.c stays the one caller of gz_node_handle in the program, tools/check-diag-hooks.py H1, so the
 * call between them is repeated here). diag_off_icount.py reads both sources: deliver() makes no other
 * call of the trace between them, and the counted step calls the same two (D-offm1-3). The ports' notes (port_random, port_clock, port_mono)
 * are repeated below and compared with executor.c's by the same check. */

static inline void port_random_seen(gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    gzpd_random(gzpd_current, purpose == GZ_RANDOM_SECRET, len);
    if (purpose == GZ_RANDOM_SECRET) GZP_SECRET("random_secret", out, len);
    (void)out;
}

static inline uint64_t port_clock_seen(uint64_t t)
{
    gzpd_exec_t *d = gzpd_current;
    if (d) {
        if (!d->now_calls++) d->now_first = t;
        d->now_last = t;
    }
    return t;
}

static inline uint64_t port_mono_seen(uint64_t t)
{
    gzpd_exec_t *d = gzpd_current;
    if (d) {
        if (!d->mono_calls++) d->mono_first = t;
        d->mono_last = t;
    }
    return t;
}

static gz_status_t off_icount_handle(void *h, const gz_event_t *ev, gz_action_list_t *list);
static void off_icount_ports(void *h, gz_ports_t *ports);
#define H_NODE_HANDLE(h, ev, list) off_icount_handle((h), (ev), (list))
#define H_PORTS(h, ports) off_icount_ports((h), (ports))
#include "../node/node_test.h"

#ifdef OFFICOUNT_PLANT_HELPER
__attribute__((noinline)) void off_icount_planted_helper(void *d)
{
    __asm__ volatile("" : : "r"(d) : "memory");
}
#endif
static unsigned off_icount_begin_calls; /* the begin control's wrapper's calls (0 in every other build) */
#ifdef OFFICOUNT_PLANT_BEGIN
int __real_gzd_begin(gzd_entry_t *e, gzd_type_t type, gzd_ref_t cause);
int __wrap_gzd_begin(gzd_entry_t *e, gzd_type_t type, gzd_ref_t cause);
int __wrap_gzd_begin(gzd_entry_t *e, gzd_type_t type, gzd_ref_t cause)
{
    off_icount_begin_calls++;
    for (unsigned i = 0; i < off_icount_plant; i++) __asm__ volatile("" ::: "memory");
    return __real_gzd_begin(e, type, cause);
}
#endif

#define PING_MS 5
#define MAX_QUEUE 4096
#define MAX_TIMERS 64

typedef struct {
    uint16_t kind;
    uint8_t scope[32];
    uint8_t *rec;
    size_t len;
} queued_t;

typedef struct {
    h_t h;                    /* the node and its harness (first: side_of) */
    gzpd_exec_t dg;           /* the executor's trace state (one per process: one per node here) */
    gz_link_t to_peer;        /* the link as this node sees it */
    queued_t q[MAX_QUEUE];    /* messages from the other node, not yet given */
    size_t qh, qn;
    struct { uint64_t id, due; int used; } timers[MAX_TIMERS];
    uint64_t events, sends, saves;
} side_t;

/* 0 the host, 1 the member. At the start of a page, and each counted call made with the stack pointer at
 * the same offset in its page (STACK_AT), in both builds: the C library's memcmp and memcpy take a number
 * of instructions that depends on their buffers' alignment, so the core's buffers sit at the same offsets
 * in both builds whatever the two executables' data and frames above. */
static _Alignas(4096) side_t sides[2];
#define STACK_AT 0x800u

static side_t *side_of(void *h)
{
    return (side_t *)(void *)h; /* h is the first member */
}

/* The counted functions. The step (B1, as deliver()): what the wall-clock test timed as "engine time per
 * step", and the first quantity of spec/diagnostics.md 10.4 rule 1. */
__attribute__((noinline)) gz_status_t gzp_off_icount_step(gzpd_exec_t *dg, gz_node_t *node, const gz_event_t *ev,
                                                          gz_action_list_t *list);
__attribute__((noinline)) gz_status_t gzp_off_icount_step(gzpd_exec_t *dg, gz_node_t *node, const gz_event_t *ev,
                                                          gz_action_list_t *list)
{
    gzp_exec_step_open(dg, ev); /* deliver, B1 */
    gz_status_t st = gz_node_handle(node, ev, list);
    gzp_exec_step_close(dg, node, st, list, 0);
    return st;
}

/* The journal both nodes' saves go to: the journal tests' file system in memory under the program's own
 * traced table (store_journal.c's forwarders, B18), opened as the program opens it (pull mode). */
static memfs_t jfs;
static gz_journal_os_t jtraced;
static gz_journal_t *jr;
static uint64_t jseq;

static void journal_open(void)
{
    gz_journal_config_t cfg;
    gz_journal_open_info_t info;
    memfs_init(&jfs);
    gzp_store_test_traced_os(&jtraced, &jfs.os);
    memset(&cfg, 0, sizeof cfg);
    cfg.dir = "/j";
    cfg.chain = gz_journal_chain_signet;
    cfg.clock_ms = 1794000000000ull;
    cfg.os = &jtraced;
    cfg.pull = 1;
    CHECK(gz_journal_open(&jr, &cfg, &info) == GZ_JOURNAL_OK);
}

/* do_save (executor.c) on its success path, B14: the trace's clock, the file summary around the append,
 * the append as js_append makes it (store_journal.c: the batch entry, then the syncs), journal.batch. */
__attribute__((noinline)) void gzp_off_icount_append(gzpd_exec_t *dg, const gz_action_t *a);
__attribute__((noinline)) void gzp_off_icount_append(gzpd_exec_t *dg, const gz_action_t *a)
{
    gz_action_t save = *a;
    save.u.save.batch.incarnation = gz_journal_incarnation(jr);
    save.u.save.batch.sequence = ++jseq;
    uint64_t t0 = gzpd_us();
    gzpf_summary_begin();
    int stored = gz_journal_save(jr, &save) == GZ_JOURNAL_OK && gz_journal_flush(jr) == GZ_JOURNAL_OK;
    gzpf_summary_end(GZPF_WITHIN_BATCH, gzpd_batch(dg, &save, stored, gzpd_us() - t0));
}

/* Around the step: the hooks the executor calls before it (confirm_one, B4; the loop's timer firing) and
 * to carry out its actions (submit, B3; execute_one, B13; do_save, B14 and B18, counted on its own;
 * timer_set, timer_cancel), in executor.c's order. */
__attribute__((noinline)) void gzp_off_icount_before(gzpd_exec_t *dg, const gz_event_t *ev);
__attribute__((noinline)) void gzp_off_icount_before(gzpd_exec_t *dg, const gz_event_t *ev)
{
    if (ev->kind == GZ_EVENT_STORAGE_CONFIRMED) gzpd_confirm(dg, ev->u.storage.batch, 0);
    if (ev->kind == GZ_EVENT_TIMER_FIRED) gzpd_timer(dg, 2, ev->u.timer.timer_id, 0, 0, 0, 0);
}

__attribute__((noinline)) void gzp_off_icount_after(gzpd_exec_t *dg, const gz_action_list_t *list);
__attribute__((noinline)) void gzp_off_icount_after(gzpd_exec_t *dg, const gz_action_list_t *list)
{
    gzpd_submit_begin(dg);
    for (size_t i = 0; i < list->count; i++) {
        const gz_action_t *a = &list->slots[i];
        gzpd_carry(dg, list, a);
        switch (a->kind) {
        case GZ_ACTION_SAVE: {
            gzp_off_icount_append(dg, a);
            gz_batch_id_t id;
            while (gz_journal_complete(jr, &id)) { /* the confirmations, taken (outside the count) */
            }
            break;
        }
        case GZ_ACTION_SET_TIMER:
            gzpd_timer(dg, 0, a->u.set_timer.timer_id, a->u.set_timer.delay_ms, 0, 0, 0);
            break;
        case GZ_ACTION_CANCEL_TIMER:
            gzpd_timer(dg, 1, a->u.cancel_timer.timer_id, 0, 0, 0, 0);
            break;
        default:
            break;
        }
        dg->carry = (gzd_ref_t){0, 0}; /* execute */
    }
    gzpd_submit_end(dg, list, GZ_OK, 0);
}

__attribute__((noinline)) static gz_status_t off_icount_counted(side_t *s, const gz_event_t *ev,
                                                                gz_action_list_t *list)
{
    gzp_off_icount_before(&s->dg, ev);
    gz_status_t st = gzp_off_icount_step(&s->dg, s->h.n, ev, list);
    if (st == GZ_OK) gzp_off_icount_after(&s->dg, list);
    return st;
}

static gz_status_t off_icount_handle(void *h, const gz_event_t *ev, gz_action_list_t *list)
{
    side_t *s = side_of(h);
    s->events++;
    gzpd_current = &s->dg;
    volatile char *pad = alloca((((uintptr_t)__builtin_frame_address(0) - STACK_AT) & 4095u) + 1);
    pad[0] = 0;
    return off_icount_counted(s, ev, list);
}

/* The ports: the harness's fixed sources, with the executor's notes. */
static void ic_fill(void *ctx, gz_random_purpose_t p, uint8_t *out, size_t len)
{
    h_fill(ctx, p, out, len);
    port_random_seen(p, out, len);
}

static uint64_t ic_now(void *ctx)
{
    return port_clock_seen(h_now(ctx));
}

static uint64_t ic_mono(void *ctx)
{
    return port_mono_seen(h_mono(ctx));
}

static void off_icount_ports(void *h, gz_ports_t *ports)
{
    (void)h;
    ports->random.fill = ic_fill;
    ports->clock.now_ms = ic_now;
    ports->clock.mono_ms = ic_mono;
}

/* The harness's action callback: a SEND goes to the other node's queue, timers are kept. */
static void on_action(void *hv, const gz_action_t *a)
{
    side_t *s = side_of(hv);
    side_t *o = s == &sides[0] ? &sides[1] : &sides[0];
    if (a->kind == GZ_ACTION_SEND) {
        s->sends++;
        CHECK(o->qn < MAX_QUEUE);
        if (o->qn == MAX_QUEUE) return;
        queued_t *m = &o->q[(o->qh + o->qn++) % MAX_QUEUE];
        m->kind = a->u.send.kind;
        memcpy(m->scope, a->u.send.scope, 32);
        m->len = a->u.send.records.len;
        m->rec = malloc(m->len ? m->len : 1);
        if (!m->rec) abort();
        if (m->len) memcpy(m->rec, a->u.send.records.data, m->len);
    } else if (a->kind == GZ_ACTION_SAVE) {
        s->saves++;
    } else if (a->kind == GZ_ACTION_SET_TIMER || a->kind == GZ_ACTION_CANCEL_TIMER) {
        uint64_t id = a->kind == GZ_ACTION_SET_TIMER ? a->u.set_timer.timer_id : a->u.cancel_timer.timer_id;
        int i, free_i = -1;
        for (i = 0; i < MAX_TIMERS; i++) {
            if (s->timers[i].used && s->timers[i].id == id) break;
            if (!s->timers[i].used && free_i < 0) free_i = i;
        }
        if (i == MAX_TIMERS) i = free_i;
        CHECK(i >= 0);
        if (i < 0) return;
        s->timers[i].used = a->kind == GZ_ACTION_SET_TIMER;
        s->timers[i].id = id;
        if (a->kind == GZ_ACTION_SET_TIMER) s->timers[i].due = s->h.clock + a->u.set_timer.delay_ms;
    }
}

/* Give every queued message, both ways, until none is left. */
static void drain(void)
{
    int moved = 1, rounds = 0;
    while (moved && rounds++ < 100000) {
        moved = 0;
        for (int k = 0; k < 2; k++) {
            side_t *s = &sides[k];
            if (!s->qn) continue;
            queued_t m = s->q[s->qh];
            s->qh = (s->qh + 1) % MAX_QUEUE;
            s->qn--;
            CHECK(h_msg(&s->h, &s->to_peer, m.kind, m.scope, m.rec, m.len) == GZ_OK);
            free(m.rec);
            moved = 1;
        }
    }
    CHECK(!moved);
}

static void fire_due(side_t *s)
{
    for (int i = 0; i < MAX_TIMERS; i++)
        if (s->timers[i].used && s->timers[i].due <= s->h.clock) {
            s->timers[i].used = 0;
            CHECK(h_timer(&s->h, s->timers[i].id) == GZ_OK);
        }
}

int main(int argc, char **argv)
{
    int rounds = argc > 1 ? atoi(argv[1]) : 200;
    const char *plant = getenv("GZP_ICOUNT_PLANT");
    uint8_t hk[33], mk[33];
    char payload[32];
    off_icount_plant = plant ? (unsigned)strtoul(plant, NULL, 10) : 0;
    if (rounds < 1 || rounds > 10000) {
        printf("usage: %s [ROUNDS 1..10000]\n", argv[0]);
        return 2;
    }
    journal_open();
    h_key('H', 0, hk);
    h_key('M', 1, mk);
    for (int k = 0; k < 2; k++) {
        gzpd_reset(&sides[k].dg);
        h_init(&sides[k].h, k == 0, 1);
        sides[k].h.on_action = on_action;
        sides[k].h.mute = 1; /* the harness's own log is not needed */
        sides[k].to_peer = k == 0 ? h_link(hk, mk) : h_link(mk, hk);
        gzpd_current = &sides[k].dg;
        CHECK(h_start(&sides[k].h) == GZ_OK);
    }
    /* The member connects (its engine sends a hello); the host hears of it with the first message. */
    CHECK(h_peer(&sides[1].h, &sides[1].to_peer, 1, 1) == GZ_OK);
    drain();
    for (int r = 0; r < rounds; r++) {
        for (int k = 0; k < 2; k++) {
            uint8_t rec[96], body[64], area[2];
            size_t at = 0;
            int n = snprintf(payload, sizeof payload, "%s/%d", k == 0 ? "m" : "h", r);
            /* The other side's pinger (testping.c): a ping straight through its network adapter. */
            memcpy(body, "GZPI", 4);
            memcpy(body + 4, payload, (size_t)n);
            gz_put_u16(area, GZ_AREA_TEST);
            gz_rec_put(rec, sizeof rec, &at, 1, body, 4 + (size_t)n);
            gz_rec_put(rec, sizeof rec, &at, 3, area, 2);
            CHECK(h_msg(&sides[k].h, &sides[k].to_peer, GZ_TE_KIND, NULL, rec, at) == GZ_OK);
            drain();
        }
        for (int k = 0; k < 2; k++) {
            sides[k].h.clock += PING_MS;
            fire_due(&sides[k]);
        }
        drain();
    }
    for (int k = 0; k < 2; k++) {
        CHECK(sides[k].h.last == GZ_OK);
        CHECK(h_records_of(&sides[k].h, (uint32_t)GZ_AREA_TEST << 16 | 0x0001u) == (size_t)rounds); /* every ping saved */
    }
    CHECK(jseq == sides[0].saves + sides[1].saves && !gz_journal_failed(jr)); /* every save appended */
    printf("icount-done rounds=%d events=%llu host_events=%llu member_events=%llu saves=%llu sends=%llu\n", rounds,
           (unsigned long long)(sides[0].events + sides[1].events), (unsigned long long)sides[0].events,
           (unsigned long long)sides[1].events, (unsigned long long)(sides[0].saves + sides[1].saves),
           (unsigned long long)(sides[0].sends + sides[1].sends));
    /* The begin control's wrapper is live for the program library's own calls: a boundary hook that tests
     * the mode with gzd_begin (gzpd_journal_start), called once outside the counted functions; diag_off_icount.py
     * reads this line (the control counts the same as OFF only because no counted hook reaches gzd_begin). In
     * every build, so the programs' data lie alike (a string function's count depends on its operands'
     * alignment). */
    {
        unsigned before = off_icount_begin_calls;
        gzpd_journal_start(&sides[0].dg, 1, 0, 0, 0);
        printf("off_icount: gzd_begin's wrapper ran %u times in the workload, then %u for a boundary hook, its "
               "loop %u iterations\n", before, off_icount_begin_calls - before, off_icount_plant);
    }
    for (int k = 0; k < 2; k++) h_free(&sides[k].h);
    gz_journal_close(jr);
    memfs_free(&jfs);
    return check_done();
}

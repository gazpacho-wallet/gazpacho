/* A small, fully deterministic harness that drives the engines directly,
 * without the simulator: one host and its members, a journal per party that
 * keeps every save at once, a message queue the test delivers by hand, ticks
 * and restarts on demand. Every action and, after every event, every party's
 * state go into a transcript digest, so a test can pin the exact messages,
 * reasons, state transitions and counters of a whole scenario. */
#ifndef GZ_TEST_SIGNING_HARNESS_H
#define GZ_TEST_SIGNING_HARNESS_H

#include "gazpacho/rules.h"
#include "world.h"

#ifndef H_MAX
#define H_MAX 9
#endif

typedef struct { uint32_t type; size_t len; uint8_t *b; uint64_t batch; } h_rec_t;
typedef struct { uint32_t from, to; size_t len; uint8_t *b; } h_msg_t;

/* What one party did, as an action: for tests that look at one kind. */
typedef struct { uint32_t party, peer; uint8_t kind; size_t len; uint8_t *b; } h_sent_t;   /* kind: the envelope's (all round kinds are below 256) */

/* The kind of an envelope, or 0. */
static uint8_t h_kind_of(const uint8_t *b, size_t len) { return len >= GZ_RMSG_HEADER && b[4] == 0 ? b[5] : 0; }

typedef struct {
    gz_sign_t *e;
    w_hctx_t hctx;
    uint64_t incarnation, fill;
    h_rec_t *recs; size_t n_recs, cap_recs, reader_at;
    gz_record_t rd[8];
    uint64_t batches;
} h_party_t;

typedef struct harness {
    uint32_t n;                 /* parties: host 0, members 1..n-1 */
    h_party_t p[H_MAX];
    w_builder_t builder;
    h_msg_t *q; size_t nq, capq;
    h_sent_t *sent; size_t n_sent, cap_sent;
    gz_sign_sha256_t tr;             /* the transcript */
    uint64_t events, errors;
    uint32_t drop_to;           /* bit g: messages to party g are lost */
    uint32_t resend_ticks, deadline_ticks, max_attempts, status_ticks, begun, unfinished_ticks;
    /* for the model check (test_signing.c): called with every action a party carries out */
    void (*watch)(struct harness *h, uint32_t party, const gz_action_t *a);
    void *watch_ctx;
} harness_t;
_Static_assert(sizeof(harness_t) <= 2u * W_STACK_MAX, "a harness is kept on tests' stacks (45 in test_signing_wb's main, inlined): keep definitions and rounds out of it");

static void h_fill(void *ctx, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    h_party_t *p = ctx;
    (void)purpose;
    for (size_t i = 0; i < len; i++) {
        p->fill = p->fill * 6364136223846793005ull + 1442695040888963407ull;
        out[i] = (uint8_t)(p->fill >> 56);
    }
}
static uint64_t g_h_now;   /* the harness's clock (Unix ms): 0 unless a test sets it (the signing budget) */
static uint64_t h_now(void *ctx) { (void)ctx; return g_h_now; }

static int h_next(void *ctx, gz_stored_batch_t *b)
{
    h_party_t *p = ctx;
    size_t k = 0;
    if (p->reader_at >= p->n_recs) return 0;
    uint64_t batch = p->recs[p->reader_at].batch;
    b->id.incarnation = 1; b->id.sequence = batch;
    while (p->reader_at < p->n_recs && p->recs[p->reader_at].batch == batch && k < 8) {   /* one saved batch */
        h_rec_t *r = &p->recs[p->reader_at++];
        p->rd[k].type = r->type; p->rd[k].bytes.data = r->b; p->rd[k].bytes.len = r->len; k++;
    }
    b->records = p->rd; b->n_records = k;
    return 1;
}
static void h_rewind(void *ctx) { ((h_party_t *)ctx)->reader_at = 0; }

static void h_fold(harness_t *h, const void *d, size_t n) { gz_sign_sha256_write(&h->tr, d, n); }
/* "test_signing trace-scenario K": the transcript's structure, line by line, without bytes,
 * identifiers or lengths (states, events, saves, messages, timers), to compare two worlds. */
static FILE *h_trace;
static void h_fold64(harness_t *h, uint64_t v)
{
    uint8_t b[8];
    for (int i = 0; i < 8; i++) b[i] = (uint8_t)(v >> (8 * i));
    h_fold(h, b, 8);
}
/* A set's members at or above 32, only when there are any: a world of 32 participants or fewer folds as
 * it did with uint32_t masks (SIGNING-64.md 7.1). */
static void h_fold_high(harness_t *h, const gz_pset_t *s)
{
    uint8_t any = 0;
    for (unsigned k = 4; k < GZ_PSET_BYTES; k++) any = (uint8_t)(any | s->b[k]);
    if (any) h_fold(h, s->b + 4, GZ_PSET_BYTES - 4);
}
static void h_fold_set(harness_t *h, const gz_pset_t *s)
{
    h_fold64(h, gz_pset_low32(s));
    h_fold_high(h, s);
}

/* Item i's signer positions whose slot holds `what` (GZ_SIGN_SLOT_NONCE or _PSIG): the per-item set the
 * transcripts have folded since before the slot pool (SIGNING-64.md 7.3), rebuilt from the slots, so that
 * every transcript stays the same bytes. */
static gz_pset_t h_slots_of(const gz_sign_round_t *r, int i, uint8_t what)
{
    gz_pset_t s;
    gz_pset_clear(&s);
    for (int k = 0; k < r->def.items[i].n_signers; k++)
        if (r->slot_have[r->first_slot[i] + k] & what) gz_pset_add(&s, (unsigned)k);
    return s;
}

/* Every party's state, into the transcript. */
static void h_snapshot(harness_t *h)
{
    for (uint32_t g = 0; g < h->n; g++) {
        const gz_sign_t *e = h->p[g].e;
        if (!e) continue;
        h_fold64(h, e->attempts); h_fold64(h, e->n_known);
        for (int c = 0; c < GZ_SIGN_COUNT_N; c++) h_fold64(h, e->counters[c]);
        for (size_t k = 0; k < e->n_known && k < GZ_SIGN_MAX_KNOWN; k++) h_fold(h, e->known[k], 4);
        for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
            const gz_sign_round_t *r = &e->rounds[k];
            if (r->state == GZ_SIGN_ROUND_FREE) { h_fold64(h, 0); continue; }
            uint8_t s[8] = {r->state, r->tier, r->ever_partial, r->me, r->why, r->tier_state[0], r->tier_state[1], (uint8_t)w_set_low(r->acked)};
            if (h_trace) fprintf(h_trace, "R %u %d st=%u tier=%u ep=%u me=%u why=%u ts=%u,%u acked=%llx blamed=%llx seq=%llu\n", (unsigned)g, k,
                                 s[0], s[1], s[2], s[3], s[4], s[5], s[6], (unsigned long long)w_set_low(r->acked), (unsigned long long)w_set_low(r->blamed),
                                 (unsigned long long)r->seq);
            h_fold(h, s, 8); h_fold(h, r->id, 4); h_fold_set(h, &r->blamed); h_fold64(h, r->seq); h_fold_set(h, &r->acked);
            h_fold64(h, r->nonces_len); h_fold64(h, r->tail_len);
            for (int i = 0; i < r->def.n_items; i++) {
                gz_pset_t hn = h_slots_of(r, i, GZ_SIGN_SLOT_NONCE), hp = h_slots_of(r, i, GZ_SIGN_SLOT_PSIG);
                h_fold64(h, (uint64_t)w_set_low(hn) | (uint64_t)w_set_low(hp) << 32);
                h_fold_high(h, &hn); h_fold_high(h, &hp);
                h_fold64(h, (uint64_t)r->have_final[i] | (uint64_t)(r->secnonce_serial[i] != 0) << 8);
            }
        }
    }
}

/* DG-2 (docs/notes/diag-explain.md 6.3, 6.4): with GZ_TEST_EXPLAIN set, every
 * step's list carries a side list and a visit list, and the test-build
 * invariants are checked after each step. The engine must behave identically
 * either way: the golden digests and every assertion are the same. */
static gz_explain_t h_xrecs[8192];
static gz_x_visit_t h_xvis[2048];
static gz_explain_list_t h_xl;
static int h_explain_mode = -1;
static unsigned long h_x_bad, h_x_steps, h_x_release[2], h_x_passed[2], h_x_refused, h_x_resend;

static void h_list_init(gz_action_list_t *l, gz_action_t *slots, size_t n_slots, uint8_t *bytes, size_t n_bytes)
{
    gz_action_list_init(l, slots, n_slots, bytes, n_bytes);
    if (h_explain_mode < 0) h_explain_mode = getenv("GZ_TEST_EXPLAIN") != NULL;
    if (h_explain_mode) {
        gz_explain_list_init(&h_xl, h_xrecs, sizeof h_xrecs / sizeof h_xrecs[0], h_xvis, sizeof h_xvis / sizeof h_xvis[0]);
        l->explain = &h_xl;
    }
}

static void h_xcheck(const gz_action_list_t *list)
{
    static const uint16_t explained[] = GZ_RULES_EXPLAINED_AREAS;
    int rc;
    if (!list->explain) return;
    h_x_steps++;
    rc = gz_x_check(list, 0, explained, GZ_RULES_N_EXPLAINED);
    if (rc) {
        h_x_bad++;
        if (h_x_bad < 5) printf("explain: invariant %d fails after a step of %zu actions\n", rc, list->count);
    }
    for (size_t i = 0; i < list->explain->count; i++) {
        const gz_explain_t *x = &list->explain->recs[i];
        h_x_release[0] += x->rule == GZ_RULE_SIGNING_RELEASE_NONCES && x->verdict == GZ_V_ACTED;
        h_x_release[1] += x->rule == GZ_RULE_SIGNING_RELEASE_PARTIALS && x->verdict == GZ_V_ACTED;
        h_x_passed[0] += x->rule == GZ_RULE_SAFETY_GATE_NONCE && x->verdict == GZ_V_PASSED;
        h_x_passed[1] += x->rule == GZ_RULE_SAFETY_GATE_PARTIAL && x->verdict == GZ_V_PASSED;
        h_x_refused += x->verdict == GZ_V_REFUSED;
        h_x_resend += x->rule == GZ_RULE_SIGNING_RESEND_SAVED;
    }
}

static void h_apply(harness_t *h, uint32_t g, const gz_action_list_t *list)
{
    h_xcheck(list);
    for (size_t k = 0; k < list->count; k++) {
        const gz_action_t *a = &list->slots[k];
        if (h->watch) h->watch(h, g, a);
        if (h_trace) fprintf(h_trace, "A %u kind=%u\n", (unsigned)g, (unsigned)a->kind);
        h_fold64(h, (uint64_t)g << 8 | a->kind);
        if (a->kind == GZ_ACTION_SAVE) {
            h->p[g].batches++;
            for (size_t r = 0; r < a->u.save.n_records; r++) {
                h_party_t *p = &h->p[g];
                if (p->n_recs == p->cap_recs) {
                    p->cap_recs = p->cap_recs ? 2 * p->cap_recs : 64;
                    p->recs = realloc(p->recs, p->cap_recs * sizeof *p->recs);
                    if (!p->recs) abort();
                }
                h_rec_t *rec = &p->recs[p->n_recs++];
                rec->type = a->u.save.records[r].type; rec->len = a->u.save.records[r].bytes.len; rec->batch = h->p[g].batches;
                rec->b = malloc(rec->len ? rec->len : 1);
                if (!rec->b) abort();
                memcpy(rec->b, a->u.save.records[r].bytes.data, rec->len);
                h_fold64(h, rec->type); h_fold(h, rec->b, rec->len);
                if (h_trace) fprintf(h_trace, "S %u type=%08x\n", (unsigned)g, (unsigned)rec->type);
            }
        } else if (a->kind == GZ_ACTION_SEND) {
            /* Kept as the whole envelope, and its addressee as the party whose key the link names. */
            static uint8_t env[GZ_SIGN_MAX_MSG];
            size_t elen = w_send_env(a, env, sizeof env);
            int to = w_send_to(a);
            uint32_t peer = to < 0 ? 0xffffffffu : (uint32_t)to;
            if (!elen) abort();
            h_fold64(h, peer); h_fold(h, env, elen);
            if (h_trace) {
                gz_sign_msg_t tm;
                int ab = h_kind_of(env, elen) == GZ_SIGN_MSG_ABORT && gz_sign_decode(env, elen, &tm);
                fprintf(h_trace, "M %u->%u kind=%u reason=%d\n", (unsigned)g, (unsigned)peer, (unsigned)h_kind_of(env, elen), ab ? (int)tm.reason : -1);
            }
            if (h->n_sent == h->cap_sent) {
                h->cap_sent = h->cap_sent ? 2 * h->cap_sent : 256;
                h->sent = realloc(h->sent, h->cap_sent * sizeof *h->sent);
                if (!h->sent) abort();
            }
            h_sent_t *s = &h->sent[h->n_sent++];
            s->party = g; s->peer = peer; s->len = elen;
            s->kind = h_kind_of(env, s->len);
            s->b = malloc(s->len ? s->len : 1);
            if (!s->b) abort();
            memcpy(s->b, env, s->len);
            if (peer < h->n && !(peer < 32 && (h->drop_to >> peer & 1u))) {
                if (h->nq == h->capq) {
                    h->capq = h->capq ? 2 * h->capq : 256;
                    h->q = realloc(h->q, h->capq * sizeof *h->q);
                    if (!h->q) abort();
                }
                h_msg_t *m = &h->q[h->nq++];
                m->from = g; m->to = peer; m->len = s->len;
                m->b = malloc(m->len ? m->len : 1);
                if (!m->b) abort();
                memcpy(m->b, s->b, m->len);
            }
        } else if (a->kind == GZ_ACTION_SET_TIMER) {
            h_fold64(h, a->u.set_timer.timer_id); h_fold64(h, a->u.set_timer.delay_ms);
            if (h_trace) fprintf(h_trace, "T %u id=%llx delay=%llu\n", (unsigned)g, (unsigned long long)a->u.set_timer.timer_id,
                                 (unsigned long long)a->u.set_timer.delay_ms);
        }
    }
}

/* The outcomes party g gave its lobby since the counts o0 (host) and m0 (member): host with how many
 * it blamed, member with whether it had released partial signatures. A macro, written out where it
 * is used, as the other trace lines are: as a function, gcc's -Werror=nonnull refuses it in a test
 * that never traces (test_signing_wb). */
#define H_TRACE_OUTCOMES(h, g, o0, m0)                                                                       \
    if (h_trace) {                                                                                         \
        for (size_t k_ = (o0); (g) == 0 && k_ < (h)->builder.n_outcomes && k_ < 64; k_++)                     \
            fprintf(h_trace, "O %u kind=%d blamed=%zu\n", (unsigned)(g), (h)->builder.outcomes[k_],           \
                    (h)->builder.outcome_blamed[k_]);                                                       \
        for (size_t k_ = (m0); (g) != 0 && k_ < (h)->builder.m_n_outcomes[g]; k_++)                           \
            fprintf(h_trace, "O %u kind=%d released=%d\n", (unsigned)(g),                                    \
                    k_ < 8 ? (h)->builder.m_outcomes[g][k_] : -1, k_ < 8 ? (h)->builder.m_released[g][k_] : -1);  \
    }

static gz_action_t h_slots[512];
static uint8_t h_bytes[1u << 23];

static gz_status_t h_event(harness_t *h, uint32_t g, const gz_event_t *ev)
{
    gz_action_list_t list;
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    size_t o0 = h->builder.n_outcomes, m0 = h->builder.m_n_outcomes[g];
    gz_status_t st = gz_sign_handle(h->p[g].e, ev, &list);
    w_keys_wiped(h->p[g].e);
    h->events++;
    h_fold64(h, 0xe7e7u); h_fold64(h, (uint64_t)g << 8 | ev->kind); h_fold64(h, (uint64_t)st);
    if (h_trace) fprintf(h_trace, "E %u kind=%u st=%d\n", (unsigned)g, (unsigned)ev->kind, (int)st);
    H_TRACE_OUTCOMES(h, g, o0, m0)
    if (st == GZ_OK) h_apply(h, g, &list); else h->errors++;
    h_snapshot(h);
    return st;
}

static void h_build(harness_t *h, uint32_t g)
{
    h_party_t *p = &h->p[g];
    gz_sign_config_t c;
    gz_ports_t ports = {{h_fill, p}, {h_now, h_now, NULL}};
    memset(&c, 0, sizeof c);
    c.host = g == 0; c.ctx = w_ctx();
    c.build = w_build; c.retry = w_retry; c.build_ctx = &h->builder;
    p->hctx.b = &h->builder; p->hctx.g = g;
    w_hooks(&p->hctx, &c);
    h->builder.max_attempts = h->max_attempts;
    c.tick_ms = 1; c.resend_ticks = h->resend_ticks; c.deadline_ticks = h->deadline_ticks;
    c.status_ticks = h->status_ticks; c.unfinished_ticks = h->unfinished_ticks;
    p->incarnation++;
    p->fill = 0x9e3779b97f4a7c15ull * (g + 1) ^ p->incarnation << 40;
    if (!p->e) p->e = malloc(sizeof *p->e);
    if (!p->e || gz_sign_init(p->e, &c, &ports, p->incarnation) != GZ_OK) abort();
}

static gz_status_t h_start(harness_t *h, uint32_t g)
{
    gz_action_list_t list;
    int more = 1;
    gz_storage_reader_t r = {h_next, h_rewind, &h->p[g], h->p[g].incarnation, 0, {NULL, 0}};
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    size_t o0 = h->builder.n_outcomes, m0 = h->builder.m_n_outcomes[g];
    gz_status_t st = gz_sign_start(h->p[g].e, &r, &list, &more);
    w_keys_wiped(h->p[g].e);
    h_fold64(h, 0x5747u); h_fold64(h, g); h_fold64(h, (uint64_t)st);
    if (h_trace) fprintf(h_trace, "B %u st=%d\n", (unsigned)g, (int)st);
    H_TRACE_OUTCOMES(h, g, o0, m0)
    if (st == GZ_OK) h_apply(h, g, &list); else h->errors++;
    h_snapshot(h);
    return st;
}

static void h_init(harness_t *h, uint32_t members)
{
    memset(h, 0, sizeof *h);
    h->n = members + 1;
    h->resend_ticks = 3; h->deadline_ticks = 12; h->max_attempts = 8; h->status_ticks = 0;
    h->builder.nonces_due_ms = h->deadline_ticks;   /* the nonce step's deadline is the proposal's: 12 ticks of 1 ms */
    gz_sign_tagged_init(&h->tr, "test/transcript");
    for (uint32_t g = 0; g < h->n; g++) { h_build(h, g); h_start(h, g); }
}

/* A crash: memory gone, the journal kept; build again and start. */
static gz_status_t h_restart(harness_t *h, uint32_t g)
{
    gz_sign_wipe(h->p[g].e);
    h_build(h, g);
    return h_start(h, g);
}

static void h_free(harness_t *h)
{
    for (uint32_t g = 0; g < h->n; g++) {
        for (size_t i = 0; i < h->p[g].n_recs; i++) free(h->p[g].recs[i].b);
        free(h->p[g].recs);
        if (h->p[g].e) gz_sign_wipe(h->p[g].e);
        free(h->p[g].e);
    }
    for (size_t i = 0; i < h->nq; i++) free(h->q[i].b);
    for (size_t i = 0; i < h->n_sent; i++) free(h->sent[i].b);
    free(h->q); free(h->sent);
}

static void h_drop_msg(harness_t *h, size_t i)
{
    free(h->q[i].b);
    memmove(h->q + i, h->q + i + 1, (h->nq - i - 1) * sizeof *h->q);
    h->nq--;
}

/* Deliver queued message i (and keep a copy if `keep`). */
static gz_status_t h_deliver(harness_t *h, size_t i, int keep)
{
    h_msg_t m = h->q[i];
    gz_event_t ev;
    gz_status_t st = GZ_OK;
    if (!keep) memmove(h->q + i, h->q + i + 1, (h->nq-- - i - 1) * sizeof *h->q);
    if (w_msg_event(&h->builder, m.from, m.to, m.b, m.len, &ev)) st = h_event(h, m.to, &ev);
    if (!keep) free(m.b);
    return st;
}

/* Inject a message (an envelope) as if `from` had sent it, on its link. */
static gz_status_t h_inject(harness_t *h, uint32_t from, uint32_t to, const uint8_t *b, size_t len)
{
    gz_event_t ev;
    if (!w_msg_event(&h->builder, from, to, b, len, &ev)) return GZ_OK;
    return h_event(h, to, &ev);
}

/* A connection to `peer` is up at party g (contract v2 section 3: the reconnect step). */
static gz_status_t h_connect(harness_t *h, uint32_t g, uint32_t peer)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_PEER_CONNECTED;
    memcpy(ev.u.peer.link.local.key, w_ckey(&h->builder, g), 33);
    memcpy(ev.u.peer.link.remote.key, w_ckey(&h->builder, peer), 33);
    return h_event(h, g, &ev);
}

static void h_tick(harness_t *h, uint32_t g)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_TIMER_FIRED; ev.u.timer.timer_id = 0x5347u;
    h_event(h, g, &ev);
}

/* Deliver in order until nothing is queued (or `max` deliveries). */
static void h_flush(harness_t *h, size_t max)
{
    while (h->nq && max--) h_deliver(h, 0, 0);
}

/* Tick every party `n` times, flushing between ticks. */
static void h_ticks(harness_t *h, int n)
{
    for (int i = 0; i < n; i++) {
        for (uint32_t g = 0; g < h->n; g++) h_tick(h, g);
        h_flush(h, 100000);
    }
}

/* The host alone ticks past its step timeout: a Complete round still waiting for acks fails (a host's
 * Complete round holds its slot until then); what that sends is lost. */
static void h_host_settle(harness_t *h)
{
    for (uint32_t t = 0; t <= h->p[0].e->cfg.deadline_ticks; t++) h_tick(h, 0);
    while (h->nq) h_drop_msg(h, 0);
}

static gz_status_t h_begin(harness_t *h, uint8_t tiers, uint32_t members, uint8_t flags)
{
    uint8_t p[W_PARAMS];
    gz_action_list_t list;
    /* every round the test begins is another attempt, on its own funding outpoint (H11) */
    w_params(p, tiers, ++h->begun, w_mask(members), flags);
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    gz_status_t st = w_begin_params(h->p[0].e, &h->builder, p, W_PARAMS, &list);
    h_fold64(h, 0xb9u); h_fold64(h, (uint64_t)st);
    if (st == GZ_OK) h_apply(h, 0, &list);
    h_snapshot(h);
    return st;
}

static uint64_t h_digest(harness_t *h)
{
    gz_sign_sha256_t copy = h->tr;
    uint8_t d[32];
    uint64_t v = 0;
    gz_sign_sha256_done(&copy, d);
    for (int i = 0; i < 8; i++) v = v << 8 | d[i];
    return v;
}

static const gz_sign_round_t *h_newest(const harness_t *h, uint32_t g) { return gz_sign_latest(h->p[g].e); }

static const gz_sign_round_t *h_find(const harness_t *h, uint32_t g, const uint8_t id[32])
{
    for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++)
        if (h->p[g].e->rounds[k].state != GZ_SIGN_ROUND_FREE && memcmp(h->p[g].e->rounds[k].id, id, 32) == 0) return &h->p[g].e->rounds[k];
    return NULL;
}

/* The oldest round party g holds (by when it took it up). */
static const gz_sign_round_t *h_oldest(const harness_t *h, uint32_t g)
{
    const gz_sign_round_t *best = NULL;
    for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
        const gz_sign_round_t *r = &h->p[g].e->rounds[k];
        if (r->state != GZ_SIGN_ROUND_FREE && (!best || r->seq < best->seq)) best = r;
    }
    return best;
}

/* The n-th message of `kind` party `from` sent (from 0), or NULL. */
static const h_sent_t *h_sent_kind(const harness_t *h, uint32_t from, uint8_t kind, size_t nth)
{
    for (size_t i = 0; i < h->n_sent; i++)
        if (h->sent[i].party == from && h->sent[i].kind == kind && nth-- == 0) return &h->sent[i];
    return NULL;
}
static size_t h_count_kind(const harness_t *h, uint32_t from, uint8_t kind)
{
    size_t n = 0;
    for (size_t i = 0; i < h->n_sent; i++) n += h->sent[i].party == from && h->sent[i].kind == kind;
    return n;
}

#endif

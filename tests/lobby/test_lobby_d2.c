/* B9-1 (docs/notes/d2-open.md 2 item 5 and 3.1; messages.md 6.4 record 64; exit.md 3.4; journal.md 9.1
 * payout_index): the payout index of a seat in a design-2 lobby and record 64 of its `ready`, on whole lobby
 * engines in the simulator's world (world.h), with no faults unless a test makes one.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.
 *
 *   1. A design-2 lobby (T1 with term 40 = 2), three members: each takes exactly one payout index, saved in the
 *      batch of its first ready and before it; every ready it sends carries that script as record 64; the host
 *      fixes it in the seat (field 22) and hands it over; the three scripts are pairwise distinct.
 *   2. An INTERIM lobby (T1): no index is ever taken, no ready carries record 64, the hand-off has none.
 *   3. Switch S-A: a member that does not take term 40 (a release build) is never seated, takes no index.
 *   4. A real duplicate (two members whose allocators give the same script): the host answers the second ready
 *      with reason 130; that member retires the index and readies with a fresh one (field 8 names the retired
 *      index); the lobby starts with three distinct scripts.
 *   5. Three claims in a row: after two retirements the member leaves as for a host fault (fault 3, leave
 *      reason 3), three payout_index records, no fourth index.
 *   6. The host's own rules, one crafted ready at a time: in a design-2 lobby a ready without record 64, or with
 *      one not of its form, is refused with reason 5 and the seat keeps its state; another seat's script gets
 *      reason 130; a fresh one is fixed and saved; a later ready with another script is refused (reason 5).
 *      In an INTERIM lobby a ready with record 64 is refused with reason 5.
 *   7. Restarts: the member and the host killed after the start and restarted keep the same scripts; no second
 *      index is taken; the resent ready is byte for byte the saved one.
 *   8. Damaged payout_index records are refused at restore. */
#include "../check.h"
#include "world.h"

/* ---- what the wire showed -------------------------------------------------- */

static struct {
    int readies, with64;               /* readies member i sent, and how many carried record 64 */
    uint8_t last64[34];                /* the last record 64 member i sent */
    int bad64;                         /* a ready whose record 64 differs from the member's script in force */
    int status_reason[8], n_status;    /* reasons of the host's lobby_status to member i (last 8) */
} wire[W_MAX];

static void on_wire(world_t *w, int from, int to, const uint8_t *b, size_t n)
{
    gz_lobby_msg_t m;
    if (gz_lobby_decode_env(b, n, &m) != GZ_DEC_OK) return;
    if (from && m.kind == GZ_KIND_READY) {
        const gz_lobby_member_t *mm = w->node[from].mem;
        wire[from].readies++;
        if (m.payout_script) {
            wire[from].with64++;
            memcpy(wire[from].last64, m.payout_script, 34);
            if (memcmp(m.payout_script, mm->payout_script, 34) != 0) wire[from].bad64++;
        }
    }
    if (!from && m.kind == GZ_KIND_LOBBY_STATUS && m.has_reason) {
        wire[to].status_reason[wire[to].n_status % 8] = m.reason;
        wire[to].n_status++;
    }
}

static int got_reason(int i, int reason)
{
    int k, n = wire[i].n_status < 8 ? wire[i].n_status : 8;
    for (k = 0; k < n; k++)
        if (wire[i].status_reason[k] == reason) return 1;
    return 0;
}

/* ---- the world ------------------------------------------------------------- */

/* T1 with term 40 (tree_design) set to `design` (0: absent). */
static void set_terms(world_t *w, uint8_t design)
{
    gz_terms_outer_t o;
    CHECK(gz_terms_parse_outer(w->outer, w->outer_len, &o) == GZ_TERMS_OK);
    o.tree_design = design;
    o.claim_delay = design == 2 ? 144 : 0;   /* term 44 */
    w->outer_len = gz_terms_encode_outer(&o, w->outer, sizeof w->outer);
    CHECK(w->outer_len > 0);
    {   /* the current record names the new outer digest */
        gz_terms_current_t c;
        uint8_t od[32];
        gz_terms_outer_digest(w->outer, w->outer_len, od);
        CHECK(gz_terms_decode_current(w->current, w->current_len, NULL, &c) == GZ_TERMS_OK);
        memcpy(c.outer_digest, od, 32);
        w->current_len = gz_terms_encode_current(&c, w->current, sizeof w->current);
        CHECK(w->current_len > 0);
    }
}

static void world(world_t *w, int n, uint8_t design, int accept)
{
    gz_lobby_conditions_t cond = lt_cond_fits();
    memset(wire, 0, sizeof wire);
    w_init(w, n, 4242, &cond);
    set_terms(w, design);
    w->accept_d2 = accept;
    w->on_wire = on_wire;
}

/* Run until the host hands a round over, at most `steps` steps of 50 ms. */
/* Until the host and every member have their hand-off (a member's comes with the host's start). */
static int all_handed(const world_t *w)
{
    for (int i = 0; i <= w->n; i++)
        if (w->node[i].n_handoffs == 0) return 0;
    return 1;
}
static void run_to_start(world_t *w, int steps)
{
    for (int i = 0; i < steps && !all_handed(w); i++) w_step(w, 0);
}

/* The k-th record of `type` in node d's journal (0-based), or NULL; its position in *at. */
static const w_rec_t *rec_of(const w_node_t *d, uint32_t type, int k, size_t *at)
{
    for (size_t j = 0; j < d->n_recs; j++)
        if (d->recs[j].type == type && k-- == 0) {
            if (at) *at = j;
            return &d->recs[j];
        }
    return NULL;
}

static uint32_t u32_field(const w_rec_t *r, unsigned type, int *have)
{
    const uint8_t *v;
    size_t n;
    *have = lt_rec_field(r->b, r->n, type, &v, &n) && n == 4;
    return *have ? (uint32_t)v[0] << 24 | (uint32_t)v[1] << 16 | (uint32_t)v[2] << 8 | v[3] : 0;
}

static const uint8_t *script_field(const w_rec_t *r)
{
    const uint8_t *v;
    size_t n;
    return lt_rec_field(r->b, r->n, 6, &v, &n) && n == 34 ? v : NULL;
}

/* The host's seat of member i. */
static const gz_lobby_seat_t *seat_of_member(world_t *w, int i)
{
    const gz_lobby_host_t *h = w->node[0].host;
    for (uint16_t k = 0; k < h->n_seats; k++)
        if (memcmp(h->seats[k].ckey, w->node[i].keys.key[2].pub, 33) == 0) return &h->seats[k];
    return NULL;
}

static int zero34(const uint8_t *p)
{
    uint8_t acc = 0;
    for (int i = 0; i < 34; i++) acc |= p[i];
    return acc == 0;
}

/* The newest seat record of member i on the host, its field 22 in *ps (NULL: none). */
static int host_seat_script(world_t *w, int i, const uint8_t **ps)
{
    const w_node_t *h = &w->node[0];
    int found = 0;
    *ps = NULL;
    for (size_t j = 0; j < h->n_recs; j++) {
        const uint8_t *v;
        size_t n;
        if (h->recs[j].type != GZ_REC_SEAT || !lt_rec_field(h->recs[j].b, h->recs[j].n, 4, &v, &n) || n != 33 ||
            memcmp(v, w->node[i].keys.key[2].pub, 33) != 0)
            continue;
        found = 1;
        *ps = lt_rec_field(h->recs[j].b, h->recs[j].n, 22, &v, &n) && n == 34 ? v : NULL;
    }
    return found;
}

/* ---- 1. design 2, three members --------------------------------------------- */

static void test_design2_ready(void)
{
    static world_t w;
    world(&w, 3, 2, 1);
    w.node[1].pay_next = 7;                           /* allocators at different marks: the index is the port's */
    w_start(&w);
    run_to_start(&w, 16000);
    CHECK(w.failures == 0 && w.oversize == 0);
    CHECK(w.node[0].n_handoffs == 1);
    const w_handoff_t *hh = &w.node[0].handoffs[0];
    CHECK(hh->n_participants == 4);
    CHECK(zero34(hh->payout[0]));                      /* the host has no payout script */
    for (int i = 1; i <= 3; i++) {
        const w_node_t *d = &w.node[i];
        size_t at_p = 0, at_r = 0;
        const w_rec_t *p = rec_of(d, GZ_REC_PAYOUT_INDEX, 0, &at_p), *r = rec_of(d, GZ_REC_READY_SENT, 0, &at_r);
        int have = 0;
        uint8_t want[34];
        CHECK(d->pay_calls == 1);                      /* one index, however many readies */
        CHECK(p != NULL && rec_of(d, GZ_REC_PAYOUT_INDEX, 1, NULL) == NULL);
        if (!p || !r) continue;
        /* saved in the batch of the first ready, before the ready record */
        CHECK(p->batch == r->batch && at_p < at_r);
        CHECK(u32_field(p, 4, &have) == (i == 1 ? 7u : 0u) && have);
        u32_field(p, 8, &have);
        CHECK(!have);                                  /* the first index replaces none */
        w_payout_script(i, i == 1 ? 7u : 0u, want);
        CHECK(script_field(p) && memcmp(script_field(p), want, 34) == 0);
        CHECK(memcmp(d->mem->payout_script, want, 34) == 0 && d->mem->payout_records == 1);
        /* every ready on the wire carried it */
        CHECK(wire[i].readies >= 1 && wire[i].with64 == wire[i].readies && wire[i].bad64 == 0);
        CHECK(memcmp(wire[i].last64, want, 34) == 0);
        /* the host fixed it in the seat, saved it (field 22), and hands it over */
        const gz_lobby_seat_t *s = seat_of_member(&w, i);
        const uint8_t *ps;
        CHECK(s && memcmp(s->pscript, want, 34) == 0);
        CHECK(host_seat_script(&w, i, &ps) && ps && memcmp(ps, want, 34) == 0);
        int k, in = 0;
        for (k = 1; k < hh->n_participants; k++)
            if (memcmp(hh->participants[k], d->keys.key[2].pub, 33) == 0) in = memcmp(hh->payout[k], want, 34) == 0;
        CHECK(in);
        CHECK(d->n_handoffs == 1 && d->handoffs[0].has_own_payout && memcmp(d->handoffs[0].own_payout, want, 34) == 0);
    }
    /* pairwise distinct */
    CHECK(memcmp(w.node[1].mem->payout_script, w.node[2].mem->payout_script, 34) != 0);
    CHECK(memcmp(w.node[1].mem->payout_script, w.node[3].mem->payout_script, 34) != 0);
    CHECK(memcmp(w.node[2].mem->payout_script, w.node[3].mem->payout_script, 34) != 0);
    w_free(&w);
}

/* ---- 2. INTERIM ------------------------------------------------------------ */

static void test_interim_none(void)
{
    static world_t w;
    world(&w, 3, 0, 1);
    w_start(&w);
    run_to_start(&w, 16000);
    CHECK(w.failures == 0);
    CHECK(w.node[0].n_handoffs == 1);
    for (int i = 1; i <= 3; i++) {
        CHECK(w.node[i].pay_calls == 0);
        CHECK(rec_of(&w.node[i], GZ_REC_PAYOUT_INDEX, 0, NULL) == NULL);
        CHECK(wire[i].readies >= 1 && wire[i].with64 == 0);
        CHECK(zero34(w.node[0].handoffs[0].payout[i]));
        CHECK(w.node[i].n_handoffs == 1 && !w.node[i].handoffs[0].has_own_payout);
        const uint8_t *ps;
        CHECK(host_seat_script(&w, i, &ps) && ps == NULL);
    }
    w_free(&w);
}

/* ---- 3. switch S-A ----------------------------------------------------------- */

static void test_switch_s_a(void)
{
    static world_t w;
    world(&w, 3, 2, 0);
    w_start(&w);
    run_to_start(&w, 16000);
    CHECK(w.node[0].n_handoffs == 0);
    CHECK(w.node[0].host->n_seats == 0);
    for (int i = 1; i <= 3; i++) {
        CHECK(w.node[i].pay_calls == 0);
        CHECK(rec_of(&w.node[i], GZ_REC_JOINED, 0, NULL) == NULL);
        CHECK(rec_of(&w.node[i], GZ_REC_PAYOUT_INDEX, 0, NULL) == NULL);
        CHECK(wire[i].readies == 0);
        CHECK(w.node[i].mem->ended && w.node[i].mem->end_how == GZ_LOBBY_END_BAD_TERMS);
    }
    w_free(&w);
}

/* ---- 4. a real duplicate ------------------------------------------------------ */

static void test_duplicate_130(void)
{
    static world_t w;
    world(&w, 3, 2, 1);
    w.node[2].pay_group = 1;                          /* member 2's allocator gives member 1's scripts */
    w_start(&w);
    run_to_start(&w, 16000);
    CHECK(w.failures == 0 && w.oversize == 0);
    CHECK(w.node[0].n_handoffs == 1 && w.node[0].handoffs[0].n_participants == 4);
    int two = 0, one = 0, who = 0;
    for (int i = 1; i <= 2; i++) {
        int n = rec_of(&w.node[i], GZ_REC_PAYOUT_INDEX, 1, NULL) ? 2 : rec_of(&w.node[i], GZ_REC_PAYOUT_INDEX, 0, NULL) ? 1 : 0;
        if (n == 2) { two++; who = i; }
        if (n == 1) one++;
    }
    CHECK(two == 1 && one == 1);                       /* exactly the second to ready retired one */
    if (who) {
        const w_node_t *d = &w.node[who];
        const w_rec_t *p1 = rec_of(d, GZ_REC_PAYOUT_INDEX, 1, NULL);
        int have = 0;
        uint8_t want[34];
        CHECK(got_reason(who, 130));
        CHECK(!got_reason(3 - who, 130));
        CHECK(d->pay_calls == 2);
        CHECK(u32_field(p1, 4, &have) == 1 && have);   /* the fresh index */
        CHECK(u32_field(p1, 8, &have) == 0 && have);   /* field 8: the retired one */
        w_payout_script(1, 1, want);
        CHECK(memcmp(d->mem->payout_script, want, 34) == 0);
        const gz_lobby_seat_t *s = seat_of_member(&w, who);
        CHECK(s && memcmp(s->pscript, want, 34) == 0);
        /* the retired script was never sent again after the claim */
        CHECK(memcmp(wire[who].last64, want, 34) == 0);
    }
    const w_handoff_t *hh = &w.node[0].handoffs[0];
    for (int a = 1; a < 4; a++)
        for (int b = a + 1; b < 4; b++) CHECK(memcmp(hh->payout[a], hh->payout[b], 34) != 0);
    w_free(&w);
}

/* ---- 5. three claims ------------------------------------------------------------ */

static void test_three_claims(void)
{
    static world_t w;
    world(&w, 3, 2, 1);
    w.node[3].pay_group = -1;                         /* member 3 is always given member 1's first script */
    w.node[3].dead = 1;                               /* member 3 comes once member 1's script is fixed */
    for (int i = 0; i <= 2; i++) w_boot(&w.node[i]);
    w_run(&w, 400, 0);
    CHECK(seat_of_member(&w, 1) && !zero34(seat_of_member(&w, 1)->pscript));
    CHECK(w.node[3].pay_calls == 0);
    w.node[3].dead = 0;
    w_boot(&w.node[3]);
    for (int i = 0; i < 4000 && !w.node[3].mem->ended; i++) w_step(&w, 0);
    w_run(&w, 10, 0);                                 /* the notice follows the confirmed save */
    const w_node_t *d = &w.node[3];
    int have = 0;
    CHECK(d->mem->ended && d->mem->left);
    CHECK(d->pay_calls == 3);
    CHECK(rec_of(d, GZ_REC_PAYOUT_INDEX, 2, NULL) != NULL && rec_of(d, GZ_REC_PAYOUT_INDEX, 3, NULL) == NULL);
    const w_rec_t *f = rec_of(d, GZ_REC_HOST_FAULT, 0, NULL);
    CHECK(f != NULL);
    if (f) {
        const uint8_t *v;
        size_t n;
        CHECK(lt_rec_field(f->b, f->n, 4, &v, &n) && n == 1 && v[0] == GZ_FAULT_PAYOUT_CLAIM);
    }
    CHECK(w_has_note(d, GZ_NOTE_HOST_FAULT, GZ_FAULT_PAYOUT_CLAIM, -1));
    CHECK(d->mem->leave_reason == 3);
    CHECK(u32_field(rec_of(d, GZ_REC_PAYOUT_INDEX, 2, NULL), 8, &have) == 1 && have);
    /* the host never fixed a script for it */
    const gz_lobby_seat_t *s = seat_of_member(&w, 3);
    CHECK(s && zero34(s->pscript));
    w_free(&w);
}

/* ---- 6. the host's rules, crafted readies ----------------------------------------- */

/* A ready of member i at the host's current values, with record 64 `ps` (NULL: none). */
static size_t crafted_ready(world_t *w, int i, const uint8_t *ps, uint8_t *buf, size_t cap)
{
    w_node_t *d = &w->node[i];
    const gz_lobby_host_t *h = w->node[0].host;
    gz_lobby_crypto_t cr = lt_crypto(&d->keys);
    gz_lobby_enc_t e;
    uint8_t b[32], sc[64];
    gz_lobby_binding(h->scope, d->keys.key[3].pub, d->keys.key[2].pub, b);
    lt_sign(&d->keys, 2, b, sc);
    gz_lobby_enc_start(&e, buf, cap, GZ_KIND_READY, h->scope);
    gz_lobby_enc_record(&e, 2, h->scope, 32);
    gz_lobby_enc_u32(&e, 4, h->values.version);
    gz_lobby_enc_record(&e, 6, h->current_digest, 32);
    gz_lobby_enc_record(&e, 12, d->keys.key[3].pub, 33);
    gz_lobby_enc_record(&e, 14, sc, 64);
    if (ps) gz_lobby_enc_record(&e, 64, ps, 34);
    return gz_lobby_enc_sign(&e, &cr, GZ_LOBBY_KEY_CONTRIBUTION);
}

/* Give the host member i's crafted ready; the reason of the status it answers with (-1: none). */
static int host_takes(world_t *w, int i, const uint8_t *ps)
{
    uint8_t env[GZ_LOBBY_MAX_SAVED_MSG];
    gz_lobby_input_t in;
    gz_link_t l = w_host_link(w, i);
    size_t n = crafted_ready(w, i, ps, env, sizeof env);
    int before = wire[i].n_status;
    CHECK(n > 0);
    CHECK(lt_in_env(&in, &l, env, n));
    w_input(&w->node[0], &in);
    w_step(w, 0);
    return wire[i].n_status > before ? wire[i].status_reason[(wire[i].n_status - 1) % 8] : -1;
}

/* A design-2 world where member 3 joins and never readies by itself (its payout port gives nothing). */
static int joined_only(world_t *w, const gz_lobby_seat_t **s3, const gz_lobby_seat_t **s1)
{
    world(w, 3, 2, 1);
    w->node[3].pay_off = 1;
    w_start(w);
    w_run(w, 400, 0);
    *s3 = seat_of_member(w, 3);
    *s1 = seat_of_member(w, 1);
    CHECK(*s3 && (*s3)->state == GZ_SEAT_JOINED && zero34((*s3)->pscript));
    CHECK(w_has_note(&w->node[3], GZ_NOTE_NO_KEY, GZ_LOBBY_KEY_PAYOUT, -1));   /* no index: no ready */
    CHECK(rec_of(&w->node[3], GZ_REC_READY_SENT, 0, NULL) == NULL);
    CHECK(*s1 && !zero34((*s1)->pscript));
    return *s3 && *s1;
}

static void test_host_rules(void)
{
    static world_t w;
    uint8_t bad[34], other[34], fresh[34], later[34];
    const gz_lobby_seat_t *s3, *s1;
    /* Two refusals as invalid on one seat (a third closes the connection, GZ_LOBBY_BAD_JOINS). */
    if (joined_only(&w, &s3, &s1)) {
        size_t seats_before = (size_t)w_count_recs(&w.node[0], GZ_REC_SEAT);
        /* no record 64 in a design-2 lobby: reason 5, the seat keeps its state, nothing saved */
        CHECK(host_takes(&w, 3, NULL) == 5);
        CHECK(s3->state == GZ_SEAT_JOINED && zero34(s3->pscript));
        /* record 64 not of its form */
        memset(bad, 0x22, 34);
        CHECK(host_takes(&w, 3, bad) == 5);
        CHECK(s3->state == GZ_SEAT_JOINED && zero34(s3->pscript));
        CHECK((size_t)w_count_recs(&w.node[0], GZ_REC_SEAT) == seats_before);
    }
    w_free(&w);
    if (!joined_only(&w, &s3, &s1)) { w_free(&w); return; }
    size_t seats_before = (size_t)w_count_recs(&w.node[0], GZ_REC_SEAT);
    /* another seat's script: reason 130, nothing fixed */
    memcpy(other, s1->pscript, 34);
    CHECK(host_takes(&w, 3, other) == 130);
    CHECK(s3->state == GZ_SEAT_JOINED && zero34(s3->pscript));
    CHECK((size_t)w_count_recs(&w.node[0], GZ_REC_SEAT) == seats_before);
    /* a fresh script: taken, fixed and saved (field 22) */
    w_payout_script(9, 0, fresh);
    host_takes(&w, 3, fresh);
    CHECK(s3->state == GZ_SEAT_READY && memcmp(s3->pscript, fresh, 34) == 0);
    {
        const uint8_t *ps;
        CHECK(host_seat_script(&w, 3, &ps) && ps && memcmp(ps, fresh, 34) == 0);
    }
    /* another script later: refused, the fixed one kept */
    w_payout_script(9, 1, later);
    CHECK(host_takes(&w, 3, later) == 5);
    CHECK(memcmp(s3->pscript, fresh, 34) == 0);
    w_free(&w);

    /* INTERIM: a ready with record 64 is refused, reason 5; the seat stays Ready, with no script */
    world(&w, 3, 0, 1);
    w_start(&w);
    w_run(&w, 400, 0);
    s3 = seat_of_member(&w, 3);
    CHECK(s3 && s3->state == GZ_SEAT_READY);
    if (s3) {
        size_t seats_before2 = (size_t)w_count_recs(&w.node[0], GZ_REC_SEAT);
        CHECK(host_takes(&w, 3, fresh) == 5);
        CHECK(s3->state == GZ_SEAT_READY && zero34(s3->pscript));
        CHECK((size_t)w_count_recs(&w.node[0], GZ_REC_SEAT) == seats_before2);
    }
    w_free(&w);
}

/* ---- 7. restarts --------------------------------------------------------------- */

static void test_restarts(void)
{
    static world_t w;
    uint8_t s1[34], h1[34];
    world(&w, 3, 2, 1);
    w_start(&w);
    run_to_start(&w, 16000);
    CHECK(w.node[0].n_handoffs == 1);
    memcpy(s1, w.node[1].mem->payout_script, 34);
    memcpy(h1, seat_of_member(&w, 1)->pscript, 34);
    CHECK(memcmp(s1, h1, 34) == 0);
    int readies = wire[1].readies;
    const w_rec_t *r0 = NULL;
    for (int k = 0; rec_of(&w.node[1], GZ_REC_READY_SENT, k, NULL); k++) r0 = rec_of(&w.node[1], GZ_REC_READY_SENT, k, NULL);
    uint8_t saved[GZ_LOBBY_MAX_SAVED_MSG];
    size_t saved_n = 0;
    {
        const uint8_t *v;
        size_t n;
        if (r0 && lt_rec_field(r0->b, r0->n, 4, &v, &n) && n <= sizeof saved) { memcpy(saved, v, n); saved_n = n; }
    }
    w_crash(&w, 1);
    w_crash(&w, 0);
    w_boot(&w.node[0]);
    w_boot(&w.node[1]);
    w_run(&w, 400, 0);
    CHECK(w.failures == 0);
    CHECK(w.node[1].pay_calls == 1);                   /* no second index */
    CHECK(rec_of(&w.node[1], GZ_REC_PAYOUT_INDEX, 1, NULL) == NULL);
    CHECK(memcmp(w.node[1].mem->payout_script, s1, 34) == 0 && w.node[1].mem->payout_records == 1);
    CHECK(memcmp(seat_of_member(&w, 1)->pscript, h1, 34) == 0);
    CHECK(saved_n > 0 && w.node[1].mem->ready_len == saved_n && memcmp(w.node[1].mem->ready_msg, saved, saved_n) == 0);
    CHECK(wire[1].bad64 == 0);
    (void)readies;
    w_free(&w);
}

/* ---- 8. damaged records ---------------------------------------------------------- */

static size_t pi_rec(uint8_t *out, size_t cap, const uint8_t scope[32], uint32_t index, const uint8_t *ps, int with8,
                     uint32_t replaces)
{
    gz_lr_t wr;
    gz_lr_start(&wr, out, cap, scope);
    gz_lr_int(&wr, 4, index, 4);
    gz_lr_put(&wr, 6, ps, 34);
    if (with8) gz_lr_int(&wr, 8, replaces, 4);
    return wr.bad ? 0 : gz_lr_done(&wr);
}

static void test_damaged_records(void)
{
    static world_t w;
    uint8_t ps[34], bad[34], b[GZ_LOBBY_REC_MAX_PAYOUT_INDEX];
    gz_record_t r;
    world(&w, 1, 2, 1);
    w_payout_script(1, 0, ps);
    memset(bad, 0x22, 34);
    gz_lobby_member_t *m = calloc(1, sizeof *m);
    gz_ports_t p = w_ports(&w.node[1]);
    gz_lobby_crypto_t cr = lt_crypto(&w.node[1].keys);
    uint8_t scope[32];
    gz_terms_outer_digest(w.outer, w.outer_len, scope);
#define FRESH() lt_member_init(m, &p, &cr, NULL, NULL, &w.node[1].cond, scope, w.node[0].keys.key[1].pub, \
                               w.node[1].keys.key[2].pub, w.node[1].keys.key[3].pub, 1)
    r.type = GZ_REC_PAYOUT_INDEX;
    r.bytes.data = b;
    /* the first record with field 8 */
    CHECK(FRESH() == GZ_OK);
    r.bytes.len = pi_rec(b, sizeof b, scope, 4, ps, 1, 3);
    CHECK(gz_lobby_member_restore(m, &r) == GZ_ERR_CORRUPT);
    /* an index of 2^31 or more: hardened, never one the allocator gives (revb9b L-2) */
    CHECK(FRESH() == GZ_OK);
    r.bytes.len = pi_rec(b, sizeof b, scope, GZ_LOBBY_PAYOUT_INDEX_END, ps, 0, 0);
    CHECK(gz_lobby_member_restore(m, &r) == GZ_ERR_CORRUPT);
    CHECK(FRESH() == GZ_OK);
    r.bytes.len = pi_rec(b, sizeof b, scope, GZ_LOBBY_PAYOUT_INDEX_END - 1, ps, 0, 0);
    CHECK(gz_lobby_member_restore(m, &r) == GZ_OK && m->payout_index == GZ_LOBBY_PAYOUT_INDEX_END - 1);
    /* a script not of record 64's form */
    CHECK(FRESH() == GZ_OK);
    r.bytes.len = pi_rec(b, sizeof b, scope, 4, bad, 0, 0);
    CHECK(gz_lobby_member_restore(m, &r) == GZ_ERR_CORRUPT);
    /* a good first, then a second without field 8, or naming another index */
    CHECK(FRESH() == GZ_OK);
    r.bytes.len = pi_rec(b, sizeof b, scope, 4, ps, 0, 0);
    CHECK(gz_lobby_member_restore(m, &r) == GZ_OK && m->payout_index == 4 && m->payout_records == 1);
    r.bytes.len = pi_rec(b, sizeof b, scope, 5, ps, 0, 0);
    CHECK(gz_lobby_member_restore(m, &r) == GZ_ERR_CORRUPT);
    r.bytes.len = pi_rec(b, sizeof b, scope, 5, ps, 1, 3);
    CHECK(gz_lobby_member_restore(m, &r) == GZ_ERR_CORRUPT);
    r.bytes.len = pi_rec(b, sizeof b, scope, 5, ps, 1, 4);
    CHECK(gz_lobby_member_restore(m, &r) == GZ_OK && m->payout_index == 5 && m->payout_records == 2);
    r.bytes.len = pi_rec(b, sizeof b, scope, 6, ps, 1, 5);
    CHECK(gz_lobby_member_restore(m, &r) == GZ_OK && m->payout_records == 3);
    r.bytes.len = pi_rec(b, sizeof b, scope, 7, ps, 1, 6);
    CHECK(gz_lobby_member_restore(m, &r) == GZ_ERR_CORRUPT);   /* a fourth: never written */
    /* the table's row (lobby.h GZ_LOBBY_REC_MAX_PAYOUT_INDEX): the largest record the member writes (with field
     * 8) is within it; padded by an odd field to exactly the row it is taken, one byte more it is refused */
    CHECK(gz_lobby_rec_max(GZ_REC_PAYOUT_INDEX) == GZ_LOBBY_REC_MAX_PAYOUT_INDEX && GZ_LOBBY_REC_MAX_PAYOUT_INDEX == 90);
    for (int extra = 0; extra <= 1; extra++) {
        uint8_t big[GZ_LOBBY_REC_MAX_PAYOUT_INDEX + 8];
        size_t n;
        CHECK(FRESH() == GZ_OK);
        r.bytes.len = pi_rec(b, sizeof b, scope, 4, ps, 0, 0);
        CHECK(gz_lobby_member_restore(m, &r) == GZ_OK);
        n = pi_rec(big, sizeof big, scope, 5, ps, 1, 4);
        CHECK(n == 34 + 6 + 36 + 6);
        big[n] = 9;                                           /* an odd field the reader skips */
        big[n + 1] = (uint8_t)(GZ_LOBBY_REC_MAX_PAYOUT_INDEX + extra - n - 2);
        memset(big + n + 2, 0, big[n + 1]);
        r.bytes.data = big;
        r.bytes.len = GZ_LOBBY_REC_MAX_PAYOUT_INDEX + extra;
        CHECK(gz_lobby_member_restore(m, &r) == (extra ? GZ_ERR_CORRUPT : GZ_OK));
        r.bytes.data = b;
    }
#undef FRESH
    free(m);
    w_free(&w);
}

/* ---- 9. no index now, one later --------------------------------------------------- */

/* The allocator gives no index (the wallet locked, or its receive chain not read yet): the member sends no ready
 * and saves nothing, and asks again on the retry timer; once the allocator gives one, it readies with it. */
static void test_payout_retry(void)
{
    static world_t w;
    uint8_t want[34];
    world(&w, 3, 2, 1);
    w.node[1].pay_off = 1;
    w_start(&w);
    w_run(&w, 300, 0);
    CHECK(w.failures == 0);
    CHECK(w.node[1].mem->joined && !w.node[1].mem->ready && w.node[1].pay_calls == 0);
    CHECK(rec_of(&w.node[1], GZ_REC_PAYOUT_INDEX, 0, NULL) == NULL && wire[1].readies == 0);
    CHECK(w.node[2].mem->ready && w.node[3].mem->ready);
    w.node[1].pay_off = 0;
    w_run(&w, 2 * GZ_LOBBY_PAYOUT_AGAIN_MS / 50 + 20, 0);
    w_payout_script(1, 0, want);
    CHECK(w.node[1].pay_calls == 1 && w.node[1].mem->payout_records == 1 &&
          memcmp(w.node[1].mem->payout_script, want, 34) == 0);
    CHECK(wire[1].readies >= 1 && memcmp(wire[1].last64, want, 34) == 0);
    CHECK(rec_of(&w.node[1], GZ_REC_PAYOUT_INDEX, 0, NULL) != NULL);
    w_free(&w);
}

/* ---- 10. a refused signature keeps the index; an index past BIP 32's range is refused ---------------------- */

/* revb9b L-1: the index is taken, then the signer refuses the ready (locked): no ready, nothing saved, and every
 * later attempt uses the same index, so the allocator is asked once; when the signer signs (here at the next
 * connection), the ready carries it and the record names it (RULE-LOBBY:PAYOUT_PENDING_KEPT). */
static void test_payout_pending(void)
{
    static world_t w;
    uint8_t want[34];
    int have = 0;
    world(&w, 3, 2, 1);
    w.node[1].pay_off = 1;
    w.node[1].pay_next = 9;
    w_start(&w);
    w_run(&w, 300, 0);
    CHECK(w.node[1].mem->joined && !w.node[1].mem->ready && w.node[1].pay_calls == 0);
    w.node[1].keys.fail_sign = 1;
    w.node[1].pay_off = 0;
    w_run(&w, 8 * GZ_LOBBY_PAYOUT_AGAIN_MS / 50, 0);
    CHECK(w.node[1].pay_calls == 1 && w.node[1].mem->payout_pending && w.node[1].mem->pend_index == 9);
    CHECK(rec_of(&w.node[1], GZ_REC_PAYOUT_INDEX, 0, NULL) == NULL && wire[1].readies == 0);
    w.node[1].keys.fail_sign = 0;
    w.cut_req[1] = 1;                                  /* the signer unlocked; the member connects again */
    w_run(&w, 8 * GZ_LOBBY_PAYOUT_AGAIN_MS / 50, 0);
    CHECK(w.failures == 0);
    w_payout_script(1, 9, want);
    CHECK(w.node[1].pay_calls == 1 && w.node[1].pay_next == 10 && !w.node[1].mem->payout_pending);
    CHECK(w.node[1].mem->payout_index == 9 && memcmp(w.node[1].mem->payout_script, want, 34) == 0);
    CHECK(u32_field(rec_of(&w.node[1], GZ_REC_PAYOUT_INDEX, 0, NULL), 4, &have) == 9 && have);
    CHECK(rec_of(&w.node[1], GZ_REC_PAYOUT_INDEX, 1, NULL) == NULL);
    CHECK(wire[1].readies >= 1 && memcmp(wire[1].last64, want, 34) == 0);
    w_free(&w);
}

/* B9b (journal.md 8.3; d2-open.md 3.1 M-a): with a guard port, the payout_index record's batch carries the guard
 * it makes for that index, right after the record and before ready_sent. A port that makes none: no ready and
 * nothing saved, the index kept pending (the allocator asked once), and asked again on the retry timer; once it
 * makes one, the ready leaves with that index (RULE-LOBBY:PAYOUT_GUARD). Members without the port save none. */
static void test_payout_guard(void)
{
    static world_t w;
    uint8_t want[34];
    size_t at_p = 0, at_g = 0, at_r = 0;
    int have = 0;
    world(&w, 3, 2, 1);
    w.node[1].pay_next = 4;
    w.node[1].guard_on = 1;
    w.node[1].guard_fail = 1;
    w_start(&w);
    w_run(&w, 8 * GZ_LOBBY_PAYOUT_AGAIN_MS / 50, 0);
    CHECK(w.node[1].mem->joined && !w.node[1].mem->ready && w.node[1].pay_calls == 1);
    CHECK(w.node[1].guard_asks >= 2 && w.node[1].mem->payout_pending && w.node[1].mem->pend_index == 4);
    CHECK(rec_of(&w.node[1], GZ_REC_PAYOUT_INDEX, 0, NULL) == NULL && rec_of(&w.node[1], W_GUARD_TYPE, 0, NULL) == NULL);
    CHECK(rec_of(&w.node[1], GZ_REC_READY_SENT, 0, NULL) == NULL && wire[1].readies == 0);
    w.node[1].guard_fail = 0;
    w_run(&w, 8 * GZ_LOBBY_PAYOUT_AGAIN_MS / 50, 0);
    CHECK(w.failures == 0);
    w_payout_script(1, 4, want);
    CHECK(w.node[1].pay_calls == 1 && w.node[1].mem->ready && w.node[1].guard_last == 4);
    const w_rec_t *p = rec_of(&w.node[1], GZ_REC_PAYOUT_INDEX, 0, &at_p);
    const w_rec_t *g = rec_of(&w.node[1], W_GUARD_TYPE, 0, &at_g);
    const w_rec_t *r = rec_of(&w.node[1], GZ_REC_READY_SENT, 0, &at_r);
    CHECK(p && g && r && u32_field(p, 4, &have) == 4 && have);
    CHECK(g && g->n == 8 && g->b[4] == 0 && g->b[5] == 0 && g->b[6] == 0 && g->b[7] == 4);
    CHECK(p && g && r && g->batch == p->batch && r->batch == p->batch && at_p < at_g && at_g < at_r);
    CHECK(rec_of(&w.node[1], W_GUARD_TYPE, 1, NULL) == NULL);
    CHECK(wire[1].readies >= 1 && memcmp(wire[1].last64, want, 34) == 0);
    for (int i = 2; i <= 3; i++) CHECK(w.node[i].guard_asks == 0 && rec_of(&w.node[i], W_GUARD_TYPE, 0, NULL) == NULL);
    w_free(&w);
}

/* revb9b L-2: the allocator gives 2^31 or more (a hardened index, never a receive address of the account): no
 * ready and nothing saved; asked again after 5 s, 10 s, 20 s, ... at most 60 s (revb9a N-3); once it gives an
 * index in range the seat readies with it (RULE-LOBBY:PAYOUT_INDEX_RANGE). */
static void test_payout_range(void)
{
    static world_t w;
    uint8_t want[34];
    int have = 0;
    world(&w, 3, 2, 1);
    w.node[1].pay_next = GZ_LOBBY_PAYOUT_INDEX_END;
    w_start(&w);
    w_run(&w, 60000 / 50, 0);
    CHECK(w.node[1].mem->joined && !w.node[1].mem->ready);
    /* asked at about 0, 5, 15 and 35 s into the minute (backed off), not every 5 s */
    CHECK(w.node[1].pay_calls >= 3 && w.node[1].pay_calls <= 5);
    CHECK(w.node[1].mem->payout_again_ms >= 20000);
    CHECK(rec_of(&w.node[1], GZ_REC_PAYOUT_INDEX, 0, NULL) == NULL && wire[1].readies == 0 &&
          w.node[1].mem->payout_records == 0);
    w_run(&w, 200000 / 50, 0);
    CHECK(w.node[1].mem->payout_again_ms == GZ_LOBBY_PAYOUT_AGAIN_MAX_MS);   /* the cap */
    w.node[1].pay_next = 7;
    w_run(&w, (GZ_LOBBY_PAYOUT_AGAIN_MAX_MS + 5000) / 50, 0);
    CHECK(w.failures == 0);
    w_payout_script(1, 7, want);
    CHECK(w.node[1].mem->payout_records == 1 && w.node[1].mem->payout_index == 7 &&
          memcmp(w.node[1].mem->payout_script, want, 34) == 0 && w.node[1].mem->payout_again_ms == 0);
    CHECK(u32_field(rec_of(&w.node[1], GZ_REC_PAYOUT_INDEX, 0, NULL), 4, &have) == 7 && have);
    CHECK(wire[1].readies >= 1 && memcmp(wire[1].last64, want, 34) == 0);
    w_free(&w);
}

/* revb9b N-2: member 1's journal up to its JOINED record restored into a fresh member, then a payout_index
 * record: taken in a design-2 lobby, refused as corrupt in an INTERIM one (no index is ever saved there). */
static gz_status_t restore_then_payout(uint8_t design)
{
    static world_t w;
    uint8_t ps[34], b[GZ_LOBBY_REC_MAX_PAYOUT_INDEX], scope[32];
    gz_record_t r;
    size_t at = 0;
    gz_status_t st = GZ_ERR_ARGUMENT;
    world(&w, 3, design, 1);
    w_start(&w);
    w_run(&w, 300, 0);
    gz_lobby_member_t *m = calloc(1, sizeof *m);
    gz_ports_t p = w_ports(&w.node[1]);
    gz_lobby_crypto_t cr = lt_crypto(&w.node[1].keys);
    gz_terms_outer_digest(w.outer, w.outer_len, scope);
    CHECK(rec_of(&w.node[1], GZ_REC_JOINED, 0, &at) != NULL);
    CHECK(lt_member_init(m, &p, &cr, NULL, NULL, &w.node[1].cond, scope, w.node[0].keys.key[1].pub,
                         w.node[1].keys.key[2].pub, w.node[1].keys.key[3].pub, 1) == GZ_OK);
    m->accept_tree_design = 1;
    for (size_t j = 0; j <= at; j++) {
        r.type = w.node[1].recs[j].type;
        r.bytes.data = w.node[1].recs[j].b;
        r.bytes.len = w.node[1].recs[j].n;
        if (r.type != GZ_REC_PAYOUT_INDEX) CHECK(gz_lobby_member_restore(m, &r) == GZ_OK);
    }
    CHECK(m->have_terms);
    w_payout_script(1, 4, ps);
    r.type = GZ_REC_PAYOUT_INDEX;
    r.bytes.data = b;
    r.bytes.len = pi_rec(b, sizeof b, scope, 4, ps, 0, 0);
    st = gz_lobby_member_restore(m, &r);
    free(m);
    w_free(&w);
    return st;
}

static void test_interim_restore(void)
{
    CHECK(restore_then_payout(2) == GZ_OK);
    CHECK(restore_then_payout(0) == GZ_ERR_CORRUPT);
}

/* A payout_index record ahead of an INTERIM lobby's terms in the journal (rev450b; older than the host reserve).
 * No writer makes that journal, but the restore takes it: the record is refused only when the terms were read
 * before it (test_interim_restore). The seat is then ready in an INTERIM lobby with an index on record, and the
 * host claims a duplicate script (reason 130). An INTERIM seat has no payout script to retire: nothing is retired,
 * sent or saved, and the seat stays ready. ([OPTIONS] D-fix450-1: the restore is left as it is; this is the check
 * that holds the line.) */
static void test_interim_130(void)
{
    static world_t w;
    static gz_action_t slots[64];
    static uint8_t buf[1 << 16];
    gz_action_list_t al;
    uint8_t ps[34], b[GZ_LOBBY_REC_MAX_PAYOUT_INDEX], scope[32], env[200], st8, v4[4];
    gz_record_t r;
    size_t at = 0, n;
    gz_lobby_input_t in;
    gz_lobby_enc_t e;
    gz_lobby_member_t *m = calloc(1, sizeof *m);
    gz_ports_t p;
    gz_lobby_crypto_t cr;
    gz_link_t l;
    int sends = 0, saves = 0;
    world(&w, 3, 0, 1);
    w_start(&w);
    run_to_start(&w, 16000);
    p = w_ports(&w.node[1]);
    cr = lt_crypto(&w.node[1].keys);
    l = lt_link(w.node[1].keys.key[2].pub, w.node[0].keys.key[1].pub);
    gz_terms_outer_digest(w.outer, w.outer_len, scope);
    CHECK(m && rec_of(&w.node[1], GZ_REC_READY_SENT, 0, &at) != NULL);
    if (!m || !rec_of(&w.node[1], GZ_REC_READY_SENT, 0, &at)) {
        free(m);
        w_free(&w);
        return;
    }
    CHECK(lt_member_init(m, &p, &cr, NULL, NULL, &w.node[1].cond, scope, w.node[0].keys.key[1].pub,
                         w.node[1].keys.key[2].pub, w.node[1].keys.key[3].pub, 1) == GZ_OK);
    m->accept_tree_design = 1;
    /* the index first, then member 1's own records up to its first ready */
    w_payout_script(1, 4, ps);
    r.type = GZ_REC_PAYOUT_INDEX;
    r.bytes.data = b;
    r.bytes.len = pi_rec(b, sizeof b, scope, 4, ps, 0, 0);
    CHECK(gz_lobby_member_restore(m, &r) == GZ_OK);
    for (size_t j = 0; j <= at; j++) {
        r.type = w.node[1].recs[j].type;
        r.bytes.data = w.node[1].recs[j].b;
        r.bytes.len = w.node[1].recs[j].n;
        CHECK(gz_lobby_member_restore(m, &r) == GZ_OK);
    }
    CHECK(m->have_terms && m->terms.tree_design != 2 && m->joined && m->ready && m->ready_len && m->payout_records == 1);
    gz_action_list_init(&al, slots, 64, buf, sizeof buf);
    lt_in(&in, GZ_LIN_CONNECTED, &l);
    CHECK(gz_lobby_member_handle(m, &in, &al) == GZ_OK);
    /* the host: the seat is ready, and its script is another seat's */
    st8 = GZ_LOBBY_OPEN;
    gz_lobby_enc_start(&e, env, sizeof env, GZ_KIND_LOBBY_STATUS, scope);
    gz_lobby_enc_record(&e, 2, &st8, 1);
    st8 = GZ_SEAT_READY;
    gz_lobby_enc_record(&e, 4, &st8, 1);
    gz_lw_put(v4, m->values.version, 4);
    gz_lobby_enc_record(&e, 6, v4, 4);
    gz_lobby_enc_u16(&e, 8, 3);
    gz_lobby_enc_u16(&e, 10, 3);
    gz_lobby_enc_u16(&e, 13, 130);
    n = gz_lobby_enc_done(&e);
    gz_action_list_init(&al, slots, 64, buf, sizeof buf);
    CHECK(lt_in_env(&in, &l, env, n) && gz_lobby_member_handle(m, &in, &al) == GZ_OK);
    for (size_t i = 0; i < al.count; i++) {
        if (slots[i].kind == GZ_ACTION_SEND) sends++;
        if (slots[i].kind == GZ_ACTION_SAVE) saves++;
    }
    CHECK(sends == 0 && saves == 0 && !m->payout_retire && m->ready && m->payout_records == 1);   /* Kills "130: taken for an INTERIM lobby" */
    free(m);
    w_free(&w);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    RUN_COUNTED(test_design2_ready);
    RUN_COUNTED(test_interim_none);
    RUN_COUNTED(test_switch_s_a);
    RUN_COUNTED(test_duplicate_130);
    RUN_COUNTED(test_three_claims);
    RUN_COUNTED(test_host_rules);
    RUN_COUNTED(test_restarts);
    RUN_COUNTED(test_damaged_records);
    RUN_COUNTED(test_payout_retry);
    RUN_COUNTED(test_payout_pending);
    RUN_COUNTED(test_payout_guard);
    RUN_COUNTED(test_payout_range);
    RUN_COUNTED(test_interim_restore);
    RUN_COUNTED(test_interim_130);
    return check_done();
}

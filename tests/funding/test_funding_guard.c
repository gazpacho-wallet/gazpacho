/* The live-funding guard (spec/exit.md C-8 and C-9; register row 232; core/funding/funding.c). A factory that went
 * Live keeps its funding txid and watched inputs watched at its burial depth:
 *   1. reorganised out after burial: REORGANISED (payments stop), saved, reported; buried again: LIVE, reported;
 *      a watched input then spent by another transaction buried at B while the funding is unconfirmed: VOID with
 *      the amount the node says it held, saved, reported, every watch given back; terminal;
 *   2. never VOID while the funding is still confirmed, nor for its own spend, nor below B;
 *   3. a restart mid-reorganisation keeps REORGANISED from the journal (payments stay stopped) and decides
 *      nothing before the facts are back; the facts then bury it again or keep it out;
 *   4. FINAL at GZ_FUND_GUARD_FINAL confirmations: saved, its watches given back, nothing held for it;
 *   5. a host's factory, the same; a watch that can never be answered stops payments (fail closed), never VOID;
 *   6. a full table lets go of its oldest LIVE entry (FINAL saved first), never a REORGANISED or VOID one; a
 *      start reads the same table back;
 *   7. a damaged funding_guard record is refused.
 * Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. */
#include "fund_test.h"

static const uint8_t SCOPE_A[32] = { 0xa1 };
static uint64_t g_lost = 0;
static int g_lost_asked = 0;

static uint64_t lost_hook(void *ctx, const uint8_t scope[32])
{
    (void)ctx;
    (void)scope;
    g_lost_asked++;
    return g_lost;
}

/* Saves seen in drain: those holding a funding_status, and those holding a funding_status and a funding_guard. */
static int g_status_saves = 0, g_status_guard_saves = 0;

static void count_saves(const ft_t *t)
{
    for (size_t i = 0; i < t->out.count; i++) {
        const gz_action_t *a = &t->out.slots[i];
        int st = 0, gd = 0;
        if (a->kind != GZ_ACTION_SAVE) continue;
        for (size_t k = 0; k < a->u.save.n_records; k++) {
            st |= a->u.save.records[k].type == GZ_FUND_REC_STATUS;
            gd |= a->u.save.records[k].type == GZ_FUND_REC_GUARD;
        }
        g_status_saves += st;
        g_status_guard_saves += st && gd;
    }
}

static int drain(ft_t *t)
{
    int n = 0;
    for (int i = 0; i < 40; i++) {
        gz_event_t e = ev_tick();
        CHECK(ft_ev(t, &e) == GZ_OK);
        count_saves(t);
        if (ft_find(t, GZ_ACTION_SET_TIMER) == NULL) break;
        if (t->out.count > 1) n++;
    }
    return n;
}

static void with_lost(ft_t *t)
{
    t->cfg.hooks.lost = lost_hook;
    t->f.cfg.hooks.lost = lost_hook;
}

/* A member factory of `scope` (tag), acked at 1000, its funding with two inputs (tag, tag + 1), Live at 1003. */
typedef struct {
    gz_outpoint_t funding;
    uint8_t in0[36], in1[36];
} mf_t;

static mf_t member_live(ft_t *t, const uint8_t scope[32], uint8_t tag, uint32_t at)
{
    gz_fund_acked_in_t a;
    ft_in_t ins[2];
    uint64_t amts[2] = { 802811, 5000 };
    uint8_t scr[2][34], tx[400];
    size_t len;
    gz_event_t e;
    mf_t m;
    memset(&a, 0, sizeof a);
    memcpy(a.scope, scope, 32);
    ft_op(ins[0].op, tag, 0);
    ft_op(ins[1].op, (uint8_t)(tag + 1), 1);
    memcpy(m.in0, ins[0].op, 36);
    memcpy(m.in1, ins[1].op, 36);
    ft_script(scr[0], 0x77);
    ft_script(scr[1], 0xcc);
    len = ft_tx(tx, ins, 2, amts, (const uint8_t(*)[34])scr, 2, 0);
    a.funding_tx = tx;
    a.funding_tx_len = len;
    gz_tx_txid(tx, len, a.funding.txid);
    a.amount = 802811;
    memcpy(a.script, scr[0], 34);
    a.ack_tip = at - 3;
    a.end_height = at + 100000;
    a.own_depth = 2;
    a.whole_tree = 1;
    a.exit = gz_exit_signet();
    a.deadline_blocks = 36;
    a.has_tree = 1;
    memset(a.tree_digest, tag, 32);
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
    ft_after(t);
    e = ev_tip(at + 2);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_conf(a.funding.txid, 3, at);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    m.funding = a.funding;
    return m;
}

/* The last funding_guard record saved in the journal, its state and loss. */
static int last_guard(const ft_t *t, uint64_t *lost, size_t *n_ins)
{
    for (size_t i = t->jn; i-- > 0;) {
        gz_bytes_t v;
        if (t->jrec[i].type != GZ_FUND_REC_GUARD) continue;
        if (lost) *lost = gz_rec_find(t->jrec[i].bytes, 14, &v) == 1 && v.len == 8 ? gz_get_u64(v.data) : UINT64_MAX;
        if (n_ins) *n_ins = gz_rec_find(t->jrec[i].bytes, 8, &v) == 1 ? v.len / 36 : 0;
        return gz_rec_find(t->jrec[i].bytes, 6, &v) == 1 && v.len == 1 ? v.data[0] : -1;
    }
    return -1;
}

static size_t guard_records(const ft_t *t)
{
    size_t n = 0;
    for (size_t i = 0; i < t->jn; i++) n += t->jrec[i].type == GZ_FUND_REC_GUARD;
    return n;
}

static size_t reports_of(const ft_t *t, gz_fund_report_kind_t k)
{
    size_t n = 0;
    for (size_t i = 0; i < t->h.n; i++) n += t->h.r[i].kind == k;
    return n;
}

static gz_event_t ev_unconf(const uint8_t txid[32]) { return ev_conf(txid, 0, 0); }

/* 1. Live, reorganised out, buried again, out again and double-spent: void, with the amount lost. */
static void test_reorg_rebury_void(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t dbl[32];
    uint64_t lost = 0;
    size_t n_ins = 0;
    gz_event_t e;
    with_lost(t);
    g_lost = 123456;
    g_lost_asked = 0;
    g_status_saves = g_status_guard_saves = 0;
    mf_t m = member_live(t, SCOPE_A, 0x40, 1003);
    CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_LIVE);
    /* the live status and the guard's LIVE entry: one save, one batch (journal.md 9.1) */
    CHECK(g_status_saves == 1 && g_status_guard_saves == 1);                                    /* RULE:GUARD_ONE_BATCH */
    /* armed in the Live batch: LIVE, both inputs, and the factory's watches kept (none given back) */
    CHECK(last_guard(t, &lost, &n_ins) == GZ_FUND_G_LIVE && n_ins == 2 && lost == UINT64_MAX);   /* RULE:GUARD_AT_LIVE */
    CHECK(t->h.unwatched == 0 && t->f.n_watches == 3);                                          /* RULE:GUARD_KEEPS_WATCH */
    CHECK(gz_fund_guard_state(&t->f, SCOPE_A, NULL) == GZ_FUND_G_LIVE);
    CHECK(gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_LIVE);
    /* reorganised out (the funding unconfirmed): REORGANISED, saved before its report */
    e = ev_unconf(m.funding.txid);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(reports_of(t, GZ_FUND_R_REORGED) == 1 && t->h.r[t->h.n - 1].host == 0 &&
          memcmp(t->h.r[t->h.n - 1].funding.txid, m.funding.txid, 32) == 0);                    /* RULE:REORG_STOPS */
    CHECK(last_guard(t, NULL, NULL) == GZ_FUND_G_REORGED);
    gz_outpoint_t got;
    CHECK(gz_fund_guard_state(&t->f, SCOPE_A, &got) == GZ_FUND_G_REORGED && memcmp(got.txid, m.funding.txid, 32) == 0);
    /* one confirmation in the new branch: still short of B, still stopped */
    e = ev_conf(m.funding.txid, 2, 1009);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(reports_of(t, GZ_FUND_R_REBURIED) == 0 && gz_fund_guard_state(&t->f, SCOPE_A, NULL) == GZ_FUND_G_REORGED);
    /* buried again (B = 3): LIVE again, reported */
    e = ev_conf(m.funding.txid, 3, 1009);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(reports_of(t, GZ_FUND_R_REBURIED) == 1 && last_guard(t, NULL, NULL) == GZ_FUND_G_LIVE);   /* RULE:REBURIED_RESUMES */
    CHECK(gz_fund_guard_state(&t->f, SCOPE_A, NULL) == GZ_FUND_G_LIVE);
    /* a shorter chain leaving it at 2: stopped again */
    e = ev_conf(m.funding.txid, 2, 1009);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(reports_of(t, GZ_FUND_R_REORGED) == 2);
    /* out, and input 1 spent by another transaction: below B, not void yet; at B, VOID */
    e = ev_unconf(m.funding.txid);
    CHECK(ft_ev(t, &e) == GZ_OK);
    memset(dbl, 0xd5, 32);
    e = ev_spent(m.in1, dbl, 2);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(reports_of(t, GZ_FUND_R_VOID) == 0 && g_lost_asked == 0);                              /* RULE:VOID_SPEND_BURIED */
    size_t unw = (size_t)t->h.unwatched;
    e = ev_spent(m.in1, dbl, 3);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(reports_of(t, GZ_FUND_R_VOID) == 1 && t->h.r[t->h.n - 1].lost == 123456 && g_lost_asked == 1);   /* RULE:VOID_FUNDING */
    CHECK(last_guard(t, &lost, NULL) == GZ_FUND_G_VOID && lost == 123456);
    CHECK((size_t)t->h.unwatched == unw + 3 && t->f.n_watches == 0);   /* every watch given back */
    CHECK(gz_fund_guard_state(&t->f, SCOPE_A, NULL) == GZ_FUND_G_VOID);
    CHECK(!t->f.guard[0].used && t->f.stopped[0].used && t->f.stopped[0].state == GZ_FUND_G_VOID);   /* RULE:VOID_FREES_ENTRY */
    /* terminal: the funding back, buried, changes nothing */
    size_t before = t->h.n, recs = guard_records(t);
    e = ev_conf(m.funding.txid, 6, 1012);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == before && guard_records(t) == recs && gz_fund_guard_state(&t->f, SCOPE_A, NULL) == GZ_FUND_G_VOID);
    /* and after a start: VOID read back, its loss, no watch set for it */
    ft_t *u = ft_restart(t);
    CHECK(gz_fund_guard_state(&u->f, SCOPE_A, NULL) == GZ_FUND_G_VOID && !u->f.guard[0].used &&
          u->f.stopped[0].used && u->f.stopped[0].lost == 123456 &&
          memcmp(u->f.stopped[0].funding.txid, m.funding.txid, 32) == 0);
    CHECK(u->f.n_watches == 0);
    /* the start's scan of VOID factories (the node re-ends their exits): this one, then none */
    uint8_t vs[32];
    CHECK(gz_fund_guard_void_at(&u->f, 0, vs) == 1 && memcmp(vs, SCOPE_A, 32) == 0 && gz_fund_guard_void_at(&u->f, 1, vs) == 0);
    free(u);
    free(t);
}

/* 2. Never VOID while the funding is confirmed, for its own spend, or for a spend below B. */
static void test_void_needs(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t dbl[32];
    gz_event_t e;
    with_lost(t);
    mf_t m = member_live(t, SCOPE_A, 0x50, 1003);
    memset(dbl, 0xd6, 32);
    /* the funding still confirmed and another spend of input 0 told buried: a view that cannot be; never void */
    e = ev_spent(m.in0, dbl, 6);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(reports_of(t, GZ_FUND_R_VOID) == 0 && reports_of(t, GZ_FUND_R_REORGED) == 0);           /* RULE:VOID_FUNDING_UNCONFIRMED */
    CHECK(gz_fund_guard_state(&t->f, SCOPE_A, NULL) == GZ_FUND_G_LIVE);
    /* out, input 0 spent by the funding itself (its own spend, buried): stopped, never void */
    e = ev_spent(m.in0, m.funding.txid, 6);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_unconf(m.funding.txid);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(reports_of(t, GZ_FUND_R_VOID) == 0 && gz_fund_guard_state(&t->f, SCOPE_A, NULL) == GZ_FUND_G_REORGED);
    /* the other spender comes back, then leaves the chain (OUTPOINT_UNSPENT): forgotten, still not void */
    e = ev_spent(m.in1, dbl, 2);
    CHECK(ft_ev(t, &e) == GZ_OK);
    {
        gz_event_t u;
        memset(&u, 0, sizeof u);
        u.kind = GZ_EVENT_CHAIN;
        u.u.chain.kind = GZ_CHAIN_OUTPOINT_UNSPENT;
        memcpy(u.u.chain.outpoint.txid, m.in1, 32);
        u.u.chain.outpoint.vout = 1;
        memcpy(u.u.chain.txid, dbl, 32);
        CHECK(ft_ev(t, &u) == GZ_OK);
    }
    drain(t);
    CHECK(t->f.guard[0].spender_known[1] == 0 && reports_of(t, GZ_FUND_R_VOID) == 0);
    free(t);
}

/* 3. A restart mid-reorganisation. */
static void test_restart_mid_reorg(void)
{
    gz_event_t e;
    /* (a) REORGANISED at the stop: read back REORGANISED, watched again, nothing decided before the facts */
    {
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        mf_t m = member_live(t, SCOPE_A, 0x60, 1003);
        e = ev_unconf(m.funding.txid);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(reports_of(t, GZ_FUND_R_REORGED) == 1);
        ft_t *u = ft_restart(t);
        CHECK(gz_fund_guard_state(&u->f, SCOPE_A, NULL) == GZ_FUND_G_REORGED);                   /* stays stopped */
        CHECK(u->f.n_watches == 3 && u->f.guard[0].watching);                                      /* RULE:GUARD_RESUMED */
        e = ev_tip(1010);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        CHECK(u->h.n == 0 && gz_fund_guard_state(&u->f, SCOPE_A, NULL) == GZ_FUND_G_REORGED);
        /* the facts: buried again at the new tip */
        e = ev_conf(m.funding.txid, 4, 1007);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        CHECK(u->h.n == 1 && u->h.r[0].kind == GZ_FUND_R_REBURIED && gz_fund_guard_state(&u->f, SCOPE_A, NULL) == GZ_FUND_G_LIVE);
        free(u);
        free(t);
    }
    /* (b) LIVE at the stop, the funding gone while it was down: its answer without a confirmation stops payments */
    {
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        mf_t m = member_live(t, SCOPE_A, 0x61, 1003);
        CHECK(gz_fund_guard_answered(&t->f, SCOPE_A) == 1);   /* armed at Live with the chain's answer */
        ft_t *u = ft_restart(t);
        CHECK(gz_fund_guard_state(&u->f, SCOPE_A, NULL) == GZ_FUND_G_LIVE);
        CHECK(gz_fund_guard_answered(&u->f, SCOPE_A) == 0);                                    /* RULE:GUARD_UNANSWERED_WAITS */
        e = ev_tip(1010);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        CHECK(u->h.n == 0 && gz_fund_guard_answered(&u->f, SCOPE_A) == 0);   /* no facts yet: nothing, still waiting */
        e = ev_synced_tx(m.funding.txid);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        CHECK(u->h.n == 1 && u->h.r[0].kind == GZ_FUND_R_REORGED && gz_fund_guard_state(&u->f, SCOPE_A, NULL) == GZ_FUND_G_REORGED);
        free(u);
        free(t);
    }
    /* (c) LIVE at the stop, still buried: told so, nothing changes */
    {
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        mf_t m = member_live(t, SCOPE_A, 0x62, 1003);
        ft_t *u = ft_restart(t);
        CHECK(gz_fund_guard_answered(&u->f, SCOPE_A) == 0);
        e = ev_conf(m.funding.txid, 8, 1003);
        CHECK(ft_ev(u, &e) == GZ_OK);
        CHECK(gz_fund_guard_answered(&u->f, SCOPE_A) == 1);   /* the funding confirmed: answered */
        e = ev_synced_tx(m.funding.txid);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        CHECK(u->h.n == 0 && gz_fund_guard_state(&u->f, SCOPE_A, NULL) == GZ_FUND_G_LIVE);
        free(u);
        free(t);
    }
    /* (d) LIVE at the stop; after the start the chain view tells the funding's watches pending (its block still
     * being linked, link_step; review A of #274, M-1) and the tip synced without them: pending is no answer, so
     * nothing is decided and payments wait, LIVE, neither REORGANISED nor VOID; the real answer then settles it */
    {
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        mf_t m = member_live(t, SCOPE_A, 0x63, 1003);
        ft_t *u = ft_restart(t);
        size_t recs = guard_records(u);
        e = ev_tip(1170);
        CHECK(ft_ev(u, &e) == GZ_OK);
        e = ev_pending_tx(m.funding.txid);
        CHECK(ft_ev(u, &e) == GZ_OK);
        e = ev_pending_op(m.in0);
        CHECK(ft_ev(u, &e) == GZ_OK);
        e = ev_tip_synced(1170);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        CHECK(gz_fund_guard_answered(&u->f, SCOPE_A) == 0);                                    /* RULE:GUARD_UNANSWERED_WAITS */
        CHECK(u->h.n == 0 && gz_fund_guard_state(&u->f, SCOPE_A, NULL) == GZ_FUND_G_LIVE && guard_records(u) == recs);
        e = ev_conf(m.funding.txid, 168, 1003);
        CHECK(ft_ev(u, &e) == GZ_OK);
        e = ev_synced_tx(m.funding.txid);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        CHECK(gz_fund_guard_answered(&u->f, SCOPE_A) == 1 && reports_of(u, GZ_FUND_R_REORGED) == 0 &&
              reports_of(u, GZ_FUND_R_VOID) == 0);
        free(u);
        free(t);
    }
}

/* 4. FINAL at GZ_FUND_GUARD_FINAL confirmations. */
static void test_final(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    gz_event_t e;
    member_live(t, SCOPE_A, 0x70, 1003);
    size_t unw = (size_t)t->h.unwatched;
    e = ev_tip(1003 + GZ_FUND_GUARD_FINAL - 2);   /* 99 confirmations */
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(gz_fund_guard_state(&t->f, SCOPE_A, NULL) == GZ_FUND_G_LIVE && last_guard(t, NULL, NULL) == GZ_FUND_G_LIVE);
    e = ev_tip(1003 + GZ_FUND_GUARD_FINAL - 1);   /* 100 */
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(last_guard(t, NULL, NULL) == GZ_FUND_G_FINAL && gz_fund_guard_state(&t->f, SCOPE_A, NULL) == 0);   /* RULE:GUARD_FINAL */
    CHECK((size_t)t->h.unwatched == unw + 3 && t->f.n_watches == 0 && t->h.n == 1);
    ft_t *u = ft_restart(t);
    CHECK(gz_fund_guard_state(&u->f, SCOPE_A, NULL) == 0 && u->f.n_watches == 0);
    free(u);
    free(t);
}

/* 5. A watch that can never be answered stops payments, never VOID. */
static void test_failed_watch(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t dbl[32];
    gz_event_t e;
    mf_t m = member_live(t, SCOPE_A, 0x80, 1003);
    e = ev_failed_tx(m.funding.txid);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(reports_of(t, GZ_FUND_R_REORGED) == 1 && gz_fund_guard_state(&t->f, SCOPE_A, NULL) == GZ_FUND_G_REORGED);   /* RULE:GUARD_FAILED_STOPS */
    /* an input's watch failing proves no spend */
    memset(dbl, 0xd7, 32);
    e = ev_failed_op(m.in0);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(reports_of(t, GZ_FUND_R_VOID) == 0);
    free(t);
}

/* 6. A full table. */
static void test_full_table(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t scope[GZ_FUND_MAX_GUARDED + 1][32];
    mf_t m[GZ_FUND_MAX_GUARDED + 1];
    gz_event_t e;
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) {
        memset(scope[i], (int)(0x10 + i), 32);
        m[i] = member_live(t, scope[i], (uint8_t)(0x10 + 2 * i), 1003 + (uint32_t)i * 5);
        CHECK(gz_fund_guard_state(&t->f, scope[i], NULL) == GZ_FUND_G_LIVE);
    }
    /* the first two reorganised out: never let go */
    for (size_t i = 0; i < 2; i++) {
        e = ev_unconf(m[i].funding.txid);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
    }
    CHECK(gz_fund_guard_state(&t->f, scope[0], NULL) == GZ_FUND_G_REORGED);
    /* the 17th: the oldest LIVE one (the third) made FINAL, saved before the new entry */
    memset(scope[GZ_FUND_MAX_GUARDED], 0x7f, 32);
    m[GZ_FUND_MAX_GUARDED] = member_live(t, scope[GZ_FUND_MAX_GUARDED], 0xf0, 1100);
    CHECK(gz_fund_guard_state(&t->f, scope[GZ_FUND_MAX_GUARDED], NULL) == GZ_FUND_G_LIVE);
    CHECK(gz_fund_guard_state(&t->f, scope[2], NULL) == 0);
    CHECK(gz_fund_guard_state(&t->f, scope[0], NULL) == GZ_FUND_G_REORGED &&
          gz_fund_guard_state(&t->f, scope[1], NULL) == GZ_FUND_G_REORGED);
    CHECK(t->f.guard_lost == 0);
    /* read back: the same table */
    ft_t *u = ft_restart(t);
    for (size_t i = 0; i <= GZ_FUND_MAX_GUARDED; i++)
        CHECK(gz_fund_guard_state(&u->f, scope[i], NULL) == gz_fund_guard_state(&t->f, scope[i], NULL));
    CHECK(u->f.n_watches == t->f.n_watches);
    free(u);
    (void)m;
    free(t);
}

/* 6b. Every entry REORGANISED: a new Live factory cannot be guarded; nothing let go. It is UNGUARDED, payments
 * stopped (fail closed; revcrb L-2), saved in its Live batch, and read back so. */
static void test_full_all_stopped(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t scope[GZ_FUND_MAX_GUARDED + 1][32];
    gz_event_t e;
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) {
        memset(scope[i], (int)(0x10 + i), 32);
        mf_t m = member_live(t, scope[i], (uint8_t)(0x10 + 2 * i), 1003 + (uint32_t)i * 5);
        e = ev_unconf(m.funding.txid);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
    }
    memset(scope[GZ_FUND_MAX_GUARDED], 0x7f, 32);
    g_status_saves = g_status_guard_saves = 0;
    mf_t m = member_live(t, scope[GZ_FUND_MAX_GUARDED], 0xf0, 1100);
    gz_outpoint_t got;
    CHECK(t->f.guard_lost == 0 && gz_fund_guard_state(&t->f, scope[GZ_FUND_MAX_GUARDED], &got) == GZ_FUND_G_UNGUARDED &&
          memcmp(got.txid, m.funding.txid, 32) == 0);                                          /* RULE:GUARD_FULL_STOPS */
    CHECK(gz_fund_guard_answered(&t->f, scope[GZ_FUND_MAX_GUARDED]) == 1);
    CHECK(last_guard(t, NULL, NULL) == GZ_FUND_G_UNGUARDED && g_status_saves == 1 && g_status_guard_saves == 1);
    CHECK(t->h.n >= 1 && t->h.r[t->h.n - 1].kind == GZ_FUND_R_LIVE);   /* still Live: its channel exists, unpaid */
    size_t w = t->f.n_watches;
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) CHECK(gz_fund_guard_state(&t->f, scope[i], NULL) == GZ_FUND_G_REORGED);
    ft_t *u = ft_restart(t);
    CHECK(u->f.guard_lost == 0 && gz_fund_guard_state(&u->f, scope[GZ_FUND_MAX_GUARDED], NULL) == GZ_FUND_G_UNGUARDED);
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) CHECK(gz_fund_guard_state(&u->f, scope[i], NULL) == GZ_FUND_G_REORGED);
    CHECK(u->f.n_watches == w);   /* nothing watched for the unguarded one */
    free(u);
    free(t);
}

/* 6c. VOID entries leave the table (revcrb L-2): 16 factories void, then a 17th is guarded LIVE; a start reads the
 * same back. */
static void test_void_frees(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t scope[GZ_FUND_MAX_GUARDED + 1][32], dbl[32];
    gz_event_t e;
    with_lost(t);
    g_lost = 7;
    memset(dbl, 0xd9, 32);
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) {
        memset(scope[i], (int)(0x10 + i), 32);
        mf_t m = member_live(t, scope[i], (uint8_t)(0x10 + 2 * i), 1003 + (uint32_t)i * 5);
        e = ev_unconf(m.funding.txid);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_spent(m.in1, dbl, 3);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(gz_fund_guard_state(&t->f, scope[i], NULL) == GZ_FUND_G_VOID);
    }
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) CHECK(!t->f.guard[i].used);   /* RULE:VOID_FREES_ENTRY */
    memset(scope[GZ_FUND_MAX_GUARDED], 0x7f, 32);
    member_live(t, scope[GZ_FUND_MAX_GUARDED], 0xf0, 1100);
    CHECK(gz_fund_guard_state(&t->f, scope[GZ_FUND_MAX_GUARDED], NULL) == GZ_FUND_G_LIVE && t->f.guard_lost == 0);
    uint8_t vs[32];
    size_t nv = 0;
    while (gz_fund_guard_void_at(&t->f, nv, vs)) nv++;
    CHECK(nv == GZ_FUND_MAX_GUARDED);
    ft_t *u = ft_restart(t);
    for (size_t i = 0; i <= GZ_FUND_MAX_GUARDED; i++)
        CHECK(gz_fund_guard_state(&u->f, scope[i], NULL) == gz_fund_guard_state(&t->f, scope[i], NULL));
    CHECK(u->f.guard_lost == 0 && u->f.n_watches == t->f.n_watches);
    free(u);
    free(t);
}

/* 7. A host's factory: armed with its funding txid and input 0, reorganised out, reported for the host. */
static void test_host(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
    gz_fund_t *f = &t->f;
    gz_fund_guard_t *g;
    size_t n_ins = 0;
    gz_event_t e;
    /* a host factory broadcast, then buried in time (the factory's table set as the engine leaves it) */
    gz_fund_factory_t *x = &f->fac[0];
    memset(x, 0, sizeof *x);
    x->used = 1;
    x->state = GZ_FUND_ST_BROADCAST;
    memcpy(x->scope, SCOPE_A, 32);
    memset(x->funding.txid, 0x99, 32);
    x->n_in = 3;
    ft_op(x->ins[0], 0x91, 0);
    ft_op(x->ins[1], 0x92, 0);
    x->deadline = 2000;
    x->watching = 1;
    f->n_watches = 2;
    e = ev_tip(1005);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_conf(x->funding.txid, 3, 1003);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_LIVE && t->h.r[0].host == 1);
    CHECK(last_guard(t, NULL, &n_ins) == GZ_FUND_G_LIVE && n_ins == 1);   /* the host watches input 0 alone */
    g = &f->guard[0];
    CHECK(g->used && g->depth == f->cfg.burial && f->n_watches == 2 && t->h.unwatched == 0);
    uint8_t txid[32];
    memset(txid, 0x99, 32);
    e = ev_unconf(txid);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 2 && t->h.r[1].kind == GZ_FUND_R_REORGED && t->h.r[1].host == 1);
    CHECK(gz_fund_guard_state(f, SCOPE_A, NULL) == GZ_FUND_G_REORGED);
    free(t);
}

/* 8. Damaged records. */
static void test_load_refusals(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    gz_batch_id_t b = { 1, 1 };
    uint8_t buf[256], op[36], ins[72];
    size_t at;
    gz_record_t r;
    memset(op, 0x33, 36);
    memset(ins, 0x34, 72);
#define REC(state, n_ins, depth, with_lost)                                                                  \
    do {                                                                                                     \
        uint8_t s1 = (state);                                                                                \
        uint8_t d4[4], t4[4], l8[8];                                                                         \
        gz_put_u32(d4, (depth));                                                                             \
        gz_put_u32(t4, 1000);                                                                                \
        gz_put_u64(l8, 5);                                                                                   \
        at = 0;                                                                                              \
        gz_rec_put(buf, sizeof buf, &at, 2, SCOPE_A, 32);                                                    \
        gz_rec_put(buf, sizeof buf, &at, 4, op, 36);                                                         \
        gz_rec_put(buf, sizeof buf, &at, 6, &s1, 1);                                                         \
        gz_rec_put(buf, sizeof buf, &at, 8, ins, 36 * (n_ins));                                              \
        gz_rec_put(buf, sizeof buf, &at, 10, d4, 4);                                                         \
        gz_rec_put(buf, sizeof buf, &at, 12, t4, 4);                                                         \
        if (with_lost) gz_rec_put(buf, sizeof buf, &at, 14, l8, 8);                                          \
        r.type = GZ_FUND_REC_GUARD;                                                                          \
        r.bytes.data = buf;                                                                                  \
        r.bytes.len = at;                                                                                    \
    } while (0)
    REC(GZ_FUND_G_REORGED, 1, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);   /* no entry to reorganise */
    REC(GZ_FUND_G_LIVE, 1, 3, 1);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);   /* a loss without VOID */
    REC(GZ_FUND_G_LIVE, 0, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);   /* no input */
    REC(GZ_FUND_G_LIVE, 1, 0, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);   /* no depth */
    REC(9, 1, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);
    REC(GZ_FUND_G_LIVE, 2, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK && gz_fund_guard_state(&t->f, SCOPE_A, NULL) == GZ_FUND_G_LIVE);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);   /* LIVE again without REORGANISED between */
    REC(GZ_FUND_G_VOID, 2, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);   /* VOID without its loss */
    REC(GZ_FUND_G_VOID, 2, 3, 1);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK && gz_fund_guard_state(&t->f, SCOPE_A, NULL) == GZ_FUND_G_VOID);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);   /* VOID twice */
    REC(GZ_FUND_G_FINAL, 2, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);   /* a VOID entry never made FINAL */
    REC(GZ_FUND_G_REORGED, 2, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT &&      /* a VOID entry never reorganised again */
          gz_fund_guard_state(&t->f, SCOPE_A, NULL) == GZ_FUND_G_VOID);
    /* a fresh engine: REORGANISED twice is refused, the entry stays REORGANISED */
    free(t);
    t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    REC(GZ_FUND_G_LIVE, 2, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK);
    REC(GZ_FUND_G_REORGED, 2, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK && gz_fund_guard_state(&t->f, SCOPE_A, NULL) == GZ_FUND_G_REORGED);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);   /* REORGANISED twice */
    /* the worst word stands (revcrb nit): VOID for one funding of the scope over REORGANISED for another */
    free(t);
    t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    REC(GZ_FUND_G_LIVE, 1, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK);
    REC(GZ_FUND_G_REORGED, 1, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK);
    memset(op, 0x35, 36);
    REC(GZ_FUND_G_LIVE, 1, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK);
    REC(GZ_FUND_G_VOID, 1, 3, 1);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK);
    CHECK(gz_fund_guard_state(&t->f, SCOPE_A, NULL) == GZ_FUND_G_VOID);                         /* RULE:GUARD_WORST_WORD */
    REC(GZ_FUND_G_LIVE, 1, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);   /* VOID for good: never LIVE again */
    /* UNGUARDED: saved only for a factory with no entry, once; it outranks REORGANISED */
    memset(op, 0x33, 36);
    REC(GZ_FUND_G_UNGUARDED, 1, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);   /* it has an entry (REORGANISED) */
    memset(op, 0x36, 36);
    REC(GZ_FUND_G_UNGUARDED, 1, 3, 1);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);   /* a loss without VOID */
    REC(GZ_FUND_G_UNGUARDED, 1, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);   /* twice */
    REC(GZ_FUND_G_LIVE, 1, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);   /* stopped for good: never LIVE */
    {
        uint8_t other[32];
        memset(other, 0xb2, 32);
        CHECK(gz_fund_guard_state(&t->f, other, NULL) == 0);
    }
    /* the worst word within the table too: a LIVE entry first, a REORGANISED one of the same scope after it */
    free(t);
    t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    memset(op, 0x37, 36);
    REC(GZ_FUND_G_LIVE, 1, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK);
    memset(op, 0x38, 36);
    REC(GZ_FUND_G_LIVE, 1, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK);
    REC(GZ_FUND_G_REORGED, 1, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK);
    {
        gz_outpoint_t got;
        CHECK(gz_fund_guard_state(&t->f, SCOPE_A, &got) == GZ_FUND_G_REORGED && got.txid[0] == 0x38);   /* RULE:GUARD_WORST_WORD */
    }
    /* a LIVE record read back with every entry stopped: fail closed as at Live, UNGUARDED (never dropped) */
    free(t);
    t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    for (int i = 0; i < (int)GZ_FUND_MAX_GUARDED; i++) {
        memset(op, 0x40 + i, 36);
        REC(GZ_FUND_G_LIVE, 1, 3, 0);
        CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK);
        REC(GZ_FUND_G_REORGED, 1, 3, 0);
        CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK);
    }
    memset(op, 0x3f, 36);
    REC(GZ_FUND_G_LIVE, 1, 3, 0);
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK && t->f.guard_lost == 0 && t->f.stopped[0].used &&
          t->f.stopped[0].state == GZ_FUND_G_UNGUARDED && gz_fund_guard_state(&t->f, SCOPE_A, NULL) == GZ_FUND_G_UNGUARDED);
#undef REC
    free(t);
}

int main(void)
{
    test_reorg_rebury_void();
    test_void_needs();
    test_restart_mid_reorg();
    test_final();
    test_failed_watch();
    test_full_table();
    test_full_all_stopped();
    test_void_frees();
    test_host();
    test_load_refusals();
    if (g_fail) {
        fprintf(stderr, "funding_guard: %d failed\n", g_fail);
        return 1;
    }
    printf("funding_guard: ok\n");
    return 0;
}

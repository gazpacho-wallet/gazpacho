/* Unit tests of the funding engine (core/funding). */
#include "fund_test.h"

static const uint8_t SCOPE_A[32] = { 0xa1 };
static const uint8_t SCOPE_B[32] = { 0xb2 };

static gz_fund_plan_in_t plan_in(const uint8_t scope[32], int released)
{
    gz_fund_plan_in_t in;
    memset(&in, 0, sizeof in);
    memcpy(in.scope, scope, 32);
    memset(in.check, 0x33, 32);
    in.attempt = 1;
    in.amount = 802811;
    ft_script(in.script, 0x77);
    in.released = released;
    return in;
}

/* Plans, runs H1 against the plan itself, applies. Returns the plan. */
static gz_fund_plan_out_t host_fund(ft_t *t, const uint8_t scope[32], int expect_h1)
{
    gz_fund_plan_in_t in = plan_in(scope, 0);
    gz_fund_plan_out_t res;
    gz_fund_h1_in_t h;
    uint8_t acked[3] = { 1, 1, 1 }, sig[5] = { 1, 1, 1, 1, 1 }, prop[GZ_FUND_MAX_TX];
    ft_reset(t);
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &res) == GZ_OK);
    ft_after(t);
    CHECK(res.ok);
    if (!res.ok) return res;
    memcpy(prop, res.tx, res.tx_len);
    memset(&h, 0, sizeof h);
    memcpy(h.scope, scope, 32);
    h.n_members = 3; h.acked = acked; h.n_nodes = 5; h.signed_ok = sig;
    h.proposed_tx = prop; h.proposed_len = res.tx_len;
    CHECK(gz_fund_host_h1(&t->f, &h) == expect_h1);
    ft_reset(t);
    CHECK(gz_fund_host_apply(&t->f, scope, &t->out) == GZ_OK);
    ft_after(t);
    CHECK(ft_saves_first(t));
    return res;
}

static void test_fees(void)
{
    CHECK(gz_fund_fee(100, 111) == 12);
    CHECK(gz_fund_fee(100, 110) == 11);
    CHECK(gz_fund_fee(1000, 111) == 111);
    CHECK(gz_fund_fee(0, 111) == 0);
    CHECK(gz_fund_fee(100000001, 1) == UINT64_MAX);
    /* Funding of 154 vB at 0.1 sat/vB pays 16; the spend-back of 111 vB. */
    CHECK(gz_fund_replace_fee(16, 154, 111, 100) == 28);
    CHECK(gz_fund_replace_fee(16, 154, 111, 1000) == 127);
    /* Rule 6 binds when the replaced transaction pays a high rate. */
    CHECK(gz_fund_replace_fee(1000, 100, 111, 100) == 1111);
    CHECK(gz_fund_replace_fee(0, 0, 111, 100) == 12);
    CHECK(gz_fund_replace_fee(UINT64_MAX, 1, 1, 1) == UINT64_MAX);
}

static void test_tx_sizes(void)
{
    ft_in_t in;
    uint64_t amt = 1000, vs;
    uint8_t scr[1][34], tx[300], st[300];
    size_t len, base, n;
    ft_op(in.op, 1, 0);
    ft_script(scr[0], 2);
    len = ft_tx(tx, &in, 1, &amt, (const uint8_t(*)[34])scr, 1, 1);
    CHECK(gz_fund_tx_vsize(tx, len, &vs, &base) && vs == 111 && base == 94 && len == 162);
    CHECK(gz_fund_tx_strip(tx, len, st, sizeof st, &n) && n == 94);
    len = ft_tx(tx, &in, 1, &amt, (const uint8_t(*)[34])scr, 1, 0);
    CHECK(n == len && memcmp(st, tx, n) == 0);
    CHECK(gz_fund_tx_vsize(tx, len, &vs, &base) && vs == 94);
    CHECK(!gz_fund_tx_vsize(tx, len - 1, &vs, &base));
    tx[len - 1] = 0; /* still parses: the lock time's last byte */
    CHECK(gz_fund_tx_vsize(tx, len, &vs, &base));
    CHECK(!gz_fund_tx_vsize(tx, 9, &vs, &base));
    {
        /* Two inputs with witnesses: 674 weight units, 169 vB (rounded up). */
        ft_in_t two[2];
        ft_op(two[0].op, 1, 0);
        ft_op(two[1].op, 1, 1);
        len = ft_tx(tx, two, 2, &amt, (const uint8_t(*)[34])scr, 1, 1);
        CHECK(len == 269 && gz_fund_tx_vsize(tx, len, &vs, &base) && base == 135 && vs == 169);
    }
    {
        /* A count not minimally encoded (0xfd 0x01 0x00 for one input), and
         * the segwit form with every witness empty: not transactions. */
        uint8_t odd[310], seg[310];
        size_t m;
        len = ft_tx(tx, &in, 1, &amt, (const uint8_t(*)[34])scr, 1, 0);
        memcpy(odd, tx, 4);
        odd[4] = 0xfd; odd[5] = 1; odd[6] = 0;
        memcpy(odd + 7, tx + 5, len - 5);
        CHECK(gz_fund_tx_vsize(tx, len, &vs, &base) && !gz_fund_tx_vsize(odd, len + 2, &vs, &base));
        m = ft_sign_empty0(tx, len, seg);
        CHECK(!gz_fund_tx_vsize(seg, m, &vs, &base));
    }
}

static void test_init(void)
{
    gz_fund_config_t c;
    gz_ports_t p = ft_ports();
    gz_fund_t *f = (gz_fund_t *)calloc(1, sizeof *f);
    ft_hooks_t h;
    gz_fund_config_default(&c, 0);
    CHECK(c.feerate == 100 && c.incremental == 100 && c.incremental_high == 1000 && c.burial == 3 &&
          c.funding_deadline_blocks == 36 && c.mode == GZ_HOST_FUNDING_AUTO);
    CHECK(gz_fund_init(f, &c, &p) == GZ_ERR_ARGUMENT);   /* no hooks */
    c.hooks.ctx = &h; c.hooks.report = fth_report;
    CHECK(gz_fund_init(f, &c, &p) == GZ_OK);
    c.host = 1;
    CHECK(gz_fund_init(f, &c, &p) == GZ_ERR_ARGUMENT);   /* a host needs its wallet */
    c.host = 0; c.burial = 0;
    CHECK(gz_fund_init(f, &c, &p) == GZ_ERR_ARGUMENT);
    c.burial = 3; c.incremental = 2000;
    CHECK(gz_fund_init(f, &c, &p) == GZ_ERR_ARGUMENT);
    c.incremental = 100; c.mode = (gz_host_funding_t)7;
    CHECK(gz_fund_init(f, &c, &p) == GZ_ERR_ARGUMENT);
    free(f);
}

static void test_auto_live(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
    gz_event_t e = ev_tip(100);
    gz_fund_plan_out_t p;
    const gz_action_t *b;
    uint32_t until;
    CHECK(ft_ev(t, &e) == GZ_OK);
    p = host_fund(t, SCOPE_A, 0);
    CHECK(ft_count(t, GZ_ACTION_SAVE) == 1 && ft_count(t, GZ_ACTION_BROADCAST) == 1);
    CHECK(ft_count(t, GZ_ACTION_WATCH_TX) == 1 && ft_count(t, GZ_ACTION_WATCH_OUTPOINT) == 1);
    CHECK(ft_saved_state(t) == GZ_FUND_ST_BROADCAST);
    b = ft_find(t, GZ_ACTION_BROADCAST);
    CHECK(b && b->u.broadcast.tx.len > p.tx_len);
    CHECK(gz_fund_scope_state(&t->f, SCOPE_A, &until) == GZ_FUND_SCOPE_OPEN && until == 100 + 36 + 3);
    CHECK(t->f.n_watches == 2);
    e = ev_conf(p.funding.txid, 2, 101);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tick();
    CHECK(ft_ev(t, &e) == GZ_OK && t->h.n == 0);
    e = ev_conf(p.funding.txid, 3, 101);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tick();
    CHECK(ft_ev(t, &e) == GZ_OK);
    CHECK(ft_saved_state(t) == GZ_FUND_ST_LIVE);
    CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_LIVE && t->h.r[0].host == 1);
    CHECK(memcmp(t->h.r[0].funding.txid, p.funding.txid, 32) == 0);
    CHECK(t->w.forgot == 1);   /* the wallet frees its hold: the factory is live (M-1, review B of PR 101) */
    CHECK(t->w.forgot_n > 0 && t->w.forgot_spent == t->w.forgot_n);   /* every input spent (F-1) */
    CHECK(t->w.forgot_spent0 == GZ_FUND_SPENT_FUNDED);   /* kills forget-funded-untold */
    /* live: the live-funding guard keeps the funding's watch and its input's (spec/exit.md C-9), nothing given back */
    {
        gz_outpoint_t g;
        CHECK(t->h.unwatched == 0 && t->f.n_watches == 2);
        CHECK(gz_fund_guard_state(&t->f, SCOPE_A, &g) == GZ_FUND_G_LIVE && memcmp(g.txid, p.funding.txid, 32) == 0);
    }
    CHECK(gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_LIVE);
    CHECK(gz_fund_scope_state(&t->f, SCOPE_B, NULL) == GZ_FUND_SCOPE_NONE);
    {
        ft_t *u = ft_restart(t);
        CHECK(gz_fund_scope_state(&u->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_LIVE);
        CHECK(u->w.held == 0);
        free(u);
    }
    free(t);
}

static void test_plans(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
    gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
    gz_fund_plan_out_t r1, r2;
    uint8_t first_in0[36], tx1[GZ_FUND_MAX_TX];
    size_t len1;
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r1) == GZ_OK && r1.ok);
    ft_after(t);
    CHECK(ft_count(t, GZ_ACTION_SAVE) == 1);
    memcpy(tx1, r1.tx, r1.tx_len);
    len1 = r1.tx_len;
    memcpy(first_in0, tx1 + 5, 36);
    /* Nothing released: the same plan, nothing saved. */
    ft_reset(t);
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r2) == GZ_OK && r2.ok);
    CHECK(t->out.count == 0 && r2.tx_len == len1 && memcmp(r2.tx, tx1, len1) == 0 && t->w.planned == 1);
    /* Released (H11): a new plan spending input 0 of the old one. */
    in.released = 1;
    ft_reset(t);
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r2) == GZ_OK && r2.ok);
    CHECK(t->w.planned == 2 && t->w.released == 1);
    CHECK(memcmp(r2.tx + 5, first_in0, 36) == 0 && memcmp(r2.funding.txid, r1.funding.txid, 32) != 0);
    /* A wallet that does not honour the reused input: refused. */
    t->w.ignore_must = 1;
    ft_reset(t);
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r2) == GZ_OK && !r2.ok);
    /* The plan whose attempt released is saved again, marked released (M1). */
    CHECK(ft_count(t, GZ_ACTION_NOTIFY) == 1 && ft_count(t, GZ_ACTION_SAVE) == 1);
    t->w.ignore_must = 0;
    /* No coins. */
    t->w.fail_plan = 1;
    ft_reset(t);
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r2) == GZ_OK && !r2.ok);
    t->w.fail_plan = 0;
    /* The factory's output twice. */
    t->w.extra_output = 1;
    in.released = 0;
    ft_reset(t);
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r2) == GZ_OK && !r2.ok);
    t->w.extra_output = 0;
    /* A spent output that is not a witness program (H1, early). */
    t->w.legacy_prev = 1;
    ft_reset(t);
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r2) == GZ_OK && !r2.ok);
    t->w.legacy_prev = 0;
    /* A witness program shorter than two bytes. */
    for (int k = 1; k <= 2; k++) {
        t->w.tiny_prev = k;
        ft_reset(t);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r2) == GZ_OK && !r2.ok);
    }
    t->w.tiny_prev = 0;
    /* The 8,192-byte cap (item 13): 197 inputs fit, 198 do not. */
    t->w.oversize = 197;
    ft_reset(t);
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r2) == GZ_OK && r2.ok && r2.tx_len <= GZ_FUND_MAX_TX);
    ft_after(t);
    t->w.oversize = 198;
    in.released = 1;
    ft_reset(t);
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r2) == GZ_OK && !r2.ok);
    t->w.oversize = 0;
    /* A bad factory output. */
    in.script[0] = 0;
    ft_reset(t);
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r2) == GZ_OK && !r2.ok);
    CHECK(t->f.refused >= 6);
    /* A member has no plans. */
    {
        ft_t *m = ft_new(0, GZ_HOST_FUNDING_AUTO);
        CHECK(gz_fund_host_plan(&m->f, &in, &m->out, &r2) == GZ_ERR_ARGUMENT);
        free(m);
    }
    free(t);
}

static void test_h1(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
    gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
    gz_fund_plan_out_t r;
    gz_fund_h1_in_t h;
    uint8_t acked[3] = { 1, 0, 1 }, sig[2] = { 1, 1 }, prop[GZ_FUND_MAX_TX];
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r) == GZ_OK && r.ok);
    memcpy(prop, r.tx, r.tx_len);
    memset(&h, 0, sizeof h);
    memcpy(h.scope, SCOPE_A, 32);
    h.n_members = 3; h.acked = acked; h.n_nodes = 2; h.signed_ok = sig;
    h.proposed_tx = prop; h.proposed_len = r.tx_len;
    CHECK(gz_fund_host_h1(&t->f, &h) == GZ_H1_ACK_MISSING);
    acked[1] = 1;
    sig[1] = 0;
    CHECK(gz_fund_host_h1(&t->f, &h) == GZ_H1_UNSIGNED);
    sig[1] = 1;
    prop[r.tx_len - 5] ^= 1;   /* not the plan */
    CHECK(gz_fund_host_h1(&t->f, &h) == GZ_H1_TX_DIFFERS);
    prop[r.tx_len - 5] ^= 1;
    t->w.fail_sign = 1;
    CHECK(gz_fund_host_h1(&t->f, &h) == GZ_FUND_H1_SIGN);
    t->w.fail_sign = 0;
    t->w.bad_signed = 1;
    CHECK(gz_fund_host_h1(&t->f, &h) == GZ_FUND_H1_SIGNED);
    t->w.bad_signed = 0;
    t->w.empty_wit = 1;   /* an input left without a witness */
    CHECK(gz_fund_host_h1(&t->f, &h) == GZ_FUND_H1_SIGNED);
    t->w.empty_wit = 0;
    memcpy(h.scope, SCOPE_B, 32);
    CHECK(gz_fund_host_h1(&t->f, &h) == GZ_FUND_H1_NO_PLAN);
    /* Apply after a failed H1: released, nothing broadcast, the slot's end. */
    ft_reset(t);
    CHECK(gz_fund_host_apply(&t->f, SCOPE_A, &t->out) == GZ_OK);
    ft_after(t);
    CHECK(ft_count(t, GZ_ACTION_BROADCAST) == 0 && ft_saved_state(t) == GZ_FUND_ST_FAILED && t->w.released == 1);
    CHECK(gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_FAILED);
    /* Apply with no plan: the composite's bug. */
    ft_reset(t);
    CHECK(gz_fund_host_apply(&t->f, SCOPE_B, &t->out) == GZ_ERR_ARGUMENT);
    /* A plan dropped by a lobby that ended. */
    in = plan_in(SCOPE_B, 0);
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r) == GZ_OK && r.ok);
    ft_reset(t);
    CHECK(gz_fund_host_drop(&t->f, SCOPE_B, &t->out) == GZ_OK && ft_saved_state(t) == GZ_FUND_ST_FAILED);
    CHECK(t->w.released == 2);
    ft_reset(t);
    CHECK(gz_fund_host_drop(&t->f, SCOPE_B, &t->out) == GZ_OK && t->out.count == 0);
    free(t);
}

static gz_event_t cmd_confirm(const uint8_t scope[32], uint16_t code, uint8_t *buf, int with_scope)
{
    size_t at = 0;
    uint8_t c[2];
    gz_event_t e;
    gz_put_u16(c, code);
    gz_rec_put(buf, 256, &at, GZ_CMD_REC_REQUEST_ID, (const uint8_t *)"r1", 2);
    gz_rec_put(buf, 256, &at, GZ_CMD_REC_COMMAND, c, 2);
    if (with_scope) gz_rec_put(buf, 256, &at, 12, scope, 32);
    memset(&e, 0, sizeof e);
    e.kind = GZ_EVENT_USER_COMMAND;
    e.u.user.bytes.data = buf;
    e.u.user.bytes.len = at;
    return e;
}

static int result_status(const ft_t *t)
{
    const gz_action_t *a = NULL;
    gz_bytes_t v;
    for (size_t i = 0; i < t->out.count; i++)
        if (t->out.slots[i].kind == GZ_ACTION_NOTIFY && t->out.slots[i].u.notify.code == GZ_NOTIFY_COMMAND_RESULT)
            a = &t->out.slots[i];
    if (!a || gz_rec_find(a->u.notify.bytes, GZ_RESULT_REC_STATUS, &v) != 1 || v.len != 2) return -1;
    return gz_get_u16(v.data);
}

static void test_confirm(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_CONFIRM), *u;
    gz_event_t e = ev_tip(200);
    uint8_t buf[256];
    CHECK(ft_ev(t, &e) == GZ_OK);
    host_fund(t, SCOPE_A, 0);
    CHECK(ft_count(t, GZ_ACTION_BROADCAST) == 0 && ft_saved_state(t) == GZ_FUND_ST_AWAITING);
    CHECK(ft_count(t, GZ_ACTION_NOTIFY) == 1 && t->w.signed_n == 0);
    /* The notice survives a restart, and the coins are held again. */
    u = ft_restart(t);
    CHECK(u->w.held == 1);
    free(t);
    t = u;
    e = ev_tip(201);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = cmd_confirm(SCOPE_B, GZ_CMD_FUNDING_CONFIRM, buf, 1);
    CHECK(ft_ev(t, &e) == GZ_OK && result_status(t) == 404);
    e = cmd_confirm(SCOPE_A, GZ_CMD_FUNDING_CONFIRM, buf, 0);
    CHECK(ft_ev(t, &e) == GZ_OK && result_status(t) == 400);
    e = cmd_confirm(SCOPE_A, 0x0399, buf, 1);
    CHECK(ft_ev(t, &e) == GZ_OK && result_status(t) == 404);
    t->w.fail_sign = 1;
    e = cmd_confirm(SCOPE_A, GZ_CMD_FUNDING_CONFIRM, buf, 1);
    CHECK(ft_ev(t, &e) == GZ_OK && result_status(t) == 503 && ft_count(t, GZ_ACTION_BROADCAST) == 0);
    t->w.fail_sign = 0;
    t->w.bad_signed = 1;   /* signed bytes that are not the plan */
    e = cmd_confirm(SCOPE_A, GZ_CMD_FUNDING_CONFIRM, buf, 1);
    CHECK(ft_ev(t, &e) == GZ_OK && result_status(t) == 503 && ft_count(t, GZ_ACTION_BROADCAST) == 0);
    t->w.bad_signed = 0;
    e = cmd_confirm(SCOPE_A, GZ_CMD_FUNDING_CONFIRM, buf, 1);
    CHECK(ft_ev(t, &e) == GZ_OK && result_status(t) == 200);
    CHECK(ft_count(t, GZ_ACTION_BROADCAST) == 1 && ft_saved_state(t) == GZ_FUND_ST_BROADCAST && ft_saves_first(t));
    e = cmd_confirm(SCOPE_A, GZ_CMD_FUNDING_CONFIRM, buf, 1);
    CHECK(ft_ev(t, &e) == GZ_OK && result_status(t) == 409);
    /* A command without a request id is dropped. */
    {
        gz_event_t z;
        memset(&z, 0, sizeof z);
        z.kind = GZ_EVENT_USER_COMMAND;
        CHECK(ft_ev(t, &z) == GZ_OK && t->out.count == 0);
    }
    free(t);
}

/* Runs ticks until nothing is due; returns the number of steps that did something. */
static int drain(ft_t *t)
{
    int n = 0;
    for (int i = 0; i < 40; i++) {
        gz_event_t e = ev_tick();
        CHECK(ft_ev(t, &e) == GZ_OK);
        if (ft_find(t, GZ_ACTION_SET_TIMER) == NULL) break;
        if (t->out.count > 1) n++;
    }
    return n;
}

static void test_confirm_deadline(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_CONFIRM);
    gz_event_t e = ev_tip(300);
    const gz_action_t *b;
    CHECK(ft_ev(t, &e) == GZ_OK);
    host_fund(t, SCOPE_A, 0);
    e = ev_tip(300 + 36);   /* the deadline: the tip at the plan + 36 */
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 0);
    e = ev_tip(300 + 37);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tick();
    CHECK(ft_ev(t, &e) == GZ_OK);
    CHECK(ft_saved_state(t) == GZ_FUND_ST_ABANDONED && ft_saves_first(t));
    CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_ABANDONED && t->h.r[0].cancel_reason == 4);
    b = ft_find(t, GZ_ACTION_BROADCAST);
    /* Never signed: nothing to replace, the ordinary rate (12 sat on 111 vB). */
    CHECK(b && t->w.last_sb_fee == 12);
    free(t);
}

/* What an end keeps of whether its funding ever went out (the host's recovery frees a dead lobby's place by it,
 * core/node/fundslot.c gz_fd_host_over), in the run that ends it and in one that reads the journal. */
static int end_sent(ft_t *t, int state)
{
    ft_t *u = ft_restart(t);
    const gz_fund_ended_t *e = &t->f.ended[0], *r = &u->f.ended[0];
    int sent = e->sent;
    CHECK(t->f.n_ended == 1 && u->f.n_ended == 1 && e->state == state && r->state == state && r->sent == sent);
    free(u);
    return sent;
}

static void test_end_sent(void)
{
    for (int confirm = 0; confirm < 2; confirm++) {          /* given up at the deadline, its spend-back buried: Dead */
        ft_t *t = ft_new(1, confirm ? GZ_HOST_FUNDING_CONFIRM : GZ_HOST_FUNDING_AUTO);
        gz_event_t e = ev_tip(300);
        uint8_t in0[36], sb[32];
        CHECK(ft_ev(t, &e) == GZ_OK);
        host_fund(t, SCOPE_A, 0);
        e = ev_tip(300 + 39);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_tick();
        CHECK(ft_ev(t, &e) == GZ_OK && ft_saved_state(t) == GZ_FUND_ST_ABANDONED && t->f.fac[0].sb_len != 0);
        memcpy(in0, t->f.fac[0].in0, 36);
        memcpy(sb, t->f.fac[0].sb_txid, 32);
        e = ev_spent(in0, sb, 3);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_tick();
        CHECK(ft_ev(t, &e) == GZ_OK);
        CHECK(end_sent(t, GZ_FUND_ST_DEAD) == !confirm);      /* kills end-sent-never, end-sent-dead */
        free(t);
    }
    {                                                         /* signed in memory for H1, then dropped: it never left */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_event_t e = ev_tip(300);
        gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
        gz_fund_plan_out_t res;
        gz_fund_h1_in_t h;
        uint8_t acked[3] = { 1, 1, 1 }, sig[5] = { 1, 1, 1, 1, 1 }, prop[GZ_FUND_MAX_TX];
        CHECK(ft_ev(t, &e) == GZ_OK);
        ft_reset(t);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &res) == GZ_OK && res.ok);
        ft_after(t);
        memcpy(prop, res.tx, res.tx_len);
        memset(&h, 0, sizeof h);
        memcpy(h.scope, SCOPE_A, 32);
        h.n_members = 3; h.acked = acked; h.n_nodes = 5; h.signed_ok = sig;
        h.proposed_tx = prop; h.proposed_len = res.tx_len;
        CHECK(gz_fund_host_h1(&t->f, &h) == GZ_H1_OK && t->f.fac[0].signed_len != 0);
        ft_reset(t);
        CHECK(gz_fund_host_drop(&t->f, SCOPE_A, &t->out) == GZ_OK);
        ft_after(t);
        CHECK(end_sent(t, GZ_FUND_ST_FAILED) == 0);           /* kills end-sent-memory */
        free(t);
    }
    {                                     /* never confirmed here, yet buried: its keys signed it elsewhere, it went out */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_CONFIRM);
        gz_event_t e = ev_tip(300);
        uint8_t id[32];
        CHECK(ft_ev(t, &e) == GZ_OK);
        host_fund(t, SCOPE_A, 0);
        memcpy(id, t->f.fac[0].funding.txid, 32);
        e = ev_tip(300 + 37);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_tick();
        CHECK(ft_ev(t, &e) == GZ_OK && ft_saved_state(t) == GZ_FUND_ST_ABANDONED && t->f.fac[0].signed_len == 0);
        e = ev_conf(id, 3, 301 + 37);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_tip(300 + 40);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_tick();
        CHECK(ft_ev(t, &e) == GZ_OK);
        CHECK(end_sent(t, GZ_FUND_ST_LIVE_LATE) == 1);        /* kills end-sent-live-late */
        free(t);
    }
    {                                     /* an end that went out, then a later one of the same lobby that did not */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO), *u;
        gz_event_t e = ev_tip(300);
        uint8_t in0[36], sb[32];
        CHECK(ft_ev(t, &e) == GZ_OK);
        host_fund(t, SCOPE_A, 0);
        e = ev_tip(300 + 39);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_tick();
        CHECK(ft_ev(t, &e) == GZ_OK && t->f.fac[0].sb_len != 0);
        memcpy(in0, t->f.fac[0].in0, 36);
        memcpy(sb, t->f.fac[0].sb_txid, 32);
        e = ev_spent(in0, sb, 3);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_tick();
        CHECK(ft_ev(t, &e) == GZ_OK && t->f.n_ended == 1 && t->f.ended[0].sent == 1);
        for (int k = 0; k < 2; k++) {
            gz_fund_plan_in_t in = plan_in(k ? SCOPE_A : SCOPE_B, 0);
            gz_fund_plan_out_t res;
            ft_reset(t);
            CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &res) == GZ_OK && res.ok);
            ft_after(t);
            ft_reset(t);
            CHECK(gz_fund_host_drop(&t->f, k ? SCOPE_A : SCOPE_B, &t->out) == GZ_OK);
            ft_after(t);
        }
        u = ft_restart(t);
        for (int k = 0; k < 2; k++) {
            const gz_fund_t *f = k ? &u->f : &t->f;
            CHECK(f->n_ended == 3 && f->ended[1].state == GZ_FUND_ST_FAILED && f->ended[2].state == GZ_FUND_ST_FAILED);
            CHECK(f->ended[1].sent == 0);                     /* another lobby's word is its own: kills end-sent-any-lobby */
            CHECK(f->ended[2].sent == 1);                     /* kills end-sent-forgotten */
        }
        free(u);
        free(t);
    }
}

static void test_abandon_replace(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
    gz_event_t e = ev_tip(400);
    gz_fund_plan_out_t p;
    uint8_t in0[36], sb_txid[32];
    gz_fund_factory_t *x;
    uint64_t ffee, fvs;
    CHECK(ft_ev(t, &e) == GZ_OK);
    p = host_fund(t, SCOPE_A, 0);
    memcpy(in0, p.tx + 5, 36);
    x = &t->f.fac[0];
    /* The funding seen in the mempool. */
    e = ev_spent(in0, p.funding.txid, 0);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tip(400 + 39);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tick();
    CHECK(ft_ev(t, &e) == GZ_OK);
    CHECK(ft_saved_state(t) == GZ_FUND_ST_ABANDONED && t->h.n == 1 && ft_saves_first(t));
    CHECK(gz_fund_tx_vsize(x->signed_tx, x->signed_len, &fvs, NULL));
    ffee = 2u * 600000u - 802811u - (2u * 600000u - 802811u - 200u);
    CHECK(ffee == 200);
    CHECK(t->w.last_sb_fee == gz_fund_replace_fee(200, fvs, 111, 100));
    CHECK(x->sb_escalated == 1);
    memcpy(sb_txid, x->sb_txid, 32);
    /* Refused (a 28.x or 29.0 server): the higher increment, once. */
    e = ev_bres(sb_txid, GZ_BROADCAST_REFUSED);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tick();
    CHECK(ft_ev(t, &e) == GZ_OK);
    CHECK(t->w.last_sb_fee == gz_fund_replace_fee(200, fvs, 111, 1000) && x->sb_escalated == 2);
    CHECK(ft_saves_first(t));   /* the escalated spend-back saved before it is sent */
    CHECK(ft_count(t, GZ_ACTION_BROADCAST) == 1 && ft_saved_state(t) == GZ_FUND_ST_ABANDONED);
    memcpy(sb_txid, x->sb_txid, 32);
    e = ev_bres(sb_txid, GZ_BROADCAST_REFUSED);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tick();
    CHECK(ft_ev(t, &e) == GZ_OK && ft_count(t, GZ_ACTION_BROADCAST) == 0 && x->sb_escalated == 2);
    /* A restart keeps the spend-back and sends it again. */
    {
        ft_t *u = ft_restart(t);
        CHECK(u->f.fac[0].used && u->f.fac[0].sb_len == x->sb_len && u->f.fac[0].sb_escalated == 2);
        CHECK(memcmp(u->f.fac[0].sb_txid, x->sb_txid, 32) == 0);
        /* and the wallet is shown it, so its change raises the mark (B2-3, review B of PR 93) */
        CHECK(u->w.noted == 1 && u->w.noted_tag == 0xee);
        free(u);
    }
    /* The spend-back buried: Dead, nothing more reported. */
    e = ev_spent(in0, sb_txid, 3);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tick();
    CHECK(ft_ev(t, &e) == GZ_OK);
    CHECK(ft_saved_state(t) == GZ_FUND_ST_DEAD && t->h.n == 1 && t->f.n_watches == 0);
    CHECK(gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_DEAD);
    /* dead: only the input spent elsewhere (the spend-back's) is told spent (F-1) */
    CHECK(t->w.forgot == 1 && t->w.forgot_n >= 1 && t->w.forgot_spent == 1 && t->w.forgot_spent0 == GZ_FUND_SPENT_BACK);   /* kills forget-back-untold */
    free(t);
}

static void test_abandon_unseen_then_late(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
    gz_event_t e = ev_tip(500);
    gz_fund_plan_out_t p;
    gz_fund_factory_t *x;
    CHECK(ft_ev(t, &e) == GZ_OK);
    p = host_fund(t, SCOPE_A, 0);
    x = &t->f.fac[0];
    e = ev_tip(539);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tick();
    CHECK(ft_ev(t, &e) == GZ_OK);
    CHECK(t->w.last_sb_fee == 12 && x->sb_escalated == 0);   /* never seen: the ordinary rate */
    e = ev_bres(x->sb_txid, GZ_BROADCAST_REFUSED);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tick();
    CHECK(ft_ev(t, &e) == GZ_OK && x->sb_escalated == 1);
    /* The funding buried first: live after all, funded late. */
    e = ev_conf(p.funding.txid, 3, 540);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tick();
    CHECK(ft_ev(t, &e) == GZ_OK);
    CHECK(ft_saved_state(t) == GZ_FUND_ST_LIVE_LATE && t->h.n == 2 && t->h.r[1].kind == GZ_FUND_R_FUNDED_LATE);
    CHECK(gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_LIVE);
    free(t);
}

static void test_host_dead_and_reorg(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
    gz_event_t e = ev_tip(600);
    gz_fund_plan_out_t p, q;
    uint8_t in0[36], other[32];
    memset(other, 0x99, 32);
    CHECK(ft_ev(t, &e) == GZ_OK);
    t->w.n_in = 3;
    p = host_fund(t, SCOPE_A, 0);
    t->w.n_in = 0;
    q = host_fund(t, SCOPE_B, 0);
    memcpy(in0, p.tx + 5, 36);
    /* Reorganised away before burial: not live. */
    e = ev_conf(q.funding.txid, 2, 601);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_conf(q.funding.txid, 0, 0);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_conf(q.funding.txid, 1, 603);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 0);
    e = ev_conf(q.funding.txid, 3, 601);   /* buried, then reorganised away before the tick */
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_conf(q.funding.txid, 0, 0);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 0);
    /* Input 0 spent elsewhere, 0 then 3 confirmations. */
    e = ev_spent(in0, other, 0);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 0);
    e = ev_spent(in0, other, 3);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_DEAD && t->h.r[0].cancel_reason == 4);
    CHECK(memcmp(t->h.r[0].scope, SCOPE_A, 32) == 0);
    /* the wallet is told of each input what the engine knows: spent by a transaction not its own; not spent; not watched */
    CHECK(t->w.forgot == 1 && t->w.forgot_n == 3 && t->w.forgot_word[0] == GZ_FUND_SPENT_ELSEWHERE);
    CHECK(t->w.forgot_word[1] == GZ_FUND_SPENT_NOT && t->w.forgot_word[2] == GZ_FUND_SPENT_UNSEEN);   /* kills forget-unseen-untold */
    /* Both due at once: one change per tick. */
    e = ev_conf(q.funding.txid, 3, 603);
    CHECK(ft_ev(t, &e) == GZ_OK);
    CHECK(drain(t) == 1 && t->h.n == 2 && t->h.r[1].kind == GZ_FUND_R_LIVE);
    free(t);
}

/* What the wallet returns is checked: the spend-back spends the chosen
 * input, does not pay the factory and pays exactly the fee asked; a plan has
 * one spent output per input. A fault: nothing broadcast, the factory still
 * Abandoned (or the plan refused). */
static void test_wallet_checked(void)
{
    for (int k = 0; k < 4; k++) {
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_event_t e = ev_tip(900);
        CHECK(ft_ev(t, &e) == GZ_OK);
        host_fund(t, SCOPE_A, 0);
        t->w.sb_other_input = k == 1;
        t->w.sb_to_factory = k == 2;
        t->w.sb_fee_off = k == 3;
        e = ev_tip(900 + 39);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_tick();
        CHECK(ft_ev(t, &e) == GZ_OK);
        CHECK(ft_saved_state(t) == GZ_FUND_ST_ABANDONED && t->h.n == 1);
        /* k 0, the wallet's own: one spend-back. */
        CHECK(ft_count(t, GZ_ACTION_BROADCAST) == (k == 0 ? 1u : 0u) && (t->f.fac[0].sb_len != 0) == (k == 0));
        free(t);
    }
    {
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
        gz_fund_plan_out_t r;
        t->w.extra_prev = 1;
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r) == GZ_OK && !r.ok && t->w.released == 1);
        free(t);
    }
    /* An output nobody agreed (M2), the factory's output twice in two
     * outputs, or a second output that is not P2TR: refused. (A funding
     * with no change is accepted since P9: test_no_change_plan.) */
    for (int k = 0; k < 3; k++) {
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
        gz_fund_plan_out_t r;
        t->w.third_output = k == 0;
        t->w.factory_twice = k == 1;
        t->w.p2wsh_change = k == 2;
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r) == GZ_OK && !r.ok && t->w.released == 1);
        free(t);
    }
    {   /* the factory's output alone, but not output 0 cannot happen; the
         * factory's output missing from a one-output funding: refused */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
        gz_fund_plan_out_t r;
        t->w.no_change = 1;
        t->w.factory_at_1 = 1;   /* output 0 is the change, and the only output */
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r) == GZ_OK && !r.ok && t->w.released == 1);
        free(t);
    }
}

/* Owner decision 17c (safety-rule.md H16, Slice 1.5 P9): a funding with no
 * change, the factory's output alone, is a valid host choice. It is planned,
 * passes H1, is broadcast, and goes live at burial for the host; its
 * spend-back at the deadline is still input 0 back to the wallet. */
static void test_no_change_plan(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
    gz_event_t e = ev_tip(100);
    gz_fund_plan_out_t p;
    gz_tx_info_t info;
    uint64_t amt;
    const uint8_t *scr;
    size_t sl;
    uint8_t want[34];
    CHECK(ft_ev(t, &e) == GZ_OK);
    t->w.no_change = 1;
    p = host_fund(t, SCOPE_A, 0);
    CHECK(p.ok && p.funding.vout == 0);
    CHECK(gz_tx_parse(p.tx, p.tx_len, &info) && info.n_out == 1);
    ft_script(want, 0x77);
    CHECK(gz_tx_output(p.tx, p.tx_len, &info, 0, &amt, &scr, &sl) && amt == 802811 && sl == 34 &&
          memcmp(scr, want, 34) == 0);
    CHECK(ft_count(t, GZ_ACTION_BROADCAST) == 1 && ft_saved_state(t) == GZ_FUND_ST_BROADCAST);
    e = ev_tip(103);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_conf(p.funding.txid, 3, 101);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_LIVE && t->h.r[0].host == 1);
    free(t);
    /* not confirmed: abandoned at the deadline, input 0 spent back */
    t = ft_new(1, GZ_HOST_FUNDING_AUTO);
    e = ev_tip(900);
    CHECK(ft_ev(t, &e) == GZ_OK);
    t->w.no_change = 1;
    p = host_fund(t, SCOPE_A, 0);
    CHECK(p.ok);
    e = ev_tip(900 + 39);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tick();
    CHECK(ft_ev(t, &e) == GZ_OK);
    CHECK(ft_saved_state(t) == GZ_FUND_ST_ABANDONED && t->h.n == 1);
    CHECK(ft_count(t, GZ_ACTION_BROADCAST) == 1 && t->f.fac[0].sb_len != 0 && t->w.last_sb_index == 0);
    free(t);
}

/* A member's verdict is the same for every funding shape the host may
 * choose (owner decision 17c, refinement: C1 reads only the factory's
 * output): the factory's output alone, with change, and with a further host
 * output. Each goes live at burial, watching the same inputs. */
static void test_member_shapes(void)
{
    for (int k = 0; k < 3; k++) {
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        gz_fund_acked_in_t a;
        ft_in_t ins[2];
        uint64_t amts[3] = { 802811, 5000, 330 };
        uint8_t scr[3][34], tx[400];
        size_t len;
        gz_event_t e;
        uint32_t until;
        memset(&a, 0, sizeof a);
        memcpy(a.scope, SCOPE_A, 32);
        ft_op(ins[0].op, 0x40, 0);
        ft_op(ins[1].op, 0x41, 1);
        ft_script(scr[0], 0x77);
        ft_script(scr[1], 0xcc);
        ft_script(scr[2], 0xce);
        len = ft_tx(tx, ins, 2, amts, (const uint8_t(*)[34])scr, (size_t)k + 1, 0);
        a.funding_tx = tx;
        a.funding_tx_len = len;
        gz_tx_txid(tx, len, a.funding.txid);
        a.amount = 802811;
        memcpy(a.script, scr[0], 34);
        a.ack_tip = 1000;
        a.end_height = 1180;
        a.own_depth = 2;
        a.whole_tree = 1;
        a.exit = gz_exit_signet();
        a.deadline_blocks = 36;
        a.has_tree = 1;
        memset(a.tree_digest, 0x40, 32);
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        ft_after(t);
        CHECK(ft_saved_state(t) == GZ_FUND_ST_ACKED && t->f.n_watches == 3);
        CHECK(gz_fund_scope_state(&t->f, SCOPE_A, &until) == GZ_FUND_SCOPE_OPEN && until == 1000 + 36 + 3);
        e = ev_tip(1005);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_conf(a.funding.txid, 3, 1003);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_LIVE && t->h.r[0].host == 0);
        free(t);
    }
}

/* The speed-up setting, the warning and the waiting status (owner decision
 * 17c; Slice 1.5 P9): pure rules, each at its boundaries. */
static void test_speedup_rules(void)
{
    uint32_t n = 99, m = 99;
    /* a handle wanted: Always and Never at any rate; Auto up to 1 sat/vB inclusive */
    CHECK(gz_fund_handle_wanted(GZ_FUND_SPEEDUP_ALWAYS, 100) == 1);
    CHECK(gz_fund_handle_wanted(GZ_FUND_SPEEDUP_ALWAYS, 50000) == 1);
    CHECK(gz_fund_handle_wanted(GZ_FUND_SPEEDUP_NEVER, 100) == 0);
    CHECK(gz_fund_handle_wanted(GZ_FUND_SPEEDUP_NEVER, 1) == 0);
    CHECK(gz_fund_handle_wanted(GZ_FUND_SPEEDUP_AUTO, 100) == 1);
    CHECK(gz_fund_handle_wanted(GZ_FUND_SPEEDUP_AUTO, 1000) == 1);
    CHECK(gz_fund_handle_wanted(GZ_FUND_SPEEDUP_AUTO, 1001) == 0);
    CHECK(gz_fund_handle_wanted(GZ_FUND_SPEEDUP_AUTO, 1) == 1);
    /* an unknown setting fails closed: a handle wanted */
    CHECK(gz_fund_handle_wanted((gz_fund_speedup_t)3, 50000) == 1);
    CHECK(gz_fund_handle_wanted((gz_fund_speedup_t)-1, 50000) == 1);
    /* names, both ways */
    CHECK(gz_fund_speedup_parse("auto") == GZ_FUND_SPEEDUP_AUTO && gz_fund_speedup_parse("always") == GZ_FUND_SPEEDUP_ALWAYS &&
          gz_fund_speedup_parse("never") == GZ_FUND_SPEEDUP_NEVER);
    CHECK((int)gz_fund_speedup_parse("Auto") == -1 && (int)gz_fund_speedup_parse("") == -1 &&
          (int)gz_fund_speedup_parse(NULL) == -1 && (int)gz_fund_speedup_parse("neverx") == -1);
    CHECK(strcmp(gz_fund_speedup_name(GZ_FUND_SPEEDUP_AUTO), "auto") == 0 &&
          strcmp(gz_fund_speedup_name(GZ_FUND_SPEEDUP_ALWAYS), "always") == 0 &&
          strcmp(gz_fund_speedup_name(GZ_FUND_SPEEDUP_NEVER), "never") == 0 &&
          strcmp(gz_fund_speedup_name((gz_fund_speedup_t)5), "unknown") == 0);
    /* the warning: no handle, and the rate at most twice the higher of the
     * floor and the servers' minimum */
    CHECK(gz_fund_stuck_warning(0, 0, 100, 100, 0) == 1);
    CHECK(gz_fund_stuck_warning(0, 0, 200, 100, 0) == 1);
    CHECK(gz_fund_stuck_warning(0, 0, 201, 100, 0) == 0);
    CHECK(gz_fund_stuck_warning(0, 0, 201, 100, 101) == 1);    /* the servers' minimum is the higher */
    CHECK(gz_fund_stuck_warning(0, 0, 2000, 100, 1000) == 1);
    CHECK(gz_fund_stuck_warning(0, 0, 2001, 1000, 100) == 0);  /* the floor is the higher */
    CHECK(gz_fund_stuck_warning(0, 0, 2000, 1000, 100) == 1);
    CHECK(gz_fund_stuck_warning(0, 1, 100, 100, 1000) == 0);   /* a handle: never */
    /* a handle wanted and none left: warned at any rate, the servers aside (review B of PR 156, M-2) */
    CHECK(gz_fund_stuck_warning(1, 0, 50000, 100, 0) == 1);
    CHECK(gz_fund_stuck_warning(1, 0, 201, 100, 0) == 1);
    CHECK(gz_fund_stuck_warning(1, 1, 50000, 100, 0) == 0);   /* wanted, and there: never */
    CHECK(gz_fund_stuck_warning(1, 1, 100, 100, 1000) == 0);
    CHECK(gz_fund_stuck_warning(0, 0, 50, 100, 0) == 1);       /* below the floor too */
    CHECK(gz_fund_stuck_warning(0, 0, UINT64_MAX, 100, UINT64_MAX) == 1);   /* no wrap */
    CHECK(gz_fund_stuck_warning(0, 0, UINT64_MAX - 1, 100, UINT64_MAX / 2) == 1);   /* exactly twice */
    CHECK(gz_fund_stuck_warning(0, 0, UINT64_MAX, 100, UINT64_MAX / 2) == 0);       /* one above */
    CHECK(gz_fund_stuck_warning(0, 0, 201, 0, 0) == 0 && gz_fund_stuck_warning(0, 0, 0, 0, 0) == 1);
    /* the waiting status: N from the ack's tip, M to the deadline (ack tip + 36) */
    CHECK(gz_fund_wait_level(1000, 1000, 1036, &n, &m) == GZ_FUND_WAIT_OK && n == 0 && m == 36);
    CHECK(gz_fund_wait_level(1006, 1000, 1036, &n, &m) == GZ_FUND_WAIT_OK && n == 6 && m == 30);
    CHECK(gz_fund_wait_level(1007, 1000, 1036, &n, &m) == GZ_FUND_WAIT_AMBER && n == 7 && m == 29);
    CHECK(gz_fund_wait_level(1029, 1000, 1036, &n, &m) == GZ_FUND_WAIT_AMBER && n == 29 && m == 7);
    CHECK(gz_fund_wait_level(1030, 1000, 1036, &n, &m) == GZ_FUND_WAIT_RED && n == 30 && m == 6);
    CHECK(gz_fund_wait_level(1036, 1000, 1036, &n, &m) == GZ_FUND_WAIT_RED && n == 36 && m == 0);
    CHECK(gz_fund_wait_level(1040, 1000, 1036, &n, &m) == GZ_FUND_WAIT_RED && n == 40 && m == 0);
    CHECK(gz_fund_wait_level(990, 1000, 1036, &n, &m) == GZ_FUND_WAIT_OK && n == 0 && m == 46);   /* tip behind: N is 0 */
    /* a short deadline: red before amber */
    CHECK(gz_fund_wait_level(100, 100, 105, &n, &m) == GZ_FUND_WAIT_RED && n == 0 && m == 5);
    CHECK(gz_fund_wait_level(100, 100, 106, &n, &m) == GZ_FUND_WAIT_RED && m == 6);
    CHECK(gz_fund_wait_level(100, 100, 107, &n, &m) == GZ_FUND_WAIT_OK && m == 7);
    CHECK(gz_fund_wait_level(100, 100, 107, NULL, NULL) == GZ_FUND_WAIT_OK);
}

/* H11 across a refused plan (review A of PR 56, M1): the released plan is
 * kept, held again and saved marked; every later plan of the scope spends its
 * input 0, with and without a restart, and its outpoint is never reused. */
static void test_must_kept(void)
{
    for (int restart = 0; restart <= 1; restart++) {
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
        gz_fund_plan_out_t r1, r2, r3;
        uint8_t in0[36], txid1[32];
        gz_event_t e = ev_tip(50);
        int held;
        CHECK(ft_ev(t, &e) == GZ_OK);
        ft_reset(t);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r1) == GZ_OK && r1.ok);
        ft_after(t);
        memcpy(in0, r1.tx + 5, 36);
        memcpy(txid1, r1.funding.txid, 32);
        /* Released, and the next plan fails: the old plan is adopted again
         * and saved, marked released. */
        in.released = 1;
        t->w.fail_plan = 1;
        held = t->w.held;
        ft_reset(t);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r2) == GZ_OK && !r2.ok);
        ft_after(t);
        CHECK(t->w.held == held + 1 && ft_count(t, GZ_ACTION_SAVE) == 1);
        t->w.fail_plan = 0;
        if (restart) {
            ft_t *u = ft_restart(t);
            free(t);
            t = u;
        }
        /* The next attempt released nothing itself: still a new plan, on
         * input 0 of the released one. */
        in.released = 0;
        ft_reset(t);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r2) == GZ_OK && r2.ok);
        ft_after(t);
        CHECK(memcmp(r2.funding.txid, txid1, 32) != 0 && memcmp(r2.tx + 5, in0, 36) == 0);
        /* That plan, not released, serves again as it is. */
        ft_reset(t);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r3) == GZ_OK && r3.ok &&
              memcmp(r3.funding.txid, r2.funding.txid, 32) == 0 && t->out.count == 0);
        free(t);
    }
    {
        /* The coin that must be spent is input 0, not another input (L2);
         * the refused plan's predecessor is held again by the wallet. */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
        gz_fund_plan_out_t r;
        int held;
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r) == GZ_OK && r.ok);
        in.released = 1;
        t->w.must_at_1 = 1;
        held = t->w.held;
        ft_reset(t);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r) == GZ_OK && !r.ok && t->w.held == held + 1);
        free(t);
    }
    {
        /* The amount changed, nothing released: a new plan, not the old one. */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_fund_plan_in_t in = plan_in(SCOPE_B, 0);
        gz_fund_plan_out_t a1, a2;
        uint8_t id1[32];
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &a1) == GZ_OK && a1.ok);
        memcpy(id1, a1.funding.txid, 32);
        in.amount += 1;
        ft_reset(t);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &a2) == GZ_OK && a2.ok);
        CHECK(memcmp(a2.funding.txid, id1, 32) != 0 && t->w.planned == 2);
        free(t);
    }
}

/* The host's deadline is its tip at the plan + 36 (review A of PR 56, M3):
 * a burial by it is Live; a later one is Abandoned, with no spend-back, then
 * funded late. */
static void test_deadline_basis(void)
{
    for (int late = 0; late <= 1; late++) {
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_event_t e = ev_tip(1000);
        gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
        gz_fund_plan_out_t p;
        gz_fund_h1_in_t h;
        uint8_t acked[3] = { 1, 1, 1 }, sig[5] = { 1, 1, 1, 1, 1 }, prop[GZ_FUND_MAX_TX];
        uint32_t until;
        CHECK(ft_ev(t, &e) == GZ_OK);
        ft_reset(t);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &p) == GZ_OK && p.ok);
        ft_after(t);
        memcpy(prop, p.tx, p.tx_len);
        e = ev_tip(1005);   /* the round takes five blocks */
        CHECK(ft_ev(t, &e) == GZ_OK);
        memset(&h, 0, sizeof h);
        memcpy(h.scope, SCOPE_A, 32);
        h.n_members = 3; h.acked = acked; h.n_nodes = 5; h.signed_ok = sig;
        h.proposed_tx = prop; h.proposed_len = p.tx_len;
        CHECK(gz_fund_host_h1(&t->f, &h) == 0);
        ft_reset(t);
        CHECK(gz_fund_host_apply(&t->f, SCOPE_A, &t->out) == GZ_OK);
        ft_after(t);
        CHECK(t->f.fac[0].deadline == 1036);
        CHECK(gz_fund_scope_state(&t->f, SCOPE_A, &until) == GZ_FUND_SCOPE_OPEN && until == 1039);
        /* Buried at 1036 (on time) or at 1037 (late). */
        e = ev_conf(p.funding.txid, 3, (uint32_t)(1034 + late));
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_tip((uint32_t)(1036 + late));
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_tick();
        CHECK(ft_ev(t, &e) == GZ_OK);
        if (!late) {
            CHECK(ft_saved_state(t) == GZ_FUND_ST_LIVE && t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_LIVE);
        } else {
            CHECK(ft_saved_state(t) == GZ_FUND_ST_ABANDONED && ft_count(t, GZ_ACTION_BROADCAST) == 0);
            CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_ABANDONED && t->w.sb_n == 0);
            drain(t);
            CHECK(t->h.n == 2 && t->h.r[1].kind == GZ_FUND_R_FUNDED_LATE);
            CHECK(gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_LIVE);
        }
        free(t);
    }
}

/* A restart between the plan and the outcome keeps the plan's tip as the
 * deadline's basis. */
static void test_deadline_after_restart(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO), *u;
    gz_event_t e = ev_tip(1000);
    gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
    gz_fund_plan_out_t p;
    gz_fund_h1_in_t h;
    uint8_t acked[3] = { 1, 1, 1 }, sig[5] = { 1, 1, 1, 1, 1 }, prop[GZ_FUND_MAX_TX];
    CHECK(ft_ev(t, &e) == GZ_OK);
    ft_reset(t);
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &p) == GZ_OK && p.ok);
    ft_after(t);
    memcpy(prop, p.tx, p.tx_len);
    u = ft_restart(t);
    free(t);
    e = ev_tip(1005);
    CHECK(ft_ev(u, &e) == GZ_OK);
    memset(&h, 0, sizeof h);
    memcpy(h.scope, SCOPE_A, 32);
    h.n_members = 3; h.acked = acked; h.n_nodes = 5; h.signed_ok = sig;
    h.proposed_tx = prop; h.proposed_len = p.tx_len;
    CHECK(gz_fund_host_h1(&u->f, &h) == 0);
    ft_reset(u);
    CHECK(gz_fund_host_apply(&u->f, SCOPE_A, &u->out) == GZ_OK);
    ft_after(u);
    CHECK(u->f.fac[0].used && u->f.fac[0].deadline == 1036);
    free(u);
}

/* No tip known at the plan or at the outcome: the deadline comes from the
 * first tip, is saved and is kept to. */
static void test_deadline_pending(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
    gz_event_t e;
    host_fund(t, SCOPE_A, 0);
    CHECK(t->f.fac[0].deadline_pending == 1);
    e = ev_tip(2000);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tick();
    CHECK(ft_ev(t, &e) == GZ_OK);
    CHECK(ft_saved_state(t) == GZ_FUND_ST_BROADCAST && t->f.fac[0].deadline == 2036 && !t->f.fac[0].deadline_pending);
    drain(t);
    CHECK(t->h.n == 0);
    e = ev_tip(2036);   /* at the deadline, unburied: not yet */
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 0 && t->f.fac[0].state == GZ_FUND_ST_BROADCAST);
    e = ev_tip(2037);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_ABANDONED);
    free(t);
}

/* The spend-back spends input 0, the input members watch, though input 1 is
 * larger; a refusal of another transaction changes nothing; once the
 * spend-back is mined, no new level and nothing sent again (L10). */
static void test_spend_back_settled(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
    gz_event_t e = ev_tip(3000);
    gz_fund_plan_out_t p;
    gz_fund_factory_t *x;
    uint8_t in0[36], other[32];
    int esc;
    memset(other, 0x97, 32);
    t->w.in1_bigger = 1;
    CHECK(ft_ev(t, &e) == GZ_OK);
    p = host_fund(t, SCOPE_A, 0);
    memcpy(in0, p.tx + 5, 36);
    x = &t->f.fac[0];
    e = ev_spent(in0, p.funding.txid, 0);   /* seen in the mempool */
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tip(3037);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tick();
    CHECK(ft_ev(t, &e) == GZ_OK);
    CHECK(ft_saved_state(t) == GZ_FUND_ST_ABANDONED && ft_count(t, GZ_ACTION_BROADCAST) == 1);
    CHECK(x->sb_index == 0 && t->w.last_sb_index == 0 && t->w.sb_n == 1);
    esc = x->sb_escalated;
    e = ev_bres(other, GZ_BROADCAST_REFUSED);   /* another transaction refused */
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(x->sb_escalated == esc && t->w.sb_n == 1);
    /* The spend-back mined, one confirmation: refused when sent again (its
     * input is spent), then a new tip: nothing. */
    e = ev_spent(in0, x->sb_txid, 1);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_bres(x->sb_txid, GZ_BROADCAST_REFUSED);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tip(3038);
    CHECK(ft_ev(t, &e) == GZ_OK);
    for (int i = 0; i < 5; i++) {
        e = ev_tick();
        CHECK(ft_ev(t, &e) == GZ_OK && ft_count(t, GZ_ACTION_BROADCAST) == 0 && ft_count(t, GZ_ACTION_SAVE) == 0);
    }
    CHECK(x->sb_escalated == esc && t->w.sb_n == 1 && x->used);
    /* that block taken back, and the input spent by a transaction that is not the spend-back, buried */
    e = ev_spent(in0, other, 3);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->w.forgot == 1 && t->w.forgot_word[0] == GZ_FUND_SPENT_ELSEWHERE);   /* kills forget-elsewhere-ours */
    free(t);
}

/* The wallet signs only a plan it holds, by txid (M4): after a restart it
 * must adopt the plan again; one it refuses is never signed. */
static void test_adopt(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_CONFIRM), *u;
    gz_event_t e = ev_tip(4000);
    uint8_t buf[256];
    CHECK(ft_ev(t, &e) == GZ_OK);
    host_fund(t, SCOPE_A, 0);
    t->w.adopt_refuse = 1;
    u = ft_restart(t);
    CHECK(u->w.held == 1);
    e = cmd_confirm(SCOPE_A, GZ_CMD_FUNDING_CONFIRM, buf, 1);
    CHECK(ft_ev(u, &e) == GZ_OK && result_status(u) == 503 && ft_count(u, GZ_ACTION_BROADCAST) == 0);
    free(u);
    t->w.adopt_refuse = 0;
    u = ft_restart(t);
    e = cmd_confirm(SCOPE_A, GZ_CMD_FUNDING_CONFIRM, buf, 1);
    CHECK(ft_ev(u, &e) == GZ_OK && result_status(u) == 200 && ft_count(u, GZ_ACTION_BROADCAST) == 1);
    free(u);
    free(t);
}

/* After a start the chain facts come back only through the watches (review B
 * of PR 56, H-1): funded at 1000 (deadline 1036), down while the funding is
 * buried at 1003, started again at 1050. The first tip decides nothing; the
 * reports then give Live. With the funding in the chain but not buried, both
 * reports back decide at once; with nothing to report (never mined), a block
 * later the deadline holds. */
static void test_restart_resync(void)
{
    /* Funded at 1000 (deadline 1036), down while the funding is buried at
     * 1003, started again past the deadline. Only WATCH_SYNCED says a watch
     * has had its answer: no tip decides, however many and in whatever
     * order. c: 0 tip 1050, then the reports; 1 tips 1050 and 1051 (a block
     * before the answers), then the reports; 2 tips 1049 and 1050 back to
     * back, then the reports; 3 tip 1050 twice (a reorganisation replacing
     * the tip block), then nothing; 4 in the chain but not buried: the
     * reports, then the SYNCED of the outpoint watch, then of the txid's; 5 never
     * mined: a block is no answer, the SYNCED of both lets the deadline hold. */
    for (int c = 0; c < 6; c++) {
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO), *u;
        gz_event_t e = ev_tip(1000);
        gz_fund_plan_out_t p;
        uint8_t in0[36], id[32];
        CHECK(ft_ev(t, &e) == GZ_OK);
        p = host_fund(t, SCOPE_A, 0);
        memcpy(in0, p.tx + 5, 36);
        memcpy(id, p.funding.txid, 32);
        u = ft_restart(t);
        free(t);
        e = ev_tip(c == 2 ? 1049 : 1050);
        CHECK(ft_ev(u, &e) == GZ_OK);
        if (c >= 1 && c <= 3) {
            e = ev_tip(c == 1 ? 1051 : 1050);
            CHECK(ft_ev(u, &e) == GZ_OK);
        }
        drain(u);
        CHECK(u->h.n == 0 && u->w.sb_n == 0 && u->f.fac[0].state == GZ_FUND_ST_BROADCAST);
        if (c <= 2) {
            e = ev_conf(id, 48, 1003);
            CHECK(ft_ev(u, &e) == GZ_OK);
            e = ev_spent(in0, id, 48);
            CHECK(ft_ev(u, &e) == GZ_OK);
            e = ev_synced_tx(id);
            CHECK(ft_ev(u, &e) == GZ_OK);
            e = ev_synced_op(in0);
            CHECK(ft_ev(u, &e) == GZ_OK);
            drain(u);
            CHECK(u->h.n == 1 && u->h.r[0].kind == GZ_FUND_R_LIVE && u->w.sb_n == 0);
        } else if (c == 4) {
            e = ev_conf(id, 1, 1050);
            CHECK(ft_ev(u, &e) == GZ_OK);
            e = ev_spent(in0, id, 1);
            CHECK(ft_ev(u, &e) == GZ_OK);
            drain(u);
            CHECK(u->h.n == 0);   /* reports, but no SYNCED: not yet */
            e = ev_synced_op(in0);
            CHECK(ft_ev(u, &e) == GZ_OK);
            drain(u);
            CHECK(u->h.n == 0);   /* one watch of two */
            e = ev_synced_tx(id);
            CHECK(ft_ev(u, &e) == GZ_OK);
            drain(u);
            CHECK(u->h.n == 1 && u->h.r[0].kind == GZ_FUND_R_ABANDONED);
        } else if (c == 5) {
            e = ev_tip(1051);
            CHECK(ft_ev(u, &e) == GZ_OK);
            drain(u);
            CHECK(u->h.n == 0);   /* a block is no answer */
            e = ev_synced_tx(id);
            CHECK(ft_ev(u, &e) == GZ_OK);
            e = ev_synced_op(in0);
            CHECK(ft_ev(u, &e) == GZ_OK);
            drain(u);
            CHECK(u->h.n == 1 && u->h.r[0].kind == GZ_FUND_R_ABANDONED && u->w.sb_n == 1);
        }
        free(u);
    }
}

/* A plan handed out again takes the new attempt's tip as its deadline's
 * basis, saved (review B, M-1). */
static void test_reuse_new_basis(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO), *u;
    gz_event_t e = ev_tip(1000);
    gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
    gz_fund_plan_out_t p1, p2;
    gz_fund_h1_in_t h;
    uint8_t acked[3] = { 1, 1, 1 }, sig[5] = { 1, 1, 1, 1, 1 }, prop[GZ_FUND_MAX_TX];
    CHECK(ft_ev(t, &e) == GZ_OK);
    ft_reset(t);
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &p1) == GZ_OK && p1.ok);
    ft_after(t);
    e = ev_tip(1040);   /* attempts failed without a release until 1040 */
    CHECK(ft_ev(t, &e) == GZ_OK);
    ft_reset(t);
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &p2) == GZ_OK && p2.ok);
    ft_after(t);
    CHECK(memcmp(p1.funding.txid, p2.funding.txid, 32) == 0 && ft_count(t, GZ_ACTION_SAVE) == 1);
    u = ft_restart(t);
    CHECK(u->f.fac[0].plan_tip_known && u->f.fac[0].plan_tip == 1040);
    free(u);
    memcpy(prop, p2.tx, p2.tx_len);
    memset(&h, 0, sizeof h);
    memcpy(h.scope, SCOPE_A, 32);
    h.n_members = 3; h.acked = acked; h.n_nodes = 5; h.signed_ok = sig;
    h.proposed_tx = prop; h.proposed_len = p2.tx_len;
    CHECK(gz_fund_host_h1(&t->f, &h) == 0);
    ft_reset(t);
    CHECK(gz_fund_host_apply(&t->f, SCOPE_A, &t->out) == GZ_OK);
    ft_after(t);
    CHECK(ft_count(t, GZ_ACTION_BROADCAST) == 1 && t->f.fac[0].deadline == 1076);
    e = ev_tip(1041);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 0 && t->w.sb_n == 0);
    free(t);
}

/* Too late for a burial by the deadline: AUTO broadcasts nothing (the plan
 * Failed, its coins released); CONFIRM's command is refused, 409 (M-1). */
static void test_too_late(void)
{
    for (int late = 0; late <= 1; late++) {
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_event_t e = ev_tip(1000);
        gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
        gz_fund_plan_out_t p;
        gz_fund_h1_in_t h;
        uint8_t acked[3] = { 1, 1, 1 }, sig[5] = { 1, 1, 1, 1, 1 }, prop[GZ_FUND_MAX_TX];
        CHECK(ft_ev(t, &e) == GZ_OK);
        ft_reset(t);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &p) == GZ_OK && p.ok);
        ft_after(t);
        memcpy(prop, p.tx, p.tx_len);
        e = ev_tip((uint32_t)(1034 + late));   /* 1034 + B - 1 = 1036: still possible */
        CHECK(ft_ev(t, &e) == GZ_OK);
        memset(&h, 0, sizeof h);
        memcpy(h.scope, SCOPE_A, 32);
        h.n_members = 3; h.acked = acked; h.n_nodes = 5; h.signed_ok = sig;
        h.proposed_tx = prop; h.proposed_len = p.tx_len;
        CHECK(gz_fund_host_h1(&t->f, &h) == (late ? GZ_FUND_H1_TOO_LATE : 0));   /* before the lobby's save */
        ft_reset(t);
        CHECK(gz_fund_host_apply(&t->f, SCOPE_A, &t->out) == GZ_OK);
        ft_after(t);
        if (late)
            CHECK(ft_count(t, GZ_ACTION_BROADCAST) == 0 && ft_saved_state(t) == GZ_FUND_ST_FAILED && t->w.released == 1);
        else
            CHECK(ft_count(t, GZ_ACTION_BROADCAST) == 1 && ft_saved_state(t) == GZ_FUND_ST_BROADCAST);
        free(t);
    }
    for (int late = 0; late <= 1; late++) {
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_CONFIRM);
        gz_event_t e = ev_tip(1000);
        uint8_t buf[256];
        CHECK(ft_ev(t, &e) == GZ_OK);
        host_fund(t, SCOPE_A, 0);
        e = ev_tip((uint32_t)(1034 + late));
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = cmd_confirm(SCOPE_A, GZ_CMD_FUNDING_CONFIRM, buf, 1);
        CHECK(ft_ev(t, &e) == GZ_OK && result_status(t) == (late ? 409 : 200) &&
              ft_count(t, GZ_ACTION_BROADCAST) == (late ? 0u : 1u));
        free(t);
    }
    {
        /* CONFIRM, already too late at H1: the verdict, nothing awaits. */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_CONFIRM);
        gz_event_t e = ev_tip(1000);
        gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
        gz_fund_plan_out_t p;
        gz_fund_h1_in_t h;
        uint8_t acked[3] = { 1, 1, 1 }, sig[5] = { 1, 1, 1, 1, 1 }, prop[GZ_FUND_MAX_TX];
        CHECK(ft_ev(t, &e) == GZ_OK);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &p) == GZ_OK && p.ok);
        memcpy(prop, p.tx, p.tx_len);
        e = ev_tip(1035);
        CHECK(ft_ev(t, &e) == GZ_OK);
        memset(&h, 0, sizeof h);
        memcpy(h.scope, SCOPE_A, 32);
        h.n_members = 3; h.acked = acked; h.n_nodes = 5; h.signed_ok = sig;
        h.proposed_tx = prop; h.proposed_len = p.tx_len;
        CHECK(gz_fund_host_h1(&t->f, &h) == GZ_FUND_H1_TOO_LATE);
        ft_reset(t);
        CHECK(gz_fund_host_apply(&t->f, SCOPE_A, &t->out) == GZ_OK);
        ft_after(t);
        CHECK(ft_saved_state(t) == GZ_FUND_ST_FAILED && ft_count(t, GZ_ACTION_NOTIFY) >= 1);
        free(t);
    }
}

/* Guards the second review found unpinned (review B, M-2). */
static void test_guards(void)
{
    uint8_t acked[3] = { 1, 1, 1 }, sig[5] = { 1, 1, 1, 1, 1 }, prop[GZ_FUND_MAX_TX];
    gz_fund_h1_in_t h;
    gz_event_t e;
    memset(&h, 0, sizeof h);
    memcpy(h.scope, SCOPE_A, 32);
    h.n_members = 3; h.acked = acked; h.n_nodes = 5; h.signed_ok = sig;
    {
        /* Over a broadcast funding: no second plan, no H1; apply cleared its pass. */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_fund_plan_in_t in = plan_in(SCOPE_A, 1);
        gz_fund_plan_out_t p, r;
        e = ev_tip(100);
        CHECK(ft_ev(t, &e) == GZ_OK);
        p = host_fund(t, SCOPE_A, 0);
        CHECK(t->f.fac[0].h1_ok == 0);
        ft_reset(t);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r) == GZ_OK && !r.ok && t->w.planned == 1);
        in.released = 0;
        ft_reset(t);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r) == GZ_OK && !r.ok && t->w.planned == 1);
        memcpy(prop, p.tx, p.tx_len);
        h.proposed_tx = prop; h.proposed_len = p.tx_len;
        CHECK(gz_fund_host_h1(&t->f, &h) == GZ_FUND_H1_NO_PLAN);
        free(t);
    }
    {
        /* A pass, then H1 again against another proposal: the pass is gone. */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
        gz_fund_plan_out_t p;
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &p) == GZ_OK && p.ok);
        memcpy(prop, p.tx, p.tx_len);
        h.proposed_tx = prop; h.proposed_len = p.tx_len;
        CHECK(gz_fund_host_h1(&t->f, &h) == 0);
        prop[p.tx_len - 5] ^= 1;
        CHECK(gz_fund_host_h1(&t->f, &h) == GZ_H1_TX_DIFFERS);
        ft_reset(t);
        CHECK(gz_fund_host_apply(&t->f, SCOPE_A, &t->out) == GZ_OK);
        ft_after(t);
        CHECK(ft_count(t, GZ_ACTION_BROADCAST) == 0 && ft_saved_state(t) == GZ_FUND_ST_FAILED);
        free(t);
    }
    {
        /* A pass for an attempt that went no further, then the plan handed
         * out again: that pass does not count for the new attempt. */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
        gz_fund_plan_out_t p, q;
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &p) == GZ_OK && p.ok);
        memcpy(prop, p.tx, p.tx_len);
        h.proposed_tx = prop; h.proposed_len = p.tx_len;
        CHECK(gz_fund_host_h1(&t->f, &h) == 0);
        ft_reset(t);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &q) == GZ_OK && q.ok);
        ft_reset(t);
        CHECK(gz_fund_host_apply(&t->f, SCOPE_A, &t->out) == GZ_OK);
        ft_after(t);
        CHECK(ft_count(t, GZ_ACTION_BROADCAST) == 0 && ft_saved_state(t) == GZ_FUND_ST_FAILED);
        free(t);
    }
    for (int k = 0; k < 3; k++) {
        /* A scriptSig on an input; a spent output of 0 sat; the factory not
         * at output 0: refused. */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
        gz_fund_plan_out_t r;
        t->w.scriptsig = k == 0;
        t->w.zero_prev = k == 1;
        t->w.factory_at_1 = k == 2;
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r) == GZ_OK && !r.ok);
        free(t);
    }
    {
        /* Sent again at every new block while not buried. */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        const gz_action_t *b;
        e = ev_tip(100);
        CHECK(ft_ev(t, &e) == GZ_OK);
        host_fund(t, SCOPE_A, 0);
        e = ev_tip(101);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_tick();
        CHECK(ft_ev(t, &e) == GZ_OK);
        b = ft_find(t, GZ_ACTION_BROADCAST);
        CHECK(b && b->u.broadcast.tx.len == t->f.fac[0].signed_len);
        free(t);
    }
    {
        /* Confirmed once, then reorganised away, never seen spending input
         * 0: still seen, so the spend-back replaces (level 1). */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_fund_plan_out_t p;
        e = ev_tip(600);
        CHECK(ft_ev(t, &e) == GZ_OK);
        p = host_fund(t, SCOPE_A, 0);
        e = ev_conf(p.funding.txid, 1, 601);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_conf(p.funding.txid, 0, 0);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_tip(637);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 1 && t->f.fac[0].sb_escalated == 1);
        free(t);
    }
    for (int k = 0; k < 2; k++) {
        /* A spend-back whose fee would eat its input; one with two outputs:
         * nothing broadcast. */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
        gz_fund_plan_out_t p;
        uint8_t in0[36];
        if (k == 0) t->w.in_amount = 150;   /* inputs of 150 sat, a level-1 fee of 212 */
        e = ev_tip(700);
        CHECK(ft_ev(t, &e) == GZ_OK);
        if (k == 0) in.amount = 100;
        ft_reset(t);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &p) == GZ_OK && p.ok);
        ft_after(t);
        memcpy(prop, p.tx, p.tx_len);
        h.proposed_tx = prop; h.proposed_len = p.tx_len;
        CHECK(gz_fund_host_h1(&t->f, &h) == 0);
        ft_reset(t);
        CHECK(gz_fund_host_apply(&t->f, SCOPE_A, &t->out) == GZ_OK);
        ft_after(t);
        memcpy(in0, p.tx + 5, 36);
        e = ev_spent(in0, p.funding.txid, 0);
        CHECK(ft_ev(t, &e) == GZ_OK);
        t->w.sb_two_outputs = k == 1;
        e = ev_tip(737);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_tick();
        CHECK(ft_ev(t, &e) == GZ_OK);
        CHECK(ft_saved_state(t) == GZ_FUND_ST_ABANDONED && ft_count(t, GZ_ACTION_BROADCAST) == 0);
        free(t);
    }
    {
        /* Not made at the deadline (the wallet failed): made at the next
         * tip, at the level "seen" asks (1, replacing); an UNREACHABLE
         * result then raises nothing; a start sends it again. */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO), *u;
        gz_fund_plan_out_t p;
        uint8_t in0[36];
        int sbn;
        e = ev_tip(800);
        CHECK(ft_ev(t, &e) == GZ_OK);
        p = host_fund(t, SCOPE_A, 0);
        memcpy(in0, p.tx + 5, 36);
        e = ev_spent(in0, p.funding.txid, 0);
        CHECK(ft_ev(t, &e) == GZ_OK);
        t->w.fail_sb = 1;
        e = ev_tip(837);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 1 && t->f.fac[0].sb_len == 0);
        t->w.fail_sb = 0;
        e = ev_tip(838);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->f.fac[0].sb_len && t->f.fac[0].sb_escalated == 1);
        sbn = t->w.sb_n;
        e = ev_bres(t->f.fac[0].sb_txid, GZ_BROADCAST_UNREACHABLE);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->w.sb_n == sbn && t->f.fac[0].sb_escalated == 1);
        u = ft_restart(t);
        CHECK(u->h.broadcasts == 1 && u->f.fac[0].sb_len == t->f.fac[0].sb_len);
        free(u);
        free(t);
    }
    {
        /* After a start, a spend-back not yet made waits for the facts too. */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO), *u;
        gz_fund_plan_out_t p;
        uint8_t in0[36];
        e = ev_tip(820);
        CHECK(ft_ev(t, &e) == GZ_OK);
        p = host_fund(t, SCOPE_A, 0);
        memcpy(in0, p.tx + 5, 36);
        e = ev_spent(in0, p.funding.txid, 0);
        CHECK(ft_ev(t, &e) == GZ_OK);
        t->w.fail_sb = 1;
        e = ev_tip(857);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 1 && t->f.fac[0].sb_len == 0);
        t->w.fail_sb = 0;
        u = ft_restart(t);
        free(t);
        e = ev_tip(860);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        CHECK(u->w.sb_n == 0 && u->f.fac[0].sb_len == 0);
        e = ev_tip(861);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        CHECK(u->w.sb_n == 0 && u->f.fac[0].sb_len == 0);   /* a block is no answer */
        e = ev_synced_tx(p.funding.txid);
        CHECK(ft_ev(u, &e) == GZ_OK);
        e = ev_synced_op(in0);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        CHECK(u->f.fac[0].sb_len != 0 && u->w.sb_n == 1);
        free(u);
    }
}

static void test_restart_broadcast(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO), *u;
    gz_event_t e = ev_tip(700);
    gz_fund_plan_out_t p;
    CHECK(ft_ev(t, &e) == GZ_OK);
    p = host_fund(t, SCOPE_A, 0);
    u = ft_restart(t);
    CHECK(u->w.held == 1 && u->h.broadcasts == 1);   /* held again, and sent again */
    /* with the outputs its inputs spend, so the wallet can sign it again (P97-3) */
    CHECK(u->w.adopted_prev == 1 && t->f.fac[0].n_in > 0 && u->w.last_n_prev == t->f.fac[0].n_in);
    CHECK(u->w.adopt_feerate == t->f.fac[0].feerate && u->w.adopt_feerate > 0);   /* its fee rate too */
    CHECK(u->f.fac[0].used && u->f.fac[0].state == GZ_FUND_ST_BROADCAST && u->f.fac[0].signed_len == t->f.fac[0].signed_len);
    CHECK(u->f.n_watches == 2);
    /* A plan whose round crashed: held again, not broadcast. */
    {
        gz_fund_plan_in_t in = plan_in(SCOPE_B, 0);
        gz_fund_plan_out_t r;
        ft_t *v;
        CHECK(gz_fund_host_plan(&u->f, &in, &u->out, &r) == GZ_OK && r.ok);
        ft_after(u);
        v = ft_restart(u);
        CHECK(v->w.held == 2 && v->f.n_watches == 2);
        free(v);
    }
    (void)p;
    free(u);
    free(t);
}

static gz_fund_acked_in_t acked_in(ft_t *t, const uint8_t scope[32], uint8_t tag, uint32_t ack_tip, uint8_t (*fund_tx)[400],
                                   size_t *len)
{
    gz_fund_acked_in_t a;
    ft_in_t ins[2];
    uint64_t amts[2] = { 802811, 5000 };
    uint8_t scr[2][34];
    (void)t;
    memset(&a, 0, sizeof a);
    memcpy(a.scope, scope, 32);
    ft_op(ins[0].op, tag, 0);
    ft_op(ins[1].op, (uint8_t)(tag + 1), 1);
    ft_script(scr[0], 0x77);
    ft_script(scr[1], 0xcc);
    *len = ft_tx(*fund_tx, ins, 2, amts, (const uint8_t(*)[34])scr, 2, 0);
    a.funding_tx = *fund_tx;
    a.funding_tx_len = *len;
    gz_tx_txid(*fund_tx, *len, a.funding.txid);
    a.funding.vout = 0;
    a.amount = 802811;
    memcpy(a.script, scr[0], 34);
    a.ack_tip = ack_tip;
    a.end_height = ack_tip + 180;
    a.own_depth = 2;
    a.whole_tree = 1;
    a.exit = gz_exit_signet();
    a.deadline_blocks = 36;
    a.has_tree = 1;                    /* round 5: a new factory names the tree acked (field 40, required) */
    memset(a.tree_digest, tag, 32);
    return a;
}

/* The member's last funding_status of `txid` in the journal, and its field 42 (why, funded-not-live) in *why
 * (0 if none). -1 if none saved. */
static int last_status(const ft_t *t, const uint8_t txid[32], int *why)
{
    int st = -1;
    if (why) *why = 0;
    for (size_t i = 0; i < t->jn; i++) {
        gz_bytes_t v, id;
        if (t->jrec[i].type != GZ_FUND_REC_STATUS || gz_rec_find(t->jrec[i].bytes, 4, &id) != 1 || id.len != 32 ||
            memcmp(id.data, txid, 32) != 0 || gz_rec_find(t->jrec[i].bytes, 6, &v) != 1 || v.len != 1)
            continue;
        st = v.data[0];
        if (why) *why = gz_rec_find(t->jrec[i].bytes, 42, &v) == 1 && v.len == 1 ? v.data[0] : 0;
    }
    return st;
}

static void test_member(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO), *u;
    uint8_t tx[400], tx2[400], tx3[400], op[36], other[32];
    size_t len, len2, len3;
    gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
    gz_fund_acked_in_t b = acked_in(t, SCOPE_B, 0x50, 1000, &tx2, &len2);
    gz_event_t e;
    uint32_t until;
    memset(other, 0x98, 32);
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
    ft_after(t);
    CHECK(ft_count(t, GZ_ACTION_SAVE) == 1 && ft_saved_state(t) == GZ_FUND_ST_ACKED);
    CHECK(ft_count(t, GZ_ACTION_WATCH_TX) == 1 && ft_count(t, GZ_ACTION_WATCH_OUTPOINT) == 2 && t->f.n_watches == 3);
    CHECK(gz_fund_scope_state(&t->f, SCOPE_A, &until) == GZ_FUND_SCOPE_OPEN && until == 1000 + 36 + 3);
    /* Given twice (rule 3): nothing. */
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK && t->out.count == 0 && t->f.same_tx == 0);
    {   /* review B of #137, H1: another output of the same funding transaction is no silent match of
         * the factory: counted, and not followed (its records would name it by txid alone) */
        gz_fund_acked_in_t a1 = a;
        a1.funding.vout = 1;
        a1.amount = 5000;
        ft_script(a1.script, 0xcc);
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a1, &t->out) == GZ_OK && t->out.count == 0 && t->f.same_tx == 1);
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK && t->out.count == 0 && t->f.same_tx == 1);
    }
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &b, &t->out) == GZ_OK);
    ft_after(t);
    /* A: live on time. */
    e = ev_tip(1005);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_conf(a.funding.txid, 3, 1003);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_LIVE && t->h.r[0].host == 0);
    /* B: its own input spent by the funding itself: not dead. */
    memcpy(op, tx2 + 5, 36);
    e = ev_spent(op, b.funding.txid, 3);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 1);
    /* B abandoned at its deadline. */
    e = ev_tip(1037);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 2 && t->h.r[1].kind == GZ_FUND_R_ABANDONED && t->h.r[1].cancel_reason == 4);
    CHECK(gz_fund_scope_state(&t->f, SCOPE_B, NULL) == GZ_FUND_SCOPE_ABANDONED);
    /* The restart: B stays abandoned and watched; A is live. */
    u = ft_restart(t);
    CHECK(gz_fund_scope_state(&u->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_LIVE);
    /* B's 3 watches, and live A's guard watches again its funding and its 2 inputs (C-9) */
    CHECK(gz_fund_scope_state(&u->f, SCOPE_B, NULL) == GZ_FUND_SCOPE_ABANDONED && u->f.n_watches == 6);
    CHECK(gz_fund_guard_state(&u->f, SCOPE_A, NULL) == GZ_FUND_G_LIVE && gz_fund_guard_state(&u->f, SCOPE_B, NULL) == 0);
    free(u);
    /* Buried late with its seat open, the whole tree and the time check passing: live late (safety-rule.md
     * C11), reported funded late and saved "live late", never as an on-time Live. */
    e = ev_conf(b.funding.txid, 3, 1040);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 3 && t->h.r[2].kind == GZ_FUND_R_FUNDED_LATE && t->h.r[2].host == 0 &&
          !memcmp(t->h.r[2].funding.txid, b.funding.txid, 32) && t->h.r[2].why == 0);
    CHECK(last_status(t, b.funding.txid, NULL) == GZ_FUND_ST_LIVE_LATE);
    CHECK(gz_fund_scope_state(&t->f, SCOPE_B, NULL) == GZ_FUND_SCOPE_LIVE);
    /* C: an input spent elsewhere and buried: dead. */
    {
        gz_fund_acked_in_t c = acked_in(t, SCOPE_A, 0x60, 1040, &tx3, &len3);
        memset(c.scope, 0xc3, 32);
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &c, &t->out) == GZ_OK);
        ft_after(t);
        memcpy(op, tx3 + 5 + 41, 36);   /* input 1 */
        e = ev_spent(op, other, 2);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 3);
        e = ev_spent(op, other, 3);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 4 && t->h.r[3].kind == GZ_FUND_R_DEAD);
        CHECK(gz_fund_scope_state(&t->f, c.scope, NULL) == GZ_FUND_SCOPE_DEAD);
        CHECK(gz_fund_guard_state(&t->f, c.scope, NULL) == 0);   /* dead: never guarded */
    }
    /* only the guards of live A and live-late B still watch: 3 each (C-9) */
    CHECK(t->f.n_watches == 6);
    CHECK(gz_fund_guard_state(&t->f, SCOPE_A, NULL) == GZ_FUND_G_LIVE && gz_fund_guard_state(&t->f, SCOPE_B, NULL) == GZ_FUND_G_LIVE);
    free(t);
}

/* C4 (DESIGN-2-BUILD.md 4.1; safety-rule.md 12; journal.md 9): the profile the gate derived at the ack is
 * saved as tree_profile in the batch that makes the factory live, with the funding outpoint, the builder pin
 * and the tip; a factory with no profile derived, or never live, writes none; a start loads it, and a record
 * not as written is refused. */
static long c4_find(const ft_t *t, uint32_t type, size_t from)
{
    for (size_t i = from; i < t->jn; i++)
        if (t->jrec[i].type == type) return (long)i;
    return -1;
}

/* The node's answer to "which builder version is this factory's" (hook builder_version). */
static uint32_t C4_VER, C4_ASKED;
static gz_outpoint_t C4_FUNDING;
static uint32_t c4_version(void *ctx, const uint8_t scope[32], const gz_outpoint_t *funding, uint8_t profile)
{
    (void)ctx;
    C4_ASKED++;
    CHECK(memcmp(scope, SCOPE_A, 32) == 0 && profile == 2 && funding->vout == C4_FUNDING.vout &&
          memcmp(funding->txid, C4_FUNDING.txid, 32) == 0);
    return C4_VER;
}

static void test_tree_profile_c4(void)
{
    static const uint8_t pin[20] = { 0x50, 0xf7, 0xfa, 0x13, 0x8b, 0x43, 0x7a, 0xf9, 0xb7, 0xa1,
                                     0x0a, 0xca, 0xe8, 0xcd, 0x65, 0x98, 0x63, 0x56, 0x81, 0x0f };
    for (int prof = 0; prof <= 2; prof++) {
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO), *u;
        uint8_t tx[400];
        size_t len, n_saves = 0;
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
        gz_event_t e;
        gz_bytes_t v;
        long st0, pr;
        a.profile = (uint8_t)prof;
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        ft_after(t);
        /* the first status carries the profile (field 44), and no tree_profile yet */
        st0 = c4_find(t, GZ_FUND_REC_STATUS, 0);
        CHECK(st0 >= 0 && c4_find(t, GZ_FUND_REC_PROFILE, 0) < 0);
        CHECK(gz_rec_find(t->jrec[st0].bytes, 44, &v) == (prof ? 1 : 0));
        if (prof) CHECK(v.len == 1 && v.data[0] == prof);
        /* a restart before Live keeps the profile: Live after it still writes it */
        u = ft_restart(t);
        e = ev_tip(1005);
        CHECK(ft_ev(u, &e) == GZ_OK);
        e = ev_conf(a.funding.txid, 3, 1003);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        /* one batch: the live status and, right after it in the same SAVE, its tree_profile */
        for (size_t i = 0; i < u->jn; i++) {
            gz_bytes_t w;
            if (u->jrec[i].type == GZ_FUND_REC_STATUS && gz_rec_find(u->jrec[i].bytes, 6, &w) == 1 && w.data[0] == GZ_FUND_ST_LIVE) {
                n_saves++;
                CHECK((i + 1 < u->jn && u->jrec[i + 1].type == GZ_FUND_REC_PROFILE) == (prof != 0));
            }
        }
        CHECK(n_saves == 1 && gz_fund_scope_state(&u->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_LIVE);
        pr = c4_find(u, GZ_FUND_REC_PROFILE, 0);
        if (!prof) CHECK(pr < 0);
        else {
            gz_bytes_t f2, f4, f6, f8, f10, f12;
            CHECK(pr >= 0 && c4_find(u, GZ_FUND_REC_PROFILE, (size_t)pr + 1) < 0);   /* one, never replaced */
            CHECK(gz_rec_find(u->jrec[pr].bytes, 2, &f2) == 1 && f2.len == 32 && memcmp(f2.data, SCOPE_A, 32) == 0);
            CHECK(gz_rec_find(u->jrec[pr].bytes, 4, &f4) == 1 && f4.len == 36 && memcmp(f4.data, a.funding.txid, 32) == 0 &&
                  gz_get_u32(f4.data + 32) == 0);
            CHECK(gz_rec_find(u->jrec[pr].bytes, 6, &f6) == 1 && f6.len == 1 && f6.data[0] == prof);
            CHECK(gz_rec_find(u->jrec[pr].bytes, 8, &f8) == 1 && f8.len == 20 && memcmp(f8.data, pin, 20) == 0);
            CHECK(gz_rec_find(u->jrec[pr].bytes, 10, &f10) == 1 && f10.len == 4 && gz_get_u32(f10.data) == GZ_FUND_BUILDER_VERSION);
            CHECK(gz_rec_find(u->jrec[pr].bytes, 12, &f12) == 1 && f12.len == 4 && gz_get_u32(f12.data) == 1005);
            {   /* a start loads it, whatever it says and whatever its shape */
                ft_t *w = ft_restart(u);
                gz_batch_id_t b = { 1, 1 };
                uint8_t bad[256];
                gz_record_t r;
                size_t L = u->jrec[pr].bytes.len;
                CHECK(gz_fund_scope_state(&w->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_LIVE);
                CHECK(L <= sizeof bad);
                r.type = GZ_FUND_REC_PROFILE;
                r.bytes.data = bad;
                r.bytes.len = L;
                memcpy(bad, u->jrec[pr].bytes.data, L);
                CHECK(gz_fund_load(&w->f, &r, b) == GZ_OK);
                /* journal.md 9.4: what its fields say stops no start here (the owner's rule, D-chat-72): the node has judged
                 * it before this load, beside the factory's proposal, and locked that factory down to its exit, it alone
                 * (tests/node/verstart.h vt_damaged). */
                bad[f6.data - u->jrec[pr].bytes.data] = 3;                         /* no such profile */
                CHECK(gz_fund_load(&w->f, &r, b) == GZ_OK);            /* kills fund-profile-judged */
                bad[f6.data - u->jrec[pr].bytes.data] = 0;
                CHECK(gz_fund_load(&w->f, &r, b) == GZ_OK);
                memcpy(bad, u->jrec[pr].bytes.data, L);
                bad[f8.data - u->jrec[pr].bytes.data] ^= 1;                        /* another pin */
                CHECK(gz_fund_load(&w->f, &r, b) == GZ_OK);            /* kills fund-pin-judged */
                memcpy(bad, u->jrec[pr].bytes.data, L);
                memset(bad + (f10.data - u->jrec[pr].bytes.data), 0, 4);         /* version 0 */
                CHECK(gz_fund_load(&w->f, &r, b) == GZ_OK);            /* kills fund-version-zero-judged */
                for (uint32_t ver = 2; ver <= 5; ver++) {
                    gz_put_u32(bad + (f10.data - u->jrec[pr].bytes.data), ver == 5 ? UINT32_MAX : ver);
                    CHECK(gz_fund_load(&w->f, &r, b) == GZ_OK);       /* kills fund-version-judged */
                }
                /* Its shape neither (rev474b H-1b; until then a short one was refused here, and with it the whole start):
                 * the node names the factory of it and locks that one. */
                memcpy(bad, u->jrec[pr].bytes.data, L);
                for (size_t cut = 0; cut < L; cut++) {                             /* cut short anywhere, and empty */
                    r.bytes.len = cut;
                    CHECK(gz_fund_load(&w->f, &r, b) == GZ_OK);        /* kills fund-profile-shape-judged */
                }
                CHECK(L + 3 <= sizeof bad);
                memcpy(bad + L, "\016\001\001", 3);                                 /* an even field more, 14 */
                r.bytes.len = L + 3;
                CHECK(gz_fund_load(&w->f, &r, b) == GZ_OK);            /* kills fund-profile-field-judged */
                CHECK(gz_fund_scope_state(&w->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_LIVE);
                free(w);
                w = ft_new(1, GZ_HOST_FUNDING_AUTO);                                /* a host writes none: a line of the node's */
                r.bytes.len = L;
                CHECK(gz_fund_load(&w->f, &r, b) == GZ_OK);            /* kills fund-profile-host-judged */
                free(w);
            }
        }
        free(u);
        free(t);
    }
    /* The version saved is the one the node gives for the factory (journal.md 9.4), asked once, for it alone; with none
     * known no tree_profile is saved, and Live is saved as ever. */
    for (uint32_t ver = 0; ver <= 3; ver++) {
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        uint8_t tx[400];
        size_t len;
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
        gz_event_t e;
        gz_bytes_t v;
        long pr;
        a.profile = 2;
        C4_VER = ver;
        C4_ASKED = 0;
        C4_FUNDING = a.funding;
        t->f.cfg.hooks.builder_version = c4_version;
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        ft_after(t);
        CHECK(C4_ASKED == 0);
        e = ev_tip(1005);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_conf(a.funding.txid, 3, 1003);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        /* kills fund-version-not-asked */
        CHECK(C4_ASKED == 1 && gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_LIVE);
        pr = c4_find(t, GZ_FUND_REC_PROFILE, 0);
        CHECK((pr >= 0) == (ver != 0));                         /* kills c4-profile-unsaved, fund-version-unknown-saved */
        if (pr >= 0) CHECK(gz_rec_find(t->jrec[pr].bytes, 10, &v) == 1 && v.len == 4 && gz_get_u32(v.data) == ver);   /* kills fund-version-constant */
        free(t);
    }
    {   /* no such profile given: refused at the ack */
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        uint8_t tx[400];
        size_t len;
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
        a.profile = 3;
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_ERR_ARGUMENT && c4_find(t, GZ_FUND_REC_STATUS, 0) < 0);
        free(t);
    }
    {   /* abandoned, never live: no tree_profile */
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        uint8_t tx[400];
        size_t len;
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
        gz_event_t e;
        a.profile = 2;
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        ft_after(t);
        e = ev_tip(1037);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_ABANDONED && c4_find(t, GZ_FUND_REC_PROFILE, 0) < 0);
        free(t);
    }
}

/* safety-rule.md section 2 and C11 (the hostile suite's fund_late finding): a member's Abandoned creation whose own
 * funding is buried late is Live late only with its seat open, the whole signed tree held and the late time check
 * passing at the burial; else it is funded, not live: terminal, saved (funding_status 10, with why), reported
 * GZ_FUND_R_NOT_LIVE with why (local-api.md 11.4 `funded_not_live`: not_held, left, late), its watches given up,
 * counted as Dead for the slot, and never judged again: not by more blocks, not after a restart. */
static void test_member_late_too_late(void)
{
    /* which: 0 not held, 1 seat closed (with everything else passing), 2 late time check, 3 the time check's
     * boundary (one block earlier: live late), 4 seat closed and not held (left wins: the seat is checked first) */
    for (int which = 0; which <= 4; which++) {
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO), *u;
        uint8_t tx[400];
        size_t len;
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
        uint32_t B = a.exit.B > t->cfg.burial ? a.exit.B : t->cfg.burial;
        int64_t leave_by = gz_exit_leave_by(a.end_height, a.own_depth, (uint32_t)a.own_depth + 3, &a.exit);
        uint32_t conf_h = 1098;
        int why = -1, want_why;
        gz_event_t e;
        if (which == 0 || which == 4) a.whole_tree = 0;
        if (which == 1 || which == 4) t->h.seat_closed = 1;
        CHECK(leave_by > 1100 + (int64_t)B);   /* the late checks below are judged past the deadline */
        if (which == 2) conf_h = (uint32_t)(leave_by - B + 1);   /* buried at leave_by: no block of being live */
        if (which == 3) conf_h = (uint32_t)(leave_by - B);       /* buried at leave_by - 1: one block, live */
        want_why = which == 0 ? GZ_FUND_NL_NOT_HELD : which == 2 ? GZ_FUND_NL_LATE : which == 3 ? 0 : GZ_FUND_NL_LEFT;
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        e = ev_tip(1100);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_ABANDONED);
        CHECK(t->h.seat_asked == 0);   /* nothing asked before a burial */
        /* Two confirmations: not buried, no verdict yet. */
        e = ev_tip(conf_h + 1);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_conf(a.funding.txid, B - 1, conf_h);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 1 && gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_ABANDONED);
        /* Buried. */
        e = ev_tip(conf_h + B - 1);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_conf(a.funding.txid, B, conf_h);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 2);
        if (which == 3) {
            CHECK(t->h.r[1].kind == GZ_FUND_R_FUNDED_LATE && t->h.r[1].why == 0);
            CHECK(last_status(t, a.funding.txid, &why) == GZ_FUND_ST_LIVE_LATE && why == 0);
            CHECK(gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_LIVE);
        } else {
            CHECK(t->h.r[1].kind == GZ_FUND_R_NOT_LIVE && t->h.r[1].why == want_why && t->h.r[1].host == 0 &&
                  !memcmp(t->h.r[1].funding.txid, a.funding.txid, 32) && t->h.r[1].funding.vout == a.funding.vout &&
                  t->h.r[1].cancel_reason == 0);
            CHECK(last_status(t, a.funding.txid, &why) == GZ_FUND_ST_NOT_LIVE && why == want_why);
            CHECK(gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_DEAD);   /* counts as Dead (section 2) */
        }
        /* terminal: the factory follows nothing any more; live late is guarded (C-9): its funding and 2 inputs */
        CHECK(t->f.n_watches == (which == 3 ? 3u : 0u) && !t->f.fac[0].used);
        CHECK(gz_fund_guard_state(&t->f, SCOPE_A, NULL) == (which == 3 ? GZ_FUND_G_LIVE : 0));
        /* Terminal: more blocks, a reorganisation report, a restart judge nothing again. */
        e = ev_conf(a.funding.txid, B + 5, conf_h);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_tip(conf_h + B + 10);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 2);
        u = ft_restart(t);
        CHECK(gz_fund_scope_state(&u->f, SCOPE_A, NULL) ==
              (which == 3 ? GZ_FUND_SCOPE_LIVE : GZ_FUND_SCOPE_DEAD) && u->f.n_watches == (which == 3 ? 3u : 0u));
        e = ev_tip(conf_h + B + 11);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        CHECK(u->h.n == 0);
        free(u);
        free(t);
    }
    {   /* Still Acked (its abandonment not yet decided) when a burial after its deadline is seen: the late branch
         * all the same, never an on-time Live: live late with its seat open, funded, not live (left) with it closed. */
        for (int closed = 0; closed < 3; closed++) {   /* 2: no seat hook at all: closed (fail closed) */
            ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
            uint8_t tx[400];
            size_t len;
            gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
            gz_event_t e;
            int why = -1;
            t->h.seat_closed = closed == 1;
            if (closed == 2) t->f.cfg.hooks.seat_open = NULL;
            ft_reset(t);
            CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
            e = ev_tip(1001);                       /* a tip before the deadline 1036: Acked, nothing to judge */
            CHECK(ft_ev(t, &e) == GZ_OK);
            drain(t);
            CHECK(t->h.n == 0);
            e = ev_conf(a.funding.txid, 3, 1040);   /* buried at 1042, past the deadline; no tip past it yet */
            CHECK(ft_ev(t, &e) == GZ_OK);
            drain(t);
            CHECK(t->h.n == 1 && t->h.r[0].kind == (closed ? GZ_FUND_R_NOT_LIVE : GZ_FUND_R_FUNDED_LATE) &&
                  t->h.r[0].why == (closed ? GZ_FUND_NL_LEFT : 0));
            CHECK(last_status(t, a.funding.txid, &why) == (closed ? GZ_FUND_ST_NOT_LIVE : GZ_FUND_ST_LIVE_LATE) &&
                  why == (closed ? GZ_FUND_NL_LEFT : 0));
            free(t);
        }
    }
    {   /* A status "funded, not live" with a why other than the three, or without one, is damage; so is one on a
         * host, or the why on another state. */
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        uint8_t tx[400], rec[256];
        size_t len, at;
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
        gz_batch_id_t bid = { 1, 1 };
        gz_record_t r;
        uint8_t v4[4] = { 0, 0, 4, 0x4c };
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        for (int k = 0; k < 4; k++) {
            ft_t *u = ft_restart(t);
            uint8_t st = k == 3 ? GZ_FUND_ST_ABANDONED : GZ_FUND_ST_NOT_LIVE, w = k == 0 ? 4 : k == 1 ? 0 : 1;
            at = 0;
            CHECK(gz_rec_put(rec, sizeof rec, &at, 2, SCOPE_A, 32) == GZ_OK);
            CHECK(gz_rec_put(rec, sizeof rec, &at, 4, a.funding.txid, 32) == GZ_OK);
            CHECK(gz_rec_put(rec, sizeof rec, &at, 6, &st, 1) == GZ_OK);
            CHECK(gz_rec_put(rec, sizeof rec, &at, 8, v4, 4) == GZ_OK);
            CHECK(gz_rec_put(rec, sizeof rec, &at, 10, v4, 4) == GZ_OK);
            if (k != 2) CHECK(gz_rec_put(rec, sizeof rec, &at, 42, &w, 1) == GZ_OK);
            r.type = GZ_FUND_REC_STATUS;
            r.bytes.data = rec;
            r.bytes.len = at;
            CHECK(gz_fund_load(&u->f, &r, bid) == GZ_ERR_CORRUPT);
            free(u);
        }
        free(t);
    }
}

/* safety-rule.md C7, "one tree per funding output, ever", at the funding engine: an output on which a creation ended
 * funded, not live never makes another Live. Tree 1 is acked, its funding buried late with the tree not held (why 1);
 * then the seat is open and everything of tree 2 would pass. The output_closed hook answers as the signing engine's
 * exposure records do (test_not_live and the node's hostile case hold it to them). */
static gz_status_t cl_ack(ft_t *t, const gz_fund_acked_in_t *a)
{
    gz_status_t st;
    ft_reset(t);
    st = gz_fund_member_acked(&t->f, a, &t->out);
    ft_after(t);
    return st;
}

static void cl_bury(ft_t *t, const gz_fund_acked_in_t *a, uint32_t at)
{
    gz_event_t e = ev_tip(at + 2);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_conf(a->funding.txid, 3, at);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
}

static ft_t *cl_restart(ft_t *t)
{
    ft_t *u = ft_restart(t);
    u->h.n_closed = t->h.n_closed;            /* the exposure records come back at a start */
    memcpy(u->h.closed, t->h.closed, sizeof u->h.closed);
    free(t);
    return u;
}

static void test_member_closed_output(void)
{
    uint8_t tx[400];
    size_t len;
    for (int restart = 0; restart < 2; restart++) {
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len), b;
        size_t jn;
        a.whole_tree = 0;
        CHECK(cl_ack(t, &a) == GZ_OK);
        cl_bury(t, &a, 1098);
        CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_NOT_LIVE && t->h.r[0].why == GZ_FUND_NL_NOT_HELD);
        if (restart) t = cl_restart(t);
        jn = t->jn;
        for (int k = 0; k < 3; k++) {         /* another tree in another lobby, in the same one, and tree 1 again */
            b = a;
            b.whole_tree = 1;
            b.ack_tip = 1100;                 /* its deadline is ahead: buried on time, by this ack */
            b.end_height = 1100 + 180;
            if (k == 0) memcpy(b.scope, SCOPE_B, 32);
            if (k < 2) memset(b.tree_digest, 0x99, 32);
            CHECK(gz_fund_member_would_take(&t->f, &b) == 0);                                  /* Kills closed-would-take */
            CHECK(cl_ack(t, &b) == GZ_ERR_ARGUMENT && t->f.closed_ack == (uint64_t)k + 1);     /* Kills closed-ack-taken */
            CHECK(t->jn == jn && !t->f.fac[0].used && t->f.n_watches == 0);   /* nothing saved, nothing followed */
        }
        b.funding.vout = 1;                   /* another output of that transaction: not this rule's (H11's) */
        b.amount = 5000;
        ft_script(b.script, 0xcc);
        CHECK(gz_fund_member_would_take(&t->f, &b) == 1);
        free(t);
    }
    /* Tree 2 signed and acked too, as an earlier version did: never Live, on time (0) or late with the seat open and
     * the tree held (1), also when it is judged after a start. */
    for (int late = 0; late < 2; late++)
        for (int restart = 0; restart < 2; restart++) {
            ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
            gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len), b = a;
            int why = 0;
            a.whole_tree = 0;
            memcpy(b.scope, SCOPE_B, 32);
            b.ack_tip = late ? 1001 : 1090;
            b.end_height = b.ack_tip + 180;
            memset(b.tree_digest, 0x99, 32);
            CHECK(cl_ack(t, &a) == GZ_OK);
            cl_bury(t, &a, 1098);
            CHECK(t->h.n_closed == 1);
            t->h.n_closed = 0;                /* that version forgot it */
            CHECK(cl_ack(t, &b) == GZ_OK && t->f.fac[0].used);
            t->h.n_closed = 1;
            if (restart) t = cl_restart(t);
            t->h.n = 0;
            cl_bury(t, &b, 1098);
            CHECK(t->h.n >= 1 && t->h.r[t->h.n - 1].kind == GZ_FUND_R_NOT_LIVE && t->h.r[t->h.n - 1].why == GZ_FUND_NL_LATE);
            for (size_t i = 0; i < t->h.n; i++)
                CHECK(t->h.r[i].kind != GZ_FUND_R_LIVE && t->h.r[i].kind != GZ_FUND_R_FUNDED_LATE);    /* Kills closed-live */
            CHECK(gz_fund_scope_state(&t->f, SCOPE_B, NULL) == GZ_FUND_SCOPE_DEAD);
            CHECK(last_status(t, b.funding.txid, &why) == GZ_FUND_ST_NOT_LIVE && why == GZ_FUND_NL_LATE);
            free(t);
        }
    {   /* The engine's depth above the member's B (6, 3): at 3 confirmations C11 says Live and the engine does not call
         * it buried yet; the closed output is asked about all the same. */
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
        int why = 0;
        t->f.cfg.burial = 6;
        CHECK(a.exit.B == 3 && cl_ack(t, &a) == GZ_OK);
        t->h.closed[t->h.n_closed++] = a.funding;
        cl_bury(t, &a, 1005);
        CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_NOT_LIVE && t->h.r[0].why == GZ_FUND_NL_LATE);   /* Kills closed-at-b-live */
        CHECK(last_status(t, a.funding.txid, &why) == GZ_FUND_ST_NOT_LIVE && why == GZ_FUND_NL_LATE);
        free(t);
    }
    {   /* Buried late with the tree not held: the closed output is the reason told, before C11's own. */
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
        a.whole_tree = 0;
        CHECK(cl_ack(t, &a) == GZ_OK);
        t->h.closed[t->h.n_closed++] = a.funding;
        cl_bury(t, &a, 1040);
        CHECK(t->h.n >= 1 && t->h.r[t->h.n - 1].kind == GZ_FUND_R_NOT_LIVE);
        CHECK(t->h.n >= 1 && t->h.r[t->h.n - 1].why == GZ_FUND_NL_LATE);                     /* Kills closed-at-depth-only-b */
        free(t);
    }
    /* The records that would say were lost: an ack is refused, and an honest creation buried, on time (0) or late with
     * the seat open (1), is neither Live nor ended. It stays followed, nothing saved, over a start as well; with the
     * records whole again it is judged as ever, from the same burial, and goes Live. */
    for (int late = 0; late < 2; late++) {
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len), b = a;
        const uint32_t at = late ? 1040 : 1005;
        size_t jn;
        CHECK(cl_ack(t, &a) == GZ_OK);
        jn = t->jn;
        for (int again = 0; again < 2; again++) {
            t->h.records_lost = 1;
            cl_bury(t, &a, at);
            CHECK(t->h.n == 0 && t->jn == jn);                                                /* Kills closed-lost-ends, closed-lost-live */
            CHECK(t->f.fac[0].used && gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_OPEN);
            if (!again) t = cl_restart(t);
        }
        memcpy(b.scope, SCOPE_B, 32);
        CHECK(gz_fund_member_would_take(&t->f, &b) == 0 && cl_ack(t, &b) == GZ_ERR_ARGUMENT && t->jn == jn);
        t = cl_restart(t);
        cl_bury(t, &a, at);
        CHECK(t->h.n == 1 && t->h.r[0].kind == (late ? GZ_FUND_R_FUNDED_LATE : GZ_FUND_R_LIVE));
        CHECK(gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_LIVE);
        free(t);
    }
    {   /* Nobody to ask: closed (fail closed), at the ack and at the burial; asked nothing before the burial. */
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
        gz_event_t e = ev_tip(1001);
        CHECK(cl_ack(t, &a) == GZ_OK);
        t->f.cfg.hooks.output_closed = NULL;
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 0);
        cl_bury(t, &a, 1005);
        CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_NOT_LIVE);                            /* Kills closed-unknown-open */
        free(t);
        t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        t->f.cfg.hooks.output_closed = NULL;
        CHECK(cl_ack(t, &a) == GZ_ERR_ARGUMENT && t->jn == 0);
        free(t);
    }
}

/* A burial after the deadline, with the engine's depth above the member's B (RULE:MEMBER_DEPTH: burial 6, B 3).
 * C11 counts the funding buried at B confirmations and judges a late one by its late branch; the engine counts it
 * buried only at its own depth, and judges a late one by its own late branch, the seat first (safety-rule.md C11,
 * section 2). Between the two depths the funding is seen late but not yet buried: no verdict may be live then, and
 * once buried at the engine's depth the late branch decides: funded, not live (left, or not held), or live late. */
static void test_member_late_depth_above_b(void)
{
    /* which: 0 seat closed, whole tree held; 1 seat open, whole tree not held; 2 seat open, held */
    for (int which = 0; which < 3; which++) {
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        uint8_t tx[400];
        size_t len;
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);   /* exit B 3, deadline 1036 */
        gz_event_t e;
        int why = -1, live = 0;
        t->f.cfg.burial = 6;
        t->h.seat_closed = which == 0;
        if (which == 1) a.whole_tree = 0;
        CHECK(a.exit.B == 3 && gz_exit_leave_by(a.end_height, a.own_depth, (uint32_t)a.own_depth + 3, &a.exit) > 1046);
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        e = ev_tip(1001);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 0);
        /* Confirmed at 1040: B deep at 1042, the engine's depth at 1045, both past the deadline. */
        for (uint32_t n = 1; n < 6; n++) {
            e = ev_conf(a.funding.txid, n, 1040);
            CHECK(ft_ev(t, &e) == GZ_OK);
            drain(t);
            for (size_t i = 0; i < t->h.n; i++) live |= t->h.r[i].kind == GZ_FUND_R_LIVE || t->h.r[i].kind == GZ_FUND_R_FUNDED_LATE;
            live |= gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_LIVE;
        }
        CHECK(!live);   /* not buried at the engine's depth: no live verdict, on time or late */
        CHECK(last_status(t, a.funding.txid, NULL) != GZ_FUND_ST_LIVE && last_status(t, a.funding.txid, NULL) != GZ_FUND_ST_LIVE_LATE);
        if (which == 1)   /* C11: seen late without the whole tree, abandoned (G-1); never live */
            CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_ABANDONED &&
                  gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_ABANDONED);
        else
            CHECK(t->h.n == 0 && gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_OPEN);
        /* Buried at the engine's depth: the late branch. */
        e = ev_conf(a.funding.txid, 6, 1040);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n >= 1);
        if (which == 2) {
            CHECK(t->h.r[t->h.n - 1].kind == GZ_FUND_R_FUNDED_LATE);
            CHECK(last_status(t, a.funding.txid, &why) == GZ_FUND_ST_LIVE_LATE && why == 0);
            CHECK(gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_LIVE);
        } else {
            int want = which == 0 ? GZ_FUND_NL_LEFT : GZ_FUND_NL_NOT_HELD;
            CHECK(t->h.r[t->h.n - 1].kind == GZ_FUND_R_NOT_LIVE && t->h.r[t->h.n - 1].why == want);
            CHECK(last_status(t, a.funding.txid, &why) == GZ_FUND_ST_NOT_LIVE && why == want);
            CHECK(gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_DEAD);
        }
        free(t);
    }
    {   /* The boundary: buried at the engine's depth exactly at the deadline is on time, live at B as before. */
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        uint8_t tx[400];
        size_t len;
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
        gz_event_t e;
        int why = -1;
        t->f.cfg.burial = 6;
        t->h.seat_closed = 1;   /* on time: the seat is not the question */
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        e = ev_tip(1001);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        e = ev_conf(a.funding.txid, 3, 1031);   /* the engine's depth at 1036, the deadline */
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_LIVE);
        CHECK(last_status(t, a.funding.txid, &why) == GZ_FUND_ST_LIVE && why == 0);
        free(t);
    }
}

static void test_member_shared_input(void)
{
    /* Two attempts of one lobby share input 0 (H11): one watch for it. */
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t tx[400], tx2[400];
    size_t len, len2;
    gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
    gz_fund_acked_in_t b = acked_in(t, SCOPE_A, 0x40, 1000, &tx2, &len2);
    gz_event_t e;
    tx2[5 + 41 + 4] = 0x55;   /* a different input 1: another funding */
    gz_tx_txid(tx2, len2, b.funding.txid);
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &b, &t->out) == GZ_OK);
    CHECK(t->f.n_watches == 5);
    /* B's funding buried: B live, A dead (its input 0 spent by B). */
    e = ev_tip(1004);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_conf(b.funding.txid, 3, 1002);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_spent(tx + 5, b.funding.txid, 3);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    /* A's own 2 watches given back; live B's guard keeps its funding, the shared input 0 and its input 1 (C-9) */
    CHECK(t->h.n == 2 && t->f.n_watches == 3 && t->h.unwatched == 2);
    {
        gz_outpoint_t g;
        CHECK(gz_fund_guard_state(&t->f, SCOPE_A, &g) == GZ_FUND_G_LIVE && memcmp(g.txid, b.funding.txid, 32) == 0);
    }
    free(t);
}

static void test_member_table_full(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t tx[400];
    size_t len;
    gz_event_t e;
    for (int i = 0; i < 20; i++) {
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, (uint8_t)(2 * i + 1), 1000, &tx, &len);
        a.scope[1] = (uint8_t)i;
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        ft_after(t);
        CHECK(t->f.n_watches <= GZ_FUND_FACTORY_WATCHES);
    }
    CHECK(t->f.untracked == 4);
    {
        uint8_t s[32];
        memcpy(s, SCOPE_A, 32);
        s[1] = 19;
        CHECK(gz_fund_scope_state(&t->f, s, NULL) == GZ_FUND_SCOPE_OPEN);
    }
    e = ev_tip(1037);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 20);
    /* A restart reloads them the same way. */
    {
        ft_t *u = ft_restart(t);
        CHECK(u->f.n_watches <= GZ_FUND_FACTORY_WATCHES);
        free(u);
    }
    free(t);
}

/* A full table: a new creation never takes the place of an Abandoned one (re-reviews of #137, round 3: two
 * attempts of one lobby). An Abandoned factory's funding can still be buried late, and C11 then revives it:
 * its watches stay. The new one is followed past the table (pending: never live), which the node does not
 * count as followed and brings to the person's attention (fundslot.c); given again, it is not added twice. */
static void test_member_evict(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t tx[400];
    size_t len;
    gz_event_t e;
    for (int i = 0; i < 16; i++) {
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, (uint8_t)(2 * i + 1), 1000, &tx, &len);
        a.scope[1] = (uint8_t)i;
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        ft_after(t);
    }
    CHECK(t->f.n_watches == GZ_FUND_FACTORY_WATCHES);
    e = ev_tip(1037);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 16 && t->f.n_watches == GZ_FUND_FACTORY_WATCHES);   /* all Abandoned, still watched */
    {
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x61, 1037, &tx, &len);
        size_t pend = 0;
        a.scope[1] = 99;
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        ft_after(t);
        CHECK(ft_count(t, GZ_ACTION_UNWATCH) == 0 && ft_count(t, GZ_ACTION_WATCH_TX) == 0);   /* none given up */
        CHECK(t->f.n_watches == GZ_FUND_FACTORY_WATCHES && t->f.untracked == 1);
        for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++)
            CHECK(t->f.fac[k].used && t->f.fac[k].state == GZ_FUND_ST_ABANDONED);
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK && ft_count(t, GZ_ACTION_SAVE) == 0);   /* given again */
        for (size_t k = 0; k < GZ_FUND_MAX_ENDED; k++)
            pend += t->f.pending[k].used && !memcmp(t->f.pending[k].funding.txid, a.funding.txid, 32);
        CHECK(pend == 1 && t->f.untracked == 1);
    }
    free(t);
}

/* Re-reviews of #137, round 3 (review D's H-1 of the signing checks): two attempts of one lobby, the
 * first Abandoned at its deadline, the second acked after it, and both funded. With room in the table
 * both are followed and both burials are reported; with the table full the first is still followed (its
 * late burial reported) and the second waits past the table, which the node brings to the person's
 * attention. Before, the second took the first's place, and the first's late burial was never seen. */
static void test_member_two_attempts_funded(void)
{
    for (int full = 0; full < 2; full++) {
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        uint8_t tx1[400], tx2[400], txo[400];
        size_t l1, l2, lo;
        gz_event_t e;
        gz_fund_acked_in_t a1 = acked_in(t, SCOPE_A, 0x41, 1000, &tx1, &l1);
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a1, &t->out) == GZ_OK);
        ft_after(t);
        for (int i = 0; full && i < 15; i++) {
            gz_fund_acked_in_t o = acked_in(t, SCOPE_B, (uint8_t)(0x81 + 2 * i), 1000, &txo, &lo);
            o.scope[1] = (uint8_t)i;
            ft_reset(t);
            CHECK(gz_fund_member_acked(&t->f, &o, &t->out) == GZ_OK);
            ft_after(t);
        }
        e = ev_tip(1037);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == (full ? 16u : 1u) && t->h.r[0].kind == GZ_FUND_R_ABANDONED);   /* attempt 1 Abandoned */
        gz_fund_acked_in_t a2 = acked_in(t, SCOPE_A, 0x71, 1037, &tx2, &l2);
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a2, &t->out) == GZ_OK);
        ft_after(t);
        int f1 = 0, f2 = 0;
        for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++) {
            f1 |= t->f.fac[k].used && !memcmp(t->f.fac[k].funding.txid, a1.funding.txid, 32);
            f2 |= t->f.fac[k].used && !memcmp(t->f.fac[k].funding.txid, a2.funding.txid, 32);
        }
        CHECK(f1 && f2 == !full && t->f.untracked == (uint64_t)full);   /* attempt 1 still followed */
        size_t n0 = t->h.n;
        e = ev_conf(a1.funding.txid, 3, 1040);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == n0 + 1 && t->h.r[n0].kind == GZ_FUND_R_FUNDED_LATE &&
              !memcmp(t->h.r[n0].funding.txid, a1.funding.txid, 32));   /* its late burial seen: live late (C11) */
        e = ev_conf(a2.funding.txid, 3, 1040);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        if (!full) CHECK(t->h.n == n0 + 2 && t->h.r[n0 + 1].kind == GZ_FUND_R_LIVE &&
                         !memcmp(t->h.r[n0 + 1].funding.txid, a2.funding.txid, 32));
        else CHECK(t->h.n == n0 + 1);   /* past the table: the node's attention, not a report */
        free(t);
    }
}

/* Re-reviews of #137, round 4, ruling 2 (safety-rule.md C7, the watch budget): with the table full of Abandoned
 * factories, the node makes room by dropping one, never silently. The victim is the oldest Abandoned factory of the
 * oldest lobby every one of whose factories is Abandoned, never one of the lobby asking, never a lobby with a
 * creation in progress (an acked factory). Dropping it saves its status "dropped", gives its watches up and frees
 * its place; a start does not follow it again, and the lobby is remembered as dropped. Only an Abandoned factory
 * held can be dropped. */
static void test_member_drop(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO), *u;
    uint8_t tx[400], keep[32], vs[32], busy[32];
    size_t len;
    gz_event_t e;
    gz_outpoint_t vo, ao;
    for (int i = 0; i < 16; i++) {
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, (uint8_t)(2 * i + 1), 1000, &tx, &len);
        a.scope[1] = (uint8_t)(i < 2 ? 0 : i);        /* lobby 0 holds the two oldest factories */
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        ft_after(t);
    }
    memcpy(keep, SCOPE_A, 32);
    keep[1] = 99;
    CHECK(!gz_fund_member_room(&t->f) && gz_fund_member_places(&t->f, keep) == 0);   /* every one acked: none to drop */
    CHECK(!gz_fund_member_victim(&t->f, keep, vs, &vo));
    e = ev_tip(1037);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 16);                                                  /* all Abandoned */
    CHECK(gz_fund_member_places(&t->f, keep) == 16);
    memcpy(busy, SCOPE_A, 32);
    busy[1] = 0;
    CHECK(gz_fund_member_places(&t->f, busy) == 14);                      /* never the asking lobby's own */
    CHECK(gz_fund_member_victim(&t->f, keep, vs, &vo) && !memcmp(vs, busy, 32));   /* the oldest lobby */
    {   /* its oldest factory: the lowest age among the lobby's */
        uint64_t lo = UINT64_MAX, vseq = 0;
        for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++) {
            if (!t->f.fac[k].used || memcmp(t->f.fac[k].scope, busy, 32) != 0) continue;
            if (t->f.fac[k].seq < lo) lo = t->f.fac[k].seq;
            if (!memcmp(t->f.fac[k].funding.txid, vo.txid, 32)) vseq = t->f.fac[k].seq;
        }
        CHECK(vseq != 0 && vseq == lo);
    }
    /* the asking lobby's own is never the victim: lobby 0 asking, the next lobby's */
    CHECK(gz_fund_member_victim(&t->f, busy, vs, &ao) && vs[1] == 2);
    /* a lobby with a creation in progress (an acked factory beside its Abandoned ones) is never dropped */
    {
        gz_fund_factory_t *x = NULL;
        for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++)
            if (t->f.fac[k].used && !memcmp(t->f.fac[k].scope, busy, 32) && memcmp(t->f.fac[k].funding.txid, vo.txid, 32))
                x = &t->f.fac[k];
        CHECK(x != NULL);
        if (x) {
            x->state = GZ_FUND_ST_ACKED;
            CHECK(gz_fund_member_victim(&t->f, keep, vs, &ao) && vs[1] == 2 && gz_fund_member_places(&t->f, keep) == 14);
            ft_reset(t);
            CHECK(gz_fund_member_drop(&t->f, busy, &vo, &t->out) == GZ_OK);   /* by hand: it is Abandoned */
            ft_after(t);
            CHECK(gz_fund_member_drop(&t->f, busy, &x->funding, &t->out) == GZ_ERR_ARGUMENT);   /* acked: never */
            x->state = GZ_FUND_ST_ABANDONED;
        }
    }
    CHECK(ft_saved_state(t) == GZ_FUND_ST_DROPPED && ft_count(t, GZ_ACTION_UNWATCH) == 3);
    CHECK(gz_fund_member_room(&t->f) && gz_fund_scope_dropped(&t->f, busy) && !gz_fund_scope_dropped(&t->f, keep));
    for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++)
        CHECK(!t->f.fac[k].used || memcmp(t->f.fac[k].funding.txid, vo.txid, 32) != 0);
    ft_reset(t);
    CHECK(gz_fund_member_drop(&t->f, busy, &vo, &t->out) == GZ_ERR_ARGUMENT && t->out.count == 0);   /* not held now */
    /* a start: the dropped factory is not followed again; the lobby is still known dropped */
    u = ft_restart(t);
    {
        size_t used = 0;
        for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++) {
            used += u->f.fac[k].used;
            CHECK(!u->f.fac[k].used || memcmp(u->f.fac[k].funding.txid, vo.txid, 32) != 0);
        }
        CHECK(used == 15 && gz_fund_member_room(&u->f) && gz_fund_scope_dropped(&u->f, busy));
    }
    free(u);
    free(t);
}

/* Re-reviews of #137, round 5. (1) Ruling 1: a lobby is dropped only if every factory of it in the table is Abandoned,
 * none of it waits past the table, and the node knows of no creation of it in progress (the `busy` question): else the
 * next lobby is tried, and with none, nothing is dropped and no place is counted. (2) Ruling 47: a factory waiting past
 * the table takes a place freed for it when it is given again, its first status saved again, so that a start puts it
 * in the table too; a stop between the drop and that save leaves it waiting with the place free, and giving it again
 * then takes the place. gz_fund_member_would_take says for which factories a place may be made. (3) Rulings 46 and 48:
 * the drops are remembered for good, past the ring of ends; once GZ_FUND_MAX_DROPS are held no further lobby is dropped,
 * so that none is forgotten. (4) A new factory names its tree, and a first status without field 40 fails a start. */
static uint8_t R5_BUSY[32];
static int r5_busy(void *ctx, const uint8_t scope[32]) { (void)ctx; return memcmp(scope, R5_BUSY, 32) == 0; }
static int r5_all(void *ctx, const uint8_t scope[32]) { (void)ctx; (void)scope; return 1; }
static int r5_held(const ft_t *t, const gz_fund_acked_in_t *a)
{
    for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++)
        if (t->f.fac[k].used && !memcmp(t->f.fac[k].funding.txid, a->funding.txid, 32)) return 1;
    return 0;
}
static int r5_pending(const ft_t *t, const gz_fund_acked_in_t *a)
{
    int n = 0;
    for (size_t k = 0; k < GZ_FUND_MAX_ENDED; k++)
        n += t->f.pending[k].used && !memcmp(t->f.pending[k].funding.txid, a->funding.txid, 32);
    return n;
}

static void test_member_drop_round5(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO), *u;
    uint8_t tx[400], txr[400], txn[400], keep[32], vs[32], l0[32], l1[32];
    size_t len, lr, ln, mark;
    gz_event_t e;
    gz_outpoint_t vo;
    for (int i = 0; i < 16; i++) {   /* lobby 0 the two oldest factories, lobby 1 the next two, then a lobby each */
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, (uint8_t)(2 * i + 1), 1000, &tx, &len);
        a.scope[1] = (uint8_t)(i < 2 ? 0 : i < 4 ? 1 : i);
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        ft_after(t);
    }
    e = ev_tip(1037);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 16);                                                  /* all Abandoned */
    memcpy(keep, SCOPE_A, 32); keep[1] = 99;
    memcpy(l0, SCOPE_A, 32); l0[1] = 0;
    memcpy(l1, SCOPE_A, 32); l1[1] = 1;
    /* (1) the table alone would drop lobby 0; with a creation of it in progress at the node, lobby 1 */
    memcpy(R5_BUSY, l0, 32);
    CHECK(gz_fund_member_victim(&t->f, keep, vs, &vo) && !memcmp(vs, l0, 32));
    CHECK(gz_fund_member_victim_if(&t->f, keep, r5_busy, NULL, vs, &vo) && !memcmp(vs, l1, 32));
    CHECK(gz_fund_member_places(&t->f, keep) == 16 && gz_fund_member_places_if(&t->f, keep, r5_busy, NULL) == 14);
    CHECK(!gz_fund_member_victim_if(&t->f, keep, r5_all, NULL, vs, &vo) && gz_fund_member_places_if(&t->f, keep, r5_all, NULL) == 0);
    /* one of lobby 0 waiting past the table: lobby 0 is not settled, lobby 1 is dropped first */
    t->f.pending[0].used = 1;
    memcpy(t->f.pending[0].scope, l0, 32);
    memset(t->f.pending[0].funding.txid, 0xee, 32);
    t->f.pending[0].deadline = 900000;
    CHECK(gz_fund_member_victim(&t->f, keep, vs, &vo) && !memcmp(vs, l1, 32) && gz_fund_member_places(&t->f, keep) == 14);
    memset(&t->f.pending[0], 0, sizeof t->f.pending[0]);
    /* (2) another lobby's factory with the table full: past the table; given again while no place: nothing again */
    gz_fund_acked_in_t ar = acked_in(t, keep, 0x70, 1040, &txr, &lr);
    CHECK(gz_fund_member_would_take(&t->f, &ar) == 1);
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &ar, &t->out) == GZ_OK);
    ft_after(t);
    CHECK(r5_pending(t, &ar) == 1 && !r5_held(t, &ar) && gz_fund_member_would_take(&t->f, &ar) == 1);
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &ar, &t->out) == GZ_OK && ft_count(t, GZ_ACTION_SAVE) == 0);
    ft_after(t);
    CHECK(r5_pending(t, &ar) == 1 && !r5_held(t, &ar));
    /* the node drops lobby 0's oldest for it, then gives it again: it takes the place, its first status saved again */
    CHECK(gz_fund_member_victim(&t->f, keep, vs, &vo) && !memcmp(vs, l0, 32));
    ft_reset(t);
    CHECK(gz_fund_member_drop(&t->f, l0, &vo, &t->out) == GZ_OK);
    ft_after(t);
    mark = t->jn;
    CHECK(gz_fund_scope_dropped(&t->f, l0) && t->f.n_drops == 1);
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &ar, &t->out) == GZ_OK && ft_saved_state(t) == GZ_FUND_ST_ACKED &&
          ft_count(t, GZ_ACTION_WATCH_TX) == 1);
    ft_after(t);
    CHECK(r5_held(t, &ar) && r5_pending(t, &ar) == 0 && gz_fund_member_would_take(&t->f, &ar) == 0 && !gz_fund_member_room(&t->f));
    /* a start: the same */
    u = ft_restart(t);
    CHECK(r5_held(u, &ar) && r5_pending(u, &ar) == 0 && gz_fund_scope_dropped(&u->f, l0) && u->f.n_drops == 1);
    free(u);
    {   /* a stop between the drop and the factory's save: it waits past the table with a place free; given again (the
         * node's pass after the start) it takes the place */
        size_t jn = t->jn;
        t->jn = mark;
        u = ft_restart(t);
        t->jn = jn;
        CHECK(r5_pending(u, &ar) == 1 && !r5_held(u, &ar) && gz_fund_member_room(&u->f) && gz_fund_scope_dropped(&u->f, l0));
        ft_reset(u);
        CHECK(gz_fund_member_acked(&u->f, &ar, &u->out) == GZ_OK && ft_saved_state(u) == GZ_FUND_ST_ACKED);
        ft_after(u);
        CHECK(r5_held(u, &ar) && r5_pending(u, &ar) == 0);
        free(u);
    }
    /* (3) the drops are kept past the ring of ends */
    for (size_t k = 0; k < GZ_FUND_MAX_ENDED; k++) {
        memset(t->f.ended[k].scope, 0x33, 32);
        t->f.ended[k].state = GZ_FUND_ST_ABANDONED;
    }
    t->f.n_ended = GZ_FUND_MAX_ENDED;
    CHECK(gz_fund_scope_dropped(&t->f, l0) && !gz_fund_scope_dropped(&t->f, l1));
    /* round 6, ruling 49 (round 5 stopped every drop here, for good): the drops cache full never stops a drop; the
     * entry let go is the oldest (no node here to say which it still needs), never lobby 0's, the newer */
    for (size_t k = t->f.n_drops; k < GZ_FUND_MAX_DROPS; k++) {
        memset(t->f.drops[k].scope, (int)(0x40 + k), 32);
        t->f.drops[k].seq = 0;
    }
    t->f.n_drops = GZ_FUND_MAX_DROPS;
    CHECK(gz_fund_member_places(&t->f, keep) == 15 && gz_fund_member_victim(&t->f, keep, vs, &vo));
    {
        gz_outpoint_t xo;
        int have = 0;
        for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++)
            if (t->f.fac[k].used && !memcmp(t->f.fac[k].scope, l1, 32)) { xo = t->f.fac[k].funding; have = 1; }
        CHECK(have);
        if (have) {
            ft_reset(t);
            CHECK(gz_fund_member_drop(&t->f, l1, &xo, &t->out) == GZ_OK && ft_saved_state(t) == GZ_FUND_ST_DROPPED);
            ft_after(t);
        }
    }
    CHECK(gz_fund_scope_dropped(&t->f, l1) && gz_fund_scope_dropped(&t->f, l0) && t->f.n_drops == GZ_FUND_MAX_DROPS);
    /* (4) the tree: a new factory without it is refused, and taken for no place; one whose transaction does not pay
     * what it names is taken for no place either */
    gz_fund_acked_in_t an = acked_in(t, SCOPE_B, 0x90, 1040, &txn, &ln);
    an.has_tree = 0;
    CHECK(gz_fund_member_would_take(&t->f, &an) == 0);
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &an, &t->out) == GZ_ERR_ARGUMENT && t->out.count == 0);
    an.has_tree = 1;
    an.amount += 1;
    CHECK(gz_fund_member_would_take(&t->f, &an) == 0);
    {   /* a member's first status without field 40 fails a start */
        long at = -1;
        for (size_t i = 0; i < t->jn; i++) {
            gz_bytes_t v;
            if (t->jrec[i].type == GZ_FUND_REC_STATUS && gz_rec_find(t->jrec[i].bytes, 40, &v) == 1 && v.len == 32) at = (long)i;
        }
        CHECK(at >= 0);
        if (at >= 0) {
            static uint8_t cut[GZ_FUND_MAX_TX + 1024];
            gz_bytes_t v;
            const gz_record_t *r = &t->jrec[at];
            gz_record_t c2;
            gz_batch_id_t b = { 1, 1 };
            ft_t *w = ft_new(0, GZ_HOST_FUNDING_AUTO);
            size_t pre;
            CHECK(gz_rec_find(r->bytes, 40, &v) == 1 && r->bytes.len <= sizeof cut);
            pre = (size_t)(v.data - r->bytes.data) - 2;                   /* its type and its length, one byte each */
            memcpy(cut, r->bytes.data, pre);
            memcpy(cut + pre, v.data + 32, r->bytes.len - pre - 34);
            c2.type = r->type;
            c2.bytes.data = cut;
            c2.bytes.len = r->bytes.len - 34;
            CHECK(gz_rec_valid(c2.bytes) && gz_rec_find(c2.bytes, 40, &v) == 0);
            CHECK(gz_fund_load(&w->f, &c2, b) == GZ_ERR_CORRUPT);
            CHECK(gz_fund_load(&w->f, r, b) == GZ_OK);
            free(w);
        }
    }
    free(t);
}

/* Re-reviews of #137, round 6. (1) Ruling 49, the review's hostile host: four lobbies of 16 acked attempts each, given
 * up, each dropped whole (one call, 16 factories, within GZ_FUND_DROP_LOBBY_ACTIONS) when the next lobby is acked: 64
 * factories dropped, and a fifth lobby pinning the table can still be dropped for a later proposal (round 5: none, for
 * good). Then forty more lobbies dropped, more than the drops cache holds: every drop made, counted once a lobby.
 * (2) A start after them: the count from the journal, the newest lobbies in the cache, a place. (3) The node's question:
 * a lobby it still needs is never let go of; with every one needed, the oldest is, counted. (4) Ruling 51: a factory's
 * first status read again, the same factory held (output, tree, ack tip), changes nothing; with another tree the start
 * fails. Every give within GZ_FUND_GIVE_ACTIONS (B-N3). */
static uint8_t R6_NEED[32];
static int r6_need(void *ctx, const uint8_t scope[32]) { (void)ctx; return memcmp(scope, R6_NEED, 32) == 0; }
static void r6_scope(uint8_t s[32], int i)
{
    memcpy(s, SCOPE_A, 32);
    s[1] = 0x50;
    s[2] = (uint8_t)i;
}

/* ft_after for a step the node takes beside the engine's own (a lobby dropped whole): its own bound, then journaled. */
static void r6_after(ft_t *t, size_t bound)
{
    CHECK(t->out.count <= bound);
    for (size_t i = 0; i < t->out.count; i++) {
        const gz_action_t *a = &t->out.slots[i];
        if (a->kind != GZ_ACTION_SAVE) continue;
        for (size_t k = 0; k < a->u.save.n_records; k++) {
            const gz_record_t *r = &a->u.save.records[k];
            if (t->jn == 4096 || t->jat + r->bytes.len > sizeof t->jbuf) exit(4);
            memcpy(t->jbuf + t->jat, r->bytes.data, r->bytes.len);
            t->jrec[t->jn].type = r->type;
            t->jrec[t->jn].bytes.data = t->jbuf + t->jat;
            t->jrec[t->jn].bytes.len = r->bytes.len;
            t->jat += r->bytes.len;
            t->jn++;
        }
    }
}

/* A fresh member engine with the node's question `fn`, t's journal loaded into it (no resume); its status in *st. */
static ft_t *r6_reload(ft_t *t, gz_fund_busy_fn fn, gz_status_t *st)
{
    ft_t *u = ft_new(0, GZ_HOST_FUNDING_AUTO);
    gz_batch_id_t b = { 1, 1 };
    gz_fund_member_set_drop_needed(&u->f, fn, NULL);
    *st = GZ_OK;
    for (size_t i = 0; i < t->jn && *st == GZ_OK; i++) *st = gz_fund_load(&u->f, &t->jrec[i], b);
    return u;
}

/* Lobby i: k factories acked at tip h, then the tip past their deadline: all Abandoned. */
static void r6_lobby(ft_t *t, int i, int k, uint32_t h, int *tag)
{
    uint8_t s[32], tx[400];
    size_t len;
    gz_event_t e;
    r6_scope(s, i);
    for (int j = 0; j < k; j++) {
        gz_fund_acked_in_t a = acked_in(t, s, (uint8_t)(*tag)++, h, &tx, &len);
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK && t->out.count <= GZ_FUND_GIVE_ACTIONS);
        ft_after(t);
    }
    e = ev_tip(h + 37);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
}

/* The victim is lobby i: dropped whole, its n factories, each its status. */
static void r6_drop(ft_t *t, const uint8_t keep[32], int i, size_t n)
{
    uint8_t vs[32], s[32];
    gz_outpoint_t vo;
    size_t got = 0;
    r6_scope(s, i);
    CHECK(gz_fund_member_victim(&t->f, keep, vs, &vo) && !memcmp(vs, s, 32));
    ft_reset(t);
    CHECK(gz_fund_member_drop_lobby(&t->f, s, &t->out, &got) == GZ_OK && got == n && ft_count(t, GZ_ACTION_SAVE) == n);
    r6_after(t, GZ_FUND_DROP_LOBBY_ACTIONS);
    CHECK(gz_fund_scope_dropped(&t->f, s));
    for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++) CHECK(!t->f.fac[k].used || memcmp(t->f.fac[k].scope, s, 32) != 0);
}

static void test_member_drop_round6(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO), *u;
    uint8_t keep[32], s[32], vs[32];
    gz_outpoint_t vo;
    gz_status_t st;
    int tag = 1, i;
    memcpy(keep, SCOPE_B, 32);
    for (i = 0; i < 5; i++) {
        if (i) r6_drop(t, keep, i - 1, 16);
        r6_lobby(t, i, 16, 1000 + 100 * (uint32_t)i, &tag);
    }
    CHECK(t->f.drop_count == 4);
    {   /* a lobby not settled is refused whole */
        size_t n = 9;
        ft_reset(t);
        CHECK(gz_fund_member_drop_lobby(&t->f, keep, &t->out, &n) == GZ_ERR_ARGUMENT && n == 0 && t->out.count == 0);
    }
    CHECK(!gz_fund_member_room(&t->f) && gz_fund_member_places(&t->f, keep) == 16);
    r6_scope(s, 4);
    CHECK(gz_fund_member_victim(&t->f, keep, vs, &vo) && !memcmp(vs, s, 32));
    for (i = 5; i < 45; i++) {
        r6_drop(t, keep, i - 1, i == 5 ? 16 : 2);
        r6_lobby(t, i, 2, 1000 + 100 * (uint32_t)i, &tag);
    }
    CHECK(t->f.drop_count == 44 && t->f.n_drops == GZ_FUND_MAX_DROPS && t->f.drops_lost == 0);
    r6_scope(s, 43);
    CHECK(gz_fund_scope_dropped(&t->f, s));
    r6_scope(s, 0);
    CHECK(!gz_fund_scope_dropped(&t->f, s));                              /* past the cache, needed by no one */
    CHECK(gz_fund_member_places(&t->f, keep) == 16 && gz_fund_member_victim(&t->f, keep, vs, &vo));
    /* (2) */
    u = ft_restart(t);
    CHECK(u->f.drop_count == 44 && u->f.n_drops == GZ_FUND_MAX_DROPS && u->f.drops_lost == 0);
    r6_scope(s, 43);
    CHECK(gz_fund_scope_dropped(&u->f, s));
    r6_scope(s, 12);
    CHECK(gz_fund_scope_dropped(&u->f, s));                               /* the 32 newest: lobbies 12 to 43 */
    r6_scope(s, 11);
    CHECK(!gz_fund_scope_dropped(&u->f, s));
    CHECK(gz_fund_member_places(&u->f, keep) == 16 && gz_fund_member_victim(&u->f, keep, vs, &vo));
    free(u);
    /* (3) */
    r6_scope(R6_NEED, 0);
    u = r6_reload(t, r6_need, &st);
    CHECK(st == GZ_OK && u->f.drop_count == 44 && u->f.drops_lost == 0);
    r6_scope(s, 0);
    CHECK(gz_fund_scope_dropped(&u->f, s));                               /* still needed: kept */
    r6_scope(s, 12);
    CHECK(!gz_fund_scope_dropped(&u->f, s));                              /* the oldest not needed let go for it */
    r6_scope(s, 13);
    CHECK(gz_fund_scope_dropped(&u->f, s));
    free(u);
    u = r6_reload(t, r5_all, &st);
    CHECK(st == GZ_OK && u->f.drops_lost == 44 - GZ_FUND_MAX_DROPS && u->f.n_drops == GZ_FUND_MAX_DROPS);
    free(u);
    {   /* (4) */
        ft_t *w = ft_new(0, GZ_HOST_FUNDING_AUTO), *x;
        static uint8_t copy[GZ_FUND_MAX_TX + 1024];
        uint8_t tx[400];
        size_t len, held = 0;
        long at = -1;
        gz_fund_acked_in_t a = acked_in(w, keep, 0xf0, 2000, &tx, &len);
        ft_reset(w);
        CHECK(gz_fund_member_acked(&w->f, &a, &w->out) == GZ_OK);
        ft_after(w);
        for (size_t k = 0; k < w->jn; k++) {
            gz_bytes_t v;
            if (w->jrec[k].type == GZ_FUND_REC_STATUS && gz_rec_find(w->jrec[k].bytes, 40, &v) == 1) at = (long)k;
        }
        CHECK(at >= 0 && w->jrec[at >= 0 ? at : 0].bytes.len <= sizeof copy);
        if (at >= 0 && w->jrec[at].bytes.len <= sizeof copy) {
            gz_bytes_t v;
            w->jrec[w->jn++] = w->jrec[at];                                 /* the same record again */
            x = r6_reload(w, NULL, &st);
            for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++) held += x->f.fac[k].used;
            CHECK(st == GZ_OK && held == 1);
            free(x);
            memcpy(copy, w->jrec[at].bytes.data, w->jrec[at].bytes.len);
            w->jrec[w->jn - 1].bytes.data = copy;
            CHECK(gz_rec_find(w->jrec[w->jn - 1].bytes, 40, &v) == 1 && v.len == 32);
            copy[(size_t)(v.data - copy)] ^= 1;                             /* another tree */
            x = r6_reload(w, NULL, &st);
            CHECK(st == GZ_ERR_CORRUPT);
            free(x);
        }
        free(w);
    }
    free(t);
}

/* Re-review B of #137, round 4 (Blocker, fix 2; M1): an ack of an outpoint the table already follows is a
 * silent match only when it is the same factory: the same tree and the same ack tip (the node's pass giving it
 * again). Another tree, or the same tree acked at another tip (a later attempt on the outpoint of one acked
 * before), is refused and counted, and the entry keeps its own ack: never judged by the other's deadline. The
 * tree digest is saved with the first status and read back. */
static void test_member_other_ack(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO), *u;
    uint8_t tx[400];
    size_t len;
    gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len), b;
    memset(a.tree_digest, 0x3c, 32);
    a.has_tree = 1;
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
    ft_after(t);
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK && t->out.count == 0 && t->f.other_ack == 0);   /* given again */
    b = a;
    b.ack_tip = 1040;                                                     /* the same tree, acked later */
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &b, &t->out) == GZ_ERR_ARGUMENT && t->out.count == 0 && t->f.other_ack == 1);
    b = a;
    b.tree_digest[5] ^= 1;                                                /* another tree */
    CHECK(gz_fund_member_acked(&t->f, &b, &t->out) == GZ_ERR_ARGUMENT && t->f.other_ack == 2);
    b = a;
    b.has_tree = 0;                                                       /* no tree named */
    CHECK(gz_fund_member_acked(&t->f, &b, &t->out) == GZ_ERR_ARGUMENT && t->f.other_ack == 3);
    for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++)
        if (t->f.fac[k].used) CHECK(t->f.fac[k].ack_tip == 1000 && t->f.fac[k].deadline == 1036 && t->f.fac[k].has_tree);
    u = ft_restart(t);
    {
        int found = 0;
        for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++)
            if (u->f.fac[k].used) {
                found = 1;
                CHECK(u->f.fac[k].has_tree && !memcmp(u->f.fac[k].tree_digest, a.tree_digest, 32));
            }
        CHECK(found);
    }
    free(u);
    free(t);
}

/* A member's own burial depth B, not the host's. */
static void test_member_own_depth(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t tx[400];
    size_t len;
    gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
    const gz_action_t *w;
    gz_event_t e;
    a.exit.B = 6;
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
    ft_after(t);
    w = ft_find(t, GZ_ACTION_WATCH_TX);
    CHECK(w && w->u.watch_tx.depth == 6 && ft_count(t, GZ_ACTION_WATCH_OUTPOINT) == 2);
    for (size_t i = 0; i < t->out.count; i++)
        if (t->out.slots[i].kind == GZ_ACTION_WATCH_OUTPOINT) CHECK(t->out.slots[i].u.watch_outpoint.depth == 6);
    e = ev_tip(1010);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_conf(a.funding.txid, 3, 1004);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 0);   /* three is not six */
    e = ev_conf(a.funding.txid, 6, 1004);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_LIVE);
    free(t);
}

/* A member down across its deadline: the first tip after the start decides
 * nothing; the report then gives Live (review B, H-1). */
static void test_member_restart_resync(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO), *u;
    uint8_t tx[400];
    size_t len;
    gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
    gz_event_t e;
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
    ft_after(t);
    u = ft_restart(t);
    free(t);
    e = ev_tip(1050);
    CHECK(ft_ev(u, &e) == GZ_OK);
    drain(u);
    CHECK(u->h.n == 0);
    e = ev_tip(1051);   /* a block before the answers */
    CHECK(ft_ev(u, &e) == GZ_OK);
    drain(u);
    CHECK(u->h.n == 0);
    e = ev_conf(a.funding.txid, 49, 1003);
    CHECK(ft_ev(u, &e) == GZ_OK);
    drain(u);
    CHECK(u->h.n == 1 && u->h.r[0].kind == GZ_FUND_R_LIVE);
    free(u);
}

/* A member's funding must match what it was given: txid, amount, script. */
static void test_member_mismatch(void)
{
    for (int k = 0; k < 3; k++) {
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        uint8_t tx[400];
        size_t len;
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
        if (k == 0) a.funding.txid[0] ^= 1;
        if (k == 1) a.amount += 1;
        if (k == 2) a.script[5] ^= 1;
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_ERR_ARGUMENT && t->f.n_watches == 0);
        free(t);
    }
}

/* Integration B12: no deadline decision at a tip until the chain view has
 * answered every watch for it (TIP_SYNCED), without any restart. Funded at
 * 1000 (deadline 1036), buried at 1003, and the next tip reported is 1050:
 * with the reports still on their way, nothing is decided; then Live. A
 * TIP_SYNCED for another height, or before a newer tip, does not count;
 * never mined, the deadline holds once 1050 is answered. */
static void test_tip_jump(void)
{
    for (int mined = 0; mined <= 1; mined++) {
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_event_t e = ev_tip(1000);
        gz_fund_plan_out_t p;
        uint8_t in0[36], id[32];
        CHECK(ft_ev(t, &e) == GZ_OK);
        p = host_fund(t, SCOPE_A, 0);
        memcpy(in0, p.tx + 5, 36);
        memcpy(id, p.funding.txid, 32);
        t->lag = 1;
        e = ev_tip(1050);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 0 && t->w.sb_n == 0);
        e = ev_tip_synced(1049);   /* another height */
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 0 && t->w.sb_n == 0);
        if (mined) {
            e = ev_conf(id, 48, 1003);
            CHECK(ft_ev(t, &e) == GZ_OK);
            e = ev_spent(in0, id, 48);
            CHECK(ft_ev(t, &e) == GZ_OK);
            e = ev_tip_synced(1050);
            CHECK(ft_ev(t, &e) == GZ_OK);
            drain(t);
            CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_LIVE && t->w.sb_n == 0);
        } else {
            e = ev_tip_synced(1050);
            CHECK(ft_ev(t, &e) == GZ_OK);
            e = ev_tip(1051);   /* a newer tip before the tick: closed again */
            CHECK(ft_ev(t, &e) == GZ_OK);
            drain(t);
            CHECK(t->h.n == 0);
            e = ev_tip_synced(1051);
            CHECK(ft_ev(t, &e) == GZ_OK);
            drain(t);
            CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_ABANDONED && t->w.sb_n == 1);
        }
        free(t);
    }
    {
        /* A member: the same jump, then the report: Live, never Abandoned. */
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        uint8_t tx[400];
        size_t len;
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
        gz_event_t e;
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        ft_after(t);
        t->lag = 1;
        e = ev_tip(1050);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 0);
        e = ev_conf(a.funding.txid, 48, 1003);
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_tip_synced(1050);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_LIVE);
        free(t);
    }
}

/* Review B's second confirmation, G-1: a watch the chain view can never
 * answer (GZ_CHAIN_WATCH_FAILED: say a funding input spent deeper than it
 * follows, which a host can name) is that watch's answer, for its factory
 * only, and that factory fails closed. Members: A's input (or funding) is
 * such a watch, B is honest; A is Abandoned at once, B still reaches Live,
 * or Abandoned at its deadline. After a start, the failure answers the watch
 * too. A host: abandoned with no spend-back, and none made at later blocks,
 * while its other factory is abandoned with its spend-back. */
static void test_watch_failed(void)
{
    for (int how = 0; how < 4; how++) {
        int by_tx = how & 1, b_mined = how >> 1;
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        uint8_t txa[400], txb[400], opa[36];
        size_t la, lb;
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &txa, &la);
        gz_fund_acked_in_t b = acked_in(t, SCOPE_B, 0x50, 1000, &txb, &lb);
        gz_event_t e;
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        ft_after(t);
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &b, &t->out) == GZ_OK);
        ft_after(t);
        e = ev_tip(1001);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 0);
        ft_op(opa, 0x40, 0);
        e = by_tx ? ev_failed_tx(a.funding.txid) : ev_failed_op(opa);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_ABANDONED && memcmp(t->h.r[0].scope, SCOPE_A, 32) == 0);
        if (b_mined) {
            e = ev_tip(1010);
            CHECK(ft_ev(t, &e) == GZ_OK);
            e = ev_conf(b.funding.txid, 8, 1003);
            CHECK(ft_ev(t, &e) == GZ_OK);
            drain(t);
            CHECK(t->h.n == 2 && t->h.r[1].kind == GZ_FUND_R_LIVE && memcmp(t->h.r[1].scope, SCOPE_B, 32) == 0);
        } else {
            e = ev_tip(1030);   /* before B's deadline: nothing */
            CHECK(ft_ev(t, &e) == GZ_OK);
            drain(t);
            CHECK(t->h.n == 1);
            e = ev_tip(1045);
            CHECK(ft_ev(t, &e) == GZ_OK);
            drain(t);
            CHECK(t->h.n == 2 && t->h.r[1].kind == GZ_FUND_R_ABANDONED && memcmp(t->h.r[1].scope, SCOPE_B, 32) == 0);
        }
        free(t);
    }
    {
        /* after a start: the failure is the watch's answer, so the factory
         * is not left waiting for a SYNCED that never comes */
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO), *u;
        uint8_t tx[400], op[36];
        size_t len;
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
        gz_event_t e;
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        ft_after(t);
        u = ft_restart(t);
        free(t);
        e = ev_tip(1001);
        CHECK(ft_ev(u, &e) == GZ_OK);
        e = ev_synced_tx(a.funding.txid);
        CHECK(ft_ev(u, &e) == GZ_OK);
        ft_op(op, 0x41, 1);
        e = ev_synced_op(op);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        CHECK(u->h.n == 0);
        ft_op(op, 0x40, 0);
        e = ev_failed_op(op);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        CHECK(u->h.n == 1 && u->h.r[0].kind == GZ_FUND_R_ABANDONED);
        free(u);
    }
    {
        /* a host: A's input can never be answered, B is fine */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_event_t e = ev_tip(1000);
        gz_fund_plan_out_t p;
        uint8_t in0[36];
        int sb0;
        CHECK(ft_ev(t, &e) == GZ_OK);
        p = host_fund(t, SCOPE_A, 0);
        memcpy(in0, p.tx + 5, 36);
        (void)host_fund(t, SCOPE_B, 0);
        sb0 = t->w.sb_n;
        e = ev_failed_op(in0);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_ABANDONED && memcmp(t->h.r[0].scope, SCOPE_A, 32) == 0);
        CHECK(t->w.sb_n == sb0);   /* no spend-back of what was never answered */
        e = ev_tip(1001);   /* the next blocks: still none */
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 1 && t->w.sb_n == sb0);
        e = ev_tip(1040);   /* B at its deadline (1036): abandoned with its spend-back */
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 2 && t->h.r[1].kind == GZ_FUND_R_ABANDONED && memcmp(t->h.r[1].scope, SCOPE_B, 32) == 0);
        CHECK(t->w.sb_n == sb0 + 1);
        free(t);
    }
}

/* Review B's second confirmation, G-2: TIP_SYNCED names its block; one for a
 * block replaced at the same height is not this tip's. Also: TIP_SYNCED arms
 * the tick (d-tipsynced-no-tick), so the decision does not wait for the next
 * event. */
static void test_tip_hash(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
    gz_event_t e = ev_tip(1000);
    CHECK(ft_ev(t, &e) == GZ_OK);
    (void)host_fund(t, SCOPE_A, 0);
    t->lag = 1;
    e = ev_tip(1037);   /* past the deadline, 1036 */
    e.u.chain.block_hash[0] = 1;
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    e = ev_tip(1037);   /* that block replaced by another at the same height */
    e.u.chain.block_hash[0] = 2;
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 0);
    e = ev_tip_synced(1037);   /* for the block replaced */
    e.u.chain.block_hash[0] = 1;
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 0 && t->w.sb_n == 0);
    e = ev_tip_synced(1037);
    e.u.chain.block_hash[0] = 2;
    CHECK(ft_ev(t, &e) == GZ_OK);
    CHECK(ft_count(t, GZ_ACTION_SET_TIMER) == 1);   /* the tick, armed by TIP_SYNCED itself */
    drain(t);
    CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_ABANDONED && t->w.sb_n == 1);
    free(t);
}

/* d-synced-tx-any: a WATCH_SYNCED for one restored factory's funding does not
 * answer another's. Members A and B restored at 1050, past both deadlines:
 * A's funding and B's two inputs answered, B's funding not: nothing for B. */
static void test_restart_two(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO), *u;
    uint8_t txa[400], txb[400], op[36];
    size_t la, lb;
    gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &txa, &la);
    gz_fund_acked_in_t b = acked_in(t, SCOPE_B, 0x50, 1000, &txb, &lb);
    gz_event_t e;
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
    ft_after(t);
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &b, &t->out) == GZ_OK);
    ft_after(t);
    u = ft_restart(t);
    free(t);
    e = ev_tip(1050);
    CHECK(ft_ev(u, &e) == GZ_OK);
    drain(u);
    CHECK(u->h.n == 0);
    e = ev_synced_tx(a.funding.txid);
    CHECK(ft_ev(u, &e) == GZ_OK);
    ft_op(op, 0x50, 0);
    e = ev_synced_op(op);
    CHECK(ft_ev(u, &e) == GZ_OK);
    ft_op(op, 0x51, 1);
    e = ev_synced_op(op);
    CHECK(ft_ev(u, &e) == GZ_OK);
    drain(u);
    CHECK(u->h.n == 0);   /* A waits for its inputs, B for its funding */
    e = ev_synced_tx(b.funding.txid);
    CHECK(ft_ev(u, &e) == GZ_OK);
    drain(u);
    CHECK(u->h.n == 1 && u->h.r[0].kind == GZ_FUND_R_ABANDONED && memcmp(u->h.r[0].scope, SCOPE_B, 32) == 0);
    free(u);
}

/* Review B's third confirmation: a watch told pending (its answer put off)
 * makes its own factory wait, never another; Live still comes from the
 * report; its WATCH_SYNCED ends the wait; and a factory never answered
 * fails closed GZ_FUND_PENDING_GRACE blocks past its deadline. */
static void test_watch_pending(void)
{
    for (int end = 0; end < 3; end++) {
        /* members A (input 0 pending) and B (honest), both past their deadline */
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        uint8_t txa[400], txb[400], op[36];
        size_t la, lb;
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &txa, &la);
        gz_fund_acked_in_t b = acked_in(t, SCOPE_B, 0x50, 1000, &txb, &lb);
        gz_event_t e;
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        ft_after(t);
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &b, &t->out) == GZ_OK);
        ft_after(t);
        e = ev_tip(1001);
        CHECK(ft_ev(t, &e) == GZ_OK);
        ft_op(op, 0x40, 0);
        e = ev_pending_op(op);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 0);   /* put off is not failed */
        e = ev_tip(1045);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_ABANDONED && memcmp(t->h.r[0].scope, SCOPE_B, 32) == 0);
        if (end == 0) {
            /* the answer comes: nothing found, so A is decided */
            e = ev_synced_op(op);
            CHECK(ft_ev(t, &e) == GZ_OK);
            drain(t);
            CHECK(t->h.n == 2 && t->h.r[1].kind == GZ_FUND_R_ABANDONED && memcmp(t->h.r[1].scope, SCOPE_A, 32) == 0);
        } else if (end == 1) {
            /* a report still decides: Live */
            e = ev_conf(a.funding.txid, 43, 1003);
            CHECK(ft_ev(t, &e) == GZ_OK);
            drain(t);
            CHECK(t->h.n == 2 && t->h.r[1].kind == GZ_FUND_R_LIVE && memcmp(t->h.r[1].scope, SCOPE_A, 32) == 0);
        } else {
            /* never answered: waits to the grace, then fails closed */
            e = ev_tip(1036 + GZ_FUND_PENDING_GRACE);
            CHECK(ft_ev(t, &e) == GZ_OK);
            drain(t);
            CHECK(t->h.n == 1);
            e = ev_tip(1036 + GZ_FUND_PENDING_GRACE + 1);
            CHECK(ft_ev(t, &e) == GZ_OK);
            drain(t);
            CHECK(t->h.n == 2 && t->h.r[1].kind == GZ_FUND_R_ABANDONED && memcmp(t->h.r[1].scope, SCOPE_A, 32) == 0);
        }
        free(t);
    }
    {
        /* a host: A's funding put off, B fine; past the deadline B is abandoned
         * with its spend-back, A waits; past the grace A is abandoned with no
         * spend-back, as for a failed watch */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_event_t e = ev_tip(1000);
        gz_fund_plan_out_t p;
        int sb0;
        CHECK(ft_ev(t, &e) == GZ_OK);
        p = host_fund(t, SCOPE_A, 0);
        (void)host_fund(t, SCOPE_B, 0);
        sb0 = t->w.sb_n;
        e = ev_pending_tx(p.funding.txid);   /* its funding's answer put off */
        CHECK(ft_ev(t, &e) == GZ_OK);
        e = ev_tip(1040);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_ABANDONED && memcmp(t->h.r[0].scope, SCOPE_B, 32) == 0);
        CHECK(t->w.sb_n == sb0 + 1);
        e = ev_tip(1036 + GZ_FUND_PENDING_GRACE + 1);
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
        CHECK(t->h.n == 2 && t->h.r[1].kind == GZ_FUND_R_ABANDONED && memcmp(t->h.r[1].scope, SCOPE_A, 32) == 0);
        CHECK(t->w.sb_n == sb0 + 1);
        free(t);
    }
}

/* Review of PR 72, P-1: back after a long absence. Funded at 1000 (deadline
 * 1036), buried at 1003, and the node starts again at 1300, more than the
 * grace past the deadline: its watches are told pending while the old
 * confirmation is linked. Nothing is decided until the answers, then Live;
 * the grace counts from when the watch went pending, not from the deadline. */
static void test_long_absence(void)
{
    {
        /* a host */
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO), *u;
        gz_event_t e = ev_tip(1000);
        gz_fund_plan_out_t p;
        uint8_t in0[36], id[32];
        int sb0;
        CHECK(ft_ev(t, &e) == GZ_OK);
        p = host_fund(t, SCOPE_A, 0);
        memcpy(in0, p.tx + 5, 36);
        memcpy(id, p.funding.txid, 32);
        u = ft_restart(t);
        free(t);
        sb0 = u->w.sb_n;
        e = ev_tip(1300);
        CHECK(ft_ev(u, &e) == GZ_OK);
        e = ev_pending_tx(id);
        CHECK(ft_ev(u, &e) == GZ_OK);
        e = ev_pending_op(in0);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        CHECK(u->h.n == 0 && u->w.sb_n == sb0);
        e = ev_conf(id, 298, 1003);
        CHECK(ft_ev(u, &e) == GZ_OK);
        e = ev_spent(in0, id, 298);
        CHECK(ft_ev(u, &e) == GZ_OK);
        e = ev_synced_tx(id);
        CHECK(ft_ev(u, &e) == GZ_OK);
        e = ev_synced_op(in0);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        CHECK(u->h.n == 1 && u->h.r[0].kind == GZ_FUND_R_LIVE && u->w.sb_n == sb0);
        free(u);
    }
    for (int answered = 0; answered <= 1; answered++) {
        /* a member: Live once answered; never answered, the grace from 1300 */
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO), *u;
        uint8_t tx[400], op[36];
        size_t len;
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
        gz_event_t e;
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        ft_after(t);
        u = ft_restart(t);
        free(t);
        e = ev_tip(1300);
        CHECK(ft_ev(u, &e) == GZ_OK);
        e = ev_pending_tx(a.funding.txid);
        CHECK(ft_ev(u, &e) == GZ_OK);
        ft_op(op, 0x40, 0);
        e = ev_pending_op(op);
        CHECK(ft_ev(u, &e) == GZ_OK);
        ft_op(op, 0x41, 1);
        e = ev_pending_op(op);
        CHECK(ft_ev(u, &e) == GZ_OK);
        drain(u);
        CHECK(u->h.n == 0);
        if (answered) {
            e = ev_conf(a.funding.txid, 298, 1003);
            CHECK(ft_ev(u, &e) == GZ_OK);
            drain(u);
            CHECK(u->h.n == 1 && u->h.r[0].kind == GZ_FUND_R_LIVE);
        } else {
            e = ev_tip(1300 + GZ_FUND_PENDING_GRACE);
            CHECK(ft_ev(u, &e) == GZ_OK);
            drain(u);
            CHECK(u->h.n == 0);
            e = ev_tip(1300 + GZ_FUND_PENDING_GRACE + 1);
            CHECK(ft_ev(u, &e) == GZ_OK);
            drain(u);
            CHECK(u->h.n == 1 && u->h.r[0].kind == GZ_FUND_R_ABANDONED);
        }
        free(u);
    }
}

/* C-1: after a start, a WATCH_PENDING that comes before the first NEW_TIP.
 * The grace must count from that first tip (1300), not from the deadline:
 * nothing is decided at 1300, and the answers give Live. */
static void test_pending_before_tip(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO), *u;
    gz_event_t e = ev_tip(1000);
    gz_fund_plan_out_t p;
    uint8_t in0[36], id[32];
    int sb0;
    CHECK(ft_ev(t, &e) == GZ_OK);
    p = host_fund(t, SCOPE_A, 0);
    memcpy(in0, p.tx + 5, 36);
    memcpy(id, p.funding.txid, 32);
    u = ft_restart(t);
    free(t);
    sb0 = u->w.sb_n;
    e = ev_pending_tx(id);   /* before any tip */
    CHECK(ft_ev(u, &e) == GZ_OK);
    e = ev_pending_op(in0);
    CHECK(ft_ev(u, &e) == GZ_OK);
    e = ev_tip(1300);
    CHECK(ft_ev(u, &e) == GZ_OK);
    drain(u);
    CHECK(u->h.n == 0 && u->w.sb_n == sb0);
    e = ev_tip(1300 + GZ_FUND_PENDING_GRACE);   /* still within the grace from 1300 */
    CHECK(ft_ev(u, &e) == GZ_OK);
    drain(u);
    CHECK(u->h.n == 0);
    e = ev_conf(id, 442, 1003);
    CHECK(ft_ev(u, &e) == GZ_OK);
    e = ev_spent(in0, id, 442);
    CHECK(ft_ev(u, &e) == GZ_OK);
    e = ev_synced_tx(id);
    CHECK(ft_ev(u, &e) == GZ_OK);
    e = ev_synced_op(in0);
    CHECK(ft_ev(u, &e) == GZ_OK);
    drain(u);
    CHECK(u->h.n == 1 && u->h.r[0].kind == GZ_FUND_R_LIVE && u->w.sb_n == sb0);
    free(u);
}

/* local-api 15.2's funds_short: the set-aside plus the most the funding can
 * pay in fee, for the coins the wallet would spend, at the funding rate. */
static void test_funds_short(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
    const uint64_t aside = 37500000;
    uint64_t need = 0, have = 0, bound1, bound2, bound197;
    /* the bound: one input at 100 sat/kvB; then more inputs cost more */
    bound1 = gz_fund_funding_fee_bound(&t->cfg, 1);
    bound2 = gz_fund_funding_fee_bound(&t->cfg, 2);
    bound197 = gz_fund_funding_fee_bound(&t->cfg, 197);
    CHECK(bound1 > 0 && bound2 > bound1 && bound197 > bound2);
    CHECK(gz_fund_funding_fee_bound(&t->cfg, 0) == bound1);       /* at least one input */
    CHECK(gz_fund_funding_fee_bound(&t->cfg, 500) == bound197);   /* no plan spends more */
    /* it bounds what a real plan of that size pays: the fake wallet's
     * two-input plan, signed, at the same rate */
    {
        gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
        gz_fund_plan_out_t res;
        uint8_t sig[GZ_FUND_MAX_SIGNED];
        size_t sig_len = 0;
        uint64_t vsize = 0;
        gz_event_t e = ev_tip(1000);
        CHECK(ft_ev(t, &e) == GZ_OK);
        ft_reset(t);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &res) == GZ_OK && res.ok);
        ft_after(t);
        CHECK(ftw_sign_plan(&t->w, res.funding.txid, sig, sizeof sig, &sig_len) == 1);
        CHECK(gz_fund_tx_vsize(sig, sig_len, &vsize, NULL) == 1);
        CHECK(gz_fund_fee(t->cfg.feerate, vsize) <= bound2);
    }
    CHECK(GZ_FUND_CHANGE_DUST == 330u);   /* wallet/tx's P2TR_DUST; test_tx_funding_port checks it there */
    /* The answer is the wallet's dry run (review of PR 80, M-1, M-2; the
     * dry run itself is tested through the real wallet builder in
     * wallet_tx_funding_port, test_can_plan). It is asked for the set-aside
     * at the host's rate. */
    t->w.can_plan = 1;
    t->w.can_have = aside + bound2 + 330;
    t->w.can_n = 2;
    CHECK(gz_fund_funds_short(&t->cfg, aside, &need, &have) == GZ_FUND_FUNDS_OK);
    CHECK(t->w.can_amount == aside && t->w.can_feerate == t->cfg.feerate);
    CHECK(need == aside + bound2 + GZ_FUND_CHANGE_DUST && have == aside + bound2 + 330);
    /* the dry run says no: short, whatever the sum says (the coins may hold
     * enough but not within the input limit, or not with change) */
    t->w.can_plan = 0;
    t->w.can_have = aside + bound2 + 1000;
    CHECK(gz_fund_funds_short(&t->cfg, aside, &need, &have) == GZ_FUND_FUNDS_SHORT);
    CHECK(need == aside + bound2 + GZ_FUND_CHANGE_DUST && have == aside + bound2 + 1000);
    /* more coins, a larger need */
    t->w.can_n = 40;
    CHECK(gz_fund_funds_short(&t->cfg, aside, &need, &have) == GZ_FUND_FUNDS_SHORT);
    CHECK(need == aside + gz_fund_funding_fee_bound(&t->cfg, 40) + GZ_FUND_CHANGE_DUST);
    /* no coins at all: short, with zeros (the floor of one input in need) */
    t->w.can_have = 0;
    t->w.can_n = 0;
    CHECK(gz_fund_funds_short(&t->cfg, aside, &need, &have) == GZ_FUND_FUNDS_SHORT);
    CHECK(have == 0 && need == aside + bound1 + GZ_FUND_CHANGE_DUST);
    /* L-2: the wallet cannot tell (it answers -1), or there is no dry run:
     * unknown, never enough, and nothing reported as had */
    t->w.can_plan = -1;
    t->w.can_have = aside * 2;
    CHECK(gz_fund_funds_short(&t->cfg, aside, &need, &have) == GZ_FUND_FUNDS_UNKNOWN);
    CHECK(have == 0);
    t->w.can_plan = 1;
    t->cfg.wallet.can_plan = NULL;
    CHECK(gz_fund_funds_short(&t->cfg, aside, &need, &have) == GZ_FUND_FUNDS_UNKNOWN);
    CHECK(gz_fund_funds_short(NULL, aside, &need, &have) == GZ_FUND_FUNDS_UNKNOWN);
    /* an answer that is neither 1 nor 0 is not enough either */
    t->cfg.wallet.can_plan = ftw_can_plan;
    t->w.can_plan = 7;
    CHECK(gz_fund_funds_short(&t->cfg, aside, &need, &have) == GZ_FUND_FUNDS_UNKNOWN);
    free(t);
}

/* Review of PR 80, L-1: the fee bound assumes key-path P2TR inputs and a
 * P2TR change; a plan with anything else is refused. */
static void test_plan_key_path(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
    gz_fund_plan_in_t in = plan_in(SCOPE_A, 0);
    gz_fund_plan_out_t r;
    gz_event_t e = ev_tip(1000);
    CHECK(ft_ev(t, &e) == GZ_OK);
    for (int k = 0; k < 2; k++) {
        t->w.p2wpkh_prev = k == 0;
        t->w.p2wsh_change = k == 1;
        ft_reset(t);
        CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r) == GZ_OK && !r.ok);
        ft_after(t);
    }
    t->w.p2wpkh_prev = t->w.p2wsh_change = 0;
    ft_reset(t);
    CHECK(gz_fund_host_plan(&t->f, &in, &t->out, &r) == GZ_OK && r.ok);
    ft_after(t);
    free(t);
}

/* The boundary re-review of PR 101: a plan record whose fee rate is 0 or above
 * the engine's bound does not load; a raised one within it is not what the
 * wallet is given at a resume (the engine's own rate is). */
static gz_bytes_t ft_plan_feerate(ft_t *t)
{
    gz_bytes_t v;
    memset(&v, 0, sizeof v);
    for (size_t i = 0; i < t->jn; i++)
        if (t->jrec[i].type == GZ_FUND_REC_PLAN && gz_rec_find(t->jrec[i].bytes, 10, &v) == 1 && v.len == 8) return v;
    v.len = 0;
    return v;
}

static void test_journal_feerate(void)
{
    gz_batch_id_t b = { 1, 1 };
    static const uint64_t bad[2] = { 0, 100000001u };
    for (int k = 0; k < 2; k++) {
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO), *u = ft_new(1, GZ_HOST_FUNDING_AUTO);
        gz_event_t e = ev_tip(700);
        gz_bytes_t v;
        size_t i;
        CHECK(ft_ev(t, &e) == GZ_OK);
        (void)host_fund(t, SCOPE_A, 0);
        v = ft_plan_feerate(t);
        CHECK(v.len == 8);
        if (v.len == 8) gz_put_u64((uint8_t *)(uintptr_t)v.data, bad[k]);
        for (i = 0; i < t->jn && t->jrec[i].type != GZ_FUND_REC_PLAN; i++) {}
        CHECK(i < t->jn && gz_fund_load(&u->f, &t->jrec[i], b) == GZ_ERR_CORRUPT);
        free(u);
        free(t);
    }
    {
        ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO), *u;
        gz_event_t e = ev_tip(700);
        gz_bytes_t v;
        CHECK(ft_ev(t, &e) == GZ_OK);
        (void)host_fund(t, SCOPE_A, 0);
        v = ft_plan_feerate(t);
        if (v.len == 8) gz_put_u64((uint8_t *)(uintptr_t)v.data, 50000);   /* raised, within the bound */
        u = ft_restart(t);
        CHECK(u->w.adopted_prev == 1 && u->w.adopt_feerate == u->cfg.feerate && u->w.adopt_feerate != 50000);
        free(u);
        free(t);
    }
}

/* F1 (the boundary review of PR 101): a journal whose fee rate was raised
 * (within the engine's bound) does not set a spend-back's fee after a
 * restart: it is the engine's own rate. */
static void test_spend_back_rate_not_journal(void)
{
    /* as test_confirm_deadline, across a restart: never signed, so the
     * spend-back is at the ordinary rate, 12 sat on 111 vB at the engine's
     * 100 sat/kvB, not 555,000 at the journal's 5,000,000 */
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_CONFIRM), *u;
    gz_event_t e = ev_tip(300);
    gz_bytes_t v;
    CHECK(ft_ev(t, &e) == GZ_OK);
    (void)host_fund(t, SCOPE_A, 0);
    v = ft_plan_feerate(t);
    CHECK(v.len == 8);
    if (v.len == 8) gz_put_u64((uint8_t *)(uintptr_t)v.data, 5000000);   /* 50,000 sat/vB */
    u = ft_restart(t);
    e = ev_tip(300 + 37);
    CHECK(ft_ev(u, &e) == GZ_OK);
    e = ev_tick();
    CHECK(ft_ev(u, &e) == GZ_OK);
    CHECK(ft_saved_state(u) == GZ_FUND_ST_ABANDONED);
    CHECK(u->w.sb_n == 1 && u->w.last_sb_fee == 12);
    free(u);
    free(t);
}

static void test_corrupt(void)
{
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO);
    gz_batch_id_t b = { 1, 1 };
    gz_record_t r;
    uint8_t buf[256];
    size_t at = 0;
    uint8_t scope[32] = { 1 }, id[32] = { 2 }, st = 4, h[4] = { 0 };
    r.bytes.data = buf;
    r.bytes.len = 0;
    /* A type of the area nobody knows, even or odd: refused (every type of the
     * area must be understood). 0x00030008 used to be such a type and is now
     * the tree profile, so the test no longer saw this refusal: types far
     * past the ones in use, so the next record type does not take them. */
    r.type = 0x0003fffeu;
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);
    r.type = 0x0003ffffu;
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);
    gz_rec_put(buf, sizeof buf, &at, 2, scope, 32);
    gz_rec_put(buf, sizeof buf, &at, 4, id, 32);
    gz_rec_put(buf, sizeof buf, &at, 6, &st, 1);
    gz_rec_put(buf, sizeof buf, &at, 8, h, 4);
    gz_rec_put(buf, sizeof buf, &at, 10, h, 4);
    r.type = GZ_FUND_REC_STATUS;
    r.bytes.len = at;
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);    /* a status of nothing planned, on a host */
    gz_rec_put(buf, sizeof buf, &at, 40, h, 4);
    r.bytes.len = at;
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);    /* an unknown even field */
    r.bytes.len = 10;
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);    /* cut short */
    r.type = GZ_FUND_REC_PLAN;
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);
    r.type = GZ_FUND_REC_SIGNED;
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);
    free(t);
    /* A member: a status for an unknown creation is history only. */
    t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    r.type = GZ_FUND_REC_STATUS;
    at = 0;
    gz_rec_put(buf, sizeof buf, &at, 2, scope, 32);
    gz_rec_put(buf, sizeof buf, &at, 4, id, 32);
    gz_rec_put(buf, sizeof buf, &at, 6, &st, 1);
    gz_rec_put(buf, sizeof buf, &at, 8, h, 4);
    gz_rec_put(buf, sizeof buf, &at, 10, h, 4);
    r.bytes.len = at;
    CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK);
    CHECK(gz_fund_scope_state(&t->f, scope, NULL) == GZ_FUND_SCOPE_LIVE);
    {   /* round 4: field 40 is now the tree digest, kept for a member's first status only */
        size_t at40 = at;
        gz_rec_put(buf, sizeof buf, &at40, 40, h, 4);
        r.bytes.len = at40;
        CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);    /* field 40 outside a first status */
    }
    {   /* An unknown even field: refused. Field 42 used to be one and is now
         * the "funded, not live" why, refused here for another reason, so
         * the test no longer saw this refusal; and an unknown odd one is
         * skipped (the same status loads). */
        size_t at_odd = at;
        gz_rec_put(buf, sizeof buf, &at, 254, h, 4);
        r.bytes.len = at;
        CHECK(gz_fund_load(&t->f, &r, b) == GZ_ERR_CORRUPT);
        at = at_odd;
        gz_rec_put(buf, sizeof buf, &at, 255, h, 4);
        r.bytes.len = at;
        CHECK(gz_fund_load(&t->f, &r, b) == GZ_OK);
    }
    {   /* A state nobody knows, below the first and above the last: refused.
         * 10 used to be the first unknown one and is now "funded, not live",
         * refused here only for its missing why, so the test no longer saw
         * this refusal. A known state in the same record loads. */
        static const uint8_t states[] = { 0, GZ_FUND_ST_NOT_LIVE + 1, 0x80, 0xff, GZ_FUND_ST_LIVE };
        for (size_t i = 0; i < sizeof states; i++) {
            st = states[i];
            at = 0;
            gz_rec_put(buf, sizeof buf, &at, 2, scope, 32);
            gz_rec_put(buf, sizeof buf, &at, 4, id, 32);
            gz_rec_put(buf, sizeof buf, &at, 6, &st, 1);
            gz_rec_put(buf, sizeof buf, &at, 8, h, 4);
            gz_rec_put(buf, sizeof buf, &at, 10, h, 4);
            r.bytes.len = at;
            CHECK(gz_fund_load(&t->f, &r, b) == (st == GZ_FUND_ST_LIVE ? GZ_OK : GZ_ERR_CORRUPT));
        }
    }
    free(t);
}

static void test_journal_replay_steps(void)
{
    /* An illegal order of statuses in a journal is refused: LIVE then
     * BROADCAST for one funding. */
    ft_t *t = ft_new(1, GZ_HOST_FUNDING_AUTO), *u;
    gz_event_t e = ev_tip(800);
    gz_fund_plan_out_t p;
    gz_batch_id_t b = { 1, 1 };
    CHECK(ft_ev(t, &e) == GZ_OK);
    p = host_fund(t, SCOPE_A, 0);
    (void)p;
    u = ft_new(1, GZ_HOST_FUNDING_AUTO);
    /* plan, signed, status broadcast, then the plan again: refused. */
    for (size_t i = 0; i < t->jn; i++) CHECK(gz_fund_load(&u->f, &t->jrec[i], b) == GZ_OK);
    CHECK(gz_fund_load(&u->f, &t->jrec[0], b) == GZ_ERR_CORRUPT);
    CHECK(gz_fund_load(&u->f, &t->jrec[1], b) == GZ_ERR_CORRUPT);
    {
        uint8_t copy[512];
        gz_record_t r2 = t->jrec[2];
        gz_bytes_t v;
        CHECK(r2.type == GZ_FUND_REC_STATUS && r2.bytes.len <= sizeof copy);
        memcpy(copy, r2.bytes.data, r2.bytes.len);
        r2.bytes.data = copy;
        CHECK(gz_rec_find(r2.bytes, 6, &v) == 1 && v.len == 1 && v.data[0] == GZ_FUND_ST_BROADCAST);
        copy[(size_t)(v.data - copy)] = GZ_FUND_ST_AWAITING;
        CHECK(gz_fund_load(&u->f, &r2, b) == GZ_ERR_CORRUPT);
        copy[(size_t)(v.data - copy)] = GZ_FUND_ST_LIVE;     /* the legal next step loads */
        CHECK(gz_fund_load(&u->f, &r2, b) == GZ_OK);
    }
    {
        /* funding_signed whose bytes are not the plan: refused at load. */
        ft_t *v = ft_new(1, GZ_HOST_FUNDING_AUTO);
        static uint8_t copy[GZ_FUND_MAX_SIGNED + 256];
        gz_record_t r2 = t->jrec[1];
        gz_bytes_t w;
        CHECK(r2.type == GZ_FUND_REC_SIGNED && r2.bytes.len <= sizeof copy);
        memcpy(copy, r2.bytes.data, r2.bytes.len);
        r2.bytes.data = copy;
        CHECK(gz_rec_find(r2.bytes, 6, &w) == 1 && w.len > 60);
        copy[(size_t)(w.data - copy) + 50] ^= 1;   /* a byte of an input's outpoint */
        CHECK(gz_fund_load(&v->f, &t->jrec[0], b) == GZ_OK);
        CHECK(gz_fund_load(&v->f, &r2, b) == GZ_ERR_CORRUPT);
        CHECK(gz_fund_load(&v->f, &t->jrec[1], b) == GZ_OK);   /* the real one loads */
        free(v);
    }
    {
        /* A broadcast status without funding_signed: refused at load. */
        ft_t *v = ft_new(1, GZ_HOST_FUNDING_AUTO);
        CHECK(t->jrec[2].type == GZ_FUND_REC_STATUS);
        CHECK(gz_fund_load(&v->f, &t->jrec[0], b) == GZ_OK);
        CHECK(gz_fund_load(&v->f, &t->jrec[2], b) == GZ_ERR_CORRUPT);
        free(v);
    }
    {
        /* An abandoned status whose spend-back spends an input the plan has not. */
        ft_t *s = ft_new(1, GZ_HOST_FUNDING_AUTO), *v;
        gz_event_t e2 = ev_tip(900);
        gz_fund_plan_out_t q;
        static uint8_t copy[GZ_FUND_MAX_SPEND_BACK + 1024];
        gz_record_t r3;
        gz_bytes_t w;
        size_t last;
        CHECK(ft_ev(s, &e2) == GZ_OK);
        q = host_fund(s, SCOPE_A, 0);
        (void)q;
        e2 = ev_tip(937);
        CHECK(ft_ev(s, &e2) == GZ_OK);
        drain(s);
        last = s->jn - 1;
        r3 = s->jrec[last];
        CHECK(r3.type == GZ_FUND_REC_STATUS && r3.bytes.len <= sizeof copy);
        memcpy(copy, r3.bytes.data, r3.bytes.len);
        r3.bytes.data = copy;
        CHECK(gz_rec_find(r3.bytes, 38, &w) == 1 && w.len == 4);
        v = ft_new(1, GZ_HOST_FUNDING_AUTO);
        for (size_t i = 0; i < last; i++) CHECK(gz_fund_load(&v->f, &s->jrec[i], b) == GZ_OK);
        gz_put_u32(copy + (size_t)(w.data - copy), 5);
        CHECK(gz_fund_load(&v->f, &r3, b) == GZ_ERR_CORRUPT);
        gz_put_u32(copy + (size_t)(w.data - copy), 0);
        CHECK(gz_fund_load(&v->f, &r3, b) == GZ_OK);
        free(v);
        free(s);
    }
    free(u);
    free(t);
}

static void test_ignored_events(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    gz_event_t e;
    memset(&e, 0, sizeof e);
    e.kind = GZ_EVENT_MESSAGE_RECEIVED;   /* factory_funded: counted, never acted on */
    CHECK(ft_ev(t, &e) == GZ_OK && t->out.count == 0 && t->f.dropped == 1);
    e.kind = GZ_EVENT_TIMER_FIRED;
    e.u.timer.timer_id = 77;
    CHECK(ft_ev(t, &e) == GZ_OK && t->out.count == 0 && t->f.dropped == 2);
    e.kind = GZ_EVENT_STORAGE_CONFIRMED;
    CHECK(ft_ev(t, &e) == GZ_OK && t->out.count == 0);
    CHECK(gz_fund_handle(NULL, &e, &t->out) == GZ_ERR_ARGUMENT);
    free(t);
}

/* ---- C4(d) for an exposure a member never acked (#123's S9) ---------------- */

/* An exposure to follow: its funding outpoint (txid of bytes `tag`, output 0) and its funding's
 * first inputs. */
static gz_fund_exposed_in_t exposed_in(const uint8_t scope[32], uint8_t tag, uint8_t ins[][36], size_t n)
{
    gz_fund_exposed_in_t x;
    memset(&x, 0, sizeof x);
    memcpy(x.scope, scope, 32);
    memset(x.funding.txid, tag, 32);
    x.funding.vout = 0;
    x.ins = (const uint8_t (*)[36])ins;
    x.n_in = n;
    return x;
}

/* A member follows an exposure it never acked (partial signatures out, then Unfinished or
 * Abandoned): its funding's inputs are watched, and once one is spent by another transaction,
 * buried, the exposure is reported Dead (C4(d)); then its watches go. Nothing is saved: the node
 * gives the exposures again after a start. */
static void test_member_exposed(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t ins[2][36], other[32];
    gz_event_t e;
    int added = -1;
    ft_op(ins[0], 0x41, 0);
    ft_op(ins[1], 0x42, 1);
    memset(other, 0x98, 32);
    gz_fund_exposed_in_t a = exposed_in(SCOPE_A, 0xa1, ins, 2);
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &a, &t->out, &added) == GZ_OK && added == 1);
    ft_after(t);
    CHECK(ft_count(t, GZ_ACTION_WATCH_OUTPOINT) == 2 && ft_count(t, GZ_ACTION_WATCH_TX) == 0 &&
          ft_count(t, GZ_ACTION_SAVE) == 0 && t->f.n_watches == 2);
    CHECK(gz_fund_scope_state(&t->f, SCOPE_A, NULL) == GZ_FUND_SCOPE_NONE);   /* not a factory: no slot end condition */
    /* given again: nothing */
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &a, &t->out, &added) == GZ_OK && added == 0 && t->out.count == 0);
    /* input 1 spent elsewhere, not yet buried: nothing; buried: Dead */
    e = ev_tip(1000);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_spent(ins[1], other, 2);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 0);
    e = ev_spent(ins[1], other, 3);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_DEAD && t->h.r[0].host == 0 && t->h.r[0].cancel_reason == 4 &&
          !memcmp(t->h.r[0].scope, SCOPE_A, 32) && !memcmp(t->h.r[0].funding.txid, a.funding.txid, 32) &&
          t->h.r[0].funding.vout == 0);
    CHECK(t->f.n_watches == 0 && t->h.unwatched == 2);
    /* gone: a later spend tells nothing */
    e = ev_spent(ins[0], other, 5);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 1);
    /* an exposure whose input is spent by its own funding, buried: never Dead; no longer followed */
    gz_fund_exposed_in_t b = exposed_in(SCOPE_B, 0xb1, ins, 1);
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &b, &t->out, &added) == GZ_OK && added == 1);
    ft_after(t);
    e = ev_spent(ins[0], b.funding.txid, 3);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 1 && t->f.n_watches == 0);
    free(t);
}

/* Two exposures of one lobby share input 0 (H11): one watch for it, held while either needs it.
 * The next attempt's funding spends it, buried: the earlier attempt is Dead, and the next one's
 * exposure (spent by its own funding) is no longer followed. */
static void test_member_exposed_shared(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t i1[2][36], i2[2][36];
    gz_event_t e;
    int added = 0;
    ft_op(i1[0], 0x41, 0);
    ft_op(i1[1], 0x42, 1);
    memcpy(i2[0], i1[0], 36);
    ft_op(i2[1], 0x52, 1);
    gz_fund_exposed_in_t a = exposed_in(SCOPE_A, 0xa1, i1, 2), b = exposed_in(SCOPE_A, 0xa2, i2, 2);
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &a, &t->out, &added) == GZ_OK && added == 1);
    ft_after(t);
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &b, &t->out, &added) == GZ_OK && added == 1);
    ft_after(t);
    CHECK(ft_count(t, GZ_ACTION_WATCH_OUTPOINT) == 2 && t->f.n_watches == 3);
    e = ev_tip(1000);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_spent(i1[0], b.funding.txid, 3);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_DEAD && !memcmp(t->h.r[0].funding.txid, a.funding.txid, 32));
    CHECK(t->f.n_watches == 0 && t->h.unwatched == 3);
    free(t);
}

/* An exposure and an acked factory of the same funding: the factory follows it (C11 and C4(d));
 * the exposure is not followed twice, in either order. */
static void test_member_exposed_acked(void)
{
    for (int order = 0; order < 2; order++) {
        ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
        uint8_t tx[400];
        size_t len;
        int added = -1;
        gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
        uint8_t ins[2][36];
        memcpy(ins[0], tx + 5, 36);
        memcpy(ins[1], tx + 5 + 41, 36);
        gz_fund_exposed_in_t x = exposed_in(SCOPE_A, 0, ins, 2);
        x.funding = a.funding;
        if (order) {
            ft_reset(t);
            CHECK(gz_fund_member_exposed(&t->f, &x, &t->out, &added) == GZ_OK && added == 1);
            ft_after(t);
        }
        ft_reset(t);
        CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
        ft_after(t);
        ft_reset(t);
        CHECK(gz_fund_member_exposed(&t->f, &x, &t->out, &added) == GZ_OK && added == 0);
        ft_after(t);
        CHECK(t->f.n_watches == 3);
        for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED; i++) CHECK(!t->f.exposed[i].used);
        free(t);
    }
}

/* The table of followed exposures is bounded (the watch budget): past it, an exposure is not
 * followed (it stays Abandoned: the safe side) and is counted; a place freed takes the next. */
static void test_member_exposed_full(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t ins[GZ_FUND_MAX_EXPOSED + 1][2][36], other[32];
    gz_event_t e;
    int added = 0;
    memset(other, 0x98, 32);
    for (size_t i = 0; i <= GZ_FUND_MAX_EXPOSED; i++) {
        ft_op(ins[i][0], (uint8_t)(0x10 + i), 0);
        ft_op(ins[i][1], (uint8_t)(0x40 + i), 1);
        gz_fund_exposed_in_t x = exposed_in(SCOPE_A, (uint8_t)(0x80 + i), ins[i], 2);
        ft_reset(t);
        CHECK(gz_fund_member_exposed(&t->f, &x, &t->out, &added) == GZ_OK);
        ft_after(t);
        CHECK(added == (i < GZ_FUND_MAX_EXPOSED));
    }
    CHECK(t->f.n_watches == 2 * GZ_FUND_MAX_EXPOSED && t->f.n_watches <= GZ_FUND_MAX_WATCHES && t->f.exposed_full == 1);
    e = ev_tip(1000);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_spent(ins[0][0], other, 3);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 1 && t->f.n_watches == 2 * GZ_FUND_MAX_EXPOSED - 2);
    gz_fund_exposed_in_t last = exposed_in(SCOPE_A, (uint8_t)(0x80 + GZ_FUND_MAX_EXPOSED), ins[GZ_FUND_MAX_EXPOSED], 2);
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &last, &t->out, &added) == GZ_OK && added == 1);
    ft_after(t);
    free(t);
}

/* A host follows no exposure; bad arguments are refused, with nothing appended. */
static void test_member_exposed_args(void)
{
    ft_t *h = ft_new(1, GZ_HOST_FUNDING_AUTO), *m = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t ins[2][36];
    int added = 0;
    ft_op(ins[0], 0x41, 0);
    ft_op(ins[1], 0x42, 1);
    gz_fund_exposed_in_t x = exposed_in(SCOPE_A, 0xa1, ins, 2);
    ft_reset(h);
    CHECK(gz_fund_member_exposed(&h->f, &x, &h->out, &added) == GZ_ERR_ARGUMENT && h->out.count == 0);
    x.n_in = 0;
    ft_reset(m);
    CHECK(gz_fund_member_exposed(&m->f, &x, &m->out, &added) == GZ_ERR_ARGUMENT && m->out.count == 0);
    x.n_in = 2;
    x.ins = NULL;
    CHECK(gz_fund_member_exposed(&m->f, &x, &m->out, &added) == GZ_ERR_ARGUMENT);
    CHECK(gz_fund_member_exposed(&m->f, NULL, &m->out, &added) == GZ_ERR_ARGUMENT);
    free(h);
    free(m);
}

/* Reviews of #128, M1: an exposure dropped after a buried spend (reported Dead, whatever the report
 * resolved; or spent by its own funding) is settled: given again, it is not followed. A Dead report
 * carries the tip. An exposure let go (its round ended some other way) is not settled. */
static void test_member_exposed_settled(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t ia[2][36], ib[1][36], ic[2][36], other[32];
    gz_event_t e;
    int added = -1;
    ft_op(ia[0], 0x41, 0); ft_op(ia[1], 0x42, 1);
    ft_op(ib[0], 0x51, 0);
    ft_op(ic[0], 0x61, 0); ft_op(ic[1], 0x62, 1);
    memset(other, 0x98, 32);
    gz_fund_exposed_in_t a = exposed_in(SCOPE_A, 0xa1, ia, 2), b = exposed_in(SCOPE_B, 0xb1, ib, 1),
                         c = exposed_in(SCOPE_A, 0xc1, ic, 2);
    CHECK(gz_fund_exposed_room(&t->f) == GZ_FUND_MAX_EXPOSED && !gz_fund_exposed_known(&t->f, &a.funding));
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &a, &t->out, &added) == GZ_OK && added == 1);
    ft_after(t);
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &b, &t->out, &added) == GZ_OK && added == 1);
    ft_after(t);
    CHECK(gz_fund_exposed_room(&t->f) == GZ_FUND_MAX_EXPOSED - 2 && gz_fund_exposed_known(&t->f, &a.funding));
    e = ev_tip(1234);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_spent(ia[0], other, 3);                     /* Dead */
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_spent(ib[0], b.funding.txid, 3);            /* its own funding */
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_DEAD && t->h.r[0].height == 1234);
    CHECK(t->f.n_watches == 0 && gz_fund_exposed_room(&t->f) == GZ_FUND_MAX_EXPOSED);
    /* given again (the Dead report resolved nothing on the signing side, or the node gives it at every tip): nothing */
    for (int k = 0; k < 2; k++) {
        ft_reset(t);
        CHECK(gz_fund_member_exposed(&t->f, k ? &b : &a, &t->out, &added) == GZ_OK && added == 0 && t->out.count == 0);
        CHECK(gz_fund_exposed_known(&t->f, k ? &b.funding : &a.funding));
    }
    /* let go: its watches go, it is not settled, and it can be given again */
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &c, &t->out, &added) == GZ_OK && added == 1);
    ft_after(t);
    int unw = t->h.unwatched;
    ft_reset(t);
    CHECK(gz_fund_member_unexpose(&t->f, &c.funding, &t->out) == GZ_OK);
    ft_after(t);
    CHECK(t->h.unwatched == unw + 2 && t->f.n_watches == 0 && !gz_fund_exposed_known(&t->f, &c.funding));
    ft_reset(t);
    CHECK(gz_fund_member_unexpose(&t->f, &c.funding, &t->out) == GZ_OK && t->out.count == 0);   /* not followed: nothing */
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &c, &t->out, &added) == GZ_OK && added == 1);
    ft_after(t);
    free(t);
}

/* The burial a spend needs is the member's B when larger than the engine's, as for its acked
 * factory; the watch asks that depth. */
static void test_member_exposed_depth(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t ia[1][36], ib[1][36], other[32];
    gz_event_t e;
    int added = 0;
    ft_op(ia[0], 0x41, 0);
    ft_op(ib[0], 0x51, 0);
    memset(other, 0x98, 32);
    gz_fund_exposed_in_t a = exposed_in(SCOPE_A, 0xa1, ia, 1), b = exposed_in(SCOPE_A, 0xb1, ib, 1);
    a.depth = 6;
    b.depth = 1;
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &a, &t->out, &added) == GZ_OK && added == 1);
    CHECK(ft_find(t, GZ_ACTION_WATCH_OUTPOINT) && ft_find(t, GZ_ACTION_WATCH_OUTPOINT)->u.watch_outpoint.depth == 6);
    ft_after(t);
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &b, &t->out, &added) == GZ_OK && added == 1);
    CHECK(ft_find(t, GZ_ACTION_WATCH_OUTPOINT) &&
          ft_find(t, GZ_ACTION_WATCH_OUTPOINT)->u.watch_outpoint.depth == t->cfg.burial);   /* never below the engine's */
    ft_after(t);
    e = ev_spent(ia[0], other, 5);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_spent(ib[0], other, 2);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 0);
    e = ev_spent(ia[0], other, 6);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 1 && !memcmp(t->h.r[0].funding.txid, a.funding.txid, 32));
    e = ev_spent(ib[0], other, 3);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 2 && !memcmp(t->h.r[1].funding.txid, b.funding.txid, 32));
    free(t);
}

/* One change per tick (8.3), exposures too: two exposures buried at once go one tick each. */
static void test_member_exposed_one_per_tick(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t ia[1][36], ib[1][36], other[32];
    gz_event_t e;
    int added = 0;
    ft_op(ia[0], 0x41, 0);
    ft_op(ib[0], 0x51, 0);
    memset(other, 0x98, 32);
    gz_fund_exposed_in_t a = exposed_in(SCOPE_A, 0xa1, ia, 1), b = exposed_in(SCOPE_A, 0xb1, ib, 1);
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &a, &t->out, &added) == GZ_OK && added == 1);
    CHECK(gz_fund_member_exposed(&t->f, &b, &t->out, &added) == GZ_OK && added == 1);
    ft_after(t);
    e = ev_spent(ia[0], other, 3);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_spent(ib[0], other, 3);
    CHECK(ft_ev(t, &e) == GZ_OK);
    e = ev_tick();
    CHECK(ft_ev(t, &e) == GZ_OK);
    CHECK(t->h.n == 1 && ft_find(t, GZ_ACTION_SET_TIMER) != NULL);   /* one, and the tick again */
    e = ev_tick();
    CHECK(ft_ev(t, &e) == GZ_OK);
    CHECK(t->h.n == 2);
    free(t);
}

/* A watch the engine already holds (an acked factory's input, H11's input 0) asks the chain view
 * nothing when an exposure asks it again, so the exposure takes what the engine already knows: a
 * spend reported before it was followed still settles it. */
static void test_member_exposed_known_spend(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t tx[400];
    size_t len;
    gz_event_t e;
    int added = 0;
    gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
    ft_after(t);
    e = ev_spent(tx + 5, a.funding.txid, 3);            /* the acked attempt's funding spends input 0, buried */
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 0);                                  /* (the factory waits for its txid's burial) */
    uint8_t ins[1][36];
    memcpy(ins[0], tx + 5, 36);
    gz_fund_exposed_in_t x = exposed_in(SCOPE_A, 0xe1, ins, 1);   /* an earlier attempt on the same input 0 */
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &x, &t->out, &added) == GZ_OK && added == 1);
    CHECK(ft_find(t, GZ_ACTION_SET_TIMER) != NULL);       /* due at once: the tick is armed */
    ft_after(t);
    drain(t);
    CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_DEAD && !memcmp(t->h.r[0].funding.txid, x.funding.txid, 32));
    free(t);
}

/* A funding whose first inputs are the same outpoint twice: one watch, given back once. */
static void test_member_exposed_dup_inputs(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t ins[2][36], other[32];
    gz_event_t e;
    int added = 0;
    ft_op(ins[0], 0x41, 0);
    memcpy(ins[1], ins[0], 36);
    memset(other, 0x98, 32);
    gz_fund_exposed_in_t a = exposed_in(SCOPE_A, 0xa1, ins, 2);
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &a, &t->out, &added) == GZ_OK && added == 1);
    ft_after(t);
    CHECK(t->f.n_watches == 1);
    e = ev_spent(ins[0], other, 3);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 1 && t->f.n_watches == 0 && t->h.unwatched == 1);
    free(t);
}

/* Follow-up to #128: a seeded exposure arms the tick only when it is not armed already (one tick). */
static void test_member_exposed_seed_tick_armed(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t tx[400];
    size_t len;
    gz_event_t e;
    int added = 0;
    gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
    ft_after(t);
    e = ev_spent(tx + 5, a.funding.txid, 3);             /* arms the tick; not run yet */
    CHECK(ft_ev(t, &e) == GZ_OK && ft_find(t, GZ_ACTION_SET_TIMER) != NULL);
    uint8_t ins[1][36];
    memcpy(ins[0], tx + 5, 36);
    gz_fund_exposed_in_t x = exposed_in(SCOPE_A, 0xe1, ins, 1);
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &x, &t->out, &added) == GZ_OK && added == 1);
    CHECK(ft_find(t, GZ_ACTION_SET_TIMER) == NULL);       /* armed already */
    ft_after(t);
    drain(t);
    CHECK(t->h.n == 1 && t->h.r[0].kind == GZ_FUND_R_DEAD && !memcmp(t->h.r[0].funding.txid, x.funding.txid, 32));
    free(t);
}

/* The settled ring keeps the newest GZ_FUND_MAX_SETTLED: past it, the oldest is forgotten and can be
 * followed again (the node's rotating scan keeps the others served), the newest stay settled. */
static void test_member_exposed_settled_churn(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    gz_event_t e;
    int added = 0;
    uint8_t ins[GZ_FUND_MAX_SETTLED + 1][1][36];
    gz_fund_exposed_in_t x[GZ_FUND_MAX_SETTLED + 1];
    for (size_t i = 0; i <= GZ_FUND_MAX_SETTLED; i++) {
        ft_op(ins[i][0], (uint8_t)(0x10 + i), 0);
        x[i] = exposed_in(SCOPE_A, (uint8_t)(0x10 + i), ins[i], 1);
        x[i].funding.vout = 7;
        ft_reset(t);
        CHECK(gz_fund_member_exposed(&t->f, &x[i], &t->out, &added) == GZ_OK && added == 1);
        ft_after(t);
        e = ev_spent(ins[i][0], x[i].funding.txid, 3);   /* by its own funding: settled */
        CHECK(ft_ev(t, &e) == GZ_OK);
        drain(t);
    }
    CHECK(t->h.n == 0 && t->f.n_watches == 0 && t->f.n_settled == GZ_FUND_MAX_SETTLED);
    CHECK(!gz_fund_exposed_known(&t->f, &x[0].funding));                    /* the oldest forgotten */
    for (size_t i = 1; i <= GZ_FUND_MAX_SETTLED; i++) CHECK(gz_fund_exposed_known(&t->f, &x[i].funding));
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &x[GZ_FUND_MAX_SETTLED], &t->out, &added) == GZ_OK && added == 0);
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &x[0], &t->out, &added) == GZ_OK && added == 1);
    ft_after(t);
    free(t);
}

/* With the engine's burial above the member's B, a member's acked factory and its exposures ask the
 * larger depth, so a watch both hold is asked at one depth, and a spend counts only at that depth. */
static void test_member_depth_burial_above_b(void)
{
    ft_t *t = ft_new(0, GZ_HOST_FUNDING_AUTO);
    uint8_t tx[400], other[32];
    size_t len;
    gz_event_t e;
    int added = 0;
    t->f.cfg.burial = 6;
    memset(other, 0x98, 32);
    gz_fund_acked_in_t a = acked_in(t, SCOPE_A, 0x40, 1000, &tx, &len);   /* exit B 3 */
    ft_reset(t);
    CHECK(gz_fund_member_acked(&t->f, &a, &t->out) == GZ_OK);
    for (size_t i = 0; i < t->out.count; i++) {
        if (t->out.slots[i].kind == GZ_ACTION_WATCH_TX) CHECK(t->out.slots[i].u.watch_tx.depth == 6);
        if (t->out.slots[i].kind == GZ_ACTION_WATCH_OUTPOINT) CHECK(t->out.slots[i].u.watch_outpoint.depth == 6);
    }
    ft_after(t);
    uint8_t ins[1][36];
    memcpy(ins[0], tx + 5 + 41, 36);                       /* the factory's input 1, shared */
    gz_fund_exposed_in_t x = exposed_in(SCOPE_A, 0xe1, ins, 1);
    x.depth = 3;
    ft_reset(t);
    CHECK(gz_fund_member_exposed(&t->f, &x, &t->out, &added) == GZ_OK && added == 1);
    CHECK(ft_find(t, GZ_ACTION_WATCH_OUTPOINT) && ft_find(t, GZ_ACTION_WATCH_OUTPOINT)->u.watch_outpoint.depth == 6);
    ft_after(t);
    e = ev_spent(ins[0], other, 3);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 0);                                    /* buried to B, not to the engine's depth */
    e = ev_spent(ins[0], other, 6);
    CHECK(ft_ev(t, &e) == GZ_OK);
    drain(t);
    CHECK(t->h.n == 2 && t->h.r[0].kind == GZ_FUND_R_DEAD && t->h.r[1].kind == GZ_FUND_R_DEAD);
    free(t);
}

int main(void)
{
    test_fees();
    test_tx_sizes();
    test_init();
    test_auto_live();
    test_plans();
    test_h1();
    test_confirm();
    test_confirm_deadline();
    test_end_sent();
    test_abandon_replace();
    test_abandon_unseen_then_late();
    test_host_dead_and_reorg();
    test_wallet_checked();
    test_must_kept();
    test_no_change_plan();
    test_member_shapes();
    test_speedup_rules();
    test_deadline_basis();
    test_deadline_after_restart();
    test_deadline_pending();
    test_restart_resync();
    test_reuse_new_basis();
    test_too_late();
    test_guards();
    test_spend_back_settled();
    test_adopt();
    test_restart_broadcast();
    test_member();
    test_tree_profile_c4();
    test_member_late_too_late();
    test_member_closed_output();
    test_member_late_depth_above_b();
    test_member_shared_input();
    test_member_table_full();
    test_member_evict();
    test_member_two_attempts_funded();
    test_member_drop();
    test_member_drop_round5();
    test_member_drop_round6();
    test_member_other_ack();
    test_member_own_depth();
    test_member_restart_resync();
    test_member_mismatch();
    test_member_exposed();
    test_member_exposed_shared();
    test_member_exposed_acked();
    test_member_exposed_full();
    test_member_exposed_args();
    test_member_exposed_settled();
    test_member_exposed_depth();
    test_member_exposed_one_per_tick();
    test_member_exposed_known_spend();
    test_member_exposed_dup_inputs();
    test_member_exposed_seed_tick_armed();
    test_member_exposed_settled_churn();
    test_member_depth_burial_above_b();
    test_tip_jump();
    test_watch_failed();
    test_tip_hash();
    test_restart_two();
    test_watch_pending();
    test_long_absence();
    test_pending_before_tip();
    test_funds_short();
    test_plan_key_path();
    test_corrupt();
    test_journal_feerate();
    test_spend_back_rate_not_journal();
    test_journal_replay_steps();
    test_ignored_events();
    if (g_fail) {
        fprintf(stderr, "%d failed\n", g_fail);
        return 1;
    }
    printf("funding: all passed\n");
    return 0;
}

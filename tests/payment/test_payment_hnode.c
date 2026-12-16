/* Slice 5 piece 2: the host's node port (spec/host-node.md HN-1 to HN-9) and
 * its rules, against the fake node of HN-9 (tests/payment/fake_node.h), with
 * the quote of piece 1 (gazpacho/payment_ext.h) giving the node its limits.
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * Ledgers in msat: the fake's node, outside payee, route and public payer;
 * the member's channel side as the host fulfils (the member pays amt_in) or
 * fails back (nothing moves). Rule-off builds (gazpacho/payment_rules.h) run
 * with the fake's guard off (HN-9: a rule-off run with the guard on proves
 * nothing) and assert the loss: 23 track before pay (two payments for one
 * hash), 24 the limits (paid above the quote), 25 no answer is not a failure
 * (the host pays the node and refunds the member), 26 the hold invoice read
 * back (a wrong invoice reaches the member), 27 the node's readiness (paid
 * against a chain view 3 blocks off), 28 a lost pay read as never started
 * (the member refunded, a late request paid by the node). */
#include "gazpacho/host_node.h"
#include "gazpacho/payment_ext.h"
#include "gazpacho/payment_rules.h"
#include "gazpacho/signing.h"
#include "fake_node.h"
#include "../check.h"

#include <secp256k1.h>
#include <string.h>

static secp256k1_context *ctx;

#define NET "bcrt"
#define TIP 1000u
#define NOW 1800000000ull
#define K_OUT 24u
#define AMT_OUT 50000000ull     /* 50,000 sat */
#define RFL 60000ull            /* route_fee_limit, 60 sat */
#define AMT_IN 50110000ull      /* amt_out + 60 + the terms' 50 sat */
#define ROUTE_FEE 42000ull
#define INV_C 80u

static const uint8_t node_sec[32] = {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11,
                                     0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11,
                                     0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11};
static const uint8_t node2_sec[32] = {0x12, 0x12, 0x12, 0x12, 0x12, 0x12, 0x12, 0x12, 0x12, 0x12, 0x12,
                                      0x12, 0x12, 0x12, 0x12, 0x12, 0x12, 0x12, 0x12, 0x12, 0x12, 0x12,
                                      0x12, 0x12, 0x12, 0x12, 0x12, 0x12, 0x12, 0x12, 0x12, 0x12};
static const uint8_t payee_sec[32] = {0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22,
                                      0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22,
                                      0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22};

static void sha(const uint8_t in[32], uint8_t out[32])
{
    gz_sign_sha256_t s;
    gz_sign_sha256_init(&s);
    gz_sign_sha256_write(&s, in, 32);
    gz_sign_sha256_done(&s, out);
}

static void preimage_of(uint8_t n, uint8_t pre[32], uint8_t hash[32])
{
    memset(pre, n, 32);
    sha(pre, hash);
}

/* signet's constants (exit.md 4.3) at depth d = 2 */
static gz_pay_chan_t chan(void)
{
    gz_pay_chan_t c;
    memset(&c, 0, sizeof c);
    c.n = 5;
    c.A = 6;
    c.B = 3;
    c.M = 14;
    c.M_host = 8;
    c.host_stop_credit = TIP + 5000u;
    c.host_force_by = TIP + 4000u;
    c.fee_ppm = 1000;
    c.payment_min_sat = 1;
    c.payment_max_sat = 1000000;
    c.design2 = 1;
    c.path_seq1 = 1;
    return c;
}

/* The quote of piece 1 for `hash` with 184 blocks of route room, the
 * member's add at h_in = tip + 263, and the limit the host's check gives
 * its node with the node's tip at `node_tip` (187 at equal tips). */
typedef struct {
    gz_pw_issued_t iss;
    gz_pw_add_t add;
    uint32_t limit;
} quoted_t;

static quoted_t quoted(const uint8_t hash[32], uint32_t node_tip)
{
    gz_pay_chan_t c = chan();
    gz_pw_quote_ask_t a;
    quoted_t x;
    uint8_t cid[32], qid[32], nid[33];
    memset(&x, 0, sizeof x);
    memset(&a, 0, sizeof a);
    memset(cid, 0xc1, 32);
    memset(qid, 0x9d, 32);
    memset(nid, 0x02, 33);
    memcpy(a.payment_hash, hash, 32);
    a.amt_out_msat = AMT_OUT;
    a.c = INV_C;
    a.route_fee_limit_msat = RFL;
    a.route_cltv = 184;
    a.K_out = K_OUT;
    CHECK(gz_pw_quote_make(&c, cid, qid, nid, NOW, &a, &x.iss.q) == 0);
    x.iss.inv_c = INV_C;
    memcpy(x.add.channel_id, cid, 32);
    memcpy(x.add.payment_hash, hash, 32);
    x.add.amount_msat = AMT_IN;
    x.add.cltv_expiry = gz_pw_h_in(TIP, x.iss.q.cltv_budget, c.n, c.A, c.B, c.M_host);
    x.add.amt_to_forward_msat = AMT_OUT;
    CHECK(x.add.cltv_expiry == TIP + 263u);
    CHECK(gz_pw_host_check(&c, &x.iss, 0, 0, &x.add, K_OUT, TIP, node_tip, NOW, &x.limit) == 0);
    return x;
}

/* the member's side: the host fulfils (the member pays amt_in to the host)
 * on success, fails back (nothing) otherwise */
typedef struct {
    int64_t member, host;
} chan_ledger_t;

static chan_ledger_t member_side(const gz_hn_pay_res_t *r, const uint8_t hash[32])
{
    chan_ledger_t L = {0, 0};
    uint8_t h[32];
    if (r->state == GZ_HN_PAY_SUCCEEDED) {
        sha(r->preimage, h);
        CHECK(memcmp(h, hash, 32) == 0);   /* the preimage the member checks (PW-7) */
        L.member = -(int64_t)AMT_IN;
        L.host = (int64_t)AMT_IN;
    }
    return L;
}

/* the member as it really acts: it pays only for a preimage of the hash,
 * and refuses a wrong one (review B of #279, M-b2) */
static chan_ledger_t member_checks(const gz_hn_pay_res_t *r, const uint8_t hash[32])
{
    chan_ledger_t L = {0, 0};
    uint8_t h[32];
    if (r->state != GZ_HN_PAY_SUCCEEDED) return L;
    sha(r->preimage, h);
    if (memcmp(h, hash, 32) != 0) return L;
    L.member = -(int64_t)AMT_IN;
    L.host = (int64_t)AMT_IN;
    return L;
}

static gz_hn_port_t port;

/* a track that answers a state outside HN-2's four */
static int odd_track(void *c, const uint8_t hash[32], gz_hn_pay_res_t *out)
{
    (void)c;
    (void)hash;
    memset(out, 0, sizeof *out);
    out->state = 9;
    out->cls = GZ_HN_OK;
    return 0;
}

static void start(fake_node_t *f, gz_hn_t *h, int guard)
{
    fn_init(f, ctx, node_sec, NET, TIP);
    f->guard = (uint8_t)guard;
    port = fn_port(f);
    CHECK(gz_hn_start(h, &port, NET, NULL, 1) == GZ_HN_OK);
}

/* ---- SIM-W1 through the port: the node pays within the quote's limits ---- */

static void sim_w1_through_node(void)
{
    fake_node_t f;
    gz_hn_t h;
    gz_hn_pay_res_t r;
    chan_ledger_t L;
    const char *inv;
    uint8_t pre[32], hash[32];
    quoted_t x;
    preimage_of(1, pre, hash);
    x = quoted(hash, TIP);
    CHECK(x.limit == 187u);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &inv) == 0);
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, x.iss.q.route_fee_limit_msat, x.limit, 60, &r);
    CHECK(r.state == GZ_HN_PAY_SUCCEEDED && r.route_fee_msat == ROUTE_FEE && memcmp(r.preimage, pre, 32) == 0);
    L = member_side(&r, hash);
    CHECK(L.member == -50110000 && L.host == 50110000);
    CHECK(f.node == -50042000 && f.payee == 50000000 && f.route == 42000);
    CHECK(L.host + f.node == 68000);   /* host_fee + the unused budget (PW-10) */
    CHECK(f.pays[0].expiry == TIP + 120u && f.pays[0].expiry <= x.add.cltv_expiry - 76u);
    /* the node's one part, the limits handed as given */
    CHECK(f.pay_calls == 1 && fn_paid_count(&f, hash) == 1 && f.violations == 0);
    /* HN-1a: track came first */
    CHECK(f.n_log == 2 && f.calls_log[0] == 2 && f.calls_log[1] == 1);
}

/* ---- SIM-W2, HN-T2: limits are hard (HN-1b) ---- */

static void sim_w2_limits(void)
{
    int guard = GZ_PAY_RULE(GZ_PAY_RULE_HN_LIMITS);
    fake_node_t f;
    gz_hn_t h;
    gz_hn_pay_res_t r;
    chan_ledger_t L;
    const char *inv;
    uint8_t pre[32], hash[32];
    quoted_t x;
    /* the route needs 61 sat against the quote's 60 */
    preimage_of(2, pre, hash);
    x = quoted(hash, TIP);
    start(&f, &h, guard);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, RFL + 1000u, 120, FN_SUCCEED, 0, &inv) == 0);
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, x.iss.q.route_fee_limit_msat, x.limit, 60, &r);
    L = member_side(&r, hash);
    if (GZ_PAY_RULE(GZ_PAY_RULE_HN_LIMITS)) {
        CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NO_ROUTE);
        CHECK(gz_hn_fail_code(r.cls) == GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE);   /* no_route_in_quote (PW-22) */
        CHECK(L.member == 0 && L.host == 0 && f.node == 0 && f.payee == 0 && f.route == 0);
    } else {
        /* limits not passed, guard off: paid 61 sat of route; the host's
         * net 49 sat, its own loss of the excess, never the member's */
        CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.node == -50061000 && L.member == -50110000);
        CHECK(L.host + f.node == 49000);
    }
    /* 1 msat above the fee limit (HN-T2) */
    preimage_of(3, pre, hash);
    x = quoted(hash, TIP);
    start(&f, &h, guard);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, RFL + 1u, 120, FN_SUCCEED, 0, &inv) == 0);
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, x.limit, 60, &r);
    if (GZ_PAY_RULE(GZ_PAY_RULE_HN_LIMITS)) CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NO_ROUTE && f.node == 0);
    else {
        L = member_side(&r, hash);
        CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.route == (int64_t)RFL + 1 && L.host + f.node == 49999);
    }
    /* 1 block above the CLTV limit */
    preimage_of(4, pre, hash);
    x = quoted(hash, TIP);
    start(&f, &h, guard);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, x.limit + 1u, FN_SUCCEED, 0, &inv) == 0);
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, x.limit, 60, &r);
    if (GZ_PAY_RULE(GZ_PAY_RULE_HN_LIMITS)) {
        CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NO_ROUTE && f.node == 0 && f.payee == 0);
    } else {
        /* the node's expiry one block past h_in − Δ_pay */
        CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.pays[0].expiry == x.add.cltv_expiry - 76u + 1u);
    }
    /* exactly at both limits: paid */
    preimage_of(5, pre, hash);
    x = quoted(hash, TIP);
    start(&f, &h, guard);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, RFL, x.limit, FN_SUCCEED, 0, &inv) == 0);
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, x.limit, 60, &r);
    CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.node == -50060000 && f.pays[0].expiry == x.add.cltv_expiry - 76u);
    CHECK(f.violations == 0);
    /* an adapter that cannot enforce the limits is not used to pay */
    preimage_of(6, pre, hash);
    start(&f, &h, guard);
    port.enforces_limits = 0;
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &inv) == 0);
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    if (GZ_PAY_RULE(GZ_PAY_RULE_HN_LIMITS))
        CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NODE_UNREADY && f.pay_calls == 0 && f.track_calls == 0 &&
              f.node == 0);
    else
        CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.node == -50042000);
}

/* ---- HN-T1, SIM-W3 at the port: one payment per hash across a restart ---- */

static void hn_t1_restart(void)
{
    /* each node answer, the first call's answer lost (or the call never
     * reaching the node), then the host restarts and pays again */
    static const struct { uint8_t script; uint8_t lose_before; uint8_t first, second; } t[] = {
        {FN_SUCCEED, 0, GZ_HN_PAY_SUCCEEDED, GZ_HN_PAY_SUCCEEDED},
        {FN_FAIL, 0, GZ_HN_PAY_FAILED, GZ_HN_PAY_FAILED},
        {FN_IN_FLIGHT, 0, GZ_HN_PAY_IN_FLIGHT, GZ_HN_PAY_IN_FLIGHT},
        {FN_SUCCEED, 1, GZ_HN_PAY_NO_ANSWER, GZ_HN_PAY_SUCCEEDED},   /* lost: never "unknown" (L-1) */
    };
    int guard;
    for (guard = 0; guard < 2; guard++) {
        size_t i;
        if (!GZ_PAY_RULE(GZ_PAY_RULE_HN_TRACK) && guard) continue;   /* rule off: guard off only */
        for (i = 0; i < sizeof t / sizeof t[0]; i++) {
            fake_node_t f;
            gz_hn_t h, h2;
            gz_hn_pay_res_t r;
            const char *inv;
            uint8_t pre[32], hash[32];
            preimage_of((uint8_t)(10u + i), pre, hash);
            start(&f, &h, guard);
            CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, t[i].script, GZ_HN_PAYEE_REFUSED, &inv) ==
                  0);
            if (t[i].lose_before) f.lose_before = 1;
            else f.lose_after = 1;
            gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
            CHECK(r.state == t[i].first);   /* HN-1c: the lost answer read from track, never a failure of its own */
            if (t[i].script == FN_FAIL) CHECK(r.cls == GZ_HN_PAYEE_REFUSED);
            /* restart: a new link, the same node */
            CHECK(gz_hn_start(&h2, &port, NET, f.info.node_id, 1) == GZ_HN_OK);
            gz_hn_pay(&h2, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
            if (t[i].script == FN_IN_FLIGHT) fn_resolve(&f, hash, 1, 0);
            if (GZ_PAY_RULE(GZ_PAY_RULE_HN_TRACK) || t[i].lose_before) {
                CHECK(r.state == t[i].second);
                /* one node payment per hash, whatever the answer */
                CHECK(f.pay_calls == 1u);
                CHECK(fn_paid_count(&f, hash) == (t[i].script == FN_FAIL ? 0 : 1));
                CHECK(f.node == (t[i].script == FN_FAIL ? 0 : -50042000) && f.violations == 0);
                gz_hn_track(&h2, hash, &r);
                CHECK(r.state == (t[i].script == FN_FAIL ? GZ_HN_PAY_FAILED : GZ_HN_PAY_SUCCEEDED));
            } else if (t[i].script == FN_FAIL) {
                /* rule off: the hash tried again after a final failure (PW-23
                 * broken); the payee refuses again, nothing paid */
                CHECK(f.pay_calls == 2u && fn_paid_count(&f, hash) == 0 && f.node == 0);
            } else {
                /* rule off, guard off: the hash paid twice, the host's loss
                 * of one amt_out + route fee (node −100,084 sat) */
                CHECK(f.pay_calls == 2u && fn_paid_count(&f, hash) == 2 && f.violations == 1);
                CHECK(f.node == -100084000 && f.payee == 100000000);
            }
        }
    }
    /* track always precedes pay, also on a fresh hash */
    if (GZ_PAY_RULE(GZ_PAY_RULE_HN_TRACK)) {
        fake_node_t f;
        gz_hn_t h;
        gz_hn_pay_res_t r;
        const char *inv;
        uint8_t pre[32], hash[32];
        preimage_of(20, pre, hash);
        start(&f, &h, 1);
        CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_IN_FLIGHT, 0, &inv) == 0);
        gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
        gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
        CHECK(r.state == GZ_HN_PAY_IN_FLIGHT && f.pay_calls == 1);
        CHECK(f.n_log == 3 && f.calls_log[0] == 2 && f.calls_log[1] == 1 && f.calls_log[2] == 2);
        /* the node's own guard is a second guard: its already_paid answer is
         * read through track, never reported as a failure */
        fn_resolve(&f, hash, 0, GZ_HN_NO_ROUTE);
        gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
        CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NO_ROUTE && f.pay_calls == 1);   /* PW-23: never again */
    }
}

/* ---- Review A of #279, M-2: a lost track answer stops the pay (HN-1a) ---- */

static void hn_t1_track_lost(void)
{
    fake_node_t f;
    gz_hn_t h, h2;
    gz_hn_pay_res_t r;
    const char *inv;
    uint8_t pre[32], hash[32];
    if (GZ_PAY_RULE(GZ_PAY_RULE_HN_TRACK)) {
        /* a fresh hash: the track gives no answer, nothing is paid; the next call pays once */
        preimage_of(90, pre, hash);
        start(&f, &h, 0);
        CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &inv) == 0);
        f.track_lost = 1;
        gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
        CHECK(r.state == GZ_HN_PAY_NO_ANSWER && f.pay_calls == 0 && f.node == 0);
        gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
        CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.pay_calls == 1 && f.node == -50042000 && fn_paid_count(&f, hash) == 1);
    }
    /* paid before a restart; after it the first track is lost, the node's own
     * guard off: the track-first rule alone keeps it to one payment */
    preimage_of(91, pre, hash);
    start(&f, &h, 0);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &inv) == 0);
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.node == -50042000);
    CHECK(gz_hn_start(&h2, &port, NET, f.info.node_id, 1) == GZ_HN_OK);
    f.track_lost = 1;
    gz_hn_pay(&h2, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    if (GZ_PAY_RULE(GZ_PAY_RULE_HN_TRACK)) {
        CHECK(r.state == GZ_HN_PAY_NO_ANSWER && f.pay_calls == 1 && fn_paid_count(&f, hash) == 1);
        CHECK(f.node == -50042000 && f.violations == 0);
    } else {
        /* the hash paid twice: the host's loss of 50,042 sat */
        CHECK(f.pay_calls == 2 && fn_paid_count(&f, hash) == 2 && f.node == -100084000);
    }
}

/* ---- Review A of #279, L-1: a pay request that arrives late ---- */

static void hn_l1_late_pay(void)
{
    fake_node_t f;
    gz_hn_t h;
    gz_hn_pay_res_t r;
    chan_ledger_t L = {0, 0};
    const char *inv;
    uint8_t pre[32], hash[32];
    int failed_back = 0;
    quoted_t x;
    preimage_of(95, pre, hash);
    x = quoted(hash, TIP);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &inv) == 0);
    /* the request leaves, its answer is lost, the node has not seen it yet */
    f.pay_late = 1;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, x.limit, 60, &r);
    CHECK(f.n_pays == 0 && f.late.pending);
    /* the engine fails the member back on a failure or "never started";
     * otherwise it waits and tracks again */
    if (r.state == GZ_HN_PAY_FAILED || r.state == GZ_HN_PAY_UNKNOWN) failed_back = 1;
    if (GZ_PAY_RULE(GZ_PAY_RULE_HN_LOST)) CHECK(r.state == GZ_HN_PAY_NO_ANSWER && !failed_back);
    else CHECK(r.state == GZ_HN_PAY_UNKNOWN && failed_back);
    /* the request reaches the node; the node pays */
    CHECK(fn_deliver_late(&f) == 1 && f.node == -50042000 && f.payee == 50000000);
    if (!failed_back) {
        gz_hn_track(&h, hash, &r);
        L = member_side(&r, hash);
    }
    if (GZ_PAY_RULE(GZ_PAY_RULE_HN_LOST)) {
        CHECK(r.state == GZ_HN_PAY_SUCCEEDED && L.member == -50110000 && L.host + f.node == 68000);
    } else {
        /* the member refunded, the node paid: the host's loss of 50,042 sat */
        CHECK(L.member == 0 && L.host + f.node == -50042000);
    }
    if (!GZ_PAY_RULE(GZ_PAY_RULE_HN_LOST)) return;
    /* when "unknown" becomes final: the invoice expired and the call's
     * timeout passed, plus GZ_HN_LATE_SLACK_S */
    CHECK(gz_hn_lost_pay_final(NOW, TIP, 60, NOW + 3600u, NOW + 3600u + GZ_HN_LATE_SLACK_S - 1u, TIP + 3u) == 0);
    CHECK(gz_hn_lost_pay_final(NOW, TIP, 60, NOW + 3600u, NOW + 3600u + GZ_HN_LATE_SLACK_S, TIP + 3u) == 1);
    CHECK(gz_hn_lost_pay_final(NOW, TIP, 60, NOW + 10u, NOW + 60u + GZ_HN_LATE_SLACK_S - 1u, TIP + 2u) == 0);
    CHECK(gz_hn_lost_pay_final(NOW, TIP, 60, NOW + 10u, NOW + 60u + GZ_HN_LATE_SLACK_S, TIP + 2u) == 1);
    /* review B of #279, L-b2: the clock alone is not enough; the tip must
     * have moved one block per 20 min of the span (half the expected rate), at least 2 */
    CHECK(gz_hn_lost_pay_final(NOW, TIP, 60, NOW + 3600u, NOW + 3600u + GZ_HN_LATE_SLACK_S, TIP + 2u) == 0);
    CHECK(gz_hn_lost_pay_final(NOW, TIP, 60, NOW + 3600u, NOW + 1000000000u, TIP) == 0);   /* a forward clock jump */
    CHECK(gz_hn_lost_pay_final(NOW, TIP, 60, NOW + 10u, NOW + 60u + GZ_HN_LATE_SLACK_S, TIP + 1u) == 0);
    CHECK(gz_hn_lost_pay_final(NOW, TIP, 60, NOW + 10u, NOW + 1000000000u, TIP + 1u) == 0);
    CHECK(gz_hn_lost_pay_final(NOW, TIP, 60, NOW + 10u, NOW + 1000000000u, TIP - 5u) == 0);   /* a tip going back */
    /* never by wrapping */
    CHECK(gz_hn_lost_pay_final(UINT64_MAX - 10u, TIP, 60, 0, 1000, UINT32_MAX) == 0);
    CHECK(gz_hn_lost_pay_final(NOW, TIP, 60, UINT64_MAX - 100u, UINT64_MAX, UINT32_MAX) == 0);
    CHECK(gz_hn_lost_pay_final(UINT64_MAX - GZ_HN_LATE_SLACK_S - 60u, TIP, 60, 0, UINT64_MAX, TIP + 2u) == 1);
    CHECK(gz_hn_lost_pay_final(0, TIP, 60, UINT64_MAX - 100u, 1000, TIP + 2u) == 0);   /* the bound would wrap to 499 */
    CHECK(gz_hn_lost_pay_final(UINT64_MAX - GZ_HN_LATE_SLACK_S - 60u, UINT32_MAX - 1u, 60, 0, UINT64_MAX, UINT32_MAX) == 0);
    /* the node refusing as unready, then knowing nothing: a failure (nothing started), not a lost request */
    preimage_of(96, pre, hash);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &inv) == 0);
    f.answer_node_unready = 1;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NODE_UNREADY && f.node == 0);
}

/* ---- HN-T3, SIM-W4 at the port: no answer is never a failure (HN-1c) ---- */

static void hn_t3_no_answer(void)
{
    fake_node_t f;
    gz_hn_t h;
    gz_hn_pay_res_t r;
    chan_ledger_t L;
    const char *inv;
    uint8_t pre[32], hash[32];
    int guard = GZ_PAY_RULE(GZ_PAY_RULE_HN_NO_ANSWER);
    /* the connection drops while the node pays */
    preimage_of(30, pre, hash);
    start(&f, &h, guard);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &inv) == 0);
    f.lose_after = 1;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    L = member_side(&r, hash);
    if (GZ_PAY_RULE(GZ_PAY_RULE_HN_NO_ANSWER)) {
        CHECK(r.state == GZ_HN_PAY_SUCCEEDED && memcmp(r.preimage, pre, 32) == 0);
        CHECK(L.member == -50110000 && L.host + f.node == 68000);
    } else {
        /* read as a failure: the member refunded, the node paid: the host's
         * loss of 50,042 sat */
        CHECK(r.state == GZ_HN_PAY_FAILED && L.member == 0 && L.host == 0);
        CHECK(f.node == -50042000 && L.host + f.node == -50042000);
    }
    /* in flight, the answer lost; the node later succeeds */
    preimage_of(31, pre, hash);
    start(&f, &h, guard);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_IN_FLIGHT, 0, &inv) == 0);
    f.lose_after = 1;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    if (GZ_PAY_RULE(GZ_PAY_RULE_HN_NO_ANSWER)) {
        CHECK(r.state == GZ_HN_PAY_IN_FLIGHT);
        fn_resolve(&f, hash, 1, 0);
        gz_hn_track(&h, hash, &r);
        L = member_side(&r, hash);
        CHECK(r.state == GZ_HN_PAY_SUCCEEDED && L.member == -50110000 && L.host + f.node == 68000);
    } else {
        CHECK(r.state == GZ_HN_PAY_FAILED);
        fn_resolve(&f, hash, 1, 0);
        CHECK(f.node == -50042000);   /* paid after the member was refunded */
    }
    if (!GZ_PAY_RULE(GZ_PAY_RULE_HN_NO_ANSWER)) return;
    /* the node unreachable for track too: no answer, never a failure */
    preimage_of(32, pre, hash);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &inv) == 0);
    port.track = NULL;   /* stands in for a track that never answers */
    gz_hn_track(&h, hash, &r);
    CHECK(r.state == GZ_HN_PAY_NO_ANSWER);
    port = fn_port(&f);
    f.unreachable = 1;
    gz_hn_track(&h, hash, &r);
    CHECK(r.state == GZ_HN_PAY_NO_ANSWER);
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NODE_UNREADY && f.pay_calls == 0);   /* nothing started */
    f.unreachable = 0;
    /* the node refuses as unready before starting: a failure, nothing paid */
    f.answer_node_unready = 1;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NODE_UNREADY && f.node == 0);
    CHECK(gz_hn_fail_code(r.cls) == GZ_PW_F_TEMPORARY_NODE_FAILURE);
    /* then it pays */
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.node == -50042000 && fn_paid_count(&f, hash) == 1);
    /* a track answer outside the four states is no answer, never a failure */
    port.track = odd_track;
    gz_hn_track(&h, hash, &r);
    CHECK(r.state == GZ_HN_PAY_NO_ANSWER);
    port = fn_port(&f);
    /* the node's own guard answers already_paid, or node_unready, while a
     * track just before saw nothing (a race): read through track again,
     * never a failure */
    preimage_of(34, pre, hash);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_IN_FLIGHT, 0, &inv) == 0);
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_IN_FLIGHT && f.pay_calls == 1);
    f.track_blind = 1;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_IN_FLIGHT && f.pay_calls == 2 && f.n_pays == 1);   /* refused already_paid by the node */
    f.track_blind = 1;
    f.answer_node_unready = 1;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_IN_FLIGHT && f.n_pays == 1);
    fn_resolve(&f, hash, 1, 0);
    gz_hn_track(&h, hash, &r);
    CHECK(r.state == GZ_HN_PAY_SUCCEEDED && fn_paid_count(&f, hash) == 1 && f.node == -50042000);
    /* the invoice string must be the engine's: another hash, amount or network refused, nothing asked */
    preimage_of(33, pre, hash);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &inv) == 0);
    {
        uint8_t other[32];
        memcpy(other, hash, 32);
        other[0] ^= 1;
        gz_hn_pay(&h, TIP, TIP, other, inv, AMT_OUT, RFL, 187, 60, &r);
        CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_INVOICE_REFUSED && f.pay_calls == 0);
        CHECK(f.track_calls == (GZ_PAY_RULE(GZ_PAY_RULE_HN_TRACK) ? 1 : 0));   /* review B, M-b1: track first */
        gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT + 1u, RFL, 187, 60, &r);
        CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_INVOICE_REFUSED && f.pay_calls == 0);
        gz_hn_pay(&h, TIP, TIP, hash, "lnbcrt1notaninvoice", AMT_OUT, RFL, 187, 60, &r);
        CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_INVOICE_REFUSED && f.pay_calls == 0 && f.node == 0);
        preimage_of(35, pre, hash);
        strcpy(f.info.network, "tb");   /* an outside invoice for another network */
        CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &inv) == 1);
        strcpy(f.info.network, NET);
        gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
        CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_INVOICE_REFUSED && f.pay_calls == 0 && f.node == 0);
    }
}

/* ---- HN-T4: the hold invoice read back (HN-3b) ---- */

static void hn_t4_readback(void)
{
    static const uint8_t dh[32] = {0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5,
                                   0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5,
                                   0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5};
    fake_node_t f;
    gz_hn_t h;
    char inv[FN_INV_LEN];
    gz_hn_decoded_t d;
    uint8_t pre[32], hash[32];
    int k;
    /* the honest hold: c_ext 84 = c_m 58 + Δ_ext 26 (signet's figures) */
    preimage_of(40, pre, hash);
    start(&f, &h, 1);
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 30000000u, 600, 84, dh, inv, sizeof inv) == GZ_HN_OK);
    CHECK(port.decode(port.ctx, inv, &d) == 0 && d.c == 84 && d.amount_msat == 30000000u && d.expiry_s == 600);
    CHECK(memcmp(d.payment_hash, hash, 32) == 0 && memcmp(d.payee_id, f.info.node_id, 33) == 0 && d.has_description_hash);
    CHECK(fn_hold(&f, hash)->state == GZ_HN_HELD_OPEN);
    /* each field wrong in turn: c_ext − 1, another amount, another hash, a longer expiry */
    for (k = 0; k < 4; k++) {
        preimage_of((uint8_t)(41 + k), pre, hash);
        start(&f, &h, 1);
        if (k == 0) f.hold_bad_c = 1;
        if (k == 1) f.hold_bad_amt = 1;
        if (k == 2) f.hold_bad_hash = 1;
        if (k == 3) f.hold_long_expiry = 1;
        memset(inv, 'x', sizeof inv);
        if (GZ_PAY_RULE(GZ_PAY_RULE_HN_READBACK)) {
            CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 30000000u, 600, 84, dh, inv, sizeof inv) == GZ_HN_INVOICE_REFUSED);
            /* refused, nothing returned, the hold ended cancelled at the node */
            CHECK(inv[0] == 0 && f.cancel_calls == 1 && fn_hold(&f, hash)->state == GZ_HN_HELD_CANCELLED);
        } else {
            /* the wrong invoice reaches the member (which PW-13 then refuses:
             * a refused receive, no loss) */
            CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 30000000u, 600, 84, dh, inv, sizeof inv) == GZ_HN_OK);
            CHECK(port.decode(port.ctx, inv, &d) == 0 && fn_hold(&f, hash)->state == GZ_HN_HELD_OPEN);
            if (k == 0) CHECK(d.c == 83);
        }
    }
    if (!GZ_PAY_RULE(GZ_PAY_RULE_HN_READBACK)) return;
    /* the description hash: asked with one, or without: the invoice must match */
    preimage_of(46, pre, hash);
    start(&f, &h, 1);
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 30000000u, 600, 84, NULL, inv, sizeof inv) == GZ_HN_OK);
    CHECK(port.decode(port.ctx, inv, &d) == 0 && !d.has_description_hash);
    /* a description hash not asked for, or another than asked: refused, cancelled */
    preimage_of(49, pre, hash);
    start(&f, &h, 1);
    f.hold_add_dh = 1;
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 30000000u, 600, 84, NULL, inv, sizeof inv) == GZ_HN_INVOICE_REFUSED);
    CHECK(inv[0] == 0 && fn_hold(&f, hash)->state == GZ_HN_HELD_CANCELLED);
    preimage_of(39, pre, hash);
    start(&f, &h, 1);
    f.hold_other_dh = 1;
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 30000000u, 600, 84, dh, inv, sizeof inv) == GZ_HN_INVOICE_REFUSED);
    CHECK(inv[0] == 0 && fn_hold(&f, hash)->state == GZ_HN_HELD_CANCELLED);
    /* a node with another key than the one confirmed signs it: refused */
    preimage_of(47, pre, hash);
    start(&f, &h, 1);
    memcpy(f.node_sec, node2_sec, 32);   /* the node signs with a key other than the one it reports */
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 30000000u, 600, 84, dh, inv, sizeof inv) == GZ_HN_INVOICE_REFUSED);
    CHECK(inv[0] == 0 && fn_hold(&f, hash)->state == GZ_HN_HELD_CANCELLED);
    /* review A of #279, L-3: the hold made but its answer lost: cancelled at once */
    preimage_of(37, pre, hash);
    start(&f, &h, 1);
    f.hold_lose_after = 1;
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 30000000u, 600, 84, dh, inv, sizeof inv) == GZ_HN_NODE_UNREADY);
    CHECK(inv[0] == 0 && f.cancel_calls == 1 && fn_hold(&f, hash)->state == GZ_HN_HELD_CANCELLED);
    /* L-4: an invoice dated 31 s after the host's clock is refused and
     * cancelled; with the host's clock 1 s later it is within the slack */
    preimage_of(38, pre, hash);
    start(&f, &h, 1);
    f.hold_future_ts = 1;
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 30000000u, 600, 84, dh, inv, sizeof inv) == GZ_HN_INVOICE_REFUSED);
    CHECK(inv[0] == 0 && fn_hold(&f, hash)->state == GZ_HN_HELD_CANCELLED);
    preimage_of(36, pre, hash);
    f.hold_future_ts = 1;
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW + 1u, hash, 30000000u, 600, 84, dh, inv, sizeof inv) == GZ_HN_OK);
    CHECK(port.decode(port.ctx, inv, &d) == 0 && d.timestamp == NOW + 31u);
    preimage_of(35, pre, hash);   /* a clock at the top of 64 bits: refused, not wrapped */
    CHECK(gz_hn_hold_invoice(&h, TIP, UINT64_MAX - 10u, hash, 30000000u, 600, 84, dh, inv, sizeof inv) ==
          GZ_HN_INVOICE_REFUSED);
    /* a buffer too small for the string: the call fails, nothing returned */
    preimage_of(48, pre, hash);
    start(&f, &h, 1);
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 30000000u, 600, 84, dh, inv, 64) == GZ_HN_NODE_UNREADY && inv[0] == 0);
}

/* ---- HN-T5: settle and cancel are idempotent (HN-4a, HN-5a) ---- */

static void hn_t5_idempotent(void)
{
    fake_node_t f;
    gz_hn_t h;
    gz_hn_held_t st;
    char inv[FN_INV_LEN];
    uint8_t pre[32], hash[32], pre2[32], hash2[32], pre3[32], hash3[32], unknown[32];
    start(&f, &h, 1);
    preimage_of(50, pre, hash);
    preimage_of(51, pre2, hash2);
    preimage_of(52, pre3, hash3);
    memset(unknown, 0x77, 32);
    /* a public payer pays 30,000 sat; the member released; the host settles twice */
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 30000000u, 600, 84, NULL, inv, sizeof inv) == GZ_HN_OK);
    CHECK(gz_hn_held_status(&h, hash, &st) == GZ_HN_OK && st.state == GZ_HN_HELD_OPEN);
    fn_hold_paid(&f, hash, 30000000u, TIP + 200u);
    CHECK(gz_hn_held_status(&h, hash, &st) == GZ_HN_OK && st.state == GZ_HN_HELD_ACCEPTED);
    CHECK(st.amt_msat == 30000000u && st.h_ext == TIP + 200u);
    CHECK(gz_hn_settle(&h, pre) == GZ_HN_OK && f.node == 30000000 && f.payer == -30000000);
    CHECK(gz_hn_settle(&h, pre) == GZ_HN_OK && f.node == 30000000 && f.payer == -30000000);
    /* cancel of a settled one: not an error, nothing refunded */
    CHECK(gz_hn_cancel(&h, hash) == GZ_HN_OK && f.payer == -30000000 && fn_hold(&f, hash)->state == GZ_HN_HELD_SETTLED);
    /* cancel of an unknown hash, and of one cancelled already */
    CHECK(gz_hn_cancel(&h, unknown) == GZ_HN_OK);
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash2, 10000000u, 600, 84, NULL, inv, sizeof inv) == GZ_HN_OK);
    fn_hold_paid(&f, hash2, 10000000u, TIP + 200u);
    CHECK(f.payer == -40000000);
    CHECK(gz_hn_cancel(&h, hash2) == GZ_HN_OK && f.payer == -30000000);
    CHECK(gz_hn_cancel(&h, hash2) == GZ_HN_OK && f.payer == -30000000 && f.node == 30000000);
    /* the node cancels on its own at h_ext − K_node; the late settle is the
     * host's loss, reported cancelled */
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash3, 20000000u, 600, 84, NULL, inv, sizeof inv) == GZ_HN_OK);
    fn_hold_paid(&f, hash3, 20000000u, TIP + 200u);
    fn_tip(&f, TIP + 189u);
    CHECK(fn_hold(&f, hash3)->state == GZ_HN_HELD_ACCEPTED);
    fn_tip(&f, TIP + 190u);
    CHECK(fn_hold(&f, hash3)->state == GZ_HN_HELD_CANCELLED && f.payer == -30000000);
    CHECK(gz_hn_settle(&h, pre3) == GZ_HN_CANCELLED && f.node == 30000000);
    /* no answer: reported unready, never settled or cancelled by assumption */
    f.unreachable = 1;
    CHECK(gz_hn_settle(&h, pre) == GZ_HN_NODE_UNREADY && gz_hn_cancel(&h, hash) == GZ_HN_NODE_UNREADY);
    CHECK(gz_hn_held_status(&h, hash, &st) == GZ_HN_NODE_UNREADY && st.state == GZ_HN_HELD_UNKNOWN);
    f.unreachable = 0;
    /* host-node.md 4, H22: after a restore no settle, pay or hold until the
     * records are proved current; cancel always */
    {
        gz_hn_t r;
        gz_hn_pay_res_t pr;
        uint8_t pre4[32], hash4[32];
        const char *oinv;
        preimage_of(53, pre4, hash4);
        CHECK(fn_add_payee(&f, payee_sec, pre4, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &oinv) == 0);
        CHECK(gz_hn_start(&r, &port, NET, f.info.node_id, 0) == GZ_HN_OK);
        f.info.tip = TIP;
        CHECK(gz_hn_settle(&r, pre) == GZ_HN_NODE_UNREADY);
        CHECK(gz_hn_hold_invoice(&r, TIP, NOW, unknown, 1000u, 600, 84, NULL, inv, sizeof inv) == GZ_HN_NODE_UNREADY);
        gz_hn_pay(&r, TIP, TIP, hash4, oinv, AMT_OUT, RFL, 187, 60, &pr);
        CHECK(pr.state == GZ_HN_PAY_FAILED && pr.cls == GZ_HN_NODE_UNREADY && f.pay_calls == 0 && f.node == 30000000);
        CHECK(gz_hn_cancel(&r, unknown) == GZ_HN_OK);
        gz_hn_records_current(&r);
        CHECK(gz_hn_settle(&r, pre) == GZ_HN_OK);
        gz_hn_pay(&r, TIP, TIP, hash4, oinv, AMT_OUT, RFL, 187, 60, &pr);
        CHECK(pr.state == GZ_HN_PAY_SUCCEEDED && f.node == 30000000 - 50042000);
    }
}

/* ---- HN-T6, SIM-W18 at the port: the node must match the wallet (HN-7a, HN-7b) ---- */

static void hn_t6_ready(void)
{
    fake_node_t f;
    gz_hn_t h;
    gz_hn_pay_res_t r;
    chan_ledger_t L;
    char inv[FN_INV_LEN];
    const char *oinv;
    uint8_t pre[32], hash[32];
    quoted_t x;
    int guard = GZ_PAY_RULE(GZ_PAY_RULE_HN_READY);
    /* the limit counted at equal tips (187); the node's chain then 3 ahead
     * when it is asked to pay */
    preimage_of(60, pre, hash);
    x = quoted(hash, TIP);
    start(&f, &h, guard);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, x.limit, FN_SUCCEED, 0, &oinv) == 0);
    f.info.tip = TIP + 3u;
    gz_hn_pay(&h, TIP, TIP, hash, oinv, AMT_OUT, RFL, x.limit, 60, &r);
    L = member_side(&r, hash);
    if (GZ_PAY_RULE(GZ_PAY_RULE_HN_READY)) {
        CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NODE_UNREADY && f.pay_calls == 0);
        CHECK(gz_hn_fail_code(r.cls) == GZ_PW_F_TEMPORARY_NODE_FAILURE);
        CHECK(L.member == 0 && f.node == 0 && f.payee == 0);
    } else {
        /* paid against a chain view 3 blocks off: the node's expiry 3 blocks
         * past h_in − Δ_pay; the public payee claiming K_out − 1 after it
         * gives the host the secret after h_in − Δ_in: the member reclaims
         * at h_in, the host's loss of 50,042 sat */
        uint32_t secret_at = f.pays[0].expiry + K_OUT - 1u;
        CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.pays[0].expiry == x.add.cltv_expiry - 76u + 3u);
        CHECK(secret_at > x.add.cltv_expiry - 52u && f.node == -50042000);
    }
    if (!GZ_PAY_RULE(GZ_PAY_RULE_HN_READY)) return;
    /* review A of #279, L-2: the limit counted at equal tips (187), the
     * node's tip 2 higher at the call: the limit handed over is 185, so the
     * node's expiry stays at h_in − Δ_pay */
    preimage_of(67, pre, hash);
    x = quoted(hash, TIP);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, x.limit, FN_SUCCEED, 0, &oinv) == 0);
    f.info.tip = TIP + 2u;
    gz_hn_pay(&h, TIP, TIP, hash, oinv, AMT_OUT, RFL, x.limit, 60, &r);
    CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NO_ROUTE && f.node == 0);   /* a route of 187 no longer fits */
    preimage_of(68, pre, hash);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, x.limit - 2u, FN_SUCCEED, 0, &oinv) == 0);
    f.info.tip = TIP + 2u;
    gz_hn_pay(&h, TIP, TIP, hash, oinv, AMT_OUT, RFL, x.limit, 60, &r);
    CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.pays[0].expiry == x.add.cltv_expiry - 76u);
    /* review B of #279, M-b3: the edges. One block moved: 186 handed over,
     * a route of 187 refused, 186 paid at h_in − Δ_pay exactly */
    preimage_of(120, pre, hash);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, x.limit, FN_SUCCEED, 0, &oinv) == 0);
    f.info.tip = TIP + 1u;
    gz_hn_pay(&h, TIP, TIP, hash, oinv, AMT_OUT, RFL, x.limit, 60, &r);
    CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NO_ROUTE && f.node == 0 && f.payee == 0);
    preimage_of(121, pre, hash);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, x.limit - 1u, FN_SUCCEED, 0, &oinv) == 0);
    f.info.tip = TIP + 1u;
    gz_hn_pay(&h, TIP, TIP, hash, oinv, AMT_OUT, RFL, x.limit, 60, &r);
    CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.node == -50042000 && f.pays[0].expiry == x.add.cltv_expiry - 76u);
    /* two blocks moved: a route of 186 refused */
    preimage_of(122, pre, hash);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, x.limit - 1u, FN_SUCCEED, 0, &oinv) == 0);
    f.info.tip = TIP + 2u;
    gz_hn_pay(&h, TIP, TIP, hash, oinv, AMT_OUT, RFL, x.limit, 60, &r);
    CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NO_ROUTE && f.node == 0 && f.payee == 0);
    /* the limit counted from a later tip than the node's: no recount */
    preimage_of(123, pre, hash);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, x.limit, FN_SUCCEED, 0, &oinv) == 0);
    f.info.tip = TIP + 1u;
    gz_hn_pay(&h, TIP, TIP + 1u, hash, oinv, AMT_OUT, RFL, x.limit, 60, &r);
    CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.pays[0].expiry == TIP + 1u + x.limit);
    /* a limit the move would take to 0: refused, nothing asked */
    preimage_of(69, pre, hash);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 1, FN_SUCCEED, 0, &oinv) == 0);
    f.info.tip = TIP + 2u;
    gz_hn_pay(&h, TIP, TIP, hash, oinv, AMT_OUT, RFL, 2, 60, &r);
    CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NODE_UNREADY && f.pay_calls == 0 && f.track_calls == 0);
    gz_hn_pay(&h, TIP, TIP, hash, oinv, AMT_OUT, RFL, 3, 60, &r);
    CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.pays[0].expiry == TIP + 3u);
    /* 3 behind, unsynced: pay and hold refused, track, settle, cancel served */
    {
        static const struct { int32_t skew; uint8_t synced; uint8_t ok; } t[] = {
            {-3, 1, 0}, {3, 1, 0}, {0, 0, 0}, {2, 1, 1}, {-2, 1, 1},
        };
        size_t i;
        for (i = 0; i < sizeof t / sizeof t[0]; i++) {
            gz_hn_held_t st;
            uint32_t limit = 0;
            gz_pay_chan_t c = chan();
            preimage_of((uint8_t)(61 + i), pre, hash);
            x = quoted(hash, TIP);
            start(&f, &h, 1);
            CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 185, FN_SUCCEED, 0, &oinv) == 0);
            f.info.tip = (uint32_t)((int32_t)TIP + t[i].skew);
            f.info.synced = t[i].synced;
            CHECK(gz_hn_ready(&h, TIP, NULL) == (t[i].ok ? GZ_HN_OK : GZ_HN_NODE_UNREADY));
            /* the host's check counts the limit from the later tip */
            if (t[i].synced && (t[i].skew == 2 || t[i].skew == -2)) {
                CHECK(gz_pw_host_check(&c, &x.iss, 0, 0, &x.add, K_OUT, TIP, f.info.tip, NOW, &limit) == 0);
                CHECK(limit == (t[i].skew > 0 ? 185u : 187u));
            } else {
                limit = 187;
            }
            gz_hn_pay(&h, TIP, f.info.tip > TIP ? f.info.tip : TIP, hash, oinv, AMT_OUT, RFL, limit, 60, &r);
            if (t[i].ok) {
                CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.node == -50042000);
                /* at the whole limit, the node's expiry never after h_in − Δ_pay */
                CHECK(f.pays[0].expiry <= x.add.cltv_expiry - 76u);
                if (t[i].skew > 0) CHECK(f.pays[0].expiry == x.add.cltv_expiry - 76u);
            } else {
                CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NODE_UNREADY && f.pay_calls == 0 && f.node == 0);
                CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 1000u, 600, 84, NULL, inv, sizeof inv) == GZ_HN_NODE_UNREADY);
                CHECK(f.n_holds == 0);
                gz_hn_track(&h, hash, &r);
                CHECK(r.state == GZ_HN_PAY_UNKNOWN);
                CHECK(gz_hn_cancel(&h, hash) == GZ_HN_OK && gz_hn_held_status(&h, hash, &st) == GZ_HN_OK);
                CHECK(gz_hn_settle(&h, pre) == GZ_HN_OTHER);   /* served: the node knows no such hold */
            }
        }
    }
    /* another network: the port stops at start, nothing is asked of the node */
    preimage_of(70, pre, hash);
    fn_init(&f, ctx, node_sec, "tb", TIP);
    port = fn_port(&f);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &oinv) == 0);
    CHECK(gz_hn_start(&h, &port, NET, NULL, 1) == GZ_HN_NODE_UNREADY && h.wrong_network);
    gz_hn_confirm_node_id(&h);   /* no confirmation lifts it */
    gz_hn_pay(&h, TIP, TIP, hash, oinv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NODE_UNREADY && f.pay_calls == 0 && f.track_calls == 0);
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 1000u, 600, 84, NULL, inv, sizeof inv) == GZ_HN_NODE_UNREADY);
    /* the node switches networks after start: refused at the call */
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &oinv) == 0);
    strcpy(f.info.network, "tb");
    gz_hn_pay(&h, TIP, TIP, hash, oinv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NODE_UNREADY && f.pay_calls == 0);
    /* HN-7b: the node's key changed between two starts: stopped until the
     * operator confirms; then served */
    {
        uint8_t old_id[33];
        start(&f, &h, 1);
        memcpy(old_id, f.info.node_id, 33);
        fn_init(&f, ctx, node2_sec, NET, TIP);
        port = fn_port(&f);
        CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &oinv) == 0);
        CHECK(gz_hn_start(&h, &port, NET, old_id, 1) == GZ_HN_NODE_UNREADY && h.id_changed);
        CHECK(memcmp(h.node_id, old_id, 33) == 0);
        gz_hn_pay(&h, TIP, TIP, hash, oinv, AMT_OUT, RFL, 187, 60, &r);
        CHECK(r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NODE_UNREADY && f.pay_calls == 0);
        CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 1000u, 600, 84, NULL, inv, sizeof inv) == GZ_HN_NODE_UNREADY);
        gz_hn_confirm_node_id(&h);
        CHECK(memcmp(h.node_id, f.info.node_id, 33) == 0);
        gz_hn_pay(&h, TIP, TIP, hash, oinv, AMT_OUT, RFL, 187, 60, &r);
        CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.node == -50042000);
        /* a changed key stays stopped until confirmed, even if the node goes back to the old one */
        start(&f, &h, 1);
        {
            uint8_t cur[33];
            memcpy(cur, f.info.node_id, 33);
            f.info.node_id[1] ^= 1;
            CHECK(gz_hn_start(&h, &port, NET, cur, 1) == GZ_HN_NODE_UNREADY && h.id_changed);
            memcpy(f.info.node_id, cur, 33);
            CHECK(gz_hn_ready(&h, TIP, NULL) == GZ_HN_NODE_UNREADY);
        }
        /* and a key changing while running: refused at the call */
        start(&f, &h, 1);
        f.info.node_id[5] ^= 1;
        CHECK(gz_hn_ready(&h, TIP, NULL) == GZ_HN_NODE_UNREADY);
    }
    /* the node unreachable at start */
    fn_init(&f, ctx, node_sec, NET, TIP);
    port = fn_port(&f);
    f.unreachable = 1;
    CHECK(gz_hn_start(&h, &port, NET, NULL, 1) == GZ_HN_NODE_UNREADY && !h.started);
    CHECK(gz_hn_ready(&h, TIP, NULL) == GZ_HN_NODE_UNREADY);
    /* a network name too long for the field, or empty: refused */
    f.unreachable = 0;
    CHECK(gz_hn_start(&h, &port, "abcdefgh", NULL, 1) == GZ_HN_NODE_UNREADY && !h.started);
    CHECK(gz_hn_start(&h, &port, "", NULL, 1) == GZ_HN_NODE_UNREADY && !h.started);
}

/* an adapter's pay answer bent after the fake's: a flag set by the
 * adapter, or a failure carrying a fee (review B, L-b3) */
static int (*real_pay)(void *, const char *, uint64_t, uint64_t, uint32_t, uint32_t, uint32_t, gz_hn_pay_res_t *);
static int bend_mode;
static int bent_pay(void *c, const char *inv, uint64_t amt, uint64_t fl, uint32_t cl, uint32_t parts, uint32_t to,
                    gz_hn_pay_res_t *out)
{
    int rc = real_pay(c, inv, amt, fl, cl, parts, to, out);
    if (bend_mode == 1) out->fee_over_limit = 1;
    if (bend_mode == 2) {
        out->state = GZ_HN_PAY_FAILED;
        out->cls = GZ_HN_NO_ROUTE;
        out->route_fee_msat = fl + 1u;
    }
    return rc;
}

/* ---- Review B of #279: a lost decode, a repeated hold, the fee flag ---- */

static void hn_b_review(void)
{
    fake_node_t f;
    gz_hn_t h;
    gz_hn_pay_res_t r;
    chan_ledger_t L;
    const char *inv;
    char hinv[FN_INV_LEN];
    uint8_t pre[32], hash[32];
    gz_hn_held_t st;
    /* M-b1: the pay sent, its answer lost, still in flight at the node; the
     * retry's decode is lost too: the node's track answers first, never a failure */
    preimage_of(124, pre, hash);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_IN_FLIGHT, 0, &inv) == 0);
    f.lose_after = 1;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_IN_FLIGHT && f.pay_calls == 1);
    f.decode_lost = 1;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_IN_FLIGHT && f.pay_calls == 1);
    f.decode_lost = 0;
    fn_resolve(&f, hash, 1, 0);
    gz_hn_track(&h, hash, &r);
    L = member_side(&r, hash);
    CHECK(r.state == GZ_HN_PAY_SUCCEEDED && L.member == -50110000 && L.host + f.node == 68000 &&
          fn_paid_count(&f, hash) == 1);
    /* the pay request late (the node has not seen it, track says unknown),
     * the retry's decode lost: no answer, not a failure; the late request
     * then pays and the member pays the host */
    preimage_of(125, pre, hash);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &inv) == 0);
    f.pay_late = 1;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_NO_ANSWER && f.late.pending);
    f.decode_lost = 1;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_NO_ANSWER && f.decode_lost == 0 && f.n_pays == 0);
    CHECK(fn_deliver_late(&f) == 1);
    gz_hn_track(&h, hash, &r);
    L = member_side(&r, hash);
    CHECK(r.state == GZ_HN_PAY_SUCCEEDED && L.member == -50110000 && L.host + f.node == 68000 &&
          fn_paid_count(&f, hash) == 1);
    /* a fresh hash, the decode lost: no answer, nothing paid; then paid once */
    preimage_of(126, pre, hash);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &inv) == 0);
    f.decode_lost = 1;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_NO_ANSWER && f.pay_calls == 0 && f.node == 0);
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.node == -50042000 && fn_paid_count(&f, hash) == 1);
    /* L-b1: a hold accepted (the payer's 30,000 sat locked); the request
     * repeated, its answer lost: the accepted hold is not cancelled */
    preimage_of(127, pre, hash);
    start(&f, &h, 1);
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 30000000u, 600, 84, NULL, hinv, sizeof hinv) == GZ_HN_OK);
    fn_hold_paid(&f, hash, 30000000u, TIP + 200u);
    CHECK(fn_hold(&f, hash)->state == GZ_HN_HELD_ACCEPTED && f.payer == -30000000);
    f.hold_lose_after = 1;
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 30000000u, 600, 84, NULL, hinv, sizeof hinv) == GZ_HN_NODE_UNREADY);
    CHECK(hinv[0] == 0 && f.cancel_calls == 0 && fn_hold(&f, hash)->state == GZ_HN_HELD_ACCEPTED);
    CHECK(gz_hn_held_status(&h, hash, &st) == GZ_HN_OK && st.state == GZ_HN_HELD_ACCEPTED);
    CHECK(gz_hn_settle(&h, pre) == GZ_HN_OK && f.node == 30000000 && f.payer == -30000000);
    /* an open hold whose repeated request is lost is still cancelled (L-3) */
    preimage_of(128, pre, hash);
    start(&f, &h, 1);
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 30000000u, 600, 84, NULL, hinv, sizeof hinv) == GZ_HN_OK);
    f.hold_lose_after = 1;
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 30000000u, 600, 84, NULL, hinv, sizeof hinv) == GZ_HN_NODE_UNREADY);
    CHECK(f.cancel_calls == 1 && fn_hold(&f, hash)->state == GZ_HN_HELD_CANCELLED);
    /* L-b3: the node's guard off, a route fee 1 msat over the limit: the
     * success is real (the preimage), and flagged; at the limit, not flagged */
    preimage_of(129, pre, hash);
    start(&f, &h, 0);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, RFL + 1u, 120, FN_SUCCEED, 0, &inv) == 0);
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_SUCCEEDED && r.route_fee_msat == RFL + 1u && r.fee_over_limit == 1);
    CHECK(f.node == -(int64_t)(AMT_OUT + RFL + 1u));
    preimage_of(130, pre, hash);
    start(&f, &h, 0);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, RFL, 120, FN_SUCCEED, 0, &inv) == 0);
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_SUCCEEDED && r.route_fee_msat == RFL && r.fee_over_limit == 0);
    /* a failure is never flagged */
    preimage_of(131, pre, hash);
    start(&f, &h, 0);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, RFL + 1u, 120, FN_FAIL, GZ_HN_NO_ROUTE, &inv) == 0);
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_FAILED && r.fee_over_limit == 0);
    /* an adapter's own flag is not trusted: the port sets it from the fee */
    preimage_of(135, pre, hash);
    start(&f, &h, 0);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &inv) == 0);
    real_pay = port.pay;
    port.pay = bent_pay;
    bend_mode = 1;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_SUCCEEDED && r.route_fee_msat == ROUTE_FEE && r.fee_over_limit == 0);
    /* a final failure that carries a fee over the limit: not flagged */
    preimage_of(136, pre, hash);
    start(&f, &h, 0);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_FAIL, GZ_HN_NO_ROUTE, &inv) == 0);
    real_pay = port.pay;
    port.pay = bent_pay;
    bend_mode = 2;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_FAILED && r.route_fee_msat == RFL + 1u && r.fee_over_limit == 0);
    bend_mode = 0;
    port = fn_port(&f);
}

/* ---- Review B of #279, M-b2: a success counts only with the hash's preimage ---- */

static void hn_b2_preimage(void)
{
    int on = GZ_PAY_RULE(GZ_PAY_RULE_HN_PREIMAGE);
    fake_node_t f;
    gz_hn_t h;
    gz_hn_pay_res_t r;
    chan_ledger_t L;
    const char *inv;
    uint8_t pre[32], hash[32];
    /* the pay answer lies; the node really paid */
    preimage_of(132, pre, hash);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &inv) == 0);
    f.pay_lie = 1;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    L = member_checks(&r, hash);
    CHECK(f.pay_calls == 1 && f.node == -50042000 && r.state == GZ_HN_PAY_SUCCEEDED);
    if (on) {
        /* read again through track: the true preimage */
        CHECK(memcmp(r.preimage, pre, 32) == 0 && f.track_calls == 2);
        CHECK(L.member == -50110000 && L.host + f.node == 68000);
    } else {
        /* a success journaled with a wrong preimage: the member refuses, the
         * node has paid: the host's loss of 50,042 sat */
        CHECK(memcmp(r.preimage, pre, 32) != 0 && L.member == 0 && L.host + f.node == -50042000);
    }
    /* the pay answer lost; the track lies */
    preimage_of(133, pre, hash);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &inv) == 0);
    f.lose_after = 1;
    f.track_lie = 1;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    L = member_checks(&r, hash);
    CHECK(f.pay_calls == 1 && f.node == -50042000 && f.track_lie == 0);
    if (on) {
        CHECK(r.state == GZ_HN_PAY_NO_ANSWER && L.member == 0);
        gz_hn_track(&h, hash, &r);   /* an honest track later */
        L = member_checks(&r, hash);
        CHECK(r.state == GZ_HN_PAY_SUCCEEDED && memcmp(r.preimage, pre, 32) == 0);
        CHECK(L.member == -50110000 && L.host + f.node == 68000);
    } else {
        CHECK(r.state == GZ_HN_PAY_SUCCEEDED && L.member == 0 && L.host + f.node == -50042000);
    }
    /* a lying track on its own, and before a pay: no answer, nothing paid twice */
    preimage_of(134, pre, hash);
    start(&f, &h, 1);
    CHECK(fn_add_payee(&f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 120, FN_SUCCEED, 0, &inv) == 0);
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == GZ_HN_PAY_SUCCEEDED && f.pay_calls == 1);
    f.track_lie = 1;
    gz_hn_track(&h, hash, &r);
    CHECK(r.state == (on ? GZ_HN_PAY_NO_ANSWER : GZ_HN_PAY_SUCCEEDED));
    f.track_lie = 1;
    gz_hn_pay(&h, TIP, TIP, hash, inv, AMT_OUT, RFL, 187, 60, &r);
    CHECK(r.state == (on ? GZ_HN_PAY_NO_ANSWER : GZ_HN_PAY_SUCCEEDED) && f.pay_calls == 1 && f.node == -50042000);
}

/* ---- HN-T8 (the engine-side bound), HN-9b and PW-16: holds are short ---- */

static void hn_t8_hold_due(void)
{
    fake_node_t f;
    gz_hn_t h;
    char inv[FN_INV_LEN];
    uint8_t pre[32], hash[32];
    uint32_t h_ext = TIP + 300u;   /* c_ext 84 = c_m 58 + Δ_ext 26 */
    CHECK(gz_hn_hold_due(NOW, NOW + 59u, 60, TIP, h_ext, 26, 58) == 0);
    CHECK(gz_hn_hold_due(NOW, NOW + 60u, 60, TIP, h_ext, 26, 58) == 1);
    /* a host setting above 600 s is held to 600 */
    CHECK(gz_hn_hold_due(NOW, NOW + 599u, 900, TIP, h_ext, 26, 58) == 0);
    CHECK(gz_hn_hold_due(NOW, NOW + 600u, 900, TIP, h_ext, 26, 58) == 1);
    /* a clock behind the acceptance ends it */
    CHECK(gz_hn_hold_due(NOW, NOW - 1u, 60, TIP, h_ext, 26, 58) == 1);
    /* never once tip > h_ext − Δ_ext − c_m */
    CHECK(gz_hn_hold_due(NOW, NOW, 60, h_ext - 84u, h_ext, 26, 58) == 0);
    CHECK(gz_hn_hold_due(NOW, NOW, 60, h_ext - 83u, h_ext, 26, 58) == 1);
    CHECK(gz_hn_hold_due(NOW, NOW, 60, 0, 10, 26, 58) == 1);   /* h_ext below the deltas: due, not wrapped */
    /* the member silent: at hold_max_s the host cancels, the payer refunded */
    preimage_of(80, pre, hash);
    start(&f, &h, 1);
    CHECK(gz_hn_hold_invoice(&h, TIP, NOW, hash, 30000000u, 600, 84, NULL, inv, sizeof inv) == GZ_HN_OK);
    fn_hold_paid(&f, hash, 30000000u, h_ext);
    CHECK(f.payer == -30000000 && fn_hold(&f, hash)->state == GZ_HN_HELD_ACCEPTED);
    if (gz_hn_hold_due(NOW, NOW + 61u, 60, TIP, h_ext, 26, 58)) CHECK(gz_hn_cancel(&h, hash) == GZ_HN_OK);
    CHECK(f.payer == 0 && f.node == 0 && fn_hold(&f, hash)->state == GZ_HN_HELD_CANCELLED);
}

/* ---- PW-22: the codes the host fails back with ---- */

static void pw22_codes(void)
{
    CHECK(gz_hn_fail_code(GZ_HN_NO_ROUTE) == 0x1007 && gz_hn_fail_code(GZ_HN_TIMEOUT) == 0x1007);
    CHECK(gz_hn_fail_code(GZ_HN_PAYEE_REFUSED) == 0x400f);
    CHECK(gz_hn_fail_code(GZ_HN_OTHER) == 0x2002 && gz_hn_fail_code(GZ_HN_NODE_UNREADY) == 0x2002);
    CHECK(gz_hn_fail_code(GZ_HN_INVOICE_REFUSED) == 0x2002 && gz_hn_fail_code(GZ_HN_ALREADY_PAID) == 0x2002);
    CHECK(gz_hn_fail_code(GZ_HN_CANCELLED) == 0x2002 && gz_hn_fail_code(200) == 0x2002);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    CHECK(ctx != NULL);
#define FOR_RULE(a) (GZ_PAY_RULE_OFF == 0 || GZ_PAY_RULE_OFF == (a))
    if (FOR_RULE(0)) {
        RUN_COUNTED(sim_w1_through_node);
        RUN_COUNTED(hn_t8_hold_due);
        RUN_COUNTED(pw22_codes);
        RUN_COUNTED(hn_t5_idempotent);
        RUN_COUNTED(hn_b_review);
    }
    if (FOR_RULE(GZ_PAY_RULE_HN_PREIMAGE)) RUN_COUNTED(hn_b2_preimage);
    if (FOR_RULE(GZ_PAY_RULE_HN_LIMITS)) RUN_COUNTED(sim_w2_limits);
    if (FOR_RULE(GZ_PAY_RULE_HN_TRACK)) {
        RUN_COUNTED(hn_t1_restart);
        RUN_COUNTED(hn_t1_track_lost);
    }
    if (FOR_RULE(GZ_PAY_RULE_HN_LOST)) RUN_COUNTED(hn_l1_late_pay);
    if (FOR_RULE(GZ_PAY_RULE_HN_NO_ANSWER)) RUN_COUNTED(hn_t3_no_answer);
    if (FOR_RULE(GZ_PAY_RULE_HN_READBACK)) RUN_COUNTED(hn_t4_readback);
    if (FOR_RULE(GZ_PAY_RULE_HN_READY)) RUN_COUNTED(hn_t6_ready);
    secp256k1_context_destroy(ctx);
    return check_done();
}

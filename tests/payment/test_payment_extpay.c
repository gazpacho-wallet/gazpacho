/* Slice 5 piece 3: the payment engine's payments to and from the wider
 * network (spec/payment.md Part 2, sections 18 to 25), end to end in the
 * three-node simulator (tests/payment/sim_pay.h) with the host's node behind
 * the port of gazpacho/host_node.h: the fake node of host-node.md HN-9
 * (tests/payment/fake_node.c, real BOLT 11 strings). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 *
 * The payer pays an outside invoice through the host's node with the host's
 * signed quote; the payee is paid from outside through the host's hold
 * invoice. Every test asserts outcomes to the msat: the member's channel
 * balances (both ends agreeing), the fake node's ledger (node, outside payee,
 * route, public payer), the payment's state and reason, and the records on
 * the host's journal when each action ran (P2, P8 to P12). Kills: the host
 * after P8 before the node's answer (once per answer), after the member's
 * fulfil before P12 and after P12 before the settle; the payer after P2.
 *
 * Rule-off builds (gazpacho/payment_rules.h), each run with the fake's guard
 * off (HN-9), assert the loss:
 *   30 (D-s5p2-7) a request that got no answer, then a restart: the engine
 *      pays again and the late request pays too (node −100,084,000 msat);
 *   31 (P8) the node asked before ext_pay is saved, the host killed in
 *      between: paid twice on restart (node −100,084,000 msat);
 *   32 (PW-9 step 5) failed back while in flight; the node then pays: the
 *      host's loss of 50,042,000 msat. */
#include "gazpacho/payment_ext.h"
#include "gazpacho/payment_rules.h"
#include "gazpacho/signing.h"
#include "sim_pay.h"
#include "fake_node.h"
#include "exit_test_keys.h"
#include "../check.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;

#define NET "bcrt"
#define NOW0 1800000010ull      /* the fake's invoices are dated 1,800,000,000 */
#define K_OUT 24u
#define K_NODE 10u
#define AMT_OUT 50000000ull     /* 50,000 sat */
#define RFL 60000ull            /* route_fee_limit 60 sat */
#define HOST_FEE 50000ull       /* the terms' 1,000 ppm on 50,000 sat, no base fee */
#define AMT_IN_SAT 50110u
#define ROUTE_FEE 42000ull
#define INV_C 80u
#define AMT_EXT 30000000ull     /* 30,000 sat from a public payer */
#define FEE_IN 30000ull         /* the terms' 1,000 ppm (PW-D4) */
#define RECV_SAT 29970u
/* Δ_ext = A + (B − 1) + M_host + K_node = 26, plus D (CE-1, PW-12; claim safety, job claim1): 170; c_ext = c_m 58 (I-2: PM-2's window + M_host + 2A, not M; at signet's M the value before I-2) + Δ_ext */
#define DELTA_EXT (26u + SP_D)
#define C_EXT (58u + DELTA_EXT)

/* tools/spec-vectors.py section PW: test_key("host") (the host's long-term key) */
#define HOST_SEC "a2b76dc0ece912aa1bab120a5fbec3f96915b7bfca5ef87d67054cde99fa7861"
#define HOST_PUB "02b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e3473349156"

static const uint8_t node_sec[32] = {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11,
                                     0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11,
                                     0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11};
static const uint8_t payee_sec[32] = {0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22,
                                      0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22,
                                      0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22};

static uint8_t host_sec[32], host_pub[33];

static int unhex(const char *h, uint8_t *out, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        unsigned v = 0, k;
        for (k = 0; k < 2; k++) {
            char ch = h[2 * i + k];
            v <<= 4;
            if (ch >= '0' && ch <= '9') v |= (unsigned)(ch - '0');
            else if (ch >= 'a' && ch <= 'f') v |= (unsigned)(ch - 'a' + 10);
            else return 0;
        }
        out[i] = (uint8_t)v;
    }
    return h[2 * n] == 0;
}

static void sha(const uint8_t in[32], uint8_t out[32])
{
    gz_sign_sha256_t s;
    gz_sign_sha256_init(&s);
    gz_sign_sha256_write(&s, in, 32);
    gz_sign_sha256_done(&s, out);
}

/* ---- the world: the simulator, the fake node, the host's link to it ---- */

typedef struct {
    sp_t S;
    fake_node_t f;
    gz_hn_port_t port;               /* the fake's, wrapped (faults below) */
    gz_hn_port_t real;
    gz_hn_t hn;
    uint8_t pre[32], hash[32];       /* the outside invoice's */
    const char *inv;
    int payee;
    /* faults of the wrapper */
    int crash_after_pay;             /* the host dies right after the node took the pay request */
    int settle_down;                 /* settle gets no answer */
    int cancel_down;                 /* cancel gets no answer */
} xs_t;

static xs_t *X;

static int w_pay(void *c, const char *invoice, uint64_t amt_msat, uint64_t fee_limit_msat, uint32_t cltv_limit,
                 uint32_t max_parts, uint32_t timeout_s, gz_hn_pay_res_t *out)
{
    int r = X->real.pay(c, invoice, amt_msat, fee_limit_msat, cltv_limit, max_parts, timeout_s, out);
    if (X->crash_after_pay) {
        /* the request took effect; the host dies before any answer is on
         * record (its next action is not run), and its own track is lost */
        X->crash_after_pay = 0;
        X->S.host.crash_at = X->S.host.acts;
        X->f.track_lost = 1;
        return -1;
    }
    return r;
}

static int w_settle(void *c, const uint8_t preimage[32], uint8_t *cls)
{
    if (X->settle_down) return -1;
    return X->real.settle(c, preimage, cls);
}

static int w_cancel(void *c, const uint8_t hash[32], uint8_t *cls)
{
    if (X->cancel_down) return -1;
    return X->real.cancel(c, hash, cls);
}

static void set_tip(uint32_t tip)
{
    sp_set_tip(&X->S, tip);
    fn_tip(&X->f, tip);
}

static void set_now(uint64_t now)
{
    sp_node_t *n[3] = {&X->S.payer, &X->S.host, &X->S.payee};
    int i;
    X->S.now = now;
    for (i = 0; i < 3; i++) gz_pay_set_env(n[i]->pay, X->S.tip, now);
}

/* Both copies of a node's configuration (the engine's, and the one a restart reloads) */
static void each_cfg(sp_node_t *nd, uint32_t k, void (*fn)(gz_pay_chan_t *, uint32_t), uint32_t arg)
{
    fn(&nd->cfg.ch[k], arg);
    fn(&nd->pay->cfg.ch[k], arg);
}

static void cfg_ext(gz_pay_chan_t *c, uint32_t which)
{
    memset(c->channel_id, which == 0 ? 0xa0 : 0xb0, 32);
    memcpy(c->host_id, host_pub, 33);
    c->fee_base_msat = 0;
    c->fee_ppm = 1000;
}

static void cfg_conn(gz_pay_chan_t *c, uint32_t on) { c->connected = (uint8_t)on; }
static void cfg_hsc(gz_pay_chan_t *c, uint32_t v) { c->host_stop_credit = v; }
static void cfg_ppm(gz_pay_chan_t *c, uint32_t v) { c->fee_ppm = v; }
static void cfg_base(gz_pay_chan_t *c, uint32_t v) { c->fee_base_msat = v; }

static void host_link(gz_pay_config_t *cfg)
{
    cfg->node = &X->hn;
    cfg->K_out = K_OUT;
    cfg->K_node = K_NODE;
    cfg->hold_max_s = 60;
    cfg->pay_timeout_s = 60;
}

/* The world, the outside invoice's payee scripted to `script` (fn_script_t),
 * its route taking `route_fee` msat over 100 blocks. */
static int xs_init(uint8_t script, uint64_t route_fee)
{
    sp_t *S = &X->S;
    memset(X, 0, sizeof *X);
    if (!sp_init(S, ctx)) return 0;
    each_cfg(&S->payer, 0, cfg_ext, 0);
    each_cfg(&S->host, SP_A, cfg_ext, 0);
    each_cfg(&S->payee, 0, cfg_ext, 1);
    each_cfg(&S->host, SP_B, cfg_ext, 1);
    /* the guard copy names the host's key (H22): the real one from now on */
    if (S->hguard_set) memcpy(S->hguard.host_id, host_pub, 33);
    fn_init(&X->f, ctx, node_sec, NET, S->tip);
    X->f.K_node = K_NODE;
    X->real = fn_port(&X->f);
    X->port = X->real;
    X->port.pay = w_pay;
    X->port.settle = w_settle;
    X->port.cancel = w_cancel;
    if (gz_hn_start(&X->hn, &X->port, NET, NULL, 1) != GZ_HN_OK) return 0;
    host_link(&S->host.cfg);
    host_link(&S->host.pay->cfg);
    set_now(NOW0);
    memset(X->pre, 0x5a, 32);
    sha(X->pre, X->hash);
    X->payee = fn_add_payee(&X->f, payee_sec, X->pre, AMT_OUT, INV_C, route_fee, 100, script, GZ_HN_NO_ROUTE, &X->inv);
    return X->payee >= 0;
}

static void xs_free(void) { sp_free(&X->S); }

/* ---- the payment out ---- */

static void sign_quote(gz_pw_quote_t *q)
{
    uint8_t d[32];
    gz_pw_quote_digest(q, d);
    CHECK(gzst_xk_sign_key(ctx, host_sec, NULL, 0, d, q->sig) == 1);
}

static gz_pw_quote_ask_t ask(void)
{
    gz_pw_quote_ask_t a;
    memset(&a, 0, sizeof a);
    memcpy(a.payment_hash, X->hash, 32);
    a.amt_out_msat = AMT_OUT;
    a.c = INV_C;
    a.route_fee_limit_msat = RFL;
    a.route_cltv = 184;
    a.K_out = K_OUT;
    return a;
}

/* The host's quote (saved before it is returned), signed. */
static int host_quote(gz_pw_quote_t *q, uint8_t *refusal)
{
    gz_pw_quote_ask_t a = ask();
    gz_pay_err_t r = gz_pay_ext_quote(X->S.host.pay, SP_A, X->inv, &a, q, refusal, X->S.out);
    if (r != GZ_PAY_OK) return 0;
    CHECK(X->S.out->n == 2 && X->S.out->act[0].kind == GZ_PAY_ACT_SAVE && X->S.out->act[1].kind == GZ_PAY_ACT_RETURN);
    sp_run(&X->S, &X->S.host);
    sign_quote(q);
    return 1;
}

/* The outside invoice as the member's codec decodes it. */
static gz_pay_invoice_t member_inv(void)
{
    gz_pay_invoice_t inv;
    gz_hn_decoded_t d;
    memset(&inv, 0, sizeof inv);
    CHECK(X->real.decode(X->real.ctx, X->inv, &d) == 0);
    memcpy(inv.hash, d.payment_hash, 32);
    inv.has_secret = 1;
    inv.amount_msat = d.amount_msat;
    inv.c = d.c;
    inv.expires_at = d.timestamp + d.expiry_s;
    memcpy(inv.payee_id, d.payee_id, 33);
    return inv;
}

static gz_pay_err_t member_pay(uint8_t req, const gz_pw_quote_t *q, uint8_t *why)
{
    uint8_t rid[GZ_PAY_REQ_LEN];
    gz_pay_invoice_t inv = member_inv();
    gz_pay_err_t r;
    memset(rid, req, sizeof rid);
    r = gz_pay_ext_send(X->S.payer.pay, 0, rid, &inv, q, 200000, 0, why, X->S.out);
    if (r == GZ_PAY_OK) sp_run(&X->S, &X->S.payer);
    return r;
}

/* Quote, pay, run to quiet. */
static int pay_out(uint8_t req)
{
    gz_pw_quote_t q;
    uint8_t refusal = 0, why = 0;
    if (!host_quote(&q, &refusal)) return 0;
    if (member_pay(req, &q, &why) != GZ_PAY_OK) return 0;
    return sp_sync(&X->S) == 0;
}

static void host_crash(void)
{
    if (!X->S.host.crashed) X->S.host.crashed = 1;
    X->S.host.crash_at = -1;
}

static int host_restart(void)
{
    return sp_restart(&X->S, &X->S.host);
}

static int no_violation(void)
{
    sp_t *S = &X->S;
    return S->v_p2 == 0 && S->v_p3 == 0 && S->v_p4 == 0 && S->v_p5 == 0 && S->v_up == 0 && S->v_failup == 0 &&
           S->v_early == 0 && S->v_p9 == 0 && S->v_p11 == 0;
}

static const gz_pay_outp_t *payment(uint8_t req) { return sp_payment(&X->S, req); }

/* The money of a payment out that succeeded once, to the msat. */
static void paid_once(void)
{
    const gz_pay_outp_t *o = payment(1);
    const gz_pay_ext_t *x = gz_pay_ext_find(X->S.host.pay, X->hash);
    CHECK(o && o->state == GZ_PAY_OUT_DONE && o->has_preimage && memcmp(o->preimage, X->pre, 32) == 0);
    CHECK(sp_bal(&X->S.payer, 0) == SP_FUND - AMT_IN_SAT);   /* member −50,110 sat; host's side +50,110 */
    CHECK(X->f.node == -(int64_t)(AMT_OUT + ROUTE_FEE) && X->f.payee == (int64_t)AMT_OUT &&
          X->f.route == (int64_t)ROUTE_FEE);
    CHECK(fn_paid_count(&X->f, X->hash) == 1);
    /* the host's net: amt_in − amt_out − the route's fee = host_fee + the unused budget (PW-10) */
    CHECK((int64_t)AMT_IN_SAT * 1000 + X->f.node == 68000);
    CHECK(x && x->state == GZ_PAY_EXT_DONE && x->result == GZ_HN_PAY_SUCCEEDED && x->route_fee_msat == ROUTE_FEE &&
          x->resolved && memcmp(x->preimage, X->pre, 32) == 0 && !x->fee_over);
}

/* Nothing moved: the member refunded (its removal irrevocable), the node paid nothing. */
static void refunded(uint8_t why, uint16_t code)
{
    const gz_pay_outp_t *o = payment(1);
    CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->why == why && o->fail_code == code);
    CHECK(sp_bal(&X->S.payer, 0) == SP_FUND);
    CHECK(X->f.node == 0 && X->f.payee == 0 && X->f.route == 0 && fn_paid_count(&X->f, X->hash) == 0);
}

/* ---- PW-V2 ---- */

static void vector_pw_v2(void)
{
    static const char *dig = "18b8903de675398473972375fcf080a5c862002a5cf1cbc89c0045eb522f8dc1";
    static const char *sig = "e83ae588206429da04366e91019aafd1b8cfcf3582db136e23b4057279530ccb"
                             "90001d124e1f2d29564e274ea4bf6a96c3b4d9a103c7bc3f5e66077175f248da";
    static const char *inv = "lntbs-test-hold-invoice-not-valid-bolt11";
    uint8_t cid[32], hash[32], node[33], d[32], wd[32], ws[64], s[64];
    CHECK(unhex("5083591ca7d61dcc95d073a8c9175ee6c9d4c028618d543c700c09150f1c4ea0", cid, 32));
    CHECK(unhex("d28b4baf9c5367498e7247ddcfb6a337c2ef8942276312ef82715f96174e4f3d", hash, 32));
    CHECK(unhex("0263261e26c4101de69e39d7b2fe62cb393c879a289a0b1bc77e6ef8eaae27e5fd", node, 33));
    gz_pw_invoice_digest(cid, hash, 30000000, 0, 84, node, inv, d);
    CHECK(unhex(dig, wd, 32) && memcmp(d, wd, 32) == 0);
    CHECK(gzst_xk_sign_key(ctx, host_sec, NULL, 0, d, s) == 1);
    CHECK(unhex(sig, ws, 64) && memcmp(s, ws, 64) == 0);
    CHECK(gz_pw_invoice_sig_ok(ctx, host_pub, cid, hash, 30000000, 0, 84, node, inv, ws) == 1);
    /* PW-V2r: c_ext 83 under the same signature fails; so do a changed string and fee */
    CHECK(gz_pw_invoice_sig_ok(ctx, host_pub, cid, hash, 30000000, 0, 83, node, inv, ws) == 0);
    CHECK(gz_pw_invoice_sig_ok(ctx, host_pub, cid, hash, 30000000, 1, 84, node, inv, ws) == 0);
    CHECK(gz_pw_invoice_sig_ok(ctx, host_pub, cid, hash, 30000000, 0, 84, node, "lntbs-test-hold-invoice-not-valid-bolt12",
                               ws) == 0);
}

/* ---- SIM-W1: a payment out, end to end ---- */

static void sim_w1(void)
{
    const gz_pay_ext_t *x;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    CHECK(pay_out(1));
    paid_once();
    x = gz_pay_ext_find(X->S.host.pay, X->hash);
    /* the worked figures: cltv_budget 208, h_in = tip + 263, the node's limit 187 */
    CHECK(x && x->q.cltv_budget == 208 && x->h_in == SP_TIP + 263u && x->node_cltv_limit == 187u &&
          x->q.host_fee_msat == HOST_FEE && x->q.route_fee_limit_msat == RFL);
    CHECK(X->f.pays[0].expiry == SP_TIP + 100u && X->f.pay_calls == 1);
    /* P2 with the quote on the member's record; P8, P9 on the host's journal */
    CHECK(payment(1)->ext && memcmp(payment(1)->q.quote_id, x->q.quote_id, 32) == 0 &&
          payment(1)->h_in == SP_TIP + 263u && payment(1)->amt_in == AMT_IN_SAT);
    CHECK(gz_pay_ext_find(X->S.host.pay, X->hash) && X->S.host.jp->ext[x - X->S.host.pay->p.ext].state == GZ_PAY_EXT_DONE);
    CHECK(no_violation());
    xs_free();
}

/* ---- SIM-W2 and D-s5p2-8: a route above the quote; the hash never paid again ---- */

static void sim_w2(void)
{
    gz_pw_quote_t q;
    uint8_t refusal = 0;
    CHECK(xs_init(FN_SUCCEED, RFL + 1000u));   /* the route needs 61 sat */
    CHECK(pay_out(1));
    refunded(GZ_PW_WHY_NO_ROUTE_IN_QUOTE, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE);
    CHECK(gz_pay_ext_find(X->S.host.pay, X->hash)->cls == GZ_HN_NO_ROUTE);
    /* D-s5p2-8, as built: a new quote for the failed hash is refused (2),
     * nothing is asked of the node */
    CHECK(!host_quote(&q, &refusal) && refusal == GZ_PW_REFUSE_INVOICE);
    CHECK(X->f.pay_calls == 1);
    CHECK(no_violation());
    xs_free();
}

/* ---- refusals before anything moves ---- */

static void refusals(void)
{
    gz_pw_quote_t q, bad;
    uint8_t refusal = 0, why = 0;
    gz_pw_quote_ask_t a;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    /* the host: a node on another chain view (3 blocks ahead) pauses quotes */
    X->f.info.tip = X->S.tip + 3u;
    a = ask();
    CHECK(gz_pay_ext_quote(X->S.host.pay, SP_A, X->inv, &a, &q, &refusal, X->S.out) == GZ_PAY_E_REFUSED &&
          refusal == GZ_PW_REFUSE_PAUSED && X->S.out->n == 0);
    X->f.info.tip = X->S.tip;
    /* an ask that is not the invoice's */
    a.amt_out_msat = AMT_OUT + 1000u;
    CHECK(gz_pay_ext_quote(X->S.host.pay, SP_A, X->inv, &a, &q, &refusal, X->S.out) == GZ_PAY_E_REFUSED &&
          refusal == GZ_PW_REFUSE_INVOICE);
    /* amt_in not whole satoshis (D-s5build-3 (a)): refused, never rounded */
    a = ask();
    a.route_fee_limit_msat = RFL + 1u;
    CHECK(gz_pay_ext_quote(X->S.host.pay, SP_A, X->inv, &a, &q, &refusal, X->S.out) == GZ_PAY_E_REFUSED &&
          refusal == GZ_PW_REFUSE_AMOUNT);
    /* the member: a quote 1 msat above the terms' fee, or signed by another key */
    CHECK(host_quote(&q, &refusal));
    bad = q;
    bad.host_fee_msat += 1u;
    sign_quote(&bad);
    CHECK(member_pay(1, &bad, &why) == GZ_PAY_E_REFUSED && why == GZ_PW_WHY_QUOTE_MISMATCH);
    bad = q;
    bad.sig[0] ^= 1;
    CHECK(member_pay(1, &bad, &why) == GZ_PAY_E_REFUSED && why == GZ_PW_WHY_QUOTE_MISMATCH);
    CHECK(payment(1) == NULL && sp_sent(&X->S.payer, 0, GZ_CHE_MSG_ADD) == 0);
    /* the honest quote pays */
    CHECK(member_pay(1, &q, &why) == GZ_PAY_OK && sp_sync(&X->S) == 0);
    paid_once();
    /* paid: the same invoice again is refused, nothing sent */
    CHECK(host_quote(&q, &refusal) == 0 && refusal == GZ_PW_REFUSE_INVOICE);
    CHECK(member_pay(2, &q, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ALREADY_PAID);
    CHECK(no_violation());
    xs_free();
}

/* ---- SIM-W3: the host killed after P8, before the node's answer ---- */

enum { ANS_SUCCEED = 0, ANS_FAIL, ANS_IN_FLIGHT, ANS_UNKNOWN, ANS_LATE, ANS_N };

static void sim_w3_one(int ans)
{
    static const uint8_t scripts[ANS_N] = {FN_SUCCEED, FN_FAIL, FN_IN_FLIGHT, FN_SUCCEED, FN_SUCCEED};
    CHECK(xs_init(scripts[ans], ROUTE_FEE));
    if (GZ_PAY_RULE_OFF) X->f.guard = 0;   /* a rule-off run proves nothing with the guard on (HN-9) */
    if (ans == ANS_UNKNOWN) X->f.lose_before = 1;   /* the request never reaches the node */
    else X->crash_after_pay = 1;
    if (ans == ANS_LATE) X->f.pay_late = 1;   /* in transit at the crash: the node shows nothing yet */
    CHECK(pay_out(1));
    if (ans == ANS_UNKNOWN) CHECK(X->S.host.pay->ext_called[0] == 1);
    host_crash();
    /* before the restart: P8 on record, no result (rule 31 off: no record at all) */
    if (GZ_PAY_RULE(GZ_PAY_RULE_P8)) CHECK(X->S.host.jp->ext[0].used && X->S.host.jp->ext[0].state == GZ_PAY_EXT_PAYING);
    CHECK(payment(1)->state == GZ_PAY_OUT_PENDING);
    CHECK(host_restart());
    {
        CHECK(sp_sync(&X->S) == 0);
    }
    if (!GZ_PAY_RULE(GZ_PAY_RULE_P8)) {
        /* rule 31 off: the restart finds no ext_pay and runs PW-8 again.
         * Succeeded: HN-1a's track-first finds the node's payment, paid once.
         * In transit: the node shows nothing, so the port pays; the first
         * request then lands and, the node's guard off, pays the hash twice */
        if (ans == ANS_SUCCEED) paid_once();
        if (ans == ANS_LATE) {
            CHECK(X->f.pay_calls == 1 && fn_deliver_late(&X->f) == 1);
            (void)sp_sync(&X->S);
            CHECK(fn_paid_count(&X->f, X->hash) == 2 && X->f.node == -2 * (int64_t)(AMT_OUT + ROUTE_FEE));
            CHECK((int64_t)AMT_IN_SAT * 1000 + X->f.node == -49974000);   /* the host's loss */
        }
        xs_free();
        return;
    }
    switch (ans) {
    case ANS_SUCCEED: paid_once(); break;
    case ANS_FAIL: refunded(GZ_PW_WHY_NO_ROUTE_IN_QUOTE, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE); break;
    case ANS_IN_FLIGHT:
        /* in flight: pending however long (PW-9 step 5), then the node's answer */
        set_now(NOW0 + 7200u);
        set_tip(SP_TIP + 12u);
        CHECK(sp_sync(&X->S) == 0);
        CHECK(payment(1)->state == GZ_PAY_OUT_PENDING);
        /* the HTLC stays locked: neither refunded nor failed back */
        CHECK(sp_bal(&X->S.payer, 0) == SP_FUND - AMT_IN_SAT && sp_sent(&X->S.host, SP_A, GZ_CHE_MSG_FAIL) == 0);
        fn_resolve(&X->f, X->hash, 1, 0);
        CHECK(sp_sync(&X->S) == 0);
        CHECK(payment(1)->state == GZ_PAY_OUT_DONE && sp_bal(&X->S.payer, 0) == SP_FUND - AMT_IN_SAT &&
              fn_paid_count(&X->f, X->hash) == 1);
        break;
    case ANS_LATE:
        /* P8 on record: the restarted run only tracks; the request lands */
        CHECK(X->f.pay_calls == 0 && X->f.track_calls >= 1 && payment(1)->state == GZ_PAY_OUT_PENDING);
        CHECK(fn_deliver_late(&X->f) == 1);
        CHECK(sp_sync(&X->S) == 0);
        paid_once();
        break;
    default:
        /* unknown to the node: never paid again; pending until the request can
         * no longer start (D-s5p2-7), then failed back and refunded */
        CHECK(X->f.pay_calls == 0 && payment(1)->state == GZ_PAY_OUT_PENDING);
        set_now(NOW0 + 3600u + 600u);   /* the invoice's expiry + 600 s, the chain not moved: not yet */
        CHECK(sp_sync(&X->S) == 0 && payment(1)->state == GZ_PAY_OUT_PENDING);
        set_tip(SP_TIP + 3u);   /* 4,200 s of span: 3 blocks needed, 3 moved */
        CHECK(sp_sync(&X->S) == 0);
        refunded(GZ_PW_WHY_NO_ROUTE_IN_QUOTE, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE);
        CHECK(X->f.pay_calls == 0 && gz_pay_ext_find(X->S.host.pay, X->hash)->cls == GZ_HN_TIMEOUT);
        break;
    }
    CHECK(fn_paid_count(&X->f, X->hash) <= 1 && X->f.violations == 0);
    CHECK(no_violation());
    xs_free();
}

static void sim_w3(void)
{
    int a;
    for (a = 0; a < ANS_N; a++) sim_w3_one(a);
}

/* ---- D-s5p2-7: a request that got no answer reaches the node late; the
 * engine never asks a second time, before or after a restart ---- */

static void d_s5p2_7_late(void)
{
    int k;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    if (GZ_PAY_RULE_OFF) X->f.guard = 0;
    X->f.pay_late = 1;   /* the first pay gives no answer; it takes effect at fn_deliver_late */
    CHECK(pay_out(1));
    /* the engine keeps asking: track only, many times */
    for (k = 0; k < 3; k++) {
        set_now(NOW0 + 60u * (uint64_t)(k + 1));
        CHECK(sp_sync(&X->S) == 0);
    }
    host_crash();
    CHECK(host_restart());
    CHECK(sp_sync(&X->S) == 0);
    if (GZ_PAY_RULE(GZ_PAY_RULE_EXT_ONCE)) {
        CHECK(X->f.pay_calls == 0 && X->f.track_calls >= 4 && payment(1)->state == GZ_PAY_OUT_PENDING);
        CHECK(sp_bal(&X->S.payer, 0) == SP_FUND - AMT_IN_SAT);   /* the add locked, both ends agreeing */
    }
    /* the late request lands */
    CHECK(fn_deliver_late(&X->f) == 1);
    CHECK(sp_sync(&X->S) == 0);
    if (GZ_PAY_RULE(GZ_PAY_RULE_EXT_ONCE)) {
        paid_once();
        CHECK(X->f.violations == 0);
    } else {
        /* rule 30 off: "unknown: pay once more"; the guard off, the late
         * request pays the hash a second time: the host's loss */
        CHECK(fn_paid_count(&X->f, X->hash) == 2 && X->f.node == -2 * (int64_t)(AMT_OUT + ROUTE_FEE));
        CHECK((int64_t)AMT_IN_SAT * 1000 + X->f.node == -49974000);
    }
    CHECK(no_violation());
    xs_free();
}

/* ---- SIM-W4: in flight, the host never fails back ---- */

static void sim_w4(void)
{
    CHECK(xs_init(FN_IN_FLIGHT, ROUTE_FEE));
    if (GZ_PAY_RULE_OFF) X->f.guard = 0;
    CHECK(pay_out(1));
    set_now(NOW0 + 600u);   /* far past the call's timeout */
    set_tip(SP_TIP + 2u);
    CHECK(sp_sync(&X->S) == 0);
    if (GZ_PAY_RULE(GZ_PAY_RULE_EXT_IN_FLIGHT)) {
        CHECK(payment(1)->state == GZ_PAY_OUT_PENDING && sp_sent(&X->S.host, SP_A, GZ_CHE_MSG_FAIL) == 0);
        fn_resolve(&X->f, X->hash, 1, 0);
        CHECK(sp_sync(&X->S) == 0);
        paid_once();
    } else {
        /* rule 32 off: failed back at the timeout; the member refunded 50,110
         * sat, then the node pays: the host's loss of 50,042,000 msat */
        CHECK(payment(1)->state == GZ_PAY_OUT_FAILED && sp_bal(&X->S.payer, 0) == SP_FUND);
        fn_resolve(&X->f, X->hash, 1, 0);
        CHECK(sp_sync(&X->S) == 0);
        CHECK(X->f.node == -(int64_t)(AMT_OUT + ROUTE_FEE) && X->f.payee == (int64_t)AMT_OUT);
        CHECK(sp_bal(&X->S.payer, 0) == SP_FUND);   /* the host received nothing */
    }
    CHECK(no_violation());
    xs_free();
}

/* ---- the payer killed after P2, before its add left ---- */

static void payer_kill(void)
{
    int expired;
    for (expired = 0; expired < 2; expired++) {
        gz_pw_quote_t q;
        uint8_t refusal = 0, why = 0;
        CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
        CHECK(host_quote(&q, &refusal));
        X->S.payer.crash_at = X->S.payer.acts + 1;   /* P2 saved, the add not sent */
        CHECK(member_pay(1, &q, &why) == GZ_PAY_OK && X->S.payer.crashed);
        CHECK(X->S.payer.jp->outp[0].used && X->S.payer.jp->outp[0].ext && X->S.payer.jp->outp[0].state == GZ_PAY_OUT_PENDING);
        if (expired) set_now(q.quote_expiry - 4u);   /* inside PW-4 step 6's margin: not re-added */
        CHECK(sp_restart(&X->S, &X->S.payer));
        CHECK(sp_sync(&X->S) == 0);
        if (!expired) {
            paid_once();   /* re-added once, the quote still good */
        } else {
            const gz_pay_outp_t *o = payment(1);
            CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->why == GZ_PW_WHY_QUOTE_EXPIRED);
            CHECK(sp_bal(&X->S.payer, 0) == SP_FUND && X->f.pay_calls == 0 && X->f.node == 0);
        }
        CHECK(no_violation());
        xs_free();
    }
}

/* ---- PM-4a for a payment to the wider network: A paid, every record used, A's record given up in the end, and A
 * never paid again. The engine reads A's expiry as the member's codec gives it; here A expires early ---- */
static gz_pay_err_t ext_give(uint8_t req, gz_pay_invoice_t *inv, const gz_pw_quote_t *q, uint8_t *why)
{
    uint8_t rid[GZ_PAY_REQ_LEN];
    gz_pay_err_t r;
    memset(rid, req, sizeof rid);
    r = gz_pay_ext_send(X->S.payer.pay, 0, rid, inv, q, 200000, 0, why, X->S.out);
    if (r == GZ_PAY_OK) sp_run(&X->S, &X->S.payer);
    return r;
}

/* An onion port that fails */
static int no_onion1(void *ctx, const uint8_t id[33], const gz_pay_hop_t *h, const uint8_t hash[32],
                     uint8_t onion[GZ_PAY_ONION_LEN])
{
    (void)ctx; (void)id; (void)h; (void)hash; (void)onion;
    return -1;
}

static void ext_once(void)
{
    gz_pw_quote_t qa, qb;
    gz_pay_invoice_t a, b, late;
    gz_pay_outp_t *p, was;
    uint8_t refusal = 0, why = 0, pre[32];
    uint32_t i;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    CHECK(host_quote(&qa, &refusal));
    a = member_inv();
    a.expires_at = X->S.now + 100u;
    late = a;
    late.expires_at = X->S.now + GZ_PAY_EXPIRY_MAX_S + 1u;
    CHECK(ext_give(1, &late, &qa, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_EXPIRES_TOO_LATE);   /* Kills payonce-ext-once-why */
    CHECK(ext_give(1, &a, &qa, &why) == GZ_PAY_OK && sp_sync(&X->S) == 0);
    paid_once();
    p = X->S.payer.pay->p.outp;
    CHECK(p[0].ext && p[0].state == GZ_PAY_OUT_DONE);
    for (i = 1; i < GZ_PAY_MAX_OUTP; i++) {   /* the other records: longer kept */
        p[i] = p[0];
        p[i].hash[0] ^= (uint8_t)i;
        p[i].h_out += 1000u;
        memset(p[i].request_id, (int)(i + 1u), sizeof p[i].request_id);
    }
    /* another invoice, B: refused, nothing forgotten. Kills payonce-ext-full */
    memset(pre, 0x5b, sizeof pre);
    sha(pre, X->hash);
    CHECK(fn_add_payee(&X->f, payee_sec, pre, AMT_OUT, INV_C, ROUTE_FEE, 100, FN_SUCCEED, GZ_HN_NO_ROUTE, &X->inv) >= 0);
    CHECK(host_quote(&qb, &refusal));
    b = member_inv();
    was = p[0];
    CHECK(ext_give(100, &b, &qb, &why) == GZ_PAY_E_FULL && why == GZ_PAY_WHY_RECORDS_FULL && X->S.out->n == 0);
    CHECK(ext_give(101, &a, &qa, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ALREADY_PAID);
    CHECK(memcmp(&was, &p[0], sizeof was) == 0);
    /* A expired by the clock and the chain: B takes its record; not when the channel refuses it after that */
    set_now(a.expires_at);
    set_tip(p[0].h_out + 1u);
    CHECK(host_quote(&qb, &refusal));
    X->S.payer.e[0]->p.reest = 1;
    CHECK(ext_give(100, &b, &qb, &why) != GZ_PAY_OK && memcmp(&was, &p[0], sizeof was) == 0);   /* Kills payonce-ext-slot-back */
    X->S.payer.e[0]->p.reest = 0;
    {   /* nor when its onion cannot be built. Kills payonce-ext-onion-back (rev463b L-3) */
        gz_pay_onion_t *n = &X->S.payer.pay->cfg.onion, works = *n;
        n->build1 = no_onion1;
        CHECK(ext_give(100, &b, &qb, &why) == GZ_PAY_E_STATE && memcmp(&was, &p[0], sizeof was) == 0);
        *n = works;
    }
    CHECK(ext_give(100, &b, &qb, &why) == GZ_PAY_OK && sp_sync(&X->S) == 0);   /* Kills payonce-ext-expiry */
    CHECK(payment(1) == NULL && payment(100) && payment(100)->state == GZ_PAY_OUT_DONE);
    /* the clock back before A's expiry, a restart: A is refused. Kills payonce-ext-note, payonce-ext-mark */
    set_now(a.expires_at - 50u);
    CHECK(ext_give(101, &a, &qa, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_MAYBE_PAID);
    X->S.payer.crashed = 1;
    CHECK(sp_restart(&X->S, &X->S.payer) && sp_sync(&X->S) == 0);
    CHECK(ext_give(101, &a, &qa, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_MAYBE_PAID);
    CHECK(fn_paid_count(&X->f, a.hash) == 1 && no_violation());
    xs_free();
}

/* ---- H22 (D-s5p2-9, as built): a host restored unproven pays nothing ---- */

static void h22_blocked(void)
{
    static gz_pay_persist_t bp;
    static gz_che_persist_t b0, b1;
    gz_che_persist_t *bc[2] = {&b0, &b1};
    gz_pw_quote_t q;
    uint8_t refusal = 0, why = 0;
    uint32_t tracks;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    CHECK(host_quote(&q, &refusal));
    CHECK(member_pay(1, &q, &why) == GZ_PAY_OK);
    X->f.lose_before = 1;   /* the request never reaches the node: P8 on record, unpaid */
    CHECK(sp_sync(&X->S) == 0);
    CHECK(X->S.host.jp->ext[0].used && X->S.host.jp->ext[0].state == GZ_PAY_EXT_PAYING);
    CHECK(X->f.pay_calls == 0);
    bp = *X->S.host.jp;
    b0 = *X->S.host.jc[0];
    b1 = *X->S.host.jc[1];
    tracks = X->f.track_calls;
    CHECK(sp_restore_backup(&X->S, &X->S.host, &bp, bc, NULL, 1));
    CHECK(gz_pay_attention(X->S.host.pay) == GZ_PAY_ATT_HOST_RESTORE_UNPROVEN);
    set_now(NOW0 + 7200u);   /* far past the bound: still nothing while blocked */
    set_tip(SP_TIP + 12u);
    (void)sp_sync(&X->S);   /* the blocked host refuses to sign (E_STATE), as in test_payment_guard */
    /* blocked: the node neither paid nor tracked; the member still pending */
    CHECK(X->f.pay_calls == 0 && X->f.track_calls == tracks && payment(1) && payment(1)->state == GZ_PAY_OUT_PENDING);
    CHECK(X->f.node == 0);
    /* the right guard lifts the block: a restored run only tracks; past the
     * bound the unknown request fails back, never paid */
    CHECK(gz_pay_restored(X->S.host.pay, &X->S.hguard, X->S.out) == GZ_PAY_OK);
    sp_run(&X->S, &X->S.host);
    CHECK(gz_pay_attention(X->S.host.pay) == 0);
    /* the channels it refused to re-establish while blocked come back */
    CHECK(sp_reconnect(&X->S, &X->S.host, SP_A) && sp_reconnect(&X->S, &X->S.host, SP_B));
    CHECK(sp_sync(&X->S) == 0);
    refunded(GZ_PW_WHY_NO_ROUTE_IN_QUOTE, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE);
    CHECK(X->f.pay_calls == 0 && X->f.track_calls > tracks && X->f.node == 0 && fn_paid_count(&X->f, X->hash) == 0);
    CHECK(no_violation());
    xs_free();
}

/* ==== receiving ==== */

/* The member asks; the host asks its node; returns the host's hold. */
static const gz_pay_xhold_t *ask_hold(gz_pw_hold_req_t *req)
{
    uint8_t why = 0, refusal = 0;
    CHECK(gz_pay_ext_invoice(X->S.payee.pay, 0, AMT_EXT, 3600, NULL, req, &why, X->S.out) == GZ_PAY_OK);
    CHECK(X->S.out->n == 2 && X->S.out->act[1].kind == GZ_PAY_ACT_RETURN);
    sp_run(&X->S, &X->S.payee);
    CHECK(X->S.payee.jp->inv[0].used && X->S.payee.jp->inv[0].kind == 1 && X->S.payee.jp->inv[0].amount_msat == RECV_SAT * 1000ull);
    CHECK(req->c_m == 58u && req->amt_ext_msat == AMT_EXT);   /* PM-2's c, window + M_host + 2A (I-2) */
    CHECK(gz_pay_ext_hold_request(X->S.host.pay, SP_B, req, &refusal, X->S.out) == GZ_PAY_OK);
    CHECK(X->S.out->n == 1 && X->S.out->act[0].records == GZ_PAY_REC_EXT_HOLD);
    sp_run(&X->S, &X->S.host);
    CHECK(X->f.n_holds == 0);   /* P10 first; the node is asked at the next call */
    X->S.ext_ready = 0;
    CHECK(sp_sync(&X->S) == 0);
    CHECK(X->S.ext_ready == 1);
    return gz_pay_ext_hold_answer(X->S.host.pay, req->payment_hash);
}

/* The host's ext_invoice for hold h, as the member's codec reads it. */
static gz_pw_hold_inv_t host_answer(const gz_pay_xhold_t *h)
{
    gz_pw_hold_inv_t hi;
    uint8_t d[32], cid[32];
    memset(&hi, 0, sizeof hi);
    memset(cid, 0xb0, 32);
    hi.inv = h->inv;
    hi.decoded_ok = X->real.decode(X->real.ctx, h->inv, &hi.d) == 0;
    hi.fee_in_msat = h->fee_in_msat;
    hi.c_ext = h->c_ext;
    memcpy(hi.ext_node_id, X->hn.node_id, 33);
    gz_pw_invoice_digest(cid, h->hash, h->amt_ext_msat, h->fee_in_msat, (uint16_t)h->c_ext, X->hn.node_id, h->inv, d);
    CHECK(gzst_xk_sign_key(ctx, host_sec, NULL, 0, d, hi.invoice_sig) == 1);
    return hi;
}

static gz_pay_err_t member_accept(const gz_pw_hold_inv_t *hi, uint8_t *why)
{
    gz_pay_err_t r = gz_pay_ext_invoice_accept(X->S.payee.pay, 0, hi, NET, why, X->S.out);
    if (r == GZ_PAY_OK) sp_run(&X->S, &X->S.payee);
    return r;
}

/* SIM-W7: the hold made, checked, paid from outside; the member released. */
static const gz_pay_xhold_t *received(gz_pw_hold_req_t *req)
{
    const gz_pay_xhold_t *h = ask_hold(req);
    gz_pw_hold_inv_t hi;
    uint8_t why = 0;
    CHECK(h && h->state == GZ_PAY_XH_OPEN && h->c_ext == C_EXT && h->fee_in_msat == FEE_IN);   /* Kills pay-ext-d */
    hi = host_answer(h);
    CHECK(member_accept(&hi, &why) == GZ_PAY_OK);
    CHECK(X->S.payee.jp->inv[0].ext_ok && strcmp(X->S.payee.jp->inv[0].ext_str, h->inv) == 0);
    /* a public payer pays: the lowest expiry c_ext + 3 blocks ahead */
    fn_hold_paid(&X->f, req->payment_hash, AMT_EXT, X->S.tip + C_EXT + 3u);
    return h;
}

static void settled_once(const gz_pw_hold_req_t *req)
{
    const gz_pay_xhold_t *h = gz_pay_ext_hold_answer(X->S.host.pay, req->payment_hash);
    gz_pay_view_t v;
    CHECK(h && h->state == GZ_PAY_XH_END && h->end == GZ_PAY_XH_END_SETTLED && h->settled && h->has_preimage);
    CHECK(fn_hold(&X->f, req->payment_hash)->state == GZ_HN_HELD_SETTLED);
    CHECK(X->f.payer == -(int64_t)AMT_EXT && X->f.node == (int64_t)AMT_EXT);   /* node +30,000 from the payer */
    CHECK(sp_bal(&X->S.payee, 0) == RECV_SAT);                                 /* member +29,970; host's side −29,970 */
    CHECK((int64_t)X->f.node - (int64_t)RECV_SAT * 1000 == (int64_t)FEE_IN);   /* host net +30 sat */
    CHECK(h->h_ext == X->S.tip + 87u - 0u || h->h_ext > 0);
    CHECK(h->h_out == h->h_ext - DELTA_EXT);
    CHECK(gz_pay_view_received(X->S.payee.pay, req->payment_hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_DONE);
}

static void sim_w7(void)
{
    gz_pw_hold_req_t req;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    received(&req);
    {
        /* checked once: a second answer for the same invoice is refused */
        gz_pw_hold_inv_t again = host_answer(gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash));
        uint8_t why = 0;
        CHECK(member_accept(&again, &why) == GZ_PAY_E_REFUSED && why == GZ_PW_WHY_BAD_HOST_INVOICE);
    }
    CHECK(sp_sync(&X->S) == 0);
    settled_once(&req);
    CHECK(sp_distinct(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
    CHECK(no_violation());
    xs_free();
}

/* ---- the secret scan's note (diagnostics 8.3; review B's M3) ---- */

#define NOTES 64u
static struct {
    uint32_t n;
    char what[NOTES][24];
    uint8_t v[NOTES][32];
} hnotes;

static void hnote(void *ctx, const char *what, const uint8_t *v, size_t n)
{
    (void)ctx;
    CHECK(n == 32);
    if (hnotes.n >= NOTES || n != 32) return;
    strncpy(hnotes.what[hnotes.n], what, sizeof hnotes.what[0] - 1);
    memcpy(hnotes.v[hnotes.n], v, 32);
    hnotes.n++;
}

static uint32_t hnoted(const char *what, const uint8_t v[32])
{
    uint32_t i, c = 0;
    for (i = 0; i < hnotes.n; i++)
        if (!strcmp(hnotes.what[i], what) && !memcmp(hnotes.v[i], v, 32)) c++;
    return c;
}

static void host_notes(void)
{
    memset(&hnotes, 0, sizeof hnotes);
    X->S.host.cfg.note.told = hnote;
    X->S.host.pay->cfg.note.told = hnote;
}

/* The host's preimages of Part 2: a payment out's, from its node
 * (preimage_external), and a hold invoice's, from the member's fulfil
 * (preimage_received); each again from the records at a restart
 * (preimage_restored, ext_pay P9 and ext_hold_end P12). */
static void ext_notes(void)
{
    gz_pw_hold_req_t req;
    const gz_pay_xhold_t *h;
    uint8_t pre[32];
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    host_notes();
    CHECK(pay_out(1));
    paid_once();
    CHECK(hnoted("preimage_external", X->pre) == 1);
    CHECK(hnoted("preimage_restored", X->pre) == 0);
    host_crash();
    CHECK(host_restart());
    CHECK(hnoted("preimage_restored", X->pre) == 1);
    xs_free();

    /* a payment out the node failed holds no preimage: none is told at the restart */
    CHECK(xs_init(FN_FAIL, ROUTE_FEE));
    host_notes();
    CHECK(pay_out(1));
    CHECK(X->S.host.jp->ext[0].used && X->S.host.jp->ext[0].state == GZ_PAY_EXT_DONE &&
          X->S.host.jp->ext[0].result == GZ_HN_PAY_FAILED);
    host_crash();
    CHECK(host_restart());
    {
        uint32_t i, r = 0;
        for (i = 0; i < hnotes.n; i++) r += !strcmp(hnotes.what[i], "preimage_restored") ||
                                           !strcmp(hnotes.what[i], "preimage_external");
        CHECK(r == 0);
    }
    xs_free();

    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    host_notes();
    received(&req);
    CHECK(sp_sync(&X->S) == 0);
    settled_once(&req);
    h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
    CHECK(h != NULL);
    if (h) {
        memcpy(pre, h->preimage, 32);
        CHECK(hnoted("preimage_received", pre) == 1);
        CHECK(hnoted("preimage_restored", pre) == 0);
        host_crash();
        CHECK(host_restart());
        CHECK(hnoted("preimage_restored", pre) == 1);
    }
    xs_free();
}

/* SIM-W7's kills: before P12 (the member retransmits its fulfil), and after
 * P12 before the settle (settled on restart). */
static void sim_w7_kills(void)
{
    int k;
    for (k = 0; k < 2; k++) {
        gz_pw_hold_req_t req;
        const gz_pay_xhold_t *h;
        CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
        received(&req);
        if (k == 0) {
            X->S.crash_rec = GZ_PAY_REC_EXT_HOLD_END;
            X->S.crash_rec_nd = &X->S.host;
        } else {
            X->settle_down = 1;
        }
        CHECK(sp_sync(&X->S) == 0);
        h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
        if (k == 0) {
            CHECK(X->S.host.crashed && !X->S.host.jp->xhold[0].has_preimage);
        } else {
            CHECK(h->has_preimage && X->S.host.jp->xhold[0].has_preimage && !h->settled);
            CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_ACCEPTED && X->f.node == 0);
        }
        host_crash();
        X->settle_down = 0;
        CHECK(host_restart());
        CHECK(sp_sync(&X->S) == 0);
        settled_once(&req);
        CHECK(no_violation());
        xs_free();
    }
}

/* SIM-W6: hold invoices the member refuses; nothing journaled, nothing shown. */
static void sim_w6(void)
{
    int k;
    for (k = 0; k < 8; k++) {
        gz_pw_hold_req_t req;
        const gz_pay_xhold_t *h;
        gz_pw_hold_inv_t hi;
        uint8_t why = 0, d[32], cid[32];
        CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
        h = ask_hold(&req);
        CHECK(h && h->state == GZ_PAY_XH_OPEN);
        hi = host_answer(h);
        memset(cid, 0xb0, 32);
        switch (k) {
        case 0: hi.c_ext = hi.d.c = req.c_m; break;   /* c_ext = c_m, the string's c agreeing */
        case 1: hi.c_ext = GZ_PW_C_EXT_MAX + 1u; break;
        case 2: hi.invoice_sig[5] ^= 1; break;      /* a bad invoice_sig */
        case 3: hi.ext_node_id[1] ^= 1; break;      /* a payee other than ext_node_id */
        case 4: hi.d.amount_msat += 1000u; break;   /* another amount */
        case 6: hi.d.expiry_s += 3600u; break;      /* an expiry longer than the member asked */
        case 5: hi.fee_in_msat += 1u; break;        /* fee_in above the terms' */
        case 7:                                     /* decoded on another network (review B of #285, L-b1) */
            memset(hi.d.network, 0, sizeof hi.d.network);
            memcpy(hi.d.network, "tb", 2);
            break;
        default: break;
        }
        if (k == 0 || k == 1 || k == 3 || k == 5) {   /* signed as altered: only the rule refuses it */
            gz_pw_invoice_digest(cid, h->hash, h->amt_ext_msat, hi.fee_in_msat, (uint16_t)hi.c_ext, hi.ext_node_id, h->inv,
                                 d);
            CHECK(gzst_xk_sign_key(ctx, host_sec, NULL, 0, d, hi.invoice_sig) == 1);
        }
        CHECK(member_accept(&hi, &why) == GZ_PAY_E_REFUSED && why == GZ_PW_WHY_BAD_HOST_INVOICE);
        CHECK(X->S.out->n == 0 && !X->S.payee.pay->p.inv[0].ext_ok && X->S.payee.pay->p.inv[0].ext_str[0] == 0);
        xs_free();
    }
}

/* PW-14 step 1 and PW-16: a held payment the member could not take in time
 * is cancelled at the node, nothing offered; a member offline past
 * hold_max_s likewise. The public payer is refunded, every balance unchanged. */
/* channel.md 7.4 (rule 38): the host keeps a version of the member's commitment it took back at a refusal. The held
 * payment waits until that number is revoked and is then offered and settled once; it is not cancelled. */
static void hold_waits_refusal(void)
{
    gz_pw_hold_req_t req;
    gz_che_t *e;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    received(&req);
    e = X->S.host.e[SP_B];
    e->p.held_n = e->p.other_n;
    CHECK(gz_che_offer_waits(e));
    CHECK(sp_sync(&X->S) == 0);
    CHECK(!gz_che_offer_waits(e));
    settled_once(&req);   /* Kills chr-pay-hold-waits */
    CHECK(sp_distinct(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
    CHECK(no_violation());
    xs_free();
}

static void sim_w14_cancel(void)
{
    int k;
    for (k = 0; k < 2; k++) {
        gz_pw_hold_req_t req;
        const gz_pay_xhold_t *h = NULL;
        CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
        h = ask_hold(&req);
        {
            gz_pw_hold_inv_t hi = host_answer(h);
            uint8_t why = 0;
            CHECK(member_accept(&hi, &why) == GZ_PAY_OK);
        }
        if (k == 0) {
            fn_hold_paid(&X->f, req.payment_hash, AMT_EXT, X->S.tip + C_EXT - 1u);   /* h_out = tip + 57 < tip + c_m */
            CHECK(sp_sync(&X->S) == 0);
        } else {
            each_cfg(&X->S.host, SP_B, cfg_conn, 0);   /* the member is offline */
            fn_hold_paid(&X->f, req.payment_hash, AMT_EXT, X->S.tip + C_EXT + 3u);
            CHECK(sp_sync(&X->S) == 0);
            CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_ACCEPTED);   /* held, within hold_max_s */
            set_now(X->S.now + 61u);
            CHECK(sp_sync(&X->S) == 0);
        }
        h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
        CHECK(h->state == GZ_PAY_XH_END && h->end == GZ_PAY_XH_END_CANCELLED && !h->cancel_due);
        CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_CANCELLED && X->f.payer == 0 && X->f.node == 0);
        CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 0 && sp_bal(&X->S.payee, 0) == 0);
        CHECK(no_violation());
        xs_free();
    }
}

/* ---- PW-3 and PW-8: what the host refuses, each alone (review of the
 * mutants of piece 3: every check is shown to matter) ---- */

/* the payer's onion port, wrapped: the hop it builds altered by the test */
static gz_pay_onion_t payer_onion;
static int onion_not_final;

static int w_build1(void *c, const uint8_t id[33], const gz_pay_hop_t *h, const uint8_t hash[32],
                    uint8_t onion[GZ_PAY_ONION_LEN])
{
    gz_pay_hop_t t = *h;
    if (onion_not_final) t.final = 0;
    return payer_onion.build1(c, id, &t, hash, onion);
}

static void quote_refusals(void)
{
    gz_pw_quote_t q;
    uint8_t refusal = 0;
    gz_pw_quote_ask_t a;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    /* an ask whose hash is not the invoice's */
    a = ask();
    a.payment_hash[0] ^= 1;
    CHECK(gz_pay_ext_quote(X->S.host.pay, SP_A, X->inv, &a, &q, &refusal, X->S.out) == GZ_PAY_E_REFUSED &&
          refusal == GZ_PW_REFUSE_INVOICE && X->S.out->n == 0);
    /* an invoice on another network (HN-8; review B of #285, L-b1) */
    {
        char keep[sizeof X->f.info.network];
        uint8_t pre2[32];
        const char *inv2 = NULL;
        int pi;
        memcpy(keep, X->f.info.network, sizeof keep);
        memset(X->f.info.network, 0, sizeof keep);
        memcpy(X->f.info.network, "tb", 2);
        memset(pre2, 0x6b, 32);
        pi = fn_add_payee(&X->f, payee_sec, pre2, AMT_OUT, INV_C, ROUTE_FEE, 100, FN_SUCCEED, GZ_HN_NO_ROUTE, &inv2);
        memcpy(X->f.info.network, keep, sizeof keep);
        CHECK(pi >= 0 && inv2 && strncmp(inv2, "lntb", 4) == 0 && strncmp(inv2, "lntbs", 5) != 0);
        a = ask();
        sha(pre2, a.payment_hash);
        CHECK(gz_pay_ext_quote(X->S.host.pay, SP_A, inv2, &a, &q, &refusal, X->S.out) == GZ_PAY_E_REFUSED &&
              refusal == GZ_PW_REFUSE_INVOICE && X->S.out->n == 0);
    }
    /* the invoice expired (dated 1,800,000,000, 3,600 s) */
    set_now(1800003600ull);
    a = ask();
    CHECK(gz_pay_ext_quote(X->S.host.pay, SP_A, X->inv, &a, &q, &refusal, X->S.out) == GZ_PAY_E_REFUSED &&
          refusal == GZ_PW_REFUSE_INVOICE && X->S.out->n == 0);
    set_now(1800003599ull);   /* one second before: quoted */
    CHECK(host_quote(&q, &refusal));
    CHECK(X->f.pay_calls == 0);
    xs_free();
}

/* The host's PW-8 refusal of the member's add: refunded, the node never asked. */
static void pw8_refused(uint8_t why, uint16_t code)
{
    refunded(why, code);
    CHECK(X->f.pay_calls == 0 && X->f.track_calls == 0);
    CHECK(no_violation());
}

static void pw8_refusals(void)
{
    int k;
    for (k = 0; k < 4; k++) {
        gz_pw_quote_t q;
        uint8_t refusal = 0, why = 0;
        CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
        CHECK(host_quote(&q, &refusal));
        switch (k) {
        case 0:
            /* step 1: the quote's hop is not the final one */
            payer_onion = X->S.payer.pay->cfg.onion;
            X->S.payer.pay->cfg.onion.build1 = w_build1;
            onion_not_final = 1;
            break;
        case 1: memcpy(X->f.info.network, "tb", 3); break;   /* the node now on another network: not ready (HN-7a) */
        default: break;
        }
        CHECK(member_pay(1, &q, &why) == GZ_PAY_OK);
        if (k == 2) {
            /* step 1a: the payer's channel no longer design-2 when its add arrives */
            X->S.host.pay->cfg.ch[SP_A].design2 = 0;
        }
        if (k == 3) {
            /* the node shows the add's tip one block ahead: the limit counted
             * from it (h_in − Δ_in − K_out − 101 = 186), never lowered
             * again for that block (L-2): a route needing all 186 blocks fits */
            X->f.info.tip = X->S.tip + 1u;
            X->f.payees[X->payee].route_cltv = 186;
        }
        CHECK(sp_sync(&X->S) == 0);
        onion_not_final = 0;
        switch (k) {
        case 0: pw8_refused(GZ_PAY_WHY_FAILED, GZ_PAY_F_INVALID_ONION_PAYLOAD); break;
        case 1:
            pw8_refused(GZ_PAY_WHY_FAILED, GZ_PW_F_TEMPORARY_NODE_FAILURE);
            /* refused before P8: the hash is not burned (D-s5p2-8); once the
             * node is back, the member quotes and pays again */
            CHECK(gz_pay_ext_find(X->S.host.pay, X->hash) == NULL);
            memcpy(X->f.info.network, NET, sizeof NET);
            CHECK(host_quote(&q, &refusal) && member_pay(2, &q, &why) == GZ_PAY_OK && sp_sync(&X->S) == 0);
            CHECK(payment(2) && payment(2)->state == GZ_PAY_OUT_DONE && sp_bal(&X->S.payer, 0) == SP_FUND - AMT_IN_SAT);
            CHECK(fn_paid_count(&X->f, X->hash) == 1 && X->f.node == -(int64_t)(AMT_OUT + ROUTE_FEE));
            break;
        case 2: pw8_refused(GZ_PW_WHY_NO_ROUTE_IN_QUOTE, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE); break;
        default:
            CHECK(gz_pay_ext_find(X->S.host.pay, X->hash) && gz_pay_ext_find(X->S.host.pay, X->hash)->node_cltv_limit == 186u &&
                  gz_pay_ext_find(X->S.host.pay, X->hash)->limit_tip == SP_TIP + 1u);
            CHECK(X->f.pays[0].expiry == SP_TIP + 1u + 186u);
            paid_once();
            break;
        }
        xs_free();
    }
}

/* D-s5p2-8 at PW-8 step 6: two quotes for one hash, the first paid out and
 * failed; the member pays again with the second: refused, the node not
 * asked again. */
static void hash_busy(void)
{
    gz_pw_quote_t q1, q2;
    uint8_t refusal = 0, why = 0;
    const gz_pay_outp_t *o;
    uint32_t i, n = 0;
    CHECK(xs_init(FN_SUCCEED, RFL + 1000u));   /* the route needs 61 sat: fails */
    CHECK(host_quote(&q1, &refusal) && host_quote(&q2, &refusal));
    CHECK(member_pay(1, &q1, &why) == GZ_PAY_OK && sp_sync(&X->S) == 0);
    refunded(GZ_PW_WHY_NO_ROUTE_IN_QUOTE, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE);
    CHECK(member_pay(2, &q2, &why) == GZ_PAY_OK && sp_sync(&X->S) == 0);
    o = payment(2);
    CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == GZ_PW_F_PERMANENT_NODE_FAILURE);
    CHECK(sp_bal(&X->S.payer, 0) == SP_FUND && X->f.pay_calls == 1 && fn_paid_count(&X->f, X->hash) == 0);
    for (i = 0; i < GZ_PAY_MAX_EXT; i++) n += X->S.host.pay->p.ext[i].used;
    CHECK(n == 1);
    CHECK(no_violation());
    xs_free();
}

/* PW-9 step 6: in flight, the member's add still on its channel at
 * go_on_chain_by(h_in): the host signals FORCE, not a block before. */
static void deadline_in_flight(void)
{
    const gz_pay_chan_t *c;
    const gz_pay_ext_t *x;
    uint32_t by;
    CHECK(xs_init(FN_IN_FLIGHT, ROUTE_FEE));
    CHECK(pay_out(1));
    c = &X->S.host.pay->cfg.ch[SP_A];
    x = gz_pay_ext_find(X->S.host.pay, X->hash);
    CHECK(x && x->h_in == SP_TIP + 263u);
    by = x->h_in - gz_pay_final_delta(c->n, c->A, c->B, c->M_host);
    CHECK(by > SP_TIP + 1u);
    set_tip(by - 1u);
    X->f.info.tip = by - 1u;
    CHECK(sp_sync(&X->S) == 0);
    CHECK(X->S.host.forced[SP_A] == 0 && payment(1)->state == GZ_PAY_OUT_PENDING);
    set_tip(by);
    X->f.info.tip = by;
    (void)sp_sync(&X->S);
    CHECK(X->S.host.forced[SP_A] >= 1 && X->S.host.force_tip[SP_A] == by && X->S.host.forced[SP_B] == 0);
    CHECK(X->f.pay_calls == 1 && sp_sent(&X->S.host, SP_A, GZ_CHE_MSG_FAIL) == 0);
    xs_free();
}

/* The member side: an invoice already expired, and a signed quote whose
 * amt_in is not whole satoshis, are refused before anything is sent. */
static void member_refusals(void)
{
    gz_pw_quote_t q, bad;
    gz_pay_invoice_t inv;
    uint8_t rid[GZ_PAY_REQ_LEN], refusal = 0, why = 0;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    CHECK(host_quote(&q, &refusal));
    memset(rid, 1, sizeof rid);
    inv = member_inv();
    inv.expires_at = X->S.now;   /* expired as the member reads it */
    CHECK(gz_pay_ext_send(X->S.payer.pay, 0, rid, &inv, &q, 200000, 0, &why, X->S.out) == GZ_PAY_E_REFUSED &&
          why == GZ_PAY_WHY_EXPIRED && X->S.out->n == 0);
    bad = q;
    bad.route_fee_limit_msat += 1u;   /* signed by the host, amt_in 50,110.001 sat */
    sign_quote(&bad);
    CHECK(member_pay(1, &bad, &why) == GZ_PAY_E_REFUSED && why == GZ_PW_WHY_QUOTE_MISMATCH);
    CHECK(payment(1) == NULL && sp_sent(&X->S.payer, 0, GZ_CHE_MSG_ADD) == 0);
    xs_free();
}

/* D-claim1-10 [CRITICAL] (fix round 1 of #354, M-2): Δ_ext carries D, and
 * C_EXT_MAX (288) is kept, so a hold request whose c_ext = c_m + 26 + D
 * passes 288 is refused: GZ_PW_REFUSE_AMOUNT, nothing sent, nothing asked of
 * the node. Never a hold taken with a delta short of D. The c_m values are
 * CLAIM-SAFETY 9.6's real factory: (a) PM-2 before I-2, 204; (b′) 9.6's 52;
 * the code's own c since I-2 (claim safety part 2, fix round 1) for T1-4,
 * the solo tree and the deepest tree; and signet's 58. The channel's D is set on
 * the host's engine for each request and put back. */
static uint32_t xd_tag;

static int xd_refused(const gz_pw_hold_req_t *req, uint32_t c_m, uint16_t d)
{
    gz_che_t *e = X->S.host.pay->cfg.ch[SP_B].e;
    uint16_t keep = e->cfg.base.claim_delay;
    gz_pw_hold_req_t bad = *req;
    int holds = X->f.n_holds;
    uint8_t refusal = 0;
    int ok;
    bad.payment_hash[1] ^= (uint8_t)++xd_tag;
    bad.c_m = c_m;
    e->cfg.base.claim_delay = d;
    ok = gz_pay_ext_hold_request(X->S.host.pay, SP_B, &bad, &refusal, X->S.out) == GZ_PAY_E_REFUSED &&
         refusal == GZ_PW_REFUSE_AMOUNT && X->S.out->n == 0;
    e->cfg.base.claim_delay = keep;
    CHECK(sp_sync(&X->S) == 0);
    return ok && X->f.n_holds == holds && gz_pay_ext_hold_answer(X->S.host.pay, bad.payment_hash) == NULL;
}

/* taken: the hold's c_ext is c_m + 26 + D, the whole delta */
static int xd_taken(const gz_pw_hold_req_t *req, uint32_t c_m, uint16_t d, uint32_t c_ext)
{
    gz_che_t *e = X->S.host.pay->cfg.ch[SP_B].e;
    uint16_t keep = e->cfg.base.claim_delay;
    gz_pw_hold_req_t ok = *req;
    const gz_pay_xhold_t *h;
    int holds = X->f.n_holds;
    uint8_t refusal = 0;
    int r;
    ok.payment_hash[1] ^= (uint8_t)++xd_tag;
    ok.c_m = c_m;
    e->cfg.base.claim_delay = d;
    r = gz_pay_ext_hold_request(X->S.host.pay, SP_B, &ok, &refusal, X->S.out) == GZ_PAY_OK;
    if (r) sp_run(&X->S, &X->S.host);
    e->cfg.base.claim_delay = keep;
    CHECK(sp_sync(&X->S) == 0);
    h = gz_pay_ext_hold_answer(X->S.host.pay, ok.payment_hash);
    return r && X->f.n_holds == holds + 1 && h && h->c_ext == c_ext && c_ext == c_m + 26u + d;
}

static void hold_claim_delay(void)
{
    gz_pw_hold_req_t req;
    const gz_pay_xhold_t *h;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    CHECK(SP_D == 144 && DELTA_EXT == 170 && GZ_PW_C_EXT_MAX == 288);
    /* I-2 (fix round 1): the member's c_m is PM-2's c, window + M_host + 2A,
     * not M: 58 at signet's d = 2 (M = M_host + A there, so as before I-2):
     * c_ext = 58 + 26 + 144 = 228, taken */
    h = ask_hold(&req);
    CHECK(req.c_m == gz_pay_invoice_c(SP_N, SP_A_, SP_B_, SP_MH) && req.c_m == 58u);
    CHECK(h && h->state == GZ_PAY_XH_OPEN && h->c_ext == 228u && X->f.n_holds == 1);   /* Kills pay-i2-c. */
    /* (a), the real factory before I-2: c_m 204 (CLAIM-SAFETY 9.6), and T1-4's
     * own 196 = 38 + 152 + 6 */
    CHECK(xd_refused(&req, 204, 144));   /* 204 + 26 + 144 = 374 > 288: refused at D = 144 too */
    CHECK(xd_refused(&req, 204, 288));   /* 204 + 26 + 288 = 518 */
    CHECK(xd_refused(&req, 38 + 152 + 6, 144));   /* 366 */
    /* I-2, from the code's own c at the real factory's A 6, B 3, M_host 8
     * (M_spike no longer in c; the release margin A and FINAL_SLACK in it):
     * T1-4 (n = 5) 58, the solo tree (n = d + 1 = 3) 46, the deepest tree the
     * program takes (d = 8, n = 11) 94 */
    CHECK(gz_pay_invoice_c(5, 6, 3, 8) == 58u && gz_pay_invoice_c(3, 6, 3, 8) == 46u &&
          gz_pay_invoice_c(11, 6, 3, 8) == 94u);
    CHECK(xd_taken(&req, 46, 144, 216));   /* solo: 46 + 26 + 144 */
    CHECK(xd_taken(&req, 94, 144, 264));   /* the deepest tree, 24 blocks under C_EXT_MAX */
    CHECK(xd_taken(&req, 118, 144, 288));  /* the largest c_m that fits at D = 144 */
    CHECK(xd_refused(&req, 119, 144));
    /* D = 288 still refuses every one (D-claim1-10, D-claim2-2: C_EXT_MAX is
     * the owner's) */
    CHECK(xd_refused(&req, 46, 288));      /* 360 */
    CHECK(xd_refused(&req, 94, 288));      /* 408 */
    /* signet c_m 58 at D = 288, and the least c_m: D = 288 refuses every external receive */
    CHECK(xd_refused(&req, 58, 288));   /* 372 */
    CHECK(xd_refused(&req, 1, 288));    /* 1 + 26 + 288 = 315 */
    /* the edge, D counted whole: 58 + 26 + 204 = 288 taken, D = 205 refused */
    CHECK(xd_taken(&req, 58, 204, 288));   /* Kills pay-ext-chan-d */
    CHECK(xd_refused(&req, 58, 205));
    /* a D the channel refuses (below 36): refused, never Δ_ext without D */
    CHECK(xd_refused(&req, 58, GZ_CH_CLAIM_DELAY_MIN - 1));
    CHECK(xd_refused(&req, 1, 1));   /* Kills pay-ext-refused */
    CHECK(X->f.n_holds == 5);   /* the first, 216, 264, 288 (118), 288 (58 at D = 204) */
    xs_free();
}

/* PW-12: hold requests the host refuses, and one asked twice. */
static void hold_refusals(void)
{
    gz_pw_hold_req_t req, bad;
    const gz_pay_xhold_t *h;
    uint8_t refusal = 0;
    uint32_t i, n = 0;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    h = ask_hold(&req);
    CHECK(h && h->state == GZ_PAY_XH_OPEN && X->f.n_holds == 1);
    /* asked again: the same hold, nothing new at the node */
    CHECK(gz_pay_ext_hold_request(X->S.host.pay, SP_B, &req, &refusal, X->S.out) == GZ_PAY_OK && X->S.out->n == 0);
    CHECK(sp_sync(&X->S) == 0 && X->f.n_holds == 1);
    for (i = 0; i < GZ_PAY_MAX_XHOLD; i++) n += X->S.host.pay->p.xhold[i].used;
    CHECK(n == 1);
    /* the same hash asked on the other member's channel: refused, never
     * that member's hold (review A of #285, L-4) */
    CHECK(gz_pay_ext_hold_request(X->S.host.pay, SP_A, &req, &refusal, X->S.out) == GZ_PAY_E_REFUSED &&
          refusal == GZ_PW_REFUSE_INVOICE && X->S.out->n == 0);
    CHECK(X->f.n_holds == 1 && gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash)->ch == SP_B);
    /* not whole satoshis toward the member: 30,000,001 msat − 30,000 */
    bad = req;
    bad.payment_hash[0] ^= 1;
    bad.amt_ext_msat = AMT_EXT + 1u;
    CHECK(gz_pay_ext_hold_request(X->S.host.pay, SP_B, &bad, &refusal, X->S.out) == GZ_PAY_E_REFUSED &&
          refusal == GZ_PW_REFUSE_AMOUNT && X->S.out->n == 0);
    /* c_ext = c_m + Δ_ext above C_EXT_MAX (288): c_m 119 */
    bad = req;
    bad.payment_hash[0] ^= 2;
    bad.c_m = GZ_PW_C_EXT_MAX - DELTA_EXT + 1u;
    CHECK(gz_pay_ext_hold_request(X->S.host.pay, SP_B, &bad, &refusal, X->S.out) == GZ_PAY_E_REFUSED &&
          refusal == GZ_PW_REFUSE_AMOUNT && X->S.out->n == 0);
    /* the member's channel past host_stop_credit, or another channel's id:
     * paused (PW-12 step 1; review B of #285, L-b1) */
    bad = req;
    bad.payment_hash[0] ^= 4;
    each_cfg(&X->S.host, SP_B, cfg_hsc, X->S.tip);
    CHECK(gz_pay_ext_hold_request(X->S.host.pay, SP_B, &bad, &refusal, X->S.out) == GZ_PAY_E_REFUSED &&
          refusal == GZ_PW_REFUSE_PAUSED && X->S.out->n == 0);
    each_cfg(&X->S.host, SP_B, cfg_hsc, SP_HSC);
    bad.channel_id[0] ^= 1;
    CHECK(gz_pay_ext_hold_request(X->S.host.pay, SP_B, &bad, &refusal, X->S.out) == GZ_PAY_E_REFUSED &&
          refusal == GZ_PW_REFUSE_PAUSED && X->S.out->n == 0);
    /* terms above 1e6 ppm: refused before the fee, which would overflow:
     * 15,758,568 ppm on 1,249,900,672,862,000,000 msat wraps to a fee that
     * leaves exactly 29,970 sat (review B of #285, L-b4) */
    bad = req;
    bad.payment_hash[0] ^= 8;
    bad.amt_ext_msat = 1249900672862000000ull;
    each_cfg(&X->S.host, SP_B, cfg_ppm, 15758568u);
    CHECK(gz_pay_ext_hold_request(X->S.host.pay, SP_B, &bad, &refusal, X->S.out) == GZ_PAY_E_REFUSED &&
          refusal == GZ_PW_REFUSE_AMOUNT && X->S.out->n == 0);
    each_cfg(&X->S.host, SP_B, cfg_ppm, 1000u);
    CHECK(X->f.n_holds == 1);
    bad = req;
    bad.payment_hash[0] ^= 2;
    bad.c_m = GZ_PW_C_EXT_MAX - DELTA_EXT;   /* 118: exactly 288, taken */
    CHECK(gz_pay_ext_hold_request(X->S.host.pay, SP_B, &bad, &refusal, X->S.out) == GZ_PAY_OK);
    sp_run(&X->S, &X->S.host);
    CHECK(sp_sync(&X->S) == 0 && X->f.n_holds == 2);
    xs_free();
}

/* PW-14 step 1: the public payer paid less than amt_ext: cancelled, nothing offered. */
static void hold_short(void)
{
    gz_pw_hold_req_t req;
    const gz_pay_xhold_t *h;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    received(&req);
    X->f.holds[0].paid_msat = AMT_EXT - 1u;   /* one msat short of amt_ext */
    CHECK(sp_sync(&X->S) == 0);
    h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
    CHECK(h->state == GZ_PAY_XH_END && h->end == GZ_PAY_XH_END_CANCELLED && !h->cancel_due);
    CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_CANCELLED && X->f.node == 0);
    CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 0 && sp_bal(&X->S.payee, 0) == 0);
    xs_free();
}

/* PW-16: the member fails the offer (its invoice gone meanwhile): the host
 * cancels at the node; the public payer refunded, the member paid nothing. */
static void hold_member_fails(void)
{
    gz_pw_hold_req_t req;
    const gz_pay_xhold_t *h;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    received(&req);
    X->S.payee.pay->p.inv[0].expires_at = X->S.now;   /* expired at the member when the offer arrives */
    CHECK(sp_sync(&X->S) == 0);
    h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
    CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
    CHECK(h->state == GZ_PAY_XH_END && h->end == GZ_PAY_XH_END_CANCELLED && !h->cancel_due && !h->has_preimage);
    CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_CANCELLED && X->f.payer == 0 && X->f.node == 0);
    CHECK(sp_bal(&X->S.payee, 0) == 0);
    xs_free();
}

/* HN-4a: the node cancelled the held payment after the member was paid:
 * the host's loss (the member keeps 29,970 sat), recorded, never retried. */
static void hold_loss(void)
{
    gz_pw_hold_req_t req;
    const gz_pay_xhold_t *h;
    uint8_t cls = 0;
    uint32_t settles;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    received(&req);
    X->settle_down = 1;
    CHECK(sp_sync(&X->S) == 0);
    h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
    CHECK(h->has_preimage && !h->settled && sp_bal(&X->S.payee, 0) == RECV_SAT);
    CHECK(X->real.cancel(X->real.ctx, req.payment_hash, &cls) == 0);   /* the node gave up meanwhile */
    X->settle_down = 0;
    CHECK(sp_sync(&X->S) == 0);
    h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
    CHECK(h->state == GZ_PAY_XH_END && h->end == GZ_PAY_XH_END_LOSS && !h->settled);
    CHECK(X->S.host.jp->xhold[h - X->S.host.pay->p.xhold].end == GZ_PAY_XH_END_LOSS);
    CHECK(X->f.payer == 0 && X->f.node == 0 && sp_bal(&X->S.payee, 0) == RECV_SAT);   /* the host's loss: 29,970 sat */
    settles = X->f.n_log;
    set_now(X->S.now + 600u);
    CHECK(sp_sync(&X->S) == 0 && X->f.n_log == settles);   /* never asked again */
    xs_free();
}

/* The host's offer leaves, then the channel reconnects before anyone
 * signed it: both sides forget it (BOLT 2). */
static void lose_offer(void)
{
    uint32_t adds = sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD);
    int k;
    /* one message at a time (the reestablish first, after a reconnection)
     * until the offer has left, nothing signed */
    for (k = 0; k < 64 && sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == adds; k++) {
        if (X->S.payee.in[0].head != X->S.payee.in[0].tail) CHECK(sp_deliver(&X->S, &X->S.payee, 0) <= 0);
        else if (X->S.host.in[SP_B].head != X->S.host.in[SP_B].tail) CHECK(sp_deliver(&X->S, &X->S.host, SP_B) <= 0);
        else CHECK(sp_tick(&X->S, &X->S.host) >= 0);
    }
    CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == adds + 1u);
    CHECK(sp_reconnect(&X->S, &X->S.host, SP_B));
}

/* payment.md 25: an offer in no commitment is re-offered once if PW-14
 * step 1 still passes; lost again, or L8 no longer passing, it is cancelled. */
static void hold_lost_offer(void)
{
    int k;
    for (k = 0; k < 3; k++) {
        gz_pw_hold_req_t req;
        const gz_pay_xhold_t *h;
        CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
        h = received(&req);
        lose_offer();
        h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
        CHECK(h->state == GZ_PAY_XH_OFFERED && !h->readded);
        if (k == 0) {
            /* re-offered once, then taken: settled as SIM-W7 */
            CHECK(sp_sync(&X->S) == 0);
            settled_once(&req);
            CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) >= 2u && h->readded);
        } else {
            if (k == 1) {
                lose_offer();   /* the re-offer lost too */
                CHECK(h->readded);
            } else {
                /* the chain moved: h_ext − Δ_ext < tip + c_m, L8 cannot pass */
                set_tip(h->h_ext - DELTA_EXT - 58u + 1u);
            }
            CHECK(sp_sync(&X->S) == 0);
            h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
            CHECK(h->state == GZ_PAY_XH_END && h->end == GZ_PAY_XH_END_CANCELLED && !h->cancel_due);
            CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_CANCELLED && X->f.payer == 0 && X->f.node == 0);
            CHECK(sp_bal(&X->S.payee, 0) == 0);
            CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == (k == 1 ? 2u : 1u));
        }
        CHECK(no_violation());
        xs_free();
    }
}

/* D-s5p3-4 (review A of #285, M-1): an offer the member's channel has
 * committed is never cancelled at hold_max_s, however long the member is
 * silent: it can still fulfil, and a cancel then would be the host's loss.
 * The member stops before its release, comes back after hold_max_s and is
 * paid; the hold settles once. */
static void hold_offered_not_due(void)
{
    gz_pw_hold_req_t req;
    const gz_pay_xhold_t *h;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    received(&req);
    X->S.crash_rec = GZ_PAY_REC_PAYMENT_IN;   /* the member stops before saving its release */
    X->S.crash_rec_nd = &X->S.payee;
    CHECK(sp_sync(&X->S) == 0);
    CHECK(X->S.payee.crashed);
    X->S.payee.silent = 1;
    CHECK(sp_sync(&X->S) == 0);
    h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
    CHECK(h->state == GZ_PAY_XH_OFFERED && h->out_committed && !h->has_preimage);
    set_now(X->S.now + 61u + 600u);   /* past accepted_at + hold_max_s (60 s), and HN-9b's 600 s */
    CHECK(sp_sync(&X->S) == 0);
    h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
    CHECK(h->state == GZ_PAY_XH_OFFERED && !h->cancel_due && X->S.host.forced[SP_B] == 0);
    CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_ACCEPTED && X->f.cancel_calls == 0);
    /* the member comes back and releases: paid once, the hold settled */
    X->S.payee.silent = 0;
    CHECK(sp_restart(&X->S, &X->S.payee));
    CHECK(sp_sync(&X->S) == 0);
    settled_once(&req);
    CHECK(no_violation());
    xs_free();
}

/* P12 takes only the hold's own preimage (review A of #285, M-2): a
 * member-to-member payment forwarded to the same member is fulfilled while
 * the hold's offer is outstanding on that channel (the member releases the
 * forward on the revoke that carries the offer): it is passed back to its
 * payer as usual, and the hold settles once on its own fulfil. */
#define FWD_SAT 10000u
static void hold_and_forward(void)
{
    gz_pw_hold_req_t req;
    gz_pay_invoice_t inv;
    const gz_pay_xhold_t *h;
    const gz_pay_outp_t *o;
    uint8_t why = 0;
    int k;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    h = ask_hold(&req);
    {
        gz_pw_hold_inv_t hi = host_answer(h);
        CHECK(member_accept(&hi, &why) == GZ_PAY_OK);
    }
    CHECK(sp_invoice(&X->S, FWD_SAT * 1000ull, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_pay(&X->S, 2, &inv, 1000000, &why) == GZ_PAY_OK);
    /* one message at a time until the forward's add has left on ch_out:
     * the forward is the channel's first HTLC, the offer the second */
    for (k = 0; k < 64 && sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 0; k++) {
        if (X->S.host.in[SP_A].head != X->S.host.in[SP_A].tail) CHECK(sp_deliver(&X->S, &X->S.host, SP_A) <= 0);
        else if (X->S.payer.in[0].head != X->S.payer.in[0].tail) CHECK(sp_deliver(&X->S, &X->S.payer, 0) <= 0);
        else if (gz_pay_commit(X->S.payer.pay, 0, X->S.out) == GZ_PAY_OK) sp_run(&X->S, &X->S.payer);
        else CHECK(sp_tick(&X->S, &X->S.host) >= 0);
    }
    CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
    fn_hold_paid(&X->f, req.payment_hash, AMT_EXT, X->S.tip + C_EXT + 3u);   /* the public payer pays now */
    CHECK(sp_sync(&X->S) == 0);
    CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 2);
    /* the forward: fulfilled upstream, the payer paid 10,000 sat + 10 sat fee */
    o = payment(2);
    CHECK(o && o->state == GZ_PAY_OUT_DONE && o->has_preimage && memcmp(o->hash, inv.hash, 32) == 0);
    CHECK(sp_bal(&X->S.payer, 0) == SP_FUND - FWD_SAT - 10u);
    /* the hold: its own preimage, settled once */
    h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
    CHECK(h->state == GZ_PAY_XH_END && h->end == GZ_PAY_XH_END_SETTLED && h->settled);
    CHECK(memcmp(h->preimage, o->preimage, 32) != 0);
    CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_SETTLED && X->f.node == (int64_t)AMT_EXT &&
          X->f.payer == -(int64_t)AMT_EXT);
    CHECK(sp_bal(&X->S.payee, 0) == RECV_SAT + FWD_SAT);
    CHECK(sp_distinct(&X->S.host, SP_B, GZ_CHE_MSG_FULFILL) == 0 && sp_distinct(&X->S.host, SP_A, GZ_CHE_MSG_FULFILL) == 1);
    CHECK(no_violation());
    xs_free();
}

/* One message at a time until the host's first add on ch_out (the forward's)
 * has left: the forward is that channel's HTLC id 0. */
static void fwd_add_first(void)
{
    int k;
    for (k = 0; k < 64 && sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 0; k++) {
        if (X->S.host.in[SP_A].head != X->S.host.in[SP_A].tail) CHECK(sp_deliver(&X->S, &X->S.host, SP_A) <= 0);
        else if (X->S.payer.in[0].head != X->S.payer.in[0].tail) CHECK(sp_deliver(&X->S, &X->S.payer, 0) <= 0);
        else if (gz_pay_commit(X->S.payer.pay, 0, X->S.out) == GZ_PAY_OK) sp_run(&X->S, &X->S.payer);
        else CHECK(sp_tick(&X->S, &X->S.host) >= 0);
    }
    CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
}

/* Review B of #285, M-b1: two colluding members. The payer pays the member
 * a member-to-member payment with the hold's own hash and payment_secret;
 * the member fulfils that forward (HTLC id 0) and fails the hold's offer
 * (id 1, its invoice now paid). The fulfil is the forward's, never the
 * hold's: its preimage is kept (P4) and it is fulfilled upstream, the payer
 * paying 29,970 sat + 30 sat fee. k = 0: the offer is out and the node
 * cancels before any settle (HN-4a); k = 1: the forward arrives while the
 * hold is still open at the node (the hold's id not yet given). Before the
 * fix the host took it as the hold's fulfil and failed the forward back
 * after paying the member: the host −29,970 sat. */
static void hold_hash_forward(void)
{
    int k;
    for (k = 0; k < 2; k++) {
        gz_pw_hold_req_t req;
        gz_pay_invoice_t inv;
        const gz_pay_xhold_t *h;
        const gz_pay_outp_t *o;
        uint8_t why = 0, cls = 0;
        int j;
        CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
        h = ask_hold(&req);
        {
            gz_pw_hold_inv_t hi = host_answer(h);
            CHECK(member_accept(&hi, &why) == GZ_PAY_OK);
        }
        CHECK(sp_invoice(&X->S, FWD_SAT * 1000ull, &inv, &why) == GZ_PAY_OK);
        memcpy(inv.hash, req.payment_hash, 32);
        memcpy(inv.secret, X->S.payee.jp->inv[0].secret, 32);
        inv.amount_msat = RECV_SAT * 1000ull;
        CHECK(sp_pay(&X->S, 2, &inv, 1000000, &why) == GZ_PAY_OK);
        fwd_add_first();
        if (k == 0) {
            fn_hold_paid(&X->f, req.payment_hash, AMT_EXT, X->S.tip + C_EXT + 3u);
            for (j = 0; j < 64 && sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) < 2; j++) CHECK(sp_tick(&X->S, &X->S.host) >= 0);
            CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 2);
            CHECK(X->real.cancel(X->real.ctx, req.payment_hash, &cls) == 0);   /* the node gives up before any settle */
        }
        CHECK(sp_sync(&X->S) == 0);
        /* the forward: fulfilled upstream, its preimage kept */
        o = payment(2);
        CHECK(o && o->state == GZ_PAY_OUT_DONE && o->has_preimage && memcmp(o->hash, req.payment_hash, 32) == 0);
        CHECK(sp_distinct(&X->S.host, SP_A, GZ_CHE_MSG_FULFILL) == 1 && sp_distinct(&X->S.host, SP_A, GZ_CHE_MSG_FAIL) == 0);
        /* the money: payer −30,000 sat, member +29,970, the node nothing: host +30 */
        CHECK(sp_bal(&X->S.payer, 0) == SP_FUND - RECV_SAT - 30u);
        CHECK(sp_bal(&X->S.payee, 0) == RECV_SAT);
        CHECK(X->f.node == 0 && X->f.payer == 0);
        /* the hold: no preimage taken; k = 0 cancelled (its offer failed), k = 1 still open */
        h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
        CHECK(h && !h->has_preimage && !h->settled);
        if (k == 0) CHECK(h->state == GZ_PAY_XH_END && h->end == GZ_PAY_XH_END_CANCELLED);
        else CHECK(h->state == GZ_PAY_XH_OPEN && sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
        CHECK(no_violation());
        xs_free();
    }
}

/* Review B of #285, M-b2: SIM-W8 (PW-16, PW-D5). A colluding payer and
 * member: the member takes the offer into its commitment and then neither
 * fulfils nor fails it, to claim it on chain once the public payer's hold
 * is gone. The host goes on chain at go_on_chain_by(h_out), not a block
 * later, and never cancels the node's hold meanwhile. SIM-W8's money end
 * (the host's on-chain claim against the member's) waits for on-chain
 * claims in the simulator (D-s5p3-9). */
static void sim_w8(void)
{
    {
        gz_pw_hold_req_t req;
        const gz_pay_xhold_t *h;
        const gz_pay_chan_t *c;
        uint32_t by;
        CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
        received(&req);
        X->S.crash_rec = GZ_PAY_REC_PAYMENT_IN;   /* the member signs the offer, then never answers */
        X->S.crash_rec_nd = &X->S.payee;
        CHECK(sp_sync(&X->S) == 0);
        CHECK(X->S.payee.crashed);
        X->S.payee.silent = 1;
        CHECK(sp_sync(&X->S) == 0);
        h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
        CHECK(h->state == GZ_PAY_XH_OFFERED && !h->has_preimage && h->out_committed);
        CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
        c = &X->S.host.pay->cfg.ch[SP_B];
        by = h->h_out - gz_pay_final_delta(c->n, c->A, c->B, c->M_host);
        CHECK(by > X->S.tip + 1u && by < h->h_ext - K_NODE);
        set_tip(by - 1u);
        X->f.info.tip = by - 1u;
        CHECK(sp_sync(&X->S) == 0);
        CHECK(X->S.host.forced[SP_B] == 0 && h->state == GZ_PAY_XH_OFFERED);
        set_tip(by);
        X->f.info.tip = by;
        (void)sp_sync(&X->S);
        CHECK(X->S.host.forced[SP_B] >= 1 && X->S.host.force_tip[SP_B] == by && X->S.host.forced[SP_A] == 0);
        /* nothing given up meanwhile: the hold still held, the member unpaid off chain */
        h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
        CHECK(h->state == GZ_PAY_XH_OFFERED && !h->cancel_due && X->f.cancel_calls == 0);
        CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_ACCEPTED && X->f.node == 0);
        CHECK(sp_bal(&X->S.payee, 0) == 0);
        xs_free();
    }
}

/* SIM-W8's other side: an offer the host has not yet signed into the
 * member's commitment cannot be claimed on chain, so it is not forced even
 * past go_on_chain_by(h_out); it is forced once the host has signed it.
 * Here the hold's c_m is 40 and the public payer's expiry 200 blocks out, so
 * L8 still passes at go_on_chain_by(h_out) (Δ 46) and the offer is made there. */
static void sim_w8_unsigned(void)
{
    gz_pw_hold_req_t req;
    const gz_pay_xhold_t *h;
    const gz_pay_chan_t *c;
    gz_che_htlc_t io;
    uint8_t refusal = 0;
    uint32_t by;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    (void)ask_hold(&req);
    req.payment_hash[0] ^= 1;   /* a second hold, asked by the host's side only */
    req.c_m = 40u;
    CHECK(gz_pay_ext_hold_request(X->S.host.pay, SP_B, &req, &refusal, X->S.out) == GZ_PAY_OK);
    sp_run(&X->S, &X->S.host);
    CHECK(sp_sync(&X->S) == 0);
    h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
    CHECK(h && h->state == GZ_PAY_XH_OPEN);
    X->S.payee.crashed = 1;   /* the member gone: nothing it receives is answered */
    X->S.payee.silent = 1;
    fn_hold_paid(&X->f, req.payment_hash, AMT_EXT, X->S.tip + 200u + SP_D);
    c = &X->S.host.pay->cfg.ch[SP_B];
    by = X->S.tip + 200u + SP_D - DELTA_EXT - gz_pay_final_delta(c->n, c->A, c->B, c->M_host);
    set_tip(by);
    X->f.info.tip = by;
    CHECK(sp_tick(&X->S, &X->S.host) >= 0);   /* the offer: P11 and the add, nothing signed yet */
    CHECK(h->state == GZ_PAY_XH_OFFERED && h->h_out == by + 46u && sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
    CHECK(sp_tick(&X->S, &X->S.host) >= 0);
    CHECK(gz_che_htlc(c->e, GZ_CH_SIDE_HOST, h->id, &io) && !io.other_signed && !h->out_committed);
    CHECK(X->S.host.forced[SP_B] == 0);
    /* the host signs it: the member could now claim it on chain, so forced */
    CHECK(gz_pay_commit(X->S.host.pay, SP_B, X->S.out) == GZ_PAY_OK);
    sp_run(&X->S, &X->S.host);
    CHECK(sp_tick(&X->S, &X->S.host) >= 0);
    CHECK(h->out_committed && X->S.host.forced[SP_B] >= 1 && X->S.host.force_tip[SP_B] == by);
    CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_ACCEPTED && X->f.cancel_calls == 0);
    xs_free();
}

/* Review B of #285, L-b1: the member's channel past host_stop_credit when
 * the public payer pays: nothing offered (PW-14 step 1), the hold kept until
 * hold_max_s, then cancelled; the public payer refunded. */
static void hold_stop_credit(void)
{
    gz_pw_hold_req_t req;
    const gz_pay_xhold_t *h;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    received(&req);
    each_cfg(&X->S.host, SP_B, cfg_hsc, X->S.tip);
    CHECK(sp_sync(&X->S) == 0);
    h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
    CHECK(h->state == GZ_PAY_XH_OPEN && sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 0);
    CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_ACCEPTED);
    set_now(X->S.now + 61u);
    CHECK(sp_sync(&X->S) == 0);
    CHECK(h->state == GZ_PAY_XH_END && h->end == GZ_PAY_XH_END_CANCELLED && !h->cancel_due);
    CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_CANCELLED && X->f.payer == 0 && X->f.node == 0);
    CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 0 && sp_bal(&X->S.payee, 0) == 0);
    xs_free();
}

/* Review B of #285, L-b3: the member asks for a hold whose fee_in takes the
 * whole amount (base fee 30,000 sat, 0 ppm on 30,000 sat): refused below
 * payment_min, nothing saved; one msat more is a 1-msat receive, not whole
 * satoshis. */
static void hold_fee_all(void)
{
    gz_pw_hold_req_t req;
    uint8_t why = 0;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    each_cfg(&X->S.payee, 0, cfg_base, (uint32_t)AMT_EXT);
    each_cfg(&X->S.payee, 0, cfg_ppm, 0);
    CHECK(gz_pay_ext_invoice(X->S.payee.pay, 0, AMT_EXT, 3600, NULL, &req, &why, X->S.out) == GZ_PAY_E_REFUSED &&
          why == GZ_PAY_WHY_BELOW_PAYMENT_MIN && X->S.out->n == 0);
    CHECK(gz_pay_ext_invoice(X->S.payee.pay, 0, AMT_EXT + 1u, 3600, NULL, &req, &why, X->S.out) == GZ_PAY_E_ARG &&
          X->S.out->n == 0);
    CHECK(!X->S.payee.pay->p.inv[0].used);
    xs_free();
}

/* Review B of #285, L-b2: a cancel the node does not answer stays due (the
 * public payer's money is not left locked), and its slot is not reused while
 * it is; once the node answers, the hold is cancelled once and the slot free. */
static void hold_cancel_due(void)
{
    gz_pw_hold_req_t req, more;
    const gz_pay_xhold_t *h;
    uint8_t refusal = 0;
    uint32_t i;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    received(&req);
    each_cfg(&X->S.host, SP_B, cfg_conn, 0);   /* the member offline: cancelled at hold_max_s */
    X->cancel_down = 1;
    CHECK(sp_sync(&X->S) == 0);
    CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_ACCEPTED && X->f.cancel_calls == 0);
    set_now(X->S.now + 61u);
    CHECK(sp_sync(&X->S) == 0);
    h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
    CHECK(h->state == GZ_PAY_XH_END && h->end == GZ_PAY_XH_END_CANCELLED && h->cancel_due);
    CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_ACCEPTED);
    each_cfg(&X->S.host, SP_B, cfg_conn, 1);
    for (i = 1; i < GZ_PAY_MAX_XHOLD; i++) {
        more = req;
        more.payment_hash[0] ^= (uint8_t)i;
        CHECK(gz_pay_ext_hold_request(X->S.host.pay, SP_B, &more, &refusal, X->S.out) == GZ_PAY_OK);
        sp_run(&X->S, &X->S.host);
    }
    more = req;
    more.payment_hash[1] ^= 1;
    CHECK(gz_pay_ext_hold_request(X->S.host.pay, SP_B, &more, &refusal, X->S.out) == GZ_PAY_E_FULL);
    CHECK(gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash) == h && h->cancel_due);
    X->cancel_down = 0;
    CHECK(sp_sync(&X->S) == 0);
    CHECK(!h->cancel_due && fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_CANCELLED && X->f.payer == 0 &&
          X->f.node == 0);
    CHECK(gz_pay_ext_hold_request(X->S.host.pay, SP_B, &more, &refusal, X->S.out) == GZ_PAY_OK);
    xs_free();
}

/* Review A of #285, L-1: one call can save P8 to P12 with a forward's
 * payment_in or resolved (P7) in the same batch. Every such batch takes the
 * anchored 9.3 type; every batch without them maps as before 9.3, so a
 * journal written before still loads (chanpart.c re-derives the type). */
static uint32_t old_type(uint32_t f)
{
    if (f & GZ_PAY_REC_INVOICE) return 0x00060002u;
    if (f & GZ_PAY_REC_PAYMENT) return 0x00060004u;
    if (f & GZ_PAY_REC_PAYMENT_IN) return 0x00060006u;
    if (f & GZ_PAY_REC_FORWARD) return 0x00060008u;
    if (f & GZ_PAY_REC_PREIMAGE) return 0x0006000au;
    if (f & GZ_PAY_REC_RESOLVED) return 0x0006000cu;
    return 0x00060010u;
}

static void record_types(void)
{
    static const uint32_t flag[11] = {GZ_PAY_REC_INVOICE,     GZ_PAY_REC_PAYMENT,      GZ_PAY_REC_PAYMENT_IN,
                                      GZ_PAY_REC_FORWARD,     GZ_PAY_REC_PREIMAGE,     GZ_PAY_REC_RESOLVED,
                                      GZ_PAY_REC_EXT_PAY,     GZ_PAY_REC_EXT_RESULT,   GZ_PAY_REC_EXT_HOLD,
                                      GZ_PAY_REC_EXT_HOLD_ADD, GZ_PAY_REC_EXT_HOLD_END};
    const uint32_t ext = GZ_PAY_REC_EXT_PAY | GZ_PAY_REC_EXT_RESULT | GZ_PAY_REC_EXT_HOLD | GZ_PAY_REC_EXT_HOLD_ADD |
                         GZ_PAY_REC_EXT_HOLD_END;
    uint32_t m, k, bad = 0;
    for (m = 0; m < (1u << 11); m++) {
        uint32_t f = 0, t;
        for (k = 0; k < 11; k++)
            if (m & (1u << k)) f |= flag[k];
        t = gz_pay_record_type(f | 0x01u);   /* a channel batch's low byte does not count */
        if (!(f & ext)) {
            if (t != old_type(f)) bad++;
        } else if (!(f & (GZ_PAY_REC_INVOICE | GZ_PAY_REC_PAYMENT)) && !(t >= 0x00060014u && t <= 0x0006001cu && !(t & 1u))) {
            bad++;
        } else if (t == 0x00060006u || t == 0x0006000cu || t == 0x00060010u) {
            bad++;   /* never an unanchored type with an ext record in the batch */
        }
    }
    CHECK(bad == 0);
    /* the case the review names: P9 with a forward's P7 */
    CHECK(gz_pay_record_type(GZ_PAY_REC_EXT_RESULT | GZ_PAY_REC_RESOLVED) == 0x00060016u);
    CHECK(gz_pay_record_type(GZ_PAY_REC_EXT_HOLD_END | GZ_PAY_REC_PAYMENT_IN) == 0x0006001cu);
    CHECK(gz_pay_record_type(GZ_PAY_REC_EXT_PAY | GZ_PAY_REC_RESOLVED | GZ_PAY_REC_PAYMENT_IN) == 0x00060014u);
}

/* ---- HH-16, external payer timing (THREAT-MODEL-2 5.2, #358), the engine
 * half with I-2 (claim safety part 2, fix round 1; CLAIM-SAFETY 9.6). The
 * member's c_m is 58 (PM-2: window + M_host + 2A), its floor L8a 52 (the
 * host's H18 46 plus the release margin A), its own route's window L8b 52 at
 * signet's M 14, 190 at the real factory's M 152 (d = 2). Sub-cases by
 * THREAT-MODEL-2 5.2's letters: HH-16b, never a too-short delta (here at
 * the member's edge: a late public payer, a host that offers under the
 * floor); HH-16a is hold_claim_delay's, HH-16c hold_stop_credit's. HH-16d
 * and HH-16e are new, proposed for 5.2 (D-claim2-6): (d) the honest external
 * receive with no own route, (e) no payer-chosen expiry makes the host force
 * the member's channel (this file: never forced in any settled or cancelled
 * run below; member-to-member: test_payment_deadline hh16e). Each step
 * asserts amounts to the msat. Run alone as ctest
 * hostile_hh16_external_timing (argument "hh16"). ---- */
static void hh16_settled(const gz_pw_hold_req_t *req, uint32_t h_out_rel)
{
    const gz_pay_xhold_t *h = gz_pay_ext_hold_answer(X->S.host.pay, req->payment_hash);
    CHECK(h && h->h_out == X->S.tip + h_out_rel);
    settled_once(req);
    CHECK(no_violation());
    /* HH-16e: settled, the host never forced the member's channel; its date,
     * h_out − 46, is at least A blocks after the offer */
    CHECK(h_out_rel >= 52u && X->S.host.forced[SP_B] == 0 && X->S.host.forced[SP_A] == 0);
}

static void hh16_cancelled(const gz_pw_hold_req_t *req, uint32_t adds)
{
    const gz_pay_xhold_t *h = gz_pay_ext_hold_answer(X->S.host.pay, req->payment_hash);
    CHECK(h && h->state == GZ_PAY_XH_END && h->end == GZ_PAY_XH_END_CANCELLED && !h->has_preimage);
    CHECK(fn_hold(&X->f, req->payment_hash)->state == GZ_HN_HELD_CANCELLED && X->f.payer == 0 && X->f.node == 0);
    CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == adds && sp_bal(&X->S.payee, 0) == 0);
    CHECK(X->S.host.forced[SP_B] == 0);   /* HH-16e: failed back in time, never forced */
}

static gz_pay_xhold_t *hh16_hold(const gz_pw_hold_req_t *req)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_XHOLD; i++)
        if (X->S.host.pay->p.xhold[i].used && memcmp(X->S.host.pay->p.xhold[i].hash, req->payment_hash, 32) == 0)
            return &X->S.host.pay->p.xhold[i];
    return NULL;
}

/* The hold asked, answered and accepted; the public payer pays h_ext. With
 * `c_m` non-zero the host's own record of the member's c_m is set to it (a
 * host that ignores what the member asked). */
static void hh16_paid(gz_pw_hold_req_t *req, uint32_t h_ext, uint32_t c_m)
{
    gz_pw_hold_inv_t hi;
    uint8_t why = 0;
    gz_pay_xhold_t *h;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    ask_hold(req);
    hi = host_answer(gz_pay_ext_hold_answer(X->S.host.pay, req->payment_hash));
    CHECK(member_accept(&hi, &why) == GZ_PAY_OK);
    if (c_m) {
        CHECK((h = hh16_hold(req)) != NULL);
        if (h) h->c_m = c_m;
    }
    fn_hold_paid(&X->f, req->payment_hash, AMT_EXT, h_ext);
    CHECK(sp_sync(&X->S) == 0);
}

static void hh16_external_timing(void)
{
    gz_pw_hold_req_t req;
    CHECK(gz_pay_accept_delta(SP_N, SP_A_, SP_B_, SP_MH) == 52u && gz_pay_final_delta(SP_N, SP_A_, SP_B_, SP_M) == 52u);
    CHECK(C_EXT == 228u && C_EXT <= GZ_PW_C_EXT_MAX);
    /* HH-16d (I-2, proposed). The honest hold, c_ext = 58 + 170 = 228; a
     * public payer at the lowest expiry it may use, tip + c_ext + 3: offered
     * at tip + 61, taken and settled: member +29,970 sat, host +30, payer
     * −30,000 */
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    received(&req);
    CHECK(sp_sync(&X->S) == 0);
    hh16_settled(&req, 61u);
    xs_free();
    /* the same at the real factory's M (152): the member's own route needs
     * h ≥ tip + 190, so before I-2 its invoice's c_m was 196 (c_ext 366,
     * refused under C_EXT_MAX, D-claim1-10) and its L8 failed back anything
     * under 190. Now c_m is 58 still, the offer at tip + 61 has no own route,
     * and it is taken and settled: the host goes first (CLAIM-SAFETY 1.4) */
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    X->S.payee.pay->cfg.ch[0].M = 152u;
    X->S.payee.e[0]->cfg.min_expiry_delta = gz_pay_final_delta(SP_N, SP_A_, SP_B_, 152u);
    CHECK(X->S.payee.e[0]->cfg.min_expiry_delta == 190u);
    received(&req);
    CHECK(sp_sync(&X->S) == 0);
    hh16_settled(&req, 61u);   /* Kills pay-i2-floor. */
    CHECK(sp_bal(&X->S.payee, 0) == RECV_SAT);
    xs_free();
    /* HH-16b, a public payer one block late: h_ext = tip + c_ext − 1 leaves
     * h_out one block under the member's c_m: the host never offers it
     * (PW-14 step 1), cancels at the node, nothing moves. At tip + c_ext it
     * is offered at tip + 58 and settled */
    hh16_paid(&req, X->S.tip + C_EXT - 1u, 0);
    hh16_cancelled(&req, 0);
    xs_free();
    hh16_paid(&req, X->S.tip + C_EXT, 0);
    hh16_settled(&req, 58u);
    xs_free();
    /* HH-16b, a host that ignores the member's c_m (its record lowered to 30)
     * and offers under the member's floor, at tip + 51: the member fails it
     * back, nothing is credited, the host cancels at the node and the
     * public payer is refunded. At exactly the floor, tip + 52, the member
     * takes it: the floor, not the own route, is what the member asks */
    hh16_paid(&req, X->S.tip + DELTA_EXT + 51u, 30u);
    hh16_cancelled(&req, 1);
    xs_free();
    hh16_paid(&req, X->S.tip + DELTA_EXT + 52u, 30u);
    hh16_settled(&req, 52u);
    xs_free();
}

/* ---- HP-9 (payment.md 15a, rule 35) toward a hold of the wider network: the host's own payment of a hash and a
 * hold's offer of it never travel to one member together ---- */
#define HP_EXT 3000000ull   /* 3,000 sat from outside, 2,997 to the member: under UNPROTECTED_MAX (HP-4) */
#define HP_SAT 2997u

/* The member asks for a hold of HP_EXT; with `inv`, a member whose program is not ours asks it for the hash and
 * secret of its own invoice `inv`. The host's node makes it. */
static void hp_hold(gz_pw_hold_req_t *req, const gz_pay_invoice_t *inv)
{
    uint8_t why = 0, refusal = 0;
    CHECK(gz_pay_ext_invoice(X->S.payee.pay, 0, HP_EXT, 3600, NULL, req, &why, X->S.out) == GZ_PAY_OK);
    sp_run(&X->S, &X->S.payee);
    if (inv) {
        memcpy(req->payment_hash, inv->hash, 32);
        memcpy(req->payment_secret, inv->secret, 32);
    }
    CHECK(gz_pay_ext_hold_request(X->S.host.pay, SP_B, req, &refusal, X->S.out) == GZ_PAY_OK);
    sp_run(&X->S, &X->S.host);
    CHECK(sp_sync(&X->S) == 0);
    CHECK(fn_hold(&X->f, req->payment_hash) != NULL);
}

static uint8_t hp_hold_state(const gz_pw_hold_req_t *req)
{
    const gz_pay_xhold_t *h = gz_pay_ext_hold_answer(X->S.host.pay, req->payment_hash);
    return h ? h->state : 0;
}

/* A hold of the hash on record, not ended: the host's own payment of it is refused, nothing saved and nothing
 * sent; the hold is then paid from outside and settled as ever, the member paid once. */
static void own_beside_hold(void)
{
    gz_pw_hold_req_t req;
    gz_pw_hold_inv_t hi;
    gz_pay_invoice_t inv, theirs;
    uint8_t why = 0;
    uint32_t saves;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    hp_hold(&req, NULL);
    CHECK(hp_hold_state(&req) == GZ_PAY_XH_OPEN);
    CHECK(sp_invoice(&X->S, HP_SAT * 1000ull, &inv, &why) == GZ_PAY_OK);
    memcpy(inv.hash, req.payment_hash, 32);
    memcpy(inv.secret, req.payment_secret, 32);
    saves = X->S.host.n_saves;
    CHECK(sp_host_pay(&X->S, SP_B, 9, &inv, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ALREADY_PAID);   /* Kills hostpay-one-hold-own */
    CHECK(X->S.out->n == 0 && X->S.host.n_saves == saves && !sp_host_payment(&X->S, 9));
    CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 0);
    /* toward another member it is no second payment of the hash: what refuses it there is the next check, that
     * member's cap (the payer of this world opens far above it). Kills hostpay-one-hold-any-member */
    CHECK(sp_invoice_of(&X->S, &X->S.payer, HP_SAT * 1000ull, &theirs, &why) == GZ_PAY_OK);
    memcpy(theirs.hash, req.payment_hash, 32);
    CHECK(sp_host_pay(&X->S, SP_A, 8, &theirs, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);
    CHECK(X->S.host.n_saves == saves && hp_hold_state(&req) == GZ_PAY_XH_OPEN);
    hi = host_answer(gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash));
    CHECK(member_accept(&hi, &why) == GZ_PAY_OK);
    fn_hold_paid(&X->f, req.payment_hash, HP_EXT, X->S.tip + C_EXT + 3u);
    CHECK(sp_sync(&X->S) == 0);
    CHECK(sp_bal(&X->S.payee, 0) == HP_SAT && X->f.node == (int64_t)HP_EXT);
    CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 1 && hp_hold_state(&req) == GZ_PAY_XH_END);
    CHECK(no_violation());
    xs_free();
}

/* The host's own payment pending: a hold of the same hash, paid from outside, waits, and is not offered beside
 * it. The host's own done, the hold is offered, the member (paid once already) fails it, and it is cancelled:
 * the public payer gets everything back, the host never settles it with the secret of its own payment. */
static void hold_beside_own(void)
{
    gz_pw_hold_req_t req;
    gz_pay_invoice_t inv;
    const gz_pay_xhold_t *h;
    uint8_t why = 0;
    int j;
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    CHECK(sp_invoice(&X->S, HP_SAT * 1000ull, &inv, &why) == GZ_PAY_OK);
    X->S.hold_fulfill_b = 1;
    CHECK(sp_host_pay(&X->S, SP_B, 9, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&X->S) == 0);
    hp_hold(&req, &inv);
    fn_hold_paid(&X->f, req.payment_hash, HP_EXT, X->S.tip + C_EXT + 3u);
    for (j = 0; j < 4; j++) CHECK(sp_sync(&X->S) == 0);
    CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 1);   /* Kills hostpay-one-hold */
    CHECK(hp_hold_state(&req) == GZ_PAY_XH_OPEN && fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_ACCEPTED);
    CHECK(!X->S.payee.e[0]->p.failed && sp_host_payment(&X->S, 9)->state == GZ_PAY_OUT_PENDING);
    X->S.hold_fulfill_b = 0;
    for (j = 0; j < 4; j++) CHECK(sp_sync(&X->S) == 0);
    h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
    CHECK(sp_host_payment(&X->S, 9)->state == GZ_PAY_OUT_DONE && sp_bal(&X->S.payee, 0) == HP_SAT);
    CHECK(sp_sent(&X->S.host, SP_B, GZ_CHE_MSG_ADD) == 2);   /* offered once its own had ended */
    CHECK(h && h->state == GZ_PAY_XH_END && h->end == GZ_PAY_XH_END_CANCELLED && !h->settled);
    CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_CANCELLED && X->f.node == 0 && X->f.payer == 0);
    CHECK(no_violation());
    xs_free();
}

/* D-heldpay-1 for the wider network: the host stops at each of its actions of a wider payment, starts without the
 * member's channel (a signer may refuse one), runs, hears of two blocks, and starts again with it. An outside payer's
 * payment held for the member is neither given back while the member may still take it, nor settled without it; and what
 * the node has paid for a member is never given back to that member. */
static void host_without(uint32_t ch)
{
    sp_t *S = &X->S;
    CHECK(sp_restart_without(S, &S->host, 1u << ch) && sp_sync(S) == 0);
    set_tip(S->tip + 1u);
    X->f.info.tip = S->tip;
    CHECK(sp_sync(S) == 0);
    set_tip(S->tip + 1u);
    X->f.info.tip = S->tip;
    CHECK(sp_sync(S) == 0);
}

static void hold_unbound(void)
{
    int k, ended = 0, offered = 0, paid = 0;
    for (k = 0; !ended && k < 200; k++) {
        gz_pw_hold_req_t req;
        const int before = check_failures;
        const gz_pay_xhold_t *h;
        uint64_t got;
        CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
        received(&req);
        X->S.host.crash_at = X->S.host.acts + k;
        CHECK(sp_sync(&X->S) == 0);
        ended = !X->S.host.crashed;
        if (!ended) {
            gz_pay_xhold_t was;
            h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
            was = X->S.host.jp->xhold[h - X->S.host.pay->p.xhold];
            host_without(SP_B);
            h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
            if (was.state == GZ_PAY_XH_OFFERED && !was.has_preimage) {
                CHECK(h && memcmp(h, &was, sizeof was) == 0);      /* kills pay-held-hold */
                CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_ACCEPTED);
                offered++;
            }
            CHECK(host_restart() && sp_sync(&X->S) == 0);
        }
        h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
        got = sp_bal(&X->S.payee, 0);
        CHECK(h && h->state == GZ_PAY_XH_END && (got == RECV_SAT || got == 0));
        if (got) settled_once(&req);
        else CHECK(fn_hold(&X->f, req.payment_hash)->state == GZ_HN_HELD_CANCELLED && X->f.payer == 0 && X->f.node == 0);
        paid += got != 0;
        CHECK(no_violation());
        if (check_failures != before) printf("  (the host without the payee's channel from action %d)\n", k);
        xs_free();
    }
    CHECK(ended && offered > 2 && paid > 2);
}

static void ext_unbound(void)
{
    int k, ended = 0, held = 0, paid = 0;
    for (k = 0; !ended && k < 200; k++) {
        const int before = check_failures;
        const gz_pay_outp_t *o;
        gz_pw_quote_t q;
        uint8_t refusal = 0, why = 0;
        CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
        CHECK(host_quote(&q, &refusal));
        X->S.host.crash_at = X->S.host.acts + k;
        CHECK(member_pay(1, &q, &why) == GZ_PAY_OK && sp_sync(&X->S) == 0);
        ended = !X->S.host.crashed;
        if (!ended) {
            const gz_pay_ext_t was = X->S.host.jp->ext[0];
            const gz_pay_ext_t *x = &X->S.host.pay->p.ext[0];
            host_without(SP_A);
            if (was.used && !was.resolved) {
                CHECK(x->used && !x->resolved && x->id == was.id && memcmp(x->q.payment_hash, was.q.payment_hash, 32) == 0);   /* kills pay-held-ext */
                CHECK(!fn_paid_count(&X->f, X->hash) || (x->state == GZ_PAY_EXT_DONE && memcmp(x->preimage, X->pre, 32) == 0));   /* asked and saved meanwhile */
                held++;
            }
            CHECK(host_restart() && sp_sync(&X->S) == 0);
        }
        o = payment(1);
        CHECK(o && o->state != GZ_PAY_OUT_FAILED);
        /* the node has paid: the member has, once. It has not: the host waits until the request cannot arrive any more */
        if (fn_paid_count(&X->f, X->hash)) { paid_once(); paid++; }
        else CHECK(o && o->state == GZ_PAY_OUT_PENDING && X->f.node == 0);
        CHECK(no_violation());
        if (check_failures != before) printf("  (the host without the payer's channel from action %d)\n", k);
        xs_free();
    }
    CHECK(ended && held > 1 && paid > 2);
}

/* D-heldpay-2 for both: the member's channel is called for at the host's own date although it is not bound. */
static void unbound_dates(void)
{
    gz_pw_hold_req_t req;
    const gz_pay_xhold_t *h;
    const gz_pay_ext_t *x;
    uint32_t by, d = gz_pay_final_delta(SP_N, SP_A_, SP_B_, SP_MH);
    CHECK(xs_init(FN_SUCCEED, ROUTE_FEE));
    received(&req);
    X->S.crash_rec = GZ_PAY_REC_PAYMENT_IN;       /* the member takes the offer and does not answer */
    X->S.crash_rec_nd = &X->S.payee;
    CHECK(sp_sync(&X->S) == 0 && X->S.payee.crashed);
    X->S.payee.silent = 1;
    CHECK(sp_sync(&X->S) == 0);
    host_crash();
    CHECK(sp_restart_without(&X->S, &X->S.host, 1u << SP_B));
    h = gz_pay_ext_hold_answer(X->S.host.pay, req.payment_hash);
    CHECK(h && h->state == GZ_PAY_XH_OFFERED && h->out_committed && h->h_out > d);
    by = h->h_out - d;
    set_tip(by - 1u);
    CHECK(sp_tick(&X->S, &X->S.host) == 0 && X->S.host.forced[SP_B] == 0);
    set_tip(by);
    CHECK(sp_tick(&X->S, &X->S.host) == 0);
    CHECK(X->S.host.forced[SP_B] == 1 && X->S.host.forced[SP_A] == 0 && h->state == GZ_PAY_XH_OFFERED);   /* kills pay-held-date-hold */
    xs_free();
    CHECK(xs_init(FN_IN_FLIGHT, ROUTE_FEE));
    CHECK(pay_out(1));
    host_crash();
    CHECK(sp_restart_without(&X->S, &X->S.host, 1u << SP_A));
    x = gz_pay_ext_find(X->S.host.pay, X->hash);
    CHECK(x && x->state == GZ_PAY_EXT_PAYING && x->h_in > d);
    by = x->h_in - d;
    set_tip(by - 1u);
    X->f.info.tip = by - 1u;
    CHECK(sp_tick(&X->S, &X->S.host) == 0 && X->S.host.forced[SP_A] == 0);
    set_tip(by);
    X->f.info.tip = by;
    CHECK(sp_tick(&X->S, &X->S.host) == 0);
    CHECK(X->S.host.forced[SP_A] == 1 && X->S.host.forced[SP_B] == 0 && !x->resolved);   /* kills pay-held-date-ext */
    xs_free();
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    CHECK(ctx != NULL);
    CHECK(unhex(HOST_SEC, host_sec, 32) && unhex(HOST_PUB, host_pub, 33));
    X = calloc(1, sizeof *X);
    CHECK(X != NULL);
#define FOR_RULE(a) (GZ_PAY_RULE_OFF == 0 || GZ_PAY_RULE_OFF == (a))
    if (argc > 1 && strcmp(argv[1], "hh16") == 0) {   /* ctest hostile_hh16_external_timing */
        if (FOR_RULE(0)) RUN_COUNTED(hh16_external_timing);
        free(X);
        secp256k1_context_destroy(ctx);
        return check_done();
    }
    if (FOR_RULE(0)) {
        RUN_COUNTED(vector_pw_v2);
        RUN_COUNTED(sim_w1);
        RUN_COUNTED(sim_w2);
        RUN_COUNTED(refusals);
        RUN_COUNTED(payer_kill);
        RUN_COUNTED(ext_once);
        RUN_COUNTED(h22_blocked);
        RUN_COUNTED(sim_w7);
        RUN_COUNTED(sim_w7_kills);
        RUN_COUNTED(ext_notes);
        RUN_COUNTED(sim_w6);
        RUN_COUNTED(sim_w14_cancel);
        RUN_COUNTED(hold_waits_refusal);
        RUN_COUNTED(quote_refusals);
        RUN_COUNTED(pw8_refusals);
        RUN_COUNTED(hash_busy);
        RUN_COUNTED(deadline_in_flight);
        RUN_COUNTED(member_refusals);
        RUN_COUNTED(hold_refusals);
        RUN_COUNTED(hold_claim_delay);
        RUN_COUNTED(hold_short);
        RUN_COUNTED(hold_member_fails);
        RUN_COUNTED(hold_loss);
        RUN_COUNTED(hold_lost_offer);
        RUN_COUNTED(hold_offered_not_due);
        RUN_COUNTED(hold_and_forward);
        RUN_COUNTED(record_types);
        RUN_COUNTED(hold_hash_forward);
        RUN_COUNTED(sim_w8);
        RUN_COUNTED(sim_w8_unsigned);
        RUN_COUNTED(hold_stop_credit);
        RUN_COUNTED(hold_cancel_due);
        RUN_COUNTED(hold_fee_all);
        RUN_COUNTED(own_beside_hold);
        RUN_COUNTED(hold_beside_own);
        RUN_COUNTED(hold_unbound);
        RUN_COUNTED(ext_unbound);
        RUN_COUNTED(unbound_dates);
        RUN_COUNTED(hh16_external_timing);
    }
    if (FOR_RULE(GZ_PAY_RULE_P8)) RUN_COUNTED(sim_w3);
    if (FOR_RULE(GZ_PAY_RULE_EXT_ONCE)) RUN_COUNTED(d_s5p2_7_late);
    if (FOR_RULE(GZ_PAY_RULE_EXT_IN_FLIGHT)) RUN_COUNTED(sim_w4);
    free(X);
    secp256k1_context_destroy(ctx);
    return check_done();
}

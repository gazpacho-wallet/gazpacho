/* Slice 5 piece 1: a payment out to the wider network through the signed
 * quote (spec/payment.md PW-1, PW-3 to PW-5, PW-8 steps 2 to 6; payment.md 28).
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * Each test runs the quote end to end: the host quotes and signs (the spec's
 * host test key, signer/tests), the member checks it and computes h_in, the
 * host checks the member's add and hands its node a CLTV limit, and a
 * scripted node pays within the limits it is given. Ledgers in msat: the
 * member, the host's factory side, the node, the outside payee, the route.
 * Whether the host learns the secret in time is PW-9 step 5's derivation:
 * the next public hop may claim on chain until K_out blocks after the node's
 * expiry, and the host must learn it by h_in − Δ_in(payer) to claim on the
 * member's path before h_in; later, the member reclaims amt_in at h_in and
 * the host has paid the node's payment.
 *
 * Rule-off builds (gazpacho/payment_rules.h) assert the loss each rule
 * prevents: 7 the stop dates, 16 the signature, 17 the fee, 18 the confirmed
 * total, 19 K_out in the node's limit, 20 the later tip, 21 the exact amount,
 * 22 the node's limit capped at the quote (D-273-1, Slice 5 piece 2).
 * The channel, the onion, the records and the node's port are later pieces;
 * the scripted node here stands in for host-node.md's fake (HN-9). */
#include "gazpacho/payment_ext.h"
#include "gazpacho/payment_rules.h"
#include "exit_test_keys.h"
#include "../check.h"

#include <secp256k1.h>
#include <string.h>

static secp256k1_context *ctx;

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

/* tools/spec-vectors.py section PW: test_key("host") and its public key, the
 * node's key, the channel, quote id and hash (vector PW-V1) */
#define HOST_SEC "a2b76dc0ece912aa1bab120a5fbec3f96915b7bfca5ef87d67054cde99fa7861"
#define HOST_PUB "02b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e3473349156"
#define OTHER_SEC "55f97fe1be95e73f58614fb8d37a414d900f0fba47c4e5d40b880f09b5861c64" /* test_key("other host PW") */
#define NODE_PUB "0263261e26c4101de69e39d7b2fe62cb393c879a289a0b1bc77e6ef8eaae27e5fd"
#define CHAN_ID "5083591ca7d61dcc95d073a8c9175ee6c9d4c028618d543c700c09150f1c4ea0"
#define QUOTE_ID "2a3370bf24b253f35aab9dd03a6ddd52ba433cefcaf25da484026a9877e2b730"
#define PAY_HASH "d28b4baf9c5367498e7247ddcfb6a337c2ef8942276312ef82715f96174e4f3d"

static uint8_t host_sec[32], other_sec[32], node_id[33], chan_id[32], quote_id[32], pay_hash[32];

/* the quote's signature by a test secret (signer/tests: test signing stays there) */
static void quote_signed_by(const uint8_t sec[32], gz_pw_quote_t *q)
{
    uint8_t d[32];
    gz_pw_quote_digest(q, d);
    CHECK(gzst_xk_sign_key(ctx, sec, NULL, 0, d, q->sig) == 1);
}

/* signet's constants (exit.md 4.3) at depth d = 2: n = 5 */
#define TIP 1000u
#define NOW 1800000000ull
#define K_OUT 24u
#define AMT_OUT 50000000ull     /* 50,000 sat */
#define RFL 60000ull            /* route_fee_limit, 60 sat */
#define HOST_FEE 50000ull       /* the terms' 1,000 ppm on 50,000 sat */
#define ROUTE_FEE 42000ull      /* what the route actually takes */
#define INV_C 80u
#define PW_TEST_MSAT_MAX 2100000000000000000ull   /* 21e6 BTC (pay_ext.c's PW_MSAT_MAX) */

static gz_pay_chan_t chan_at(uint32_t d)
{
    gz_pay_chan_t c;
    memset(&c, 0, sizeof c);
    c.n = d + 3u;
    c.A = 6;
    c.B = 3;
    c.M = 14;
    c.M_host = 8;
    c.host_stop_credit = TIP + 5000u;
    c.host_force_by = TIP + 4000u;
    c.fee_base_msat = 0;
    c.fee_ppm = 1000;
    c.payment_min_sat = 1;
    c.payment_max_sat = 1000000;
    c.design2 = 1;
    c.path_seq1 = 1;
    CHECK(unhex(HOST_PUB, c.host_id, 33));
    return c;
}

static gz_pay_invoice_t invoice(void)
{
    gz_pay_invoice_t inv;
    memset(&inv, 0, sizeof inv);
    memcpy(inv.hash, pay_hash, 32);
    inv.has_secret = 1;
    inv.amount_msat = AMT_OUT;
    inv.c = INV_C;
    inv.expires_at = NOW + 3600u;
    return inv;
}

/* The host's quote for the invoice with route room `route_cltv`, signed. */
static gz_pw_issued_t host_quote(const gz_pay_chan_t *c, uint64_t rfl, uint32_t route_cltv)
{
    gz_pw_issued_t iss;
    gz_pw_quote_ask_t a;
    memset(&a, 0, sizeof a);
    memcpy(a.payment_hash, pay_hash, 32);
    a.amt_out_msat = AMT_OUT;
    a.c = INV_C;
    a.route_fee_limit_msat = rfl;
    a.route_cltv = route_cltv;
    a.K_out = K_OUT;
    memset(&iss, 0, sizeof iss);
    CHECK(gz_pw_quote_make(c, chan_id, quote_id, node_id, NOW, &a, &iss.q) == 0);
    iss.inv_c = INV_C;
    quote_signed_by(host_sec, &iss.q);
    return iss;
}

static gz_pw_add_t add_of(const gz_pw_pay_t *p)
{
    gz_pw_add_t a;
    memset(&a, 0, sizeof a);
    memcpy(a.channel_id, chan_id, 32);
    memcpy(a.payment_hash, pay_hash, 32);
    a.amount_msat = p->amt_in_msat;
    a.cltv_expiry = p->h_in;
    a.amt_to_forward_msat = AMT_OUT;
    return a;
}

/* ---- the scripted node and the ledgers ---- */

typedef struct {
    int64_t member, host, node, payee, route;   /* msat, changes */
    uint32_t node_expiry;                        /* the node's outgoing expiry; 0 if it paid nothing */
    int paid;
} ledger_t;

/* The node pays amt_out with the route's fee and time lock when both are
 * within its limits (HN-1b), its outgoing payment expiring at node_tip +
 * route_cltv. A host check that fails pays nothing. */
static void node_pays(ledger_t *L, uint16_t code, uint32_t limit, uint64_t fee_limit, uint64_t route_fee,
                      uint32_t route_cltv, uint32_t node_tip)
{
    memset(L, 0, sizeof *L);
    if (code || route_fee > fee_limit || route_cltv > limit) return;
    L->paid = 1;
    L->node -= (int64_t)(AMT_OUT + route_fee);
    L->payee += (int64_t)AMT_OUT;
    L->route += (int64_t)route_fee;
    L->node_expiry = node_tip + route_cltv;
}

/* The public payee claims on chain `late` blocks after the node's expiry
 * (at most K_out − 1); the host claims amt_in on the member's path when it
 * learns the secret by h_in − Δ_in(payer), else the member reclaims at h_in. */
static void settle(ledger_t *L, const gz_pay_chan_t *c, uint32_t h_in, uint64_t amt_in, uint32_t late)
{
    uint32_t secret_at, by;
    if (!L->paid) return;
    secret_at = L->node_expiry + late;
    by = h_in - gz_pay_in_delta(c->n, c->A, c->B, c->M_host);
    if (secret_at <= by) {
        L->member -= (int64_t)amt_in;
        L->host += (int64_t)amt_in;
    }
}

static int64_t host_net(const ledger_t *L) { return L->host + L->node; }

/* ---- PW-V1 ---- */

static void vector_pw_v1(void)
{
    static const char *signed_hex =
        "5083591ca7d61dcc95d073a8c9175ee6c9d4c028618d543c700c09150f1c4ea0"
        "2a3370bf24b253f35aab9dd03a6ddd52ba433cefcaf25da484026a9877e2b730"
        "d28b4baf9c5367498e7247ddcfb6a337c2ef8942276312ef82715f96174e4f3d"
        "0000000002faf080000000000000ea60000000000000c3500000012000000000"
        "6b49d2000263261e26c4101de69e39d7b2fe62cb393c879a289a0b1bc77e6ef8"
        "eaae27e5fd";
    uint8_t want[GZ_PW_QUOTE_SIGNED_LEN], got[GZ_PW_QUOTE_SIGNED_LEN], d[32], wd[32], ws[64];
    gz_pw_quote_t q;
    gz_pay_chan_t c = chan_at(2);
    memset(&q, 0, sizeof q);
    memcpy(q.channel_id, chan_id, 32);
    memcpy(q.quote_id, quote_id, 32);
    memcpy(q.payment_hash, pay_hash, 32);
    q.amt_out_msat = 50000000;
    q.route_fee_limit_msat = 60000;
    q.host_fee_msat = 50000;
    q.cltv_budget = 288;
    q.quote_expiry = 1800000000;
    memcpy(q.ext_node_id, node_id, 33);
    CHECK(unhex(signed_hex, want, sizeof want));
    gz_pw_quote_signed_bytes(&q, got);
    CHECK(memcmp(got, want, sizeof want) == 0);
    gz_pw_quote_digest(&q, d);
    CHECK(unhex("632f6937d932decdd99b4ba99f63de5e769b051e3d7350e0af57edeb94f3c1fb", wd, 32));
    CHECK(memcmp(d, wd, 32) == 0);
    quote_signed_by(host_sec, &q);   /* BIP 340 with zero auxiliary randomness, as the vector */
    CHECK(unhex("ef4476d7fc5c7c9fd2c69b49a5ee81e019ddb46ffaf712f1355ed32ee1c8b8d4"
                "56132c3f876eb9451549dd61edabb1f6b3ed77006c2a586b4cb9caf6e7e3c689", ws, 64));
    CHECK(memcmp(q.sig, ws, 64) == 0);
    CHECK(gz_pw_quote_sig_ok(ctx, c.host_id, &q) == 1);
    /* PW-V1r: host_fee 50,001 msat under the same signature fails */
    q.host_fee_msat = 50001;
    CHECK(gz_pw_quote_sig_ok(ctx, c.host_id, &q) == 0);
    gz_pw_quote_signed_bytes(&q, got);
    CHECK(got[119] == 0x51 && memcmp(got, want, 119) == 0 && memcmp(got + 120, want + 120, 45) == 0);
}

/* ---- SIM-W1 (and the h_in formula, PW-5) ---- */

static void sim_w1(void)
{
    gz_pay_chan_t c = chan_at(2);
    gz_pay_invoice_t inv = invoice();
    gz_pw_issued_t iss = host_quote(&c, RFL, 184);
    gz_pw_pay_t p;
    gz_pw_add_t add;
    ledger_t L;
    uint32_t limit = 0, d_in = (c.n + 2u) * c.A + (c.B - 1u) + c.M_host;
    uint16_t code;
    CHECK(d_in == 52 && gz_pay_in_delta(c.n, c.A, c.B, c.M_host) == 52);
    CHECK(gz_pw_pay_delta(c.n, c.A, c.B, c.M_host, K_OUT) == 76);
    CHECK(iss.q.cltv_budget == 208 && iss.q.host_fee_msat == HOST_FEE && iss.q.quote_expiry == NOW + 60u);
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW, &p) == GZ_PAY_WHY_NONE);
    /* PW-5: h_in = tip + cltv_budget + Δ_in(m) + PAY_PAD; the worked figures */
    CHECK(p.h_in == TIP + iss.q.cltv_budget + d_in + GZ_PAY_PAD);
    CHECK(p.h_in == TIP + 263u && p.h_in == gz_pw_h_in(TIP, 208, c.n, c.A, c.B, c.M_host));
    CHECK(p.outgoing_cltv == TIP + 211u && p.outgoing_cltv == p.h_in - d_in);
    CHECK(p.amt_in_msat == AMT_OUT + RFL + HOST_FEE && p.amt_in_msat == 50110000u);
    add = add_of(&p);
    code = gz_pw_host_check(&c, &iss, 0, 0, &add, K_OUT, TIP, TIP, NOW + 1u, &limit);
    CHECK(code == 0 && limit == 187);   /* 184 of route room + PAY_PAD */
    /* the node at its whole limit: its expiry is h_in − Δ_pay exactly, and the
     * public hop's last claim height h_in − Δ_in */
    CHECK(TIP + limit == p.h_in - 76u && TIP + limit + K_OUT == p.outgoing_cltv);
    node_pays(&L, code, limit, iss.q.route_fee_limit_msat, ROUTE_FEE, 120, TIP);
    settle(&L, &c, p.h_in, p.amt_in_msat, K_OUT - 1u);
    CHECK(L.paid && L.node_expiry == TIP + 120u);
    CHECK(L.member == -50110000 && L.host == 50110000 && L.node == -50042000);
    CHECK(L.payee == 50000000 && L.route == 42000 && host_net(&L) == 68000);
}

/* ---- SIM-W19 (the review's Low): a cltv_budget below c + K_out fails closed ---- */

static void sim_w19_undersized_budget(void)
{
    static const struct { uint32_t budget; uint32_t node_ahead; int paid; uint32_t limit; } t[] = {
        {INV_C + 1u, 0, 0, 0},            /* the smallest the member accepts: 81 */
        {INV_C + K_OUT - 3u, 0, 0, 0},    /* limit 80: one short of c + 1 */
        {INV_C + K_OUT - 2u, 0, 1, 81},   /* limit 81 with equal tips */
        {INV_C + K_OUT - 2u, 2, 0, 0},    /* the node 2 ahead: limit 79 */
        {INV_C + K_OUT, 2, 1, 81},        /* c + K_out holds with the node 2 ahead */
    };
    size_t i;
    for (i = 0; i < sizeof t / sizeof t[0]; i++) {
        gz_pay_chan_t c = chan_at(2);
        gz_pay_invoice_t inv = invoice();
        gz_pw_issued_t iss = host_quote(&c, RFL, 184);
        gz_pw_pay_t p;
        gz_pw_add_t add;
        ledger_t L;
        uint32_t limit = 7;
        uint16_t code;
        iss.q.cltv_budget = t[i].budget;   /* a host quoting short (a bug, or hostile) */
        quote_signed_by(host_sec, &iss.q);
        CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW, &p) == GZ_PAY_WHY_NONE);
        CHECK(p.h_in == TIP + t[i].budget + 52u + GZ_PAY_PAD);
        add = add_of(&p);
        code = gz_pw_host_check(&c, &iss, 0, 0, &add, K_OUT, TIP, TIP + t[i].node_ahead, NOW, &limit);
        CHECK(code == (t[i].paid ? 0 : GZ_PAY_F_INCORRECT_CLTV_EXPIRY));
        CHECK(limit == t[i].limit);
        /* a route needing exactly the invoice's c + 1 */
        node_pays(&L, code, limit, iss.q.route_fee_limit_msat, ROUTE_FEE, INV_C + 1u, TIP + t[i].node_ahead);
        settle(&L, &c, p.h_in, p.amt_in_msat, K_OUT - 1u);
        if (t[i].paid) {
            CHECK(L.node_expiry + K_OUT <= p.h_in - 52u);
            CHECK(L.member == -50110000 && host_net(&L) == 68000);
        } else {
            /* failed back: every balance unchanged, the node paid nothing */
            CHECK(!L.paid && L.member == 0 && L.host == 0 && L.node == 0 && L.payee == 0 && L.route == 0);
        }
    }
    /* the host's own quote never goes below c: route room c − 1 is refused */
    {
        gz_pay_chan_t c = chan_at(2);
        gz_pw_quote_ask_t a;
        gz_pw_quote_t q;
        memset(&a, 0, sizeof a);
        memcpy(a.payment_hash, pay_hash, 32);
        a.amt_out_msat = AMT_OUT;
        a.c = INV_C;
        a.route_fee_limit_msat = RFL;
        a.route_cltv = INV_C - 1u;
        a.K_out = K_OUT;
        CHECK(gz_pw_quote_make(&c, chan_id, quote_id, node_id, NOW, &a, &q) == GZ_PW_REFUSE_NO_ROUTE);
        a.route_cltv = INV_C;
        CHECK(gz_pw_quote_make(&c, chan_id, quote_id, node_id, NOW, &a, &q) == 0 && q.cltv_budget == INV_C + K_OUT);
        /* the ceiling: CLTV_MAX − Δ_in − PAY_PAD = 1961 */
        a.route_cltv = 1961u - K_OUT;
        CHECK(gz_pw_quote_make(&c, chan_id, quote_id, node_id, NOW, &a, &q) == 0 && q.cltv_budget == 1961u);
        a.route_cltv++;
        CHECK(gz_pw_quote_make(&c, chan_id, quote_id, node_id, NOW, &a, &q) == GZ_PW_REFUSE_NO_ROUTE);
        a.route_cltv = INV_C;
        a.amt_out_msat = 999;   /* below payment_min_sat */
        CHECK(gz_pw_quote_make(&c, chan_id, quote_id, node_id, NOW, &a, &q) == GZ_PW_REFUSE_AMOUNT);
        a.amt_out_msat = 1000000001ull;
        CHECK(gz_pw_quote_make(&c, chan_id, quote_id, node_id, NOW, &a, &q) == GZ_PW_REFUSE_AMOUNT);
    }
}

/* ---- SIM-W11: the member's refusals, each before any add ---- */

static uint8_t member_with(gz_pw_quote_t *q, uint64_t routing, uint64_t confirmed, gz_pw_pay_t *p)
{
    gz_pay_chan_t c = chan_at(2);
    gz_pay_invoice_t inv = invoice();
    return gz_pw_quote_check(ctx, &c, chan_id, &inv, q, routing, 100000000, confirmed, TIP, NOW, p);
}

static void sim_w11(void)
{
    gz_pay_chan_t c = chan_at(2);
    gz_pw_issued_t honest = host_quote(&c, RFL, 184), x;
    gz_pw_pay_t p;
    uint8_t why;
    /* the total above the person's limit */
    CHECK(member_with(&honest.q, RFL + HOST_FEE - 1u, 0, &p) == GZ_PAY_WHY_OVER_ROUTING_LIMIT && p.amt_in_msat == 0);
    CHECK(member_with(&honest.q, RFL + HOST_FEE, 0, &p) == GZ_PAY_WHY_NONE && p.amt_in_msat == 50110000u);
    /* a second quote 1 sat above the confirmed total */
    x = host_quote(&c, RFL + 1000u, 184);
    why = member_with(&x.q, 500000, 50110000u, &p);
    if (GZ_PAY_RULE(GZ_PAY_RULE_QUOTE_TOTAL)) {
        CHECK(why == GZ_PW_WHY_QUOTE_ABOVE_CONFIRMED && p.amt_in_msat == 0);
        CHECK(member_with(&honest.q, 500000, 50110000u, &p) == GZ_PAY_WHY_NONE);   /* at the total: paid */
    } else {
        CHECK(why == GZ_PAY_WHY_NONE && p.amt_in_msat - 50110000u == 1000u);   /* the loss: 1 sat above */
    }
    /* host_fee 1 msat above the terms, signed by the host */
    x = honest;
    x.q.host_fee_msat++;
    quote_signed_by(host_sec, &x.q);
    why = member_with(&x.q, 500000, 0, &p);
    if (GZ_PAY_RULE(GZ_PAY_RULE_QUOTE_FEE)) CHECK(why == GZ_PW_WHY_QUOTE_MISMATCH && p.amt_in_msat == 0);
    else CHECK(why == GZ_PAY_WHY_NONE && p.amt_in_msat == 50110001u);   /* the loss: 1 msat */
    /* a quote signed by another key, with a larger route budget */
    x = honest;
    x.q.route_fee_limit_msat = 70000;
    quote_signed_by(other_sec, &x.q);
    why = member_with(&x.q, 500000, 0, &p);
    if (GZ_PAY_RULE(GZ_PAY_RULE_QUOTE_SIG)) CHECK(why == GZ_PW_WHY_QUOTE_MISMATCH && p.amt_in_msat == 0);
    else CHECK(why == GZ_PAY_WHY_NONE && p.amt_in_msat == 50120000u);   /* the loss: 10 sat */
    /* the honest quote with any signed field changed after signing */
    x = honest;
    x.q.cltv_budget++;
    CHECK(member_with(&x.q, 500000, 0, &p) == (GZ_PAY_RULE(GZ_PAY_RULE_QUOTE_SIG) ? GZ_PW_WHY_QUOTE_MISMATCH : GZ_PAY_WHY_NONE));
    /* signed, but for another channel, hash or amount */
    x = honest;
    x.q.channel_id[0] ^= 1;
    quote_signed_by(host_sec, &x.q);
    CHECK(member_with(&x.q, 500000, 0, &p) == GZ_PW_WHY_QUOTE_MISMATCH);
    x = honest;
    x.q.payment_hash[31] ^= 1;
    quote_signed_by(host_sec, &x.q);
    CHECK(member_with(&x.q, 500000, 0, &p) == GZ_PW_WHY_QUOTE_MISMATCH);
    x = honest;
    x.q.amt_out_msat--;
    quote_signed_by(host_sec, &x.q);
    CHECK(member_with(&x.q, 500000, 0, &p) == GZ_PW_WHY_QUOTE_MISMATCH);
}

/* ---- PW-4 steps 4 to 7, each at its edge ---- */

static void member_edges(void)
{
    gz_pay_chan_t c = chan_at(2);
    gz_pay_invoice_t inv = invoice();
    gz_pw_issued_t iss = host_quote(&c, RFL, 184), x;
    gz_pw_pay_t p;
    /* can_send */
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 50109999u, 0, TIP, NOW, &p) == GZ_PAY_WHY_NOT_ENOUGH_BALANCE);
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 50110000u, 0, TIP, NOW, &p) == GZ_PAY_WHY_NONE);
    /* the terms' amounts */
    c.payment_max_sat = 49999;
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW, &p) == GZ_PAY_WHY_ABOVE_PAYMENT_MAX);
    c = chan_at(2);
    c.payment_min_sat = 50001;
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW, &p) == GZ_PAY_WHY_BELOW_PAYMENT_MIN);
    c = chan_at(2);
    /* the budget: at least c + 1, at most CLTV_MAX − Δ_in − PAY_PAD (1961) */
    x = iss;
    x.q.cltv_budget = INV_C;
    quote_signed_by(host_sec, &x.q);
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &x.q, 500000, 100000000, 0, TIP, NOW, &p) == GZ_PAY_WHY_NOT_AN_INVOICE);
    x.q.cltv_budget = 1962;
    quote_signed_by(host_sec, &x.q);
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &x.q, 500000, 100000000, 0, TIP, NOW, &p) == GZ_PAY_WHY_NOT_AN_INVOICE);
    x.q.cltv_budget = 1961;
    quote_signed_by(host_sec, &x.q);
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &x.q, 500000, 100000000, 0, TIP, NOW, &p) == GZ_PAY_WHY_NONE);
    CHECK(p.h_in == TIP + GZ_PAY_CLTV_MAX);
    /* the quote's expiry, less 5 s */
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW + 55u, &p) == GZ_PAY_WHY_NONE);
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW + 56u, &p) == GZ_PW_WHY_QUOTE_EXPIRED);
    /* the stop dates: tip < host_stop_credit, h_in − Δ_in ≤ host_force_by */
    c.host_stop_credit = TIP;
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW, &p) == GZ_PAY_WHY_TOO_CLOSE_TO_END);
    c = chan_at(2);
    c.host_force_by = TIP + 210u;
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW, &p) == GZ_PAY_WHY_TOO_CLOSE_TO_END);
    c.host_force_by = TIP + 211u;
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW, &p) == GZ_PAY_WHY_NONE);
    /* an invoice without an amount */
    inv.amount_msat = 0;
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW, &p) == GZ_PAY_WHY_NOT_AN_INVOICE);
}

/* ---- SIM-W12 (first half) and PW-8 steps 2 to 6 ---- */

static void sim_w12_host_checks(void)
{
    gz_pay_chan_t c = chan_at(2);
    gz_pay_invoice_t inv = invoice();
    gz_pw_issued_t iss = host_quote(&c, RFL, 184), other;
    gz_pw_pay_t p;
    gz_pw_add_t add, a2;
    ledger_t L;
    uint32_t limit;
    uint16_t code;
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW, &p) == GZ_PAY_WHY_NONE);
    add = add_of(&p);
    /* the add 1 msat below the quote */
    a2 = add;
    a2.amount_msat--;
    code = gz_pw_host_check(&c, &iss, 0, 0, &a2, K_OUT, TIP, TIP, NOW, &limit);
    node_pays(&L, code, limit, RFL, ROUTE_FEE, 120, TIP);
    settle(&L, &c, a2.cltv_expiry, a2.amount_msat, 0);
    if (GZ_PAY_RULE(GZ_PAY_RULE_QUOTE_AMT)) {
        CHECK(code == GZ_PW_F_PERMANENT_NODE_FAILURE && limit == 0);
        CHECK(!L.paid && L.member == 0 && L.node == 0 && L.payee == 0);
    } else {
        CHECK(code == 0 && host_net(&L) == 67999);   /* the host's loss: 1 msat */
    }
    a2 = add;
    a2.amount_msat++;
    CHECK(gz_pw_host_check(&c, &iss, 0, 0, &a2, K_OUT, TIP, TIP, NOW, &limit) ==
          (GZ_PAY_RULE(GZ_PAY_RULE_QUOTE_AMT) ? GZ_PW_F_PERMANENT_NODE_FAILURE : 0));
    /* step 2: unknown, another channel's, used; in time to + 30 s */
    CHECK(gz_pw_host_check(&c, NULL, 0, 0, &add, K_OUT, TIP, TIP, NOW, &limit) == GZ_PW_F_PERMANENT_NODE_FAILURE);
    other = iss;
    other.q.channel_id[5] ^= 1;
    CHECK(gz_pw_host_check(&c, &other, 0, 0, &add, K_OUT, TIP, TIP, NOW, &limit) == GZ_PW_F_PERMANENT_NODE_FAILURE);
    CHECK(gz_pw_host_check(&c, &iss, 1, 0, &add, K_OUT, TIP, TIP, NOW, &limit) == GZ_PW_F_PERMANENT_NODE_FAILURE);
    CHECK(gz_pw_host_check(&c, &iss, 0, 0, &add, K_OUT, TIP, TIP, NOW + 90u, &limit) == 0 && limit == 187);
    CHECK(gz_pw_host_check(&c, &iss, 0, 0, &add, K_OUT, TIP, TIP, NOW + 91u, &limit) == GZ_PW_F_TEMPORARY_NODE_FAILURE &&
          limit == 0);
    /* step 3: the hash and amt_to_forward */
    a2 = add;
    a2.payment_hash[0] ^= 1;
    CHECK(gz_pw_host_check(&c, &iss, 0, 0, &a2, K_OUT, TIP, TIP, NOW, &limit) == GZ_PW_F_PERMANENT_NODE_FAILURE);
    a2 = add;
    a2.amt_to_forward_msat++;
    CHECK(gz_pw_host_check(&c, &iss, 0, 0, &a2, K_OUT, TIP, TIP, NOW, &limit) == GZ_PW_F_PERMANENT_NODE_FAILURE);
    /* step 4: the stop dates */
    c.host_force_by = TIP + 210u;   /* below h_in − Δ_in(payer) = tip + 211 */
    code = gz_pw_host_check(&c, &iss, 0, 0, &add, K_OUT, TIP, TIP, NOW, &limit);
    node_pays(&L, code, limit, RFL, ROUTE_FEE, 120, TIP);
    if (GZ_PAY_RULE(GZ_PAY_RULE_STOP_PAYER)) {
        CHECK(code == GZ_PAY_F_CHANNEL_DISABLED && !L.paid);
    } else {
        /* paid with the host's force-by past the height it may learn the
         * secret: the node −50,042 sat with no claim the host can time */
        CHECK(code == 0 && L.paid && L.node == -50042000 && add.cltv_expiry - 52u > c.host_force_by);
    }
    c = chan_at(2);
    c.host_force_by = TIP + 211u;
    CHECK(gz_pw_host_check(&c, &iss, 0, 0, &add, K_OUT, TIP, TIP, NOW, &limit) == 0);
    c.host_stop_credit = TIP;
    CHECK(gz_pw_host_check(&c, &iss, 0, 0, &add, K_OUT, TIP, TIP, NOW, &limit) ==
          (GZ_PAY_RULE(GZ_PAY_RULE_STOP_PAYER) ? GZ_PAY_F_CHANNEL_DISABLED : 0));
    c = chan_at(2);
    /* step 5: h_in ≤ tip + CLTV_MAX */
    a2 = add;
    a2.cltv_expiry = TIP + GZ_PAY_CLTV_MAX + 1u;
    CHECK(gz_pw_host_check(&c, &iss, 0, 0, &a2, K_OUT, TIP, TIP, NOW, &limit) == GZ_PAY_F_EXPIRY_TOO_FAR && limit == 0);
    a2.cltv_expiry = TIP + GZ_PAY_CLTV_MAX;   /* accepted, the node's limit capped at the quote (D-273-1) */
    CHECK(gz_pw_host_check(&c, &iss, 0, 0, &a2, K_OUT, TIP, TIP, NOW, &limit) == 0 && limit == 187u);
    /* step 6: a second payment for the hash */
    CHECK(gz_pw_host_check(&c, &iss, 0, 1, &add, K_OUT, TIP, TIP, NOW, &limit) == GZ_PW_F_PERMANENT_NODE_FAILURE &&
          limit == 0);
    /* step 5's floor below zero (review rev273b L-b1): an h_in under tip +
     * Δ_pay gives a negative limit, refused; counted unsigned it would hand
     * the node an unbounded limit on an add already past, and the host would
     * pay while the member reclaims */
    a2 = add;
    a2.cltv_expiry = TIP + 52u + K_OUT - 1u;   /* limit −1 */
    code = gz_pw_host_check(&c, &iss, 0, 0, &a2, K_OUT, TIP, TIP, NOW, &limit);
    node_pays(&L, code, limit, RFL, ROUTE_FEE, 120, TIP);
    CHECK(code == GZ_PAY_F_INCORRECT_CLTV_EXPIRY && limit == 0 && !L.paid && L.node == 0);
    a2.cltv_expiry = 10;
    code = gz_pw_host_check(&c, &iss, 0, 0, &a2, K_OUT, TIP, TIP, NOW, &limit);
    node_pays(&L, code, limit, RFL, ROUTE_FEE, 120, TIP);
    CHECK(code == GZ_PAY_F_INCORRECT_CLTV_EXPIRY && limit == 0 && !L.paid && L.node == 0);
    /* step 3's bound (review rev273a L1): figures above 21e6 BTC whose sum
     * wraps to the add's amount are refused, nothing paid */
    other = iss;
    other.q.host_fee_msat = 1ull << 63;
    other.q.route_fee_limit_msat = (1ull << 63) + RFL + HOST_FEE;   /* the sum ≡ amt_in mod 2^64 */
    code = gz_pw_host_check(&c, &other, 0, 0, &add, K_OUT, TIP, TIP, NOW, &limit);
    CHECK(code == GZ_PW_F_PERMANENT_NODE_FAILURE && limit == 0);
}

/* ---- the overflow and defensive guards (review rev273a L1) ---- */

static void overflow_guards(void)
{
    gz_pay_chan_t c = chan_at(2);
    gz_pay_invoice_t inv = invoice();
    gz_pw_issued_t iss = host_quote(&c, RFL, 184), x;
    gz_pw_pay_t p;
    gz_pw_quote_ask_t a;
    gz_pw_quote_t q;
    /* a signed route_fee_limit that wraps the member's fee sum: refused, not
     * read as a fee of almost nothing */
    x = iss;
    x.q.route_fee_limit_msat = 0 - HOST_FEE + 1u;   /* 2^64 − host_fee + 1: the sum wraps to 1 */
    quote_signed_by(host_sec, &x.q);
    CHECK(member_with(&x.q, 500000, 0, &p) == GZ_PAY_WHY_OVER_ROUTING_LIMIT && p.amt_in_msat == 0);
    x.q.route_fee_limit_msat = PW_TEST_MSAT_MAX + 1u;
    quote_signed_by(host_sec, &x.q);
    CHECK(member_with(&x.q, UINT64_MAX, 0, &p) == GZ_PAY_WHY_OVER_ROUTING_LIMIT);
    /* h_in past 2^32 − 1 at a tip near the top: refused */
    c.host_stop_credit = 0xffffffffu;
    c.host_force_by = 0xffffffffu;
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, 0xffffffffu - 100u, NOW, &p) ==
          GZ_PAY_WHY_NOT_AN_INVOICE && p.h_in == 0);
    CHECK(gz_pw_h_in(0xffffffffu - 100u, 208, c.n, c.A, c.B, c.M_host) == 0);
    CHECK(gz_pw_h_in(0xffffffffu - 263u, 208, c.n, c.A, c.B, c.M_host) == 0xffffffffu);
    /* the host's quote refuses a route budget above 21e6 BTC */
    memset(&a, 0, sizeof a);
    memcpy(a.payment_hash, pay_hash, 32);
    a.amt_out_msat = AMT_OUT;
    a.c = INV_C;
    a.route_cltv = 184;
    a.K_out = K_OUT;
    a.route_fee_limit_msat = PW_TEST_MSAT_MAX + 1u;
    CHECK(gz_pw_quote_make(&c, chan_id, quote_id, node_id, NOW, &a, &q) == GZ_PW_REFUSE_NO_ROUTE);
    a.route_fee_limit_msat = PW_TEST_MSAT_MAX;
    CHECK(gz_pw_quote_make(&c, chan_id, quote_id, node_id, NOW, &a, &q) == 0);
    /* the host's key must be a compressed key: another prefix is refused
     * even when its x coordinate signs */
    c = chan_at(2);
    CHECK(gz_pw_quote_sig_ok(ctx, c.host_id, &iss.q) == 1);
    c.host_id[0] = 4;
    CHECK(gz_pw_quote_sig_ok(ctx, c.host_id, &iss.q) == 0);
}

/* ---- D-273-1 (tentative, Slice 5 piece 2): the node's limit at most the quoted route room ---- */

static void node_cap_d273_1(void)
{
    /* A member pads h_in to tip + CLTV_MAX (the quote was for 184 blocks of
     * route room) and an outside payee it colludes with asks for a route of
     * 1,885 blocks, then holds the payment: the host's public liquidity is
     * locked until the node's expiry. */
    static const uint32_t pads[] = {0, 1, 2, GZ_PAY_CLTV_MAX - 263u};
    gz_pay_chan_t c = chan_at(2);
    gz_pay_invoice_t inv = invoice();
    gz_pw_issued_t iss = host_quote(&c, RFL, 184);
    gz_pw_pay_t p;
    gz_pw_add_t add;
    ledger_t L;
    uint32_t limit;
    uint16_t code;
    size_t i;
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW, &p) == GZ_PAY_WHY_NONE);
    for (i = 0; i < sizeof pads / sizeof pads[0]; i++) {
        add = add_of(&p);
        add.cltv_expiry = p.h_in + pads[i];
        code = gz_pw_host_check(&c, &iss, 0, 0, &add, K_OUT, TIP, TIP, NOW, &limit);
        CHECK(code == 0);
        node_pays(&L, code, limit, RFL, ROUTE_FEE, 1885u, TIP);
        if (GZ_PAY_RULE(GZ_PAY_RULE_NODE_CAP)) {
            /* the quote's 184 blocks plus PAY_PAD, whatever the padding: the
             * long route is refused (HN-1b), nothing paid */
            CHECK(limit == 187u && !L.paid && L.node == 0 && L.payee == 0);
        } else {
            /* the limit follows the padding: with the most padding the node
             * pays and the liquidity is locked 1,885 blocks, ten times the
             * quote's room */
            CHECK(limit == 187u + pads[i]);
            if (pads[i] == GZ_PAY_CLTV_MAX - 263u) {
                CHECK(limit == GZ_PAY_CLTV_MAX - 76u && L.paid && L.node_expiry == TIP + 1885u);
                CHECK(L.node == -50042000 && L.node_expiry - TIP > 10u * 184u);
            }
        }
        /* the quoted route room is always served */
        node_pays(&L, code, limit, RFL, ROUTE_FEE, 184u, TIP);
        settle(&L, &c, add.cltv_expiry, p.amt_in_msat, K_OUT - 1u);
        CHECK(L.paid && L.node_expiry == TIP + 184u && host_net(&L) == 68000);
    }
    /* the cap never lifts a limit: a member's tip 2 behind the host's (h_in
     * 2 lower) gives 185, and the floor c + 1 still refuses below it */
    add = add_of(&p);
    add.cltv_expiry = p.h_in - 2u;
    CHECK(gz_pw_host_check(&c, &iss, 0, 0, &add, K_OUT, TIP, TIP, NOW, &limit) == 0 && limit == 185u);
    iss.q.cltv_budget = INV_C + K_OUT - 3u;   /* cap 80: below c + 1 whatever h_in */
    add.cltv_expiry = TIP + GZ_PAY_CLTV_MAX;
    code = gz_pw_host_check(&c, &iss, 0, 0, &add, K_OUT, TIP, TIP, NOW, &limit);
    if (GZ_PAY_RULE(GZ_PAY_RULE_NODE_CAP)) CHECK(code == GZ_PAY_F_INCORRECT_CLTV_EXPIRY && limit == 0);
    else CHECK(code == 0 && limit == GZ_PAY_CLTV_MAX - 76u);
}

/* ---- D-273-2 (tentative, Slice 5 piece 2): the member bounds quote_expiry ---- */

static void quote_expiry_bound_d273_2(void)
{
    gz_pay_chan_t c = chan_at(2);
    gz_pw_issued_t iss = host_quote(&c, RFL, 184), x;
    gz_pw_pay_t p;
    gz_pay_invoice_t inv = invoice();
    /* the host's own quote: now + 60 */
    CHECK(member_with(&iss.q, 500000, 0, &p) == GZ_PAY_WHY_NONE);
    /* at now + QUOTE_TTL + 30 s: accepted (a wallet clock 30 s behind) */
    x = iss;
    x.q.quote_expiry = NOW + GZ_PW_QUOTE_TTL + GZ_PW_CLOCK_SLACK_S;
    quote_signed_by(host_sec, &x.q);
    CHECK(member_with(&x.q, 500000, 0, &p) == GZ_PAY_WHY_NONE && p.amt_in_msat == 50110000u);
    /* one second more, or a year: refused, nothing paid */
    x.q.quote_expiry++;
    quote_signed_by(host_sec, &x.q);
    CHECK(member_with(&x.q, 500000, 0, &p) == GZ_PW_WHY_QUOTE_MISMATCH && p.amt_in_msat == 0);
    x.q.quote_expiry = NOW + 31536000u;
    quote_signed_by(host_sec, &x.q);
    CHECK(member_with(&x.q, 500000, 0, &p) == GZ_PW_WHY_QUOTE_MISMATCH && p.amt_in_msat == 0);
    /* the wallet's clock 31 s behind the host's: refused; 30 s behind: accepted */
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW - 31u, &p) ==
          GZ_PW_WHY_QUOTE_MISMATCH);
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW - 30u, &p) ==
          GZ_PAY_WHY_NONE);
    /* a clock at the top of 64 bits: refused, not wrapped */
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, UINT64_MAX - 80u, &p) ==
          GZ_PW_WHY_QUOTE_EXPIRED);
    x = iss;
    x.q.quote_expiry = UINT64_MAX;
    quote_signed_by(host_sec, &x.q);
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &x.q, 500000, 100000000, 0, TIP, UINT64_MAX - 80u, &p) ==
          GZ_PW_WHY_QUOTE_MISMATCH);
}

/* ---- SIM-W15: the deltas follow the member's depth (PW-1) ---- */

static void sim_w15_depths(void)
{
    static const struct { uint32_t d, c_m, d_in, d_pay, h_in; } t[] = {
        /* c_m since I-2 (PM-2, fix round 1): (n + 1)·A + (B − 1) + M_host + 2A,
         * at signet's constants the value before I-2 (M = M_host + A) */
        {1, 52, 46, 70, TIP + 208u + 46u + 3u},
        {2, 58, 52, 76, TIP + 263u},
        {3, 64, 58, 82, TIP + 208u + 58u + 3u},
    };
    size_t i;
    for (i = 0; i < sizeof t / sizeof t[0]; i++) {
        gz_pay_chan_t c = chan_at(t[i].d);
        gz_pay_invoice_t inv = invoice();
        gz_pw_issued_t iss = host_quote(&c, RFL, 184);
        gz_pw_pay_t p;
        gz_pw_add_t add;
        ledger_t L;
        uint32_t limit;
        CHECK(gz_pay_invoice_c(c.n, c.A, c.B, c.M_host) == t[i].c_m);
        CHECK(gz_pay_in_delta(c.n, c.A, c.B, c.M_host) == t[i].d_in);
        CHECK(gz_pw_pay_delta(c.n, c.A, c.B, c.M_host, K_OUT) == t[i].d_pay);
        CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW, &p) == GZ_PAY_WHY_NONE);
        CHECK(p.h_in == t[i].h_in && p.outgoing_cltv == TIP + 211u);
        add = add_of(&p);
        CHECK(gz_pw_host_check(&c, &iss, 0, 0, &add, K_OUT, TIP, TIP, NOW, &limit) == 0);
        CHECK(limit == 187 && TIP + limit == p.h_in - t[i].d_pay);
        /* the route at the whole limit, the public hop claiming at the last block */
        node_pays(&L, 0, limit, RFL, ROUTE_FEE, limit, TIP);
        settle(&L, &c, p.h_in, p.amt_in_msat, K_OUT - 1u);
        CHECK(host_net(&L) == 68000 && L.member == -50110000);
    }
}

/* ---- SIM-W17 at the quote: K_out in the node's limit (PW-D12) ---- */

static void sim_w17_k_out(void)
{
    gz_pay_chan_t c = chan_at(2);
    gz_pay_invoice_t inv = invoice();
    gz_pw_issued_t iss = host_quote(&c, RFL, 184);
    gz_pw_pay_t p;
    gz_pw_add_t add;
    ledger_t L;
    uint32_t limit;
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW, &p) == GZ_PAY_WHY_NONE);
    add = add_of(&p);
    CHECK(gz_pw_host_check(&c, &iss, 0, 0, &add, K_OUT, TIP, TIP, NOW, &limit) == 0);
    /* the route takes the whole limit; the public payee claims on chain K_out − 1
     * blocks after the node's expiry; the member is silent */
    node_pays(&L, 0, limit, RFL, ROUTE_FEE, limit, TIP);
    settle(&L, &c, p.h_in, p.amt_in_msat, K_OUT - 1u);
    if (GZ_PAY_RULE(GZ_PAY_RULE_PAY_DELTA)) {
        CHECK(limit == 187 && L.node_expiry == p.h_in - 76u);
        CHECK(L.member == -50110000 && L.host == 50110000 && host_net(&L) == 68000);
    } else {
        /* Δ_pay = Δ_in: the secret comes too late, the member reclaims 50,110
         * at h_in, the node has paid 50,042: the host's loss */
        CHECK(limit == 211 && L.node_expiry == p.h_in - 52u);
        CHECK(L.member == 0 && L.host == 0 && host_net(&L) == -50042000);
    }
}

/* ---- SIM-W18: the node's tip against the host's (HN-7a) ---- */

static void sim_w18_tips(void)
{
    gz_pay_chan_t c = chan_at(2);
    gz_pay_invoice_t inv = invoice();
    gz_pw_issued_t iss = host_quote(&c, RFL, 184);
    gz_pw_pay_t p;
    gz_pw_add_t add;
    ledger_t L;
    uint32_t limit;
    uint16_t code;
    CHECK(gz_pw_quote_check(ctx, &c, chan_id, &inv, &iss.q, 500000, 100000000, 0, TIP, NOW, &p) == GZ_PAY_WHY_NONE);
    add = add_of(&p);
    /* the node 2 ahead: counted from its tip */
    code = gz_pw_host_check(&c, &iss, 0, 0, &add, K_OUT, TIP, TIP + 2u, NOW, &limit);
    node_pays(&L, code, limit, RFL, ROUTE_FEE, limit, TIP + 2u);
    settle(&L, &c, p.h_in, p.amt_in_msat, K_OUT - 1u);
    if (GZ_PAY_RULE(GZ_PAY_RULE_NODE_TIP)) {
        CHECK(code == 0 && limit == 185 && L.node_expiry == p.h_in - 76u);
        CHECK(host_net(&L) == 68000);
    } else {
        /* counted from the host's tip: the node's expiry 2 blocks after
         * h_in − Δ_pay, the late claim past h_in − Δ_in: the host's loss */
        CHECK(code == 0 && limit == 187 && L.node_expiry == p.h_in - 76u + 2u);
        CHECK(host_net(&L) == -50042000 && L.member == 0);
    }
    /* the node 2 behind: counted from the host's tip, its expiry earlier */
    CHECK(gz_pw_host_check(&c, &iss, 0, 0, &add, K_OUT, TIP, TIP - 2u, NOW, &limit) == 0 && limit == 187);
    node_pays(&L, 0, limit, RFL, ROUTE_FEE, limit, TIP - 2u);
    settle(&L, &c, p.h_in, p.amt_in_msat, K_OUT - 1u);
    CHECK(L.node_expiry == p.h_in - 78u && host_net(&L) == 68000);
    /* 3 ahead or 3 behind: refused (node_unready), failed back, nothing paid */
    CHECK(gz_pw_host_check(&c, &iss, 0, 0, &add, K_OUT, TIP, TIP + 3u, NOW, &limit) == GZ_PW_F_TEMPORARY_NODE_FAILURE &&
          limit == 0);
    CHECK(gz_pw_host_check(&c, &iss, 0, 0, &add, K_OUT, TIP, TIP - 3u, NOW, &limit) == GZ_PW_F_TEMPORARY_NODE_FAILURE);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    CHECK(ctx != NULL);
    CHECK(unhex(HOST_SEC, host_sec, 32) && unhex(OTHER_SEC, other_sec, 32) && unhex(NODE_PUB, node_id, 33));
    CHECK(unhex(CHAN_ID, chan_id, 32) && unhex(QUOTE_ID, quote_id, 32) && unhex(PAY_HASH, pay_hash, 32));
    /* every test with every rule on; a rule-off build runs the tests of its
     * rule, which then assert the loss (rule 19 moves every node limit, so the
     * others' exact figures do not hold there) */
#define FOR_RULES(a, b) (GZ_PAY_RULE_OFF == 0 || GZ_PAY_RULE_OFF == (a) || GZ_PAY_RULE_OFF == (b))
    if (FOR_RULES(0, 0)) {
        RUN_COUNTED(vector_pw_v1);
        RUN_COUNTED(sim_w1);
        RUN_COUNTED(sim_w19_undersized_budget);
        RUN_COUNTED(member_edges);
        RUN_COUNTED(sim_w15_depths);
        RUN_COUNTED(overflow_guards);
        RUN_COUNTED(quote_expiry_bound_d273_2);
    }
    if (FOR_RULES(GZ_PAY_RULE_NODE_CAP, 0)) RUN_COUNTED(node_cap_d273_1);
    if (FOR_RULES(GZ_PAY_RULE_QUOTE_SIG, GZ_PAY_RULE_QUOTE_FEE) || FOR_RULES(GZ_PAY_RULE_QUOTE_TOTAL, 0))
        RUN_COUNTED(sim_w11);
    if (FOR_RULES(GZ_PAY_RULE_STOP_PAYER, GZ_PAY_RULE_QUOTE_AMT)) RUN_COUNTED(sim_w12_host_checks);
    if (FOR_RULES(GZ_PAY_RULE_PAY_DELTA, 0)) RUN_COUNTED(sim_w17_k_out);
    if (FOR_RULES(GZ_PAY_RULE_NODE_TIP, 0)) RUN_COUNTED(sim_w18_tips);
    secp256k1_context_destroy(ctx);
    return check_done();
}

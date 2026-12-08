/* The funding engine's needs of the wallet (step P4.5): the unsigned bytes
 * and spent outputs of a built funding, the spend-back, and H11's coin that
 * must be spent. */
#include <stdio.h>
#include <string.h>
#include "gazpacho/wallet_tx.h"

static int fails;
#define MAXF UINT64_C(1000000)   /* a spend-back's fee ceiling the tests' fees stay under */
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static secp256k1_context *ctx;
static gzw_xprv master;
static gzt_coin coins[3];
static uint8_t factory[34];

static void setup(void)
{
    static const uint64_t amounts[3] = {300000, 200000, 5000};
    uint8_t seed[32];
    memset(seed, 0x42, 32);
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    CHECK(gzw_bip32_master(ctx, seed, 32, &master, NULL));
    for (int i = 0; i < 3; i++) {
        gzw_bip86_output o;
        CHECK(gzw_bip86_output_from_master(ctx, &master, GZW_NET_SIGNET, 0, 0, (uint32_t)i, &o, NULL));
        memset(coins[i].txid, 0x10 + i, 32);
        coins[i].vout = (uint32_t)i;
        coins[i].amount = amounts[i];
        coins[i].index = (uint32_t)i;
        memcpy(coins[i].script, o.script_pubkey, 34);
    }
    factory[0] = 0x51;
    factory[1] = 0x20;
    memset(factory + 2, 0xab, 32);
}

static gzt_funding_request request(uint64_t amount)
{
    gzt_funding_request r;
    memset(&r, 0, sizeof r);
    r.net = GZT_NET_SIGNET;
    r.funding_script = factory;
    r.funding_script_len = 34;
    r.amount = amount;
    r.change_index = 50;
    r.fee.rate.sat_per_kvb = 100;
    r.fee.ceiling.sat_per_kvb = 1000;
    return r;
}

static const gzt_feerate NO_RATE = {0};

/* Every signing of a funding in this file, through one call (the signer
 * boundary's count, tools/signer-boundary-allowed.txt). */
static gzt_err released(gzt_funding *f, const uint8_t txid[32], const uint8_t aux[32], uint8_t *out, size_t cap,
                        size_t *n)
{
    return gzt_funding_release(ctx, &master, f, txid, aux, out, cap, n);
}

static void test_unsigned_and_prevouts(void)
{
    static gzt_funding f;
    gzt_funding_request r = request(100000);
    uint8_t aux[32], tx[GZT_MAX_TX_BYTES], script[64], txid[32];
    size_t len, sl;
    uint64_t amt;
    gzt_tx parsed;
    memset(aux, 1, 32);
    CHECK(gzt_funding_unsigned(&f, tx, sizeof tx, &len) == GZT_ERR_STATE);   /* not built */
    CHECK(gzt_funding_build(ctx, &master, &r, coins, 3, aux, &f) == GZT_OK);
    CHECK(gzt_funding_unsigned(&f, tx, sizeof tx, &len) == GZT_OK);
    CHECK(gzt_tx_parse(tx, len, &parsed) == GZT_OK && gzt_tx_txid(&parsed, txid) == GZT_OK);
    CHECK(memcmp(txid, f.info.txid, 32) == 0 && parsed.n_in == 1 && parsed.in[0].witness_count == 0);
    CHECK(memcmp(parsed.in[0].prev_txid, coins[0].txid, 32) == 0);   /* the largest coin first */
    CHECK(gzt_funding_unsigned(&f, tx, 10, &len) == GZT_ERR_BUFFER);
    CHECK(gzt_funding_prevout(&f, 0, &amt, script, sizeof script, &sl) == GZT_OK && amt == 300000 && sl == 34);
    CHECK(memcmp(script, coins[0].script, 34) == 0);
    CHECK(gzt_funding_prevout(&f, 1, &amt, script, sizeof script, &sl) == GZT_ERR_ARG);
    CHECK(gzt_funding_prevout(&f, 0, &amt, script, 10, &sl) == GZT_ERR_BUFFER);
    gzt_funding_wipe(&f);
}

static void test_must_spend(void)
{
    static gzt_funding f, g;
    gzt_funding_request r = request(100000);
    uint8_t aux[32], tx[GZT_MAX_TX_BYTES];
    size_t len;
    gzt_tx parsed;
    memset(aux, 1, 32);
    /* The smallest coin must be spent: it is input 0, with another to pay. */
    r.must_spend = 1;
    memcpy(r.must_txid, coins[2].txid, 32);
    r.must_vout = coins[2].vout;
    CHECK(gzt_funding_build(ctx, &master, &r, coins, 3, aux, &f) == GZT_OK);
    CHECK(gzt_funding_unsigned(&f, tx, sizeof tx, &len) == GZT_OK && gzt_tx_parse(tx, len, &parsed) == GZT_OK);
    CHECK(parsed.n_in == 2 && memcmp(parsed.in[0].prev_txid, coins[2].txid, 32) == 0 && parsed.in[0].prev_vout == 2);
    CHECK(memcmp(parsed.in[1].prev_txid, coins[0].txid, 32) == 0);
    {
        /* It can be signed. */
        uint8_t out[GZT_MAX_TX_BYTES];
        size_t n;
        CHECK(released(&f, f.info.txid, aux, out, sizeof out, &n) == GZT_OK);
    }
    /* The largest must be spent: alone, as without the rule. */
    memcpy(r.must_txid, coins[0].txid, 32);
    r.must_vout = 0;
    CHECK(gzt_funding_build(ctx, &master, &r, coins, 3, aux, &g) == GZT_OK && g.info.selection.n_selected == 1);
    /* Not offered. */
    r.must_vout = 7;
    CHECK(gzt_funding_build(ctx, &master, &r, coins, 3, aux, &g) == GZT_ERR_ARG);
    /* Cannot pay with it. */
    r = request(600000);
    r.must_spend = 1;
    memcpy(r.must_txid, coins[2].txid, 32);
    r.must_vout = 2;
    CHECK(gzt_funding_build(ctx, &master, &r, coins, 3, aux, &g) == GZT_ERR_FUNDS);
    gzt_funding_wipe(&f);
}

static void test_spend_back(void)
{
    static gzt_funding f;
    gzt_funding_request r = request(100000);
    uint8_t aux[32], out[GZT_MAX_TX_BYTES];
    size_t n;
    gzt_tx parsed;
    gzw_bip86_output dest;
    uint64_t w, vs;
    memset(aux, 1, 32);
    CHECK(gzw_bip86_output_from_master(ctx, &master, GZW_NET_SIGNET, 0, 1, 2000, &dest, NULL));
    CHECK(gzt_funding_spend_back(ctx, &master, &f, 0, dest.script_pubkey, 34, 12, MAXF, aux, out, sizeof out, &n) == GZT_ERR_STATE);
    CHECK(gzt_funding_build(ctx, &master, &r, coins, 3, aux, &f) == GZT_OK);
    CHECK(gzt_funding_spend_back(ctx, &master, &f, 0, dest.script_pubkey, 34, 12, MAXF, aux, out, sizeof out, &n) == GZT_OK);
    CHECK(gzt_tx_parse(out, n, &parsed) == GZT_OK && parsed.n_in == 1 && parsed.n_out == 1);
    CHECK(memcmp(parsed.in[0].prev_txid, coins[0].txid, 32) == 0 && parsed.in[0].prev_vout == 0);
    CHECK(parsed.out[0].value == 300000 - 12 && parsed.in[0].witness_count == 1 && parsed.in[0].witness[0].len == 64);
    CHECK(parsed.in[0].sequence == 0xfffffffdu && parsed.version == 2);
    CHECK(gzt_tx_weight(&parsed, &w, &vs) == GZT_OK && vs == 111);
    /* Never to the factory, never below dust, never past the inputs. */
    CHECK(gzt_funding_spend_back(ctx, &master, &f, 0, factory, 34, 12, MAXF, aux, out, sizeof out, &n) == GZT_ERR_SCRIPT);
    CHECK(gzt_funding_spend_back(ctx, &master, &f, 0, dest.script_pubkey, 34, 300000 - 100, MAXF, aux, out, sizeof out, &n) ==
          GZT_ERR_DUST);
    CHECK(gzt_funding_spend_back(ctx, &master, &f, 1, dest.script_pubkey, 34, 12, MAXF, aux, out, sizeof out, &n) == GZT_ERR_ARG);
    CHECK(gzt_funding_spend_back(ctx, &master, &f, 0, dest.script_pubkey, 34, 12, MAXF, aux, out, 20, &n) == GZT_ERR_BUFFER);
    /* A fee above the input, and a destination that is not a witness program. */
    CHECK(gzt_funding_spend_back(ctx, &master, &f, 0, dest.script_pubkey, 34, 300001, MAXF, aux, out, sizeof out, &n) ==
          GZT_ERR_DUST);
    {
        uint8_t p2pkh[25] = {0x76, 0xa9, 0x14};
        p2pkh[23] = 0x88;
        p2pkh[24] = 0xac;
        CHECK(gzt_funding_spend_back(ctx, &master, &f, 0, p2pkh, 25, 12, MAXF, aux, out, sizeof out, &n) == GZT_ERR_SCRIPT);
    }
    gzt_funding_wipe(&f);
}

/* require_change: a selection that would leave no change takes another
 * coin; with none to take, GZT_ERR_FUNDS. */
static void test_require_change(void)
{
    static gzt_funding f, g, h;
    gzt_funding_request r = request(300000 - 62);
    uint8_t aux[32];
    memset(aux, 1, 32);
    CHECK(gzt_funding_build(ctx, &master, &r, coins, 3, aux, &f) == GZT_OK);
    CHECK(f.info.selection.n_selected == 1 && !f.info.has_change);   /* without it: no change */
    r.require_change = 1;
    CHECK(gzt_funding_build(ctx, &master, &r, coins, 3, aux, &g) == GZT_OK);
    CHECK(g.info.selection.n_selected == 2 && g.info.has_change);
    CHECK(gzt_funding_build(ctx, &master, &r, coins, 1, aux, &h) == GZT_ERR_FUNDS);
    gzt_funding_wipe(&f);
    gzt_funding_wipe(&g);
}

/* must_spend: the coin is not selected a second time when the selection
 * reaches its own place; and with more than 64 coins offered. */
static void test_must_reach(void)
{
    static gzt_funding f, g;
    static gzt_coin many[70];
    static gzt_tx parsed;
    gzt_funding_request r = request(400000);
    uint8_t aux[32], tx[GZT_MAX_TX_BYTES];
    size_t len;
    memset(aux, 1, 32);
    r.must_spend = 1;
    memcpy(r.must_txid, coins[0].txid, 32);   /* the largest, and two coins needed */
    r.must_vout = coins[0].vout;
    CHECK(gzt_funding_build(ctx, &master, &r, coins, 3, aux, &f) == GZT_OK);
    CHECK(gzt_funding_unsigned(&f, tx, sizeof tx, &len) == GZT_OK && gzt_tx_parse(tx, len, &parsed) == GZT_OK);
    CHECK(parsed.n_in == 2 && memcmp(parsed.in[0].prev_txid, coins[0].txid, 32) == 0 &&
          memcmp(parsed.in[1].prev_txid, coins[1].txid, 32) == 0);
    gzt_funding_wipe(&f);
    for (int i = 0; i < 70; i++) {
        gzw_bip86_output o;
        CHECK(gzw_bip86_output_from_master(ctx, &master, GZW_NET_SIGNET, 0, 0, (uint32_t)(10 + i), &o, NULL));
        memset(many[i].txid, 0x70, 32);
        many[i].txid[0] = (uint8_t)i;
        many[i].vout = (uint32_t)i;
        many[i].amount = i == 69 ? 1000 : 10000;   /* the must coin the smallest, past the best 64 */
        many[i].index = (uint32_t)(10 + i);
        memcpy(many[i].script, o.script_pubkey, 34);
    }
    r = request(50000);
    r.must_spend = 1;
    memcpy(r.must_txid, many[69].txid, 32);
    r.must_vout = 69;
    CHECK(gzt_funding_build(ctx, &master, &r, many, 70, aux, &g) == GZT_OK);
    CHECK(gzt_funding_unsigned(&g, tx, sizeof tx, &len) == GZT_OK && gzt_tx_parse(tx, len, &parsed) == GZT_OK);
    CHECK(parsed.n_in >= 2 && memcmp(parsed.in[0].prev_txid, many[69].txid, 32) == 0 && parsed.in[0].prev_vout == 69);
    for (uint32_t i = 1; i < parsed.n_in; i++) CHECK(parsed.in[i].prev_vout != 69);
    gzt_funding_wipe(&g);
    {
        /* Two coins with the same vout: the one named by txid and vout. */
        static gzt_coin two[3];
        static gzt_funding h;
        memcpy(two, coins, sizeof two);
        two[1].vout = 0;   /* coins 0 and 1 now share vout 0 */
        r = request(50000);
        r.must_spend = 1;
        memcpy(r.must_txid, two[0].txid, 32);
        r.must_vout = 0;
        CHECK(gzt_funding_build(ctx, &master, &r, two, 3, aux, &h) == GZT_OK);
        CHECK(gzt_funding_unsigned(&h, tx, sizeof tx, &len) == GZT_OK && gzt_tx_parse(tx, len, &parsed) == GZT_OK);
        CHECK(memcmp(parsed.in[0].prev_txid, two[0].txid, 32) == 0 && parsed.in[0].prev_vout == 0);
        gzt_funding_wipe(&h);
    }
}

/* The build and its dry run agree (review of PR 80, M-1, M-2; Slice 1.5 P9):
 * the same answer, and on success the same inputs, fee and change. Through
 * the real builder, on the same coins. The dry run has no must-spend input,
 * so a request with one is built only. f keeps the funding (wiped by the
 * caller) when the build succeeds. */
static gzt_err built_as_planned(const gzt_coin *cs, size_t n, const gzt_funding_request *r, gzt_err want,
                                gzt_funding *f)
{
    gzt_selection sel;
    uint8_t aux[32];
    gzt_err built, dry;
    memset(aux, 3, 32);
    built = gzt_funding_build(ctx, &master, r, cs, n, aux, f);
    CHECK(built == want);
    if (r->must_spend) return built;
    dry = gzt_funding_can_plan_handle(cs, n, r->amount, r->fee, r->require_change, r->handle_rate, &sel);
    if (!r->prefer_change && r->require_change && !r->handle_rate.sat_per_kvb)   /* the older dry run */
        dry = gzt_funding_can_plan(cs, n, r->amount, r->fee, &sel);
    if (!r->prefer_change && !r->require_change)  /* neither: the plain selection */
        dry = gzt_select_coins(cs, n, r->funding_script, r->funding_script_len, r->amount, r->fee, &sel);
    CHECK(dry == want);
    if (built == GZT_OK && dry == GZT_OK) {
        CHECK(sel.n_selected == f->info.selection.n_selected && sel.fee == f->info.fee);
        CHECK(sel.has_change == f->info.has_change && sel.change == f->info.change);
        CHECK(!f->info.has_change || f->info.change >= 330);
    }
    return built;
}

/* gzt_funding_can_plan answers what gzt_funding_build with require_change does */
static void agree(const gzt_coin *cs, size_t n, uint64_t amount, gzt_err want)
{
    static gzt_funding f;
    gzt_funding_request r = request(amount);
    r.require_change = 1;
    if (built_as_planned(cs, n, &r, want, &f) == GZT_OK) {
        CHECK(f.info.has_change);
        gzt_funding_wipe(&f);
    }
}

static void test_can_plan(void)
{
    static gzt_funding f;
    static gzt_coin many[100];
    gzt_funding_request r = request(200000);
    uint8_t aux[32], p2tr[34];
    uint64_t exact;
    memset(aux, 2, 32);
    memset(p2tr, 0, sizeof p2tr);
    p2tr[0] = 0x51;
    p2tr[1] = 0x20;
    CHECK(gzt_dust_limit(p2tr, 34) == 330);   /* GZ_FUND_CHANGE_DUST (core/funding) */
    /* One coin of 300,000: find the amount that leaves exactly 330 of change */
    r.require_change = 1;
    CHECK(gzt_funding_build(ctx, &master, &r, coins, 1, aux, &f) == GZT_OK && f.info.has_change);
    exact = 200000 + f.info.change - 330;
    gzt_funding_wipe(&f);
    agree(coins, 1, exact, GZT_OK);            /* change exactly 330: enough */
    agree(coins, 1, exact + 1, GZT_ERR_FUNDS); /* change 329: the wallet refuses, so must the check */
    agree(coins, 1, 300000, GZT_ERR_FUNDS);    /* the coin alone, no fee: short */
    /* with all three coins, the next coin is taken instead */
    agree(coins, 3, exact + 1, GZT_OK);
    /* no coins: short, not an argument error */
    {
        gzt_selection sel;
        CHECK(gzt_funding_can_plan(coins, 0, 1000, r.fee, &sel) == GZT_ERR_FUNDS);
    }
    /* Many small coins: 100 of 2,000 sat. The 64 largest hold 128,000. */
    for (int i = 0; i < 100; i++) {
        gzw_bip86_output o;
        CHECK(gzw_bip86_output_from_master(ctx, &master, GZW_NET_SIGNET, 0, 0, (uint32_t)(100 + i), &o, NULL));
        memset(many[i].txid, 0x60, 32);
        many[i].txid[0] = (uint8_t)i;
        many[i].vout = 0;
        many[i].amount = 2000;
        many[i].index = (uint32_t)(100 + i);
        memcpy(many[i].script, o.script_pubkey, 34);
    }
    agree(many, 100, 120000, GZT_OK);          /* within 64 inputs */
    agree(many, 100, 150000, GZT_ERR_LIMIT);   /* the sum (200,000) is enough; 64 coins are not */
}

/* prefer_change (owner decision 17c, item 1; Slice 1.5 P9): change when any
 * selection can leave it, taking another coin for it, and a funding without
 * change only when none can; require_change wins over it. The dry run with
 * the same choice answers what the build does. */
static void test_prefer_change(void)
{
    static gzt_funding f, g, h, k;
    gzt_funding_request r = request(300000 - 62);
    gzt_selection sel;
    uint8_t tx[GZT_MAX_TX_BYTES];
    size_t len;
    gzt_tx parsed;
    r.prefer_change = 1;
    /* three coins: the second is taken for the change, as require_change does */
    CHECK(built_as_planned(coins, 3, &r, GZT_OK, &f) == GZT_OK);
    CHECK(f.info.selection.n_selected == 2 && f.info.has_change && f.info.change >= 330);
    CHECK(f.info.change == 300000 + 200000 - (300000 - 62) - f.info.fee);
    /* one coin: no selection leaves change, so the funding has none, one
     * output, and pays what is left as its fee (62 sat, under the ceiling) */
    CHECK(built_as_planned(coins, 1, &r, GZT_OK, &g) == GZT_OK);
    CHECK(g.info.selection.n_selected == 1 && !g.info.has_change && g.info.change == 0 && g.info.fee == 62);
    CHECK(gzt_funding_unsigned(&g, tx, sizeof tx, &len) == GZT_OK && gzt_tx_parse(tx, len, &parsed) == GZT_OK);
    CHECK(parsed.n_out == 1 && parsed.out[0].value == 300000 - 62 && memcmp(parsed.out[0].script, factory, 34) == 0);
    {   /* and it is signed: one input, the one output, the same txid (R2-M1, review B of PR 156) */
        static uint8_t out[GZT_MAX_TX_BYTES];
        uint8_t aux[32], id[32];
        size_t n;
        gzt_tx st;
        memset(aux, 1, 32);
        CHECK(released(&g, g.info.txid, aux, out, sizeof out, &n) == GZT_OK);
        CHECK(gzt_tx_parse(out, n, &st) == GZT_OK && st.n_in == 1 && st.n_out == 1 &&
              st.out[0].value == 300000 - 62 && memcmp(st.out[0].script, factory, 34) == 0);
        CHECK(memcmp(st.in[0].prev_txid, coins[0].txid, 32) == 0 && st.in[0].prev_vout == coins[0].vout);
        CHECK(gzt_tx_txid(&st, id) == GZT_OK && memcmp(id, g.info.txid, 32) == 0);
    }
    /* required: one coin is short, in the build and in both dry runs */
    r.require_change = 1;
    CHECK(built_as_planned(coins, 1, &r, GZT_ERR_FUNDS, &h) == GZT_ERR_FUNDS);
    CHECK(gzt_funding_can_plan(coins, 1, 300000 - 62, r.fee, &sel) == GZT_ERR_FUNDS);
    /* not preferred, not required: the first selection that pays, without change (as before) */
    r.require_change = 0;
    r.prefer_change = 0;
    CHECK(built_as_planned(coins, 3, &r, GZT_OK, &h) == GZT_OK && h.info.selection.n_selected == 1 &&
          !h.info.has_change);
    gzt_funding_wipe(&h);
    /* preferred, one coin, and what is left above the fee ceiling: change */
    r = request(300000 - 2000);   /* 2,000 sat left over; the ceiling pays 111 vB x 1 sat/vB */
    r.prefer_change = 1;
    CHECK(built_as_planned(coins, 1, &r, GZT_OK, &k) == GZT_OK && k.info.has_change);
    gzt_funding_wipe(&k);
    /* 300 left: change would be below dust, the fee above the ceiling: refused */
    r = request(300000 - 300);
    r.prefer_change = 1;
    CHECK(built_as_planned(coins, 1, &r, GZT_ERR_FEE_CEILING, &k) == GZT_ERR_FEE_CEILING);
    /* no coins is short, not an argument error; no answer slot is an argument error */
    CHECK(gzt_funding_can_plan_handle(coins, 0, 1000, r.fee, 0, NO_RATE, &sel) == GZT_ERR_FUNDS);
    CHECK(gzt_funding_can_plan_handle(coins, 0, 1000, r.fee, 1, NO_RATE, &sel) == GZT_ERR_FUNDS);
    CHECK(gzt_funding_can_plan_handle(coins, 3, 1000, r.fee, 0, NO_RATE, NULL) == GZT_ERR_ARG);
    CHECK(gzt_funding_can_plan_handle(coins, 0, 1000, r.fee, 0, NO_RATE, NULL) == GZT_ERR_ARG);
    memset(&sel, 0xff, sizeof sel);   /* the answer is cleared when short of coins */
    CHECK(gzt_funding_can_plan_handle(coins, 0, 1000, r.fee, 0, NO_RATE, &sel) == GZT_ERR_FUNDS);
    CHECK(sel.n_selected == 0 && sel.fee == 0 && sel.has_change == 0 && sel.change == 0 && sel.total_in == 0);
    /* with the must-spend coin first, change from the next coin */
    r = request(4000);
    r.prefer_change = 1;
    r.must_spend = 1;
    memcpy(r.must_txid, coins[2].txid, 32);
    r.must_vout = coins[2].vout;
    CHECK(built_as_planned(coins, 3, &r, GZT_OK, &k) == GZT_OK && k.info.has_change &&
          k.info.selection.selected[0] == 2);
    gzt_funding_wipe(&f);
    gzt_funding_wipe(&g);
    gzt_funding_wipe(&k);
}

/* P97-3 (review B of PR 97): a funding built before a restart, held again
 * from its unsigned bytes, its spent outputs and their key paths: the same
 * txid, fee and size, and it can be signed and spent back from; a wrong
 * change index, key path or amount is refused. */
static void test_adopt(void)
{
    static gzt_funding f, g;
    gzt_funding_request r = request(100000);
    uint8_t aux[32], tx[GZT_MAX_TX_BYTES];
    static uint8_t out[GZT_MAX_TX_BYTES], out2[GZT_MAX_TX_BYTES];
    size_t len, n = 0, n2 = 0, ni;
    gzt_adopt_input in[GZT_MAX_INPUTS];
    gzw_bip86_output dest;
    gzt_feerate ceil = {1000};   /* 1 sat/vB */
    memset(aux, 1, 32);
    r.require_change = 1;
    CHECK(gzt_funding_build(ctx, &master, &r, coins, 3, aux, &f) == GZT_OK);
    CHECK(gzt_funding_unsigned(&f, tx, sizeof tx, &len) == GZT_OK);
    ni = f.info.selection.n_selected;
    for (size_t i = 0; i < ni; i++) {
        const gzt_coin *c = &coins[f.info.selection.selected[i]];
        in[i].amount = c->amount;
        in[i].script = c->script;
        in[i].script_len = 34;
        in[i].change = c->change;
        in[i].index = c->index;
    }
    CHECK(gzt_funding_adopt(ctx, &master, GZT_NET_SIGNET, 0, tx, len, in, ni, 50, ceil, aux, &g) == GZT_OK);
    CHECK(memcmp(g.info.txid, f.info.txid, 32) == 0 && g.info.fee == f.info.fee && g.info.vsize == f.info.vsize);
    CHECK(g.info.amount == 100000 && g.info.has_change && g.info.change == f.info.change && g.info.change_index == 50);
    CHECK(released(&g, f.info.txid, aux, out, sizeof out, &n) == GZT_OK);
    CHECK(released(&f, f.info.txid, aux, out2, sizeof out2, &n2) == GZT_OK);
    CHECK(n == n2 && memcmp(out, out2, n) == 0);   /* the same signed funding */
    CHECK(gzw_bip86_output_from_master(ctx, &master, GZW_NET_SIGNET, 0, 1, 2000, &dest, NULL));
    CHECK(gzt_funding_spend_back(ctx, &master, &g, 0, dest.script_pubkey, 34, 12, MAXF, aux, out, sizeof out, &n) == GZT_OK);
    /* refused: the change is not at that index; a key path that is not the
     * input's; an input worth less than the outputs; inputs miscounted */
    CHECK(gzt_funding_adopt(ctx, &master, GZT_NET_SIGNET, 0, tx, len, in, ni, 51, ceil, aux, &g) == GZT_ERR_KEY);
    in[0].index ^= 1;
    CHECK(gzt_funding_adopt(ctx, &master, GZT_NET_SIGNET, 0, tx, len, in, ni, 50, ceil, aux, &g) == GZT_ERR_KEY);
    in[0].index ^= 1;
    in[0].amount = 1;
    CHECK(gzt_funding_adopt(ctx, &master, GZT_NET_SIGNET, 0, tx, len, in, ni, 50, ceil, aux, &g) == GZT_ERR_ARG);
    in[0].amount = coins[f.info.selection.selected[0]].amount;
    CHECK(gzt_funding_adopt(ctx, &master, GZT_NET_SIGNET, 0, tx, len, in, ni + 1, 50, ceil, aux, &g) == GZT_ERR_ARG);
    CHECK(g.priv_state == 0);   /* wiped on failure */
    gzt_funding_wipe(&f);
    gzt_funding_wipe(&g);
}

/* The boundary review of PR 101: a funding whose journaled bytes were changed
 * to pay a dear fee (its change lowered) is refused before anything is
 * signed, and nothing is held. */
/* The speed-up handle's least change (H16; review B of PR 156, M-1): change a
 * one-input, one-output child can spend whole, lifting the funding and itself
 * to the handle rate and keeping 330. A wanted handle takes another coin for
 * it; with none, the change left is the coins' own, and it is no handle. */
static void test_handle_min(void)
{
    static gzt_funding f;
    gzt_feerate r1 = {1000}, r10 = {10000}, bad = {GZT_FEERATE_MAX_SAT_PER_KVB + 1};
    gzt_funding_request r;
    gzt_selection sel;
    uint64_t least;
    CHECK(gzt_funding_child_vsize() == 111);
    /* 330 + fee(r, funding + 111) - the funding's fee, never below 330 */
    CHECK(gzt_funding_handle_min(r1, 154, 16) == 330 + 265 - 16);
    CHECK(gzt_funding_handle_min(r10, 154, 16) == 330 + 2650 - 16);
    CHECK(gzt_funding_handle_min(r1, 154, 265) == 330);       /* the funding pays the package already */
    CHECK(gzt_funding_handle_min(r1, 154, 100000) == 330);
    CHECK(gzt_funding_handle_min(r1, 154, 264) == 331);
    CHECK(gzt_funding_handle_min(NO_RATE, 154, 16) == 330);
    CHECK(gzt_funding_handle_min(bad, 154, 16) == UINT64_MAX);
    CHECK(gzt_funding_handle_min(r1, 1000001, 16) == UINT64_MAX);
    CHECK(gzt_funding_handle_min(r1, 1000000 - 111, 0) == 330 + 1000000);
    CHECK(gzt_funding_handle_min(r1, 1000000 - 110, 0) == UINT64_MAX);
    CHECK(gzt_funding_handle_min(r1, UINT64_MAX - 50, 0) == UINT64_MAX);   /* no wrap past the child */
    /* one coin of 300,000 at 0.1 sat/vB: change 578 is below the least (579) at 1 sat/vB */
    least = gzt_funding_handle_min(r1, 154, 16);
    r = request(300000 - 16 - (least - 1));
    r.prefer_change = 1;
    r.handle_rate = r1;
    /* one coin: no handle possible; the change left is the plain selection's, 578 */
    CHECK(built_as_planned(coins, 1, &r, GZT_OK, &f) == GZT_OK && f.info.has_change && f.info.change == least - 1 &&
          f.info.selection.n_selected == 1);
    gzt_funding_wipe(&f);
    /* three coins: the second is taken, for a change that is a handle */
    CHECK(built_as_planned(coins, 3, &r, GZT_OK, &f) == GZT_OK && f.info.selection.n_selected == 2 &&
          f.info.change >= gzt_funding_handle_min(r1, f.info.vsize, f.info.fee));
    CHECK(f.info.change == 300000 + 200000 - r.amount - f.info.fee);
    gzt_funding_wipe(&f);
    /* required: one coin is short of a handle */
    r.require_change = 1;
    CHECK(built_as_planned(coins, 1, &r, GZT_ERR_FUNDS, &f) == GZT_ERR_FUNDS);
    /* exactly the least: a handle with one coin */
    r = request(300000 - 16 - least);
    r.require_change = 1;
    r.handle_rate = r1;
    CHECK(built_as_planned(coins, 1, &r, GZT_OK, &f) == GZT_OK && f.info.change == least && f.info.vsize == 154);
    gzt_funding_wipe(&f);
    /* the rate is read only with prefer or require: without either, change at its dust */
    r = request(300000 - 16 - (least - 1));
    r.handle_rate = r1;
    CHECK(built_as_planned(coins, 1, &r, GZT_OK, &f) == GZT_OK && f.info.has_change && f.info.change == least - 1);
    gzt_funding_wipe(&f);
    /* a rate out of range: no change can be a handle, so a required one is short */
    r = request(1000);
    r.require_change = 1;
    r.handle_rate = bad;
    CHECK(built_as_planned(coins, 3, &r, GZT_ERR_FUNDS, &f) == GZT_ERR_FUNDS);
    /* not required: the selection without that need, change at its dust */
    CHECK(gzt_funding_can_plan_handle(coins, 3, 1000, r.fee, 0, bad, &sel) == GZT_OK && sel.has_change &&
          sel.n_selected == 1);
}

static void test_adopt_fee_ceiling(void)
{
    static gzt_funding f, g;
    gzt_funding_request r = request(100000);
    uint8_t aux[32], tx[GZT_MAX_TX_BYTES];
    static uint8_t out[GZT_MAX_TX_BYTES];
    size_t len, n = 7, ni;
    gzt_adopt_input in[GZT_MAX_INPUTS];
    gzt_feerate ceil = {1000};   /* 1 sat/vB: ten times the plan's rate */
    gzt_tx t;
    memset(aux, 1, 32);
    r.require_change = 1;
    CHECK(gzt_funding_build(ctx, &master, &r, coins, 3, aux, &f) == GZT_OK);
    CHECK(gzt_funding_unsigned(&f, tx, sizeof tx, &len) == GZT_OK);
    ni = f.info.selection.n_selected;
    for (size_t i = 0; i < ni; i++) {
        const gzt_coin *c = &coins[f.info.selection.selected[i]];
        in[i].amount = c->amount;
        in[i].script = c->script;
        in[i].script_len = 34;
        in[i].change = c->change;
        in[i].index = c->index;
    }
    CHECK(gzt_funding_adopt(ctx, &master, GZT_NET_SIGNET, 0, tx, len, in, ni, 50, ceil, aux, &g) == GZT_OK);
    gzt_funding_wipe(&g);
    CHECK(gzt_tx_parse(tx, len, &t) == GZT_OK && t.n_out == 2);
    t.out[1].value -= 50000;   /* the change 50,000 sat lower: the fee 50,000 higher */
    CHECK(gzt_tx_serialize(&t, GZT_SER_NO_WITNESS, tx, sizeof tx, &len) == GZT_OK);
    CHECK(gzt_funding_adopt(ctx, &master, GZT_NET_SIGNET, 0, tx, len, in, ni, 50, ceil, aux, &g) == GZT_ERR_FEE_CEILING);
    CHECK(g.priv_state == 0);   /* nothing held */
    CHECK(released(&g, f.info.txid, aux, out, sizeof out, &n) == GZT_ERR_STATE && n == 0);
    gzt_funding_wipe(&f);
}

/* The boundary re-review of PR 101: adopt fails closed on its ceiling: one of
 * 0 or above GZT_FEERATE_MAX_SAT_PER_KVB is refused, never read as "no limit",
 * and nothing is held. */
static void test_adopt_ceiling_bounds(void)
{
    static gzt_funding f, g;
    gzt_funding_request r = request(100000);
    uint8_t aux[32], tx[GZT_MAX_TX_BYTES];
    size_t len, ni;
    gzt_adopt_input in[GZT_MAX_INPUTS];
    gzt_feerate zero = {0}, huge = {GZT_FEERATE_MAX_SAT_PER_KVB + 1}, top = {GZT_FEERATE_MAX_SAT_PER_KVB};
    memset(aux, 1, 32);
    r.require_change = 1;
    CHECK(gzt_funding_build(ctx, &master, &r, coins, 3, aux, &f) == GZT_OK);
    CHECK(gzt_funding_unsigned(&f, tx, sizeof tx, &len) == GZT_OK);
    ni = f.info.selection.n_selected;
    for (size_t i = 0; i < ni; i++) {
        const gzt_coin *c = &coins[f.info.selection.selected[i]];
        in[i].amount = c->amount;
        in[i].script = c->script;
        in[i].script_len = 34;
        in[i].change = c->change;
        in[i].index = c->index;
    }
    CHECK(gzt_funding_adopt(ctx, &master, GZT_NET_SIGNET, 0, tx, len, in, ni, 50, zero, aux, &g) == GZT_ERR_ARG);
    CHECK(g.priv_state == 0);
    CHECK(gzt_funding_adopt(ctx, &master, GZT_NET_SIGNET, 0, tx, len, in, ni, 50, huge, aux, &g) == GZT_ERR_ARG);
    CHECK(g.priv_state == 0);
    CHECK(gzt_funding_adopt(ctx, &master, GZT_NET_SIGNET, 0, tx, len, in, ni, 50, top, aux, &g) == GZT_OK);
    gzt_funding_wipe(&g);
    gzt_funding_wipe(&f);
}

/* F2 (the boundary review of PR 101): a spend-back's fee above the caller's
 * ceiling is refused before signing, and nothing is written. */
static void test_spend_back_fee_ceiling(void)
{
    static gzt_funding f;
    gzt_funding_request r = request(100000);
    uint8_t aux[32];
    static uint8_t out[GZT_MAX_TX_BYTES];
    size_t n = 7;
    gzw_bip86_output dest;
    memset(aux, 1, 32);
    CHECK(gzw_bip86_output_from_master(ctx, &master, GZW_NET_SIGNET, 0, 1, 2000, &dest, NULL));
    CHECK(gzt_funding_build(ctx, &master, &r, coins, 3, aux, &f) == GZT_OK);
    memset(out, 0xee, sizeof out);
    CHECK(gzt_funding_spend_back(ctx, &master, &f, 0, dest.script_pubkey, 34, 5000, 4999, aux, out, sizeof out, &n) ==
          GZT_ERR_FEE_CEILING);
    CHECK(n == 0 && out[0] != 0x02);   /* nothing signed is handed out */
    CHECK(gzt_funding_spend_back(ctx, &master, &f, 0, dest.script_pubkey, 34, 5000, 0, aux, out, sizeof out, &n) ==
          GZT_ERR_FEE_CEILING);
    CHECK(gzt_funding_spend_back(ctx, &master, &f, 0, dest.script_pubkey, 34, 5000, 5000, aux, out, sizeof out, &n) ==
          GZT_OK);
    gzt_funding_wipe(&f);
}

int main(void)
{
    setup();
    test_unsigned_and_prevouts();
    test_must_spend();
    test_spend_back();
    test_require_change();
    test_prefer_change();
    test_must_reach();
    test_can_plan();
    test_adopt();
    test_handle_min();
    test_adopt_fee_ceiling();
    test_adopt_ceiling_bounds();
    test_spend_back_fee_ceiling();
    secp256k1_context_destroy(ctx);
    if (fails) return 1;
    printf("wallet funding port: all passed\n");
    return 0;
}

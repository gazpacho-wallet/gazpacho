/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L   /* clock_gettime */
/* The program's wallet port for the funding engine (program/wport.c), on
 * the real wallet code (review of PR 80, N-1): a plan's holds survive a new
 * coin list, coins in the mempool and change not yet buried are not
 * offered, and can_plan answers what plan does, with the same fee policy.
 *
 * THE KEYS HERE ARE TEST KEYS. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <openssl/crypto.h>
#include <secp256k1.h>

#include "wport.h"
#include "api.h"

static int failures, checks;
#define CHECK(c)                                                                         \
    do {                                                                                 \
        checks++;                                                                        \
        if (!(c)) {                                                                      \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c);       \
            failures++;                                                                  \
        }                                                                                \
    } while (0)

static int seed_of(void *ctx, uint8_t out64[64])
{
    (void)ctx;
    memset(out64, 0x42, 64);
    return 0;
}

static secp256k1_context *secp;
static int LOCKED;   /* the seed source refuses, as a locked wallet's does */

static int seed_lockable(void *ctx, uint8_t out64[64])
{
    (void)ctx;
    memset(out64, LOCKED ? 0 : 0x42, 64);
    return LOCKED ? -1 : 0;
}
static uint8_t factory[34];

static void open_b(gzp_wport_t *w, uint32_t burial)
{
    gzp_unlock_t u;
    memset(&u, 0, sizeof u);
    u.seed = seed_of;
    CHECK(gzp_wport_open(w, secp, &u, GZW_NET_SIGNET, burial) == 0);
}

static void open_w(gzp_wport_t *w)
{
    open_b(w, 0);   /* the engine's default B */
}

static gzt_coin coin(gzp_wport_t *w, uint32_t change, uint32_t j, uint64_t amount, uint8_t tag)
{
    gzt_coin c;
    gzw_bip86_output o;
    gzw_reason why;
    memset(&c, 0, sizeof c);
    CHECK(gzw_bip86_output_from_xpub(secp, &w->account, GZW_NET_SIGNET, 0, change, j, &o, &why) == 1);
    memset(c.txid, tag, 32);
    c.vout = 0;
    c.amount = amount;
    c.change = change;
    c.index = j;
    memcpy(c.script, o.script_pubkey, 34);
    return c;
}

static int plan(gzp_wport_t *w, uint64_t amount, uint8_t *tx, size_t *len)
{
    gz_fund_prevout_t prev[GZ_FUND_MAX_INPUTS];
    size_t n_prev = 0;
    return w->port.plan(w->port.ctx, amount, factory, 100, NULL, tx, GZ_FUND_MAX_TX, len, prev, GZ_FUND_MAX_INPUTS,
                        &n_prev);
}

static int held_by_txid_tag(const gzp_wport_t *w, uint8_t tag)
{
    for (size_t i = 0; i < w->n_coins; i++)
        if (w->coins[i].txid[0] == tag) return w->held[i];
    return -1;
}

static void test_can_plan_before_and_after(void)
{
    static gzp_wport_t w;
    gzt_coin cs[2];
    uint32_t hs[2] = {100, 100};
    uint64_t have = 1;
    size_t n = 1;
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    open_w(&w);
    /* no coin list yet: cannot tell */
    CHECK(w.port.can_plan(w.port.ctx, 300000, 100, &have, &n) == -1);
    cs[0] = coin(&w, 0, 0, 500000, 0xa1);
    cs[1] = coin(&w, 0, 1, 400000, 0xa2);
    CHECK(gzp_wport_publish(&w, cs, hs, 2, 110) == 0);
    CHECK(w.port.can_plan(w.port.ctx, 300000, 100, &have, &n) == 1);
    CHECK(have == 900000 && n == 2);
    CHECK(w.port.can_plan(w.port.ctx, 900000, 100, &have, &n) == 0);   /* no room for fee and change */
    /* and the plan agrees */
    CHECK(plan(&w, 300000, tx, &len) == 1);
    gzp_wport_close(&w);
}

/* can_plan at the very edge plan finds: the same coins, the same fee policy */
static void test_can_plan_agrees_with_plan(void)
{
    static gzp_wport_t w;
    gzt_coin c;
    uint32_t h = 100;
    uint64_t have, lo = 100000, hi = 300000;
    size_t n, len;
    uint8_t tx[GZ_FUND_MAX_TX];
    open_w(&w);
    c = coin(&w, 0, 0, 300000, 0xb1);
    CHECK(gzp_wport_publish(&w, &c, &h, 1, 110) == 0);
    /* the largest amount plan accepts, by bisection, releasing each plan */
    while (lo + 1 < hi) {
        uint64_t mid = (lo + hi) / 2;
        if (plan(&w, mid, tx, &len) == 1) {
            lo = mid;
            w.port.release(w.port.ctx, tx, len);
        } else {
            hi = mid;
        }
    }
    CHECK(w.port.can_plan(w.port.ctx, lo, 100, &have, &n) == 1);
    CHECK(w.port.can_plan(w.port.ctx, lo + 1, 100, &have, &n) == 0);
    CHECK(plan(&w, lo + 1, tx, &len) == 0);
    gzp_wport_close(&w);
}

/* a plan's holds survive a new coin list */
static void test_holds_across_publish(void)
{
    static gzp_wport_t w;
    gzt_coin cs[3];
    uint32_t hs[3] = {100, 100, 100};
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    uint64_t have;
    size_t n;
    open_w(&w);
    cs[0] = coin(&w, 0, 0, 500000, 0xc1);
    cs[1] = coin(&w, 0, 1, 400000, 0xc2);
    CHECK(gzp_wport_publish(&w, cs, hs, 2, 110) == 0);
    CHECK(plan(&w, 600000, tx, &len) == 1);          /* takes both */
    CHECK(held_by_txid_tag(&w, 0xc1) > 0 && held_by_txid_tag(&w, 0xc2) > 0);
    /* the scan publishes again, with one coin more */
    cs[2] = coin(&w, 0, 2, 300000, 0xc3);
    CHECK(gzp_wport_publish(&w, cs, hs, 3, 111) == 0);
    CHECK(held_by_txid_tag(&w, 0xc1) > 0 && held_by_txid_tag(&w, 0xc2) > 0);
    CHECK(held_by_txid_tag(&w, 0xc3) == 0);
    /* so only the new coin is offered */
    CHECK(w.port.can_plan(w.port.ctx, 200000, 100, &have, &n) == 1 && have == 300000 && n == 1);
    CHECK(w.port.can_plan(w.port.ctx, 350000, 100, &have, &n) == 0);
    gzp_wport_close(&w);
}

static int has_bytes(const void *hay, size_t n, const unsigned char *needle, size_t k)
{
    for (size_t i = 0; i + k <= n; i++)
        if (memcmp((const uint8_t *)hay + i, needle, k) == 0) return 1;
    return 0;
}

/* The BIP 32 master key is never kept (signer.md 2.1, keys.md 8; the signer-boundary review of
 * #66): the port asks the seed source for each plan, signature and spend-back, and wipes what it
 * derives. Its memory holds neither the master's private key nor its chain code, before or after
 * a plan and its signature. While the source refuses (the wallet locked) nothing is planned or
 * signed; once it answers again, the port plans and signs. */
static void test_master_not_kept(void)
{
    static gzp_wport_t w;
    gzp_unlock_t u;
    gzt_coin c;
    uint32_t h = 100;
    static uint8_t tx[GZ_FUND_MAX_TX], out[GZ_FUND_MAX_TX];
    uint8_t seed[64];
    size_t len = 0, n = 0;
    gzw_xprv m;
    gzw_reason why;
    memset(&u, 0, sizeof u);
    u.seed = seed_lockable;
    LOCKED = 0;
    CHECK(gzp_wport_open(&w, secp, &u, GZW_NET_SIGNET, 0) == 0);
    memset(seed, 0x42, 64);
    CHECK(gzw_bip32_master(secp, seed, 64, &m, &why) == 1);
    CHECK(!has_bytes(&w, sizeof w, m.key, 32) && !has_bytes(&w, sizeof w, m.chain_code, 32));
    c = coin(&w, 0, 0, 500000, 0xe1);
    CHECK(gzp_wport_publish(&w, &c, &h, 1, 110) == 0);
    LOCKED = 1;                                       /* locked: no plan */
    CHECK(plan(&w, 300000, tx, &len) == 0);
    LOCKED = 0;                                       /* unlocked: a plan */
    CHECK(plan(&w, 300000, tx, &len) == 1);
    CHECK(!has_bytes(&w, sizeof w, m.key, 32) && !has_bytes(&w, sizeof w, m.chain_code, 32));
    LOCKED = 1;                                       /* locked: the plan is not signed */
    CHECK(w.port.sign_plan(w.port.ctx, w.plans[0].info.txid, out, sizeof out, &n) == 0);
    LOCKED = 0;                                       /* unlocked: it is */
    CHECK(w.port.sign_plan(w.port.ctx, w.plans[0].info.txid, out, sizeof out, &n) == 1 && n > 0);
    CHECK(!has_bytes(&w, sizeof w, m.key, 32) && !has_bytes(&w, sizeof w, m.chain_code, 32));
    gzw_wipe(&m, sizeof m);
    OPENSSL_cleanse(seed, sizeof seed);
    gzp_wport_close(&w);
}

/* coins in the mempool are not offered; change counts only once buried */
static void test_unconfirmed_and_unburied(void)
{
    static gzp_wport_t w;
    gzt_coin cs[4];
    uint32_t hs[4];
    uint64_t have;
    size_t n;
    open_w(&w);
    cs[0] = coin(&w, 0, 0, 100000, 0xd1);   hs[0] = 100;   /* confirmed, receive: offered */
    cs[1] = coin(&w, 0, 1, 200000, 0xd2);   hs[1] = 0;     /* in the mempool: not */
    cs[2] = coin(&w, 1, 0, 300000, 0xd3);   hs[2] = 109;   /* change, 2 deep at 110: not */
    cs[3] = coin(&w, 1, 1, 400000, 0xd4);   hs[3] = 108;   /* change, 3 deep at 110: offered */
    CHECK(gzp_wport_publish(&w, cs, hs, 4, 110) == 0);
    CHECK(w.n_coins == 2);
    CHECK(w.port.can_plan(w.port.ctx, 50000, 100, &have, &n) == 1 && have == 500000 && n == 2);
    /* a block later, the 2-deep change is buried too */
    CHECK(gzp_wport_publish(&w, cs, hs, 4, 111) == 0);
    CHECK(w.n_coins == 3);
    gzp_wport_close(&w);
}

/* B as the node is given it: 0 is the engine's default, any other value is used */
static void test_burial_from_config(void)
{
    static gzp_wport_t w;
    gz_fund_config_t fc;
    gzt_coin cs[2];
    uint32_t hs[2] = {108, 106};   /* change, 3 and 5 deep at 110 */
    gz_fund_config_default(&fc, 1);
    open_b(&w, 0);
    CHECK(w.burial == fc.burial);
    gzp_wport_close(&w);
    open_b(&w, 5);
    cs[0] = coin(&w, 1, 0, 300000, 0xe1);
    cs[1] = coin(&w, 1, 1, 400000, 0xe2);
    CHECK(gzp_wport_publish(&w, cs, hs, 2, 110) == 0);
    CHECK(w.n_coins == 1 && w.coins[0].txid[0] == 0xe2);   /* 3 deep is not buried at B = 5 */
    gzp_wport_close(&w);
    open_b(&w, 2);
    hs[0] = 109;                                            /* 2 deep: buried at B = 2 */
    CHECK(gzp_wport_publish(&w, cs, hs, 2, 110) == 0);
    CHECK(w.n_coins == 2);
    gzp_wport_close(&w);
}

/* L-1 (review B of PR 83): a hold belongs to the plan, not to the coin list. A
 * list that misses the held coin (one lookup failed), then a list with it again:
 * the coin is still held, and never offered to a second plan. */
static void test_hold_survives_a_gap(void)
{
    static gzp_wport_t w;
    gzt_coin cs[2];
    uint32_t hs[2] = {100, 100};
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len, n;
    uint64_t have;
    open_w(&w);
    cs[0] = coin(&w, 0, 0, 500000, 0xf1);
    cs[1] = coin(&w, 0, 1, 400000, 0xf2);
    CHECK(gzp_wport_publish(&w, cs, hs, 1, 110) == 0);         /* f1 only */
    CHECK(plan(&w, 300000, tx, &len) == 1);
    CHECK(held_by_txid_tag(&w, 0xf1) > 0);
    CHECK(gzp_wport_publish(&w, cs + 1, hs, 1, 111) == 0);     /* f2 only: f1 missed */
    CHECK(gzp_wport_publish(&w, cs, hs, 2, 112) == 0);         /* both again */
    CHECK(held_by_txid_tag(&w, 0xf1) > 0);
    CHECK(held_by_txid_tag(&w, 0xf2) == 0);
    CHECK(w.port.can_plan(w.port.ctx, 100000, 100, &have, &n) == 1 && have == 400000 && n == 1);
    /* and a release frees it in whatever list is current */
    w.port.release(w.port.ctx, tx, len);
    CHECK(held_by_txid_tag(&w, 0xf1) == 0);
    gzp_wport_close(&w);
}

/* L-1: a held change coin that a tip moving back drops, and the tip moving forward
 * brings back, is still held. */
static void test_hold_survives_a_reorg(void)
{
    static gzp_wport_t w;
    gzt_coin c;
    uint32_t h = 108;
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    open_w(&w);
    c = coin(&w, 1, 0, 500000, 0xf3);
    CHECK(gzp_wport_publish(&w, &c, &h, 1, 110) == 0);         /* 3 deep: offered */
    CHECK(plan(&w, 300000, tx, &len) == 1);
    CHECK(gzp_wport_publish(&w, &c, &h, 1, 109) == 0);         /* 2 deep: not listed */
    CHECK(w.n_coins == 0);
    CHECK(gzp_wport_publish(&w, &c, &h, 1, 110) == 0);
    CHECK(held_by_txid_tag(&w, 0xf3) > 0);
    gzp_wport_close(&w);
}

/* A chain view for the scan: outputs by script, a tip that can fail, and a tip
 * that moves once the first output lookup has been made (L-2). */
typedef struct fake_chain {
    uint8_t script[8][34];
    gz_chain_output out[8];
    int n;
    int tip_fails;          /* this many tip reads fail first */
    int outputs_fails;      /* this many output lookups fail first */
    gz_chain_result fail_as; /* how they fail (0: GZ_CHAIN_UNREACHABLE) */
    uint8_t dust_script[34]; /* an address with dust_n outputs of 330 sat, or none */
    size_t dust_n;
    uint8_t bad_script[34];  /* an address always answered bad_as, or none */
    gz_chain_result bad_as;
    size_t max_cap;          /* the largest cap a lookup asked for */
    size_t reject_over;      /* the dust address is refused (400) past this many outputs, as electrs's utxos limit */
    uint8_t dust2_script[34]; /* a second dust address: dust2_n outputs of dust2_value at dust2_height */
    size_t dust2_n;
    uint64_t dust2_value;
    uint32_t dust2_height;
    int tip_calls, outputs_calls, tip_after_outputs;
    uint32_t tip_before, tip_later;
    uint8_t spent[48][34];   /* addresses used and spent: in the history, not among the unspent */
    int n_spent;
    uint8_t hist_script[34]; /* its history answered hist_as, hist_left times */
    gz_chain_result hist_as;
    int hist_left;
    int bad_limited, bad_left; /* bad_script answered bad_as only bad_left times */
    int hist_unsupported;    /* every history answered GZ_CHAIN_UNSUPPORTED (no such route) */
    gzp_wport_t *stop_w;     /* stopped once the tip has been read stop_after times */
    int stop_after;
    void (*mid)(struct fake_chain *f);   /* called once, at the output lookup mid_at: the chain moves while a read runs */
    int mid_at;
    struct {                 /* transactions whose bytes it gives when asked */
        uint8_t txid[32], tx[600];
        size_t len;
    } raw[2];
    int n_raw, raw_calls;
} fake_chain;

static gz_chain_result fk_tip(void *ctx, gz_chain_tip *out)
{
    fake_chain *f = ctx;
    f->tip_calls++;
    if (f->stop_w && f->tip_calls >= f->stop_after) f->stop_w->stop = 1;   /* a test's time limit */
    if (f->outputs_calls) f->tip_after_outputs = 1;
    if (f->tip_fails > 0) {
        f->tip_fails--;
        return GZ_CHAIN_UNREACHABLE;
    }
    memset(out, 0, sizeof *out);
    out->height = f->outputs_calls ? f->tip_later : f->tip_before;
    return GZ_CHAIN_OK;
}

static gz_chain_result fk_outputs(void *ctx, const uint8_t *script, size_t script_len, gz_chain_output *out,
                                  size_t cap, size_t *count, bool *unconfirmed_differs)
{
    fake_chain *f = ctx;
    (void)unconfirmed_differs;
    f->outputs_calls++;
    if (f->mid && f->outputs_calls == f->mid_at) f->mid(f);
    *count = 0;
    if (f->outputs_fails > 0) {
        f->outputs_fails--;
        return f->fail_as != GZ_CHAIN_OK ? f->fail_as : GZ_CHAIN_UNREACHABLE;
    }
    if (cap > f->max_cap) f->max_cap = cap;
    if (f->bad_as != GZ_CHAIN_OK && script_len == 34 && memcmp(f->bad_script, script, 34) == 0) {
        if (!f->bad_limited) return f->bad_as;
        if (f->bad_left > 0) {
            f->bad_left--;
            return f->bad_as;
        }
    }
    if (f->dust2_n && script_len == 34 && memcmp(f->dust2_script, script, 34) == 0) {
        if (f->dust2_n > cap) return GZ_CHAIN_TOO_LARGE;
        for (size_t i = 0; i < f->dust2_n; i++) {
            memset(&out[i], 0, sizeof out[i]);
            memset(out[i].txid, 0xc7, 32);
            out[i].txid[1] = (uint8_t)(i >> 8);
            out[i].txid[2] = (uint8_t)i;
            out[i].value = f->dust2_value;
            out[i].confirmed = true;
            out[i].height = f->dust2_height;
        }
        *count = f->dust2_n;
        return GZ_CHAIN_OK;
    }
    if (f->dust_n && script_len == 34 && memcmp(f->dust_script, script, 34) == 0) {
        if (f->reject_over && f->dust_n > f->reject_over) return GZ_CHAIN_REJECTED;   /* electrs: 400 */
        if (f->dust_n > cap) return GZ_CHAIN_TOO_LARGE;   /* as the chain port does past its cap */
        for (size_t i = 0; i < f->dust_n; i++) {
            memset(&out[i], 0, sizeof out[i]);
            memset(out[i].txid, 0xd0, 32);
            out[i].txid[1] = (uint8_t)(i >> 8);
            out[i].txid[2] = (uint8_t)i;
            out[i].value = 330;
            out[i].confirmed = true;
            out[i].height = 100;
        }
        *count = f->dust_n;
        return GZ_CHAIN_OK;
    }
    for (int i = 0; i < f->n && *count < cap; i++)
        if (script_len == 34 && memcmp(f->script[i], script, 34) == 0) out[(*count)++] = f->out[i];
    return GZ_CHAIN_OK;
}

/* Whether an address was ever used: every transaction that paid or spent it. */
static gz_chain_result fk_history(void *ctx, const uint8_t *script, size_t script_len, gz_script_history *out)
{
    fake_chain *f = ctx;
    memset(out, 0, sizeof *out);
    if (script_len != 34) return GZ_CHAIN_INVALID_ARG;
    if (f->hist_unsupported) return GZ_CHAIN_UNSUPPORTED;
    if (f->hist_left > 0 && memcmp(f->hist_script, script, 34) == 0) {
        f->hist_left--;
        return f->hist_as;
    }
    for (int i = 0; i < f->n_spent; i++)
        if (memcmp(f->spent[i], script, 34) == 0) out->confirmed_txs += 2;   /* paid, then spent */
    if (f->dust_n && memcmp(f->dust_script, script, 34) == 0) out->confirmed_txs += f->dust_n;
    if (f->dust2_n && memcmp(f->dust2_script, script, 34) == 0) out->confirmed_txs += f->dust2_n;
    for (int i = 0; i < f->n; i++)
        if (memcmp(f->script[i], script, 34) == 0) {
            if (f->out[i].confirmed) out->confirmed_txs++;
            else out->mempool_txs++;
        }
    return GZ_CHAIN_OK;
}

static gz_chain_result fk_raw(void *ctx, const uint8_t txid[GZ_HASH_LEN], uint8_t *buf, size_t cap, size_t *len)
{
    fake_chain *f = ctx;
    f->raw_calls++;
    for (int i = 0; i < f->n_raw; i++)
        if (memcmp(f->raw[i].txid, txid, 32) == 0) {
            if (f->raw[i].len > cap) return GZ_CHAIN_TOO_LARGE;
            memcpy(buf, f->raw[i].tx, f->raw[i].len);
            *len = f->raw[i].len;
            return GZ_CHAIN_OK;
        }
    return GZ_CHAIN_NOT_FOUND;
}

static const gz_chain_ops fk_ops = {.tip = fk_tip, .script_outputs = fk_outputs, .script_history = fk_history, .raw_tx = fk_raw};
/* A server with no history call. */
static const gz_chain_ops fk_ops_nohist = {.tip = fk_tip, .script_outputs = fk_outputs};

static void fk_add(fake_chain *f, const gzt_coin *c, uint32_t height)
{
    memcpy(f->script[f->n], c->script, 34);
    memset(&f->out[f->n], 0, sizeof f->out[f->n]);
    memcpy(f->out[f->n].txid, c->txid, 32);
    f->out[f->n].vout = c->vout;
    f->out[f->n].value = c->amount;
    f->out[f->n].confirmed = true;
    f->out[f->n].height = height;
    f->n++;
}

/* L-2: the tip is read before the coin heights, so a block found during the
 * scan never makes an unburied change coin look buried. */
static void test_tip_read_first(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    gzt_coin c;
    open_w(&w);
    w.gap = 3;
    memset(&f, 0, sizeof f);
    f.tip_before = 110;   /* the change coin at 109 is 2 deep: not buried at B = 3 */
    f.tip_later = 120;    /* a tip read after the lookups would call it 12 deep */
    c = coin(&w, 1, 0, 500000, 0xa7);
    fk_add(&f, &c, 109);
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(f.tip_calls == 1 && !f.tip_after_outputs);
    CHECK(w.n_coins == 0);
    gzp_wport_close(&w);
}

/* L-2: a tip that cannot be read is asked again, and the coins are then published. */
static void test_tip_retried(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    gzt_coin c;
    uint64_t have;
    size_t n;
    open_w(&w);
    w.gap = 2;
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    f.tip_fails = 2;
    c = coin(&w, 0, 0, 500000, 0xa8);
    fk_add(&f, &c, 100);
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_until(&w, &view, 1) == 1);
    CHECK(f.tip_calls == 3);
    CHECK(w.port.can_plan(w.port.ctx, 100000, 100, &have, &n) == 1 && have == 500000);
    gzp_wport_close(&w);
}

/* Review of PR 85: a failed address lookup is asked again, like a failed tip
 * read; a list short of the coins behind that address is never published (it
 * would turn into a funds_short refusal). */
static void test_lookup_retried(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    gzt_coin c;
    uint64_t have;
    size_t n;
    open_w(&w);
    w.gap = 2;
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    c = coin(&w, 0, 0, 500000, 0xa9);
    fk_add(&f, &c, 100);
    view.ctx = &f;
    view.ops = &fk_ops;
    f.outputs_fails = 1;                                     /* the first lookup, the coin's address */
    CHECK(gzp_wport_scan_view(&w, &view) == 0);              /* incomplete: nothing published */
    CHECK(w.published == 0);
    CHECK(w.port.can_plan(w.port.ctx, 100000, 100, &have, &n) == -1);
    f.outputs_fails = 2;
    CHECK(gzp_wport_scan_until(&w, &view, 1) == 1);          /* asked again until every lookup answered */
    CHECK(f.outputs_fails == 0);
    CHECK(w.n_coins == 1);
    CHECK(w.port.can_plan(w.port.ctx, 100000, 100, &have, &n) == 1 && have == 500000);
    gzp_wport_close(&w);
}

/* Review of PR 85: the stop flag is read by the scan thread without the mutex
 * and written by close under it, so it is an atomic. */
static void test_stop_is_atomic(void)
{
    static gzp_wport_t w;
    memset(&w, 0, sizeof w);
    CHECK(_Generic(&w.stop, _Atomic int *: 1, default: 0) == 1);
}

/* PR 88: an address with no outputs is what a real server answers for an
 * unused address (200 [], which the chain port gives as OK with none): no
 * coins, the list is complete and published at once, never asked again. A
 * fresh wallet's list is empty, and can_plan says no, not "cannot tell". */
static void test_unused_addresses_are_no_coins(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    uint64_t have = 1;
    size_t n = 1;
    open_w(&w);
    w.gap = 3;
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;   /* no outputs at all: a fresh wallet */
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(f.outputs_calls == 6 && f.tip_calls == 1);       /* every address asked once */
    CHECK(w.published == 1 && w.n_coins == 0);
    CHECK(w.port.can_plan(w.port.ctx, 100000, 100, &have, &n) == 0 && have == 0 && n == 0);
    gzp_wport_close(&w);
}

/* PR 88: every real failure of a lookup is asked again, not only an
 * unreachable server: a 5xx or a malformed answer (both GZ_CHAIN_MALFORMED
 * from the chain port), a 404 or a refusal (NOT_FOUND, REJECTED: a real
 * server answers an unused address 200 []), an answer too large. */
static void test_lookup_failures_retried(void)
{
    static const gz_chain_result kinds[] = {GZ_CHAIN_MALFORMED, GZ_CHAIN_NOT_FOUND, GZ_CHAIN_REJECTED,
                                            GZ_CHAIN_UNREACHABLE};
    for (size_t k = 0; k < sizeof kinds / sizeof kinds[0]; k++) {
        gzp_wport_t w;
        fake_chain f;
        gz_chain view;
        gzt_coin c;
        open_w(&w);
        w.gap = 1;
        memset(&f, 0, sizeof f);
        f.tip_before = f.tip_later = 110;
        c = coin(&w, 0, 0, 500000, 0xaa);
        fk_add(&f, &c, 100);
        f.outputs_fails = 1;
        f.fail_as = kinds[k];
        view.ctx = &f;
        view.ops = &fk_ops;
        CHECK(gzp_wport_scan_view(&w, &view) == 0 && w.published == 0);
        CHECK(gzp_wport_scan_view(&w, &view) == 1 && w.n_coins == 1);
        gzp_wport_close(&w);
    }
}

static int has(const char *s, const char *part) { return strstr(s, part) != NULL; }

static void dust_view(gzp_wport_t *w, fake_chain *f, gz_chain *view, uint32_t change, uint32_t j, size_t n)
{
    gzt_coin d = coin(w, change, j, 1, 0xd1);
    memset(f, 0, sizeof *f);
    f->tip_before = f->tip_later = 110;
    memcpy(f->dust_script, d.script, 34);
    f->dust_n = n;
    view->ctx = f;
    view->ops = &fk_ops;
}

/* M-1 (review of PR 88): 33 dust outputs sent to one address are more than a
 * first lookup's 32. The address is asked again at a larger cap, and the list
 * is complete: a stranger's dust no longer stops the scan. */
static void test_dust_33(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    gzp_wport_coins_t c;
    char js[512];
    open_w(&w);
    w.gap = 1;
    dust_view(&w, &f, &view, 0, 0, 33);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.n_coins == 33 && f.max_cap >= 33);
    gzp_wport_coins(&w, &c);
    CHECK(c.state == GZP_COINS_COMPLETE && c.reason == NULL && c.attempts == 1);
    CHECK(gzp_wport_coins_json(&c, js, sizeof js) > 0 && has(js, "\"state\":\"complete\"") &&
          has(js, "\"reason\":null") && has(js, "\"attempts\":1"));
    CHECK(gzp_wport_coins_attention(&c) == 0);
    gzp_wport_close(&w);
}

/* M-1: an address with more outputs than the chain port gives at all (1024) is
 * left out; the list is published without it, marked incomplete with the
 * address and the reason, and the other coins can still fund. */
static void test_dust_too_many(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    gzp_wport_coins_t c;
    gzt_coin k;
    char js[512];
    uint64_t have;
    size_t n;
    open_w(&w);
    w.gap = 1;
    dust_view(&w, &f, &view, 0, 0, 1025);
    k = coin(&w, 1, 0, 500000, 0xe7);
    fk_add(&f, &k, 100);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.published == 1 && w.n_coins == 1);
    gzp_wport_coins(&w, &c);
    CHECK(c.state == GZP_COINS_INCOMPLETE && c.reason && !strcmp(c.reason, "address_too_large") &&
          c.chain == 0 && c.index == 0);
    CHECK(gzp_wport_coins_json(&c, js, sizeof js) > 0 && has(js, "\"state\":\"incomplete\"") &&
          has(js, "\"reason\":\"address_too_large\"") && has(js, "\"chain\":0") && has(js, "\"index\":0"));
    CHECK(gzp_wport_coins_attention(&c) == 1);
    CHECK(w.port.can_plan(w.port.ctx, 100000, 100, &have, &n) == 1 && have == 500000);
    gzp_wport_close(&w);
}

/* M-1: an address the server keeps refusing is asked again, then left out
 * after 3 refusals in a row: published, incomplete, with the reason. */
static void test_refusal_repeated(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    gzp_wport_coins_t c;
    gzt_coin k, b;
    char js[512];
    open_w(&w);
    w.gap = 1;
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    b = coin(&w, 0, 0, 1, 0xb0);
    memcpy(f.bad_script, b.script, 34);
    f.bad_as = GZ_CHAIN_REJECTED;
    k = coin(&w, 1, 0, 500000, 0xe8);
    fk_add(&f, &k, 100);
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_view(&w, &view) == 0 && w.published == 0);
    gzp_wport_coins(&w, &c);
    CHECK(c.state == GZP_COINS_SCANNING && c.reason && !strcmp(c.reason, "lookup") && c.error &&
          !strcmp(c.error, "rejected") && c.attempts == 1 && gzp_wport_coins_attention(&c) == 0);
    CHECK(gzp_wport_scan_view(&w, &view) == 0 && w.published == 0);
    CHECK(gzp_wport_scan_view(&w, &view) == 1 && w.published == 1 && w.n_coins == 1);
    gzp_wport_coins(&w, &c);
    CHECK(c.state == GZP_COINS_INCOMPLETE && c.reason && !strcmp(c.reason, "address_refused") &&
          c.chain == 0 && c.index == 0 && c.attempts == 3);
    CHECK(gzp_wport_coins_json(&c, js, sizeof js) > 0 && has(js, "\"reason\":\"address_refused\"") &&
          has(js, "\"error\":\"rejected\"") && has(js, "\"attempts\":3"));
    CHECK(gzp_wport_coins_attention(&c) == 1);
    gzp_wport_close(&w);
}

/* M-1: a server that cannot be reached is asked again for as long as it takes,
 * and nothing is published; after 3 attempts the person is told. */
static void test_unreachable_told(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    gzp_wport_coins_t c;
    char js[512];
    open_w(&w);
    w.gap = 1;
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    f.outputs_fails = 1000;
    view.ctx = &f;
    view.ops = &fk_ops;
    for (int i = 0; i < 2; i++) CHECK(gzp_wport_scan_view(&w, &view) == 0);
    gzp_wport_coins(&w, &c);
    CHECK(c.state == GZP_COINS_SCANNING && c.attempts == 2 && gzp_wport_coins_attention(&c) == 0);
    for (int i = 0; i < 3; i++) CHECK(gzp_wport_scan_view(&w, &view) == 0);
    CHECK(w.published == 0);
    gzp_wport_coins(&w, &c);
    CHECK(c.state == GZP_COINS_SCANNING && c.attempts == 5 && c.error && !strcmp(c.error, "unreachable"));
    CHECK(gzp_wport_coins_attention(&c) == 1);
    CHECK(gzp_wport_coins_json(&c, js, sizeof js) > 0 && has(js, "\"state\":\"scanning\"") &&
          has(js, "\"reason\":\"lookup\"") && has(js, "\"error\":\"unreachable\"") && has(js, "\"attempts\":5"));
    gzp_wport_close(&w);
}

/* M-1: more coins than the list holds (256) is an incomplete list, not a complete one. */
static void test_too_many_coins(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    gzp_wport_coins_t c;
    open_w(&w);
    w.gap = 1;
    dust_view(&w, &f, &view, 0, 0, GZP_WPORT_COINS + 44);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.n_coins == GZP_WPORT_COINS);
    gzp_wport_coins(&w, &c);
    CHECK(c.state == GZP_COINS_INCOMPLETE && c.reason && !strcmp(c.reason, "too_many_coins"));
    CHECK(gzp_wport_coins_attention(&c) == 1);
    gzp_wport_close(&w);
}

/* A wallet port that has not scanned yet, and the invented coin of the test build. */
static void test_coins_before_and_invented(void)
{
    static gzp_wport_t w;
    gzp_wport_coins_t c;
    char js[512];
    open_w(&w);
    gzp_wport_coins(&w, &c);
    CHECK(c.state == GZP_COINS_SCANNING && c.reason == NULL && c.attempts == 0 && gzp_wport_coins_attention(&c) == 0);
    CHECK(gzp_wport_coins_json(&c, js, sizeof js) > 0 && !strcmp(js,
          "{\"state\":\"scanning\",\"reason\":null,\"params\":{},\"attempts\":0}"));
    CHECK(gzp_wport_invent(&w) == 0);
    gzp_wport_coins(&w, &c);
    CHECK(c.state == GZP_COINS_COMPLETE);
    gzp_wport_close(&w);
}

/* M-1: can_plan's -1 is its own error, coins_unknown: not a locked wallet
 * (no_wallet), not too few coins (funds_short). */
static void test_funds_error_codes(void)
{
    CHECK(gzp_wport_funds_error(GZ_FUND_FUNDS_OK) == NULL);
    CHECK(!strcmp(gzp_wport_funds_error(GZ_FUND_FUNDS_SHORT), "funds_short"));
    CHECK(!strcmp(gzp_wport_funds_error(GZ_FUND_FUNDS_UNKNOWN), "coins_unknown"));
    CHECK(!strcmp(gzp_wport_funds_error((gz_fund_funds_t)0), "coins_unknown"));
}

/* M-1: the log says the first failed attempt, then every 10th. */
static void test_log_rate(void)
{
    CHECK(gzp_wport_log_attempt(1) == 1 && gzp_wport_log_attempt(2) == 0 && gzp_wport_log_attempt(9) == 0);
    CHECK(gzp_wport_log_attempt(10) == 1 && gzp_wport_log_attempt(11) == 0 && gzp_wport_log_attempt(20) == 1);
}

/* M-2 (review of PR 88, second round): the reviewer's probe. 300 dust outputs at
 * receive index 0 come before the real coin at index 1; the list keeps the 256
 * largest coins, so the real one is listed and can fund (the wallet spends
 * its 64 largest anyway), and the list says it is incomplete. */
static void test_dust_does_not_push_out_real_coins(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    gzp_wport_coins_t c;
    gzt_coin k;
    uint64_t have;
    size_t n;
    int listed = 0;
    open_w(&w);
    w.gap = 2;
    dust_view(&w, &f, &view, 0, 0, 300);
    k = coin(&w, 0, 1, 500000, 0xe9);
    fk_add(&f, &k, 100);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.n_coins == GZP_WPORT_COINS);
    for (size_t i = 0; i < w.n_coins; i++)
        if (w.coins[i].txid[0] == 0xe9) listed = 1;
    CHECK(listed);
    gzp_wport_coins(&w, &c);
    CHECK(c.state == GZP_COINS_INCOMPLETE && c.reason && !strcmp(c.reason, "too_many_coins"));
    CHECK(w.port.can_plan(w.port.ctx, 400000, 100, &have, &n) == 1);
    gzp_wport_close(&w);
}

/* L-2 (second round): on an incomplete list, "not enough" is not known: the
 * coins left out might cover it, so can_plan cannot tell (coins_unknown),
 * and the error carries the list's state. Enough is still enough. */
static void test_incomplete_short_is_unknown(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    gzt_coin k;
    uint64_t have;
    size_t n;
    open_w(&w);
    w.gap = 1;
    dust_view(&w, &f, &view, 0, 0, 1025);       /* left out: address_too_large */
    k = coin(&w, 1, 0, 500000, 0xea);
    fk_add(&f, &k, 100);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.port.can_plan(w.port.ctx, 100000, 100, &have, &n) == 1);
    CHECK(w.port.can_plan(w.port.ctx, 900000, 100, &have, &n) == -1);
    gzp_wport_close(&w);
}

/* No chain tip stands (the program started waiting for a source): the coins, read from one source, are listed and
 * cover the amount, yet can_plan cannot tell (coins_unknown), so no lobby is opened that could only be cancelled.
 * Once a tip stands the same coins answer. */
static int fake_tip(void *ctx) { return *(int *)ctx; }
static void test_no_tip_is_unknown(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    gzt_coin k;
    uint64_t have = 7;
    size_t n = 7;
    int tip = 0;
    open_w(&w);
    w.gap = 1;
    dust_view(&w, &f, &view, 0, 0, 1);
    k = coin(&w, 1, 0, 500000, 0xea);
    fk_add(&f, &k, 100);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    w.tip_known = fake_tip;
    w.tip_ctx = &tip;
    CHECK(w.port.can_plan(w.port.ctx, 100000, 100, &have, &n) == -1 && have == 0 && n == 0);
    CHECK(w.port.can_plan(w.port.ctx, 900000, 100, &have, &n) == -1);
    tip = 1;
    CHECK(w.port.can_plan(w.port.ctx, 100000, 100, &have, &n) == 1);
    CHECK(w.port.can_plan(w.port.ctx, 900000, 100, &have, &n) == 0);
    gzp_wport_close(&w);
}

/* L-2 (second round): Blockstream's electrs answers an address past its
 * utxos limit (--utxos-limit, 500 by default) with HTTP 400, which the chain
 * port gives as REJECTED. That is refused again at every scan: after 3 the
 * address is left out (address_refused), never a retry loop. */
static void test_electrs_utxo_limit(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    gzp_wport_coins_t c;
    gzt_coin k;
    open_w(&w);
    w.gap = 1;
    dust_view(&w, &f, &view, 0, 0, 600);
    f.reject_over = 500;
    k = coin(&w, 1, 0, 500000, 0xeb);
    fk_add(&f, &k, 100);
    CHECK(gzp_wport_scan_until(&w, &view, 1) == 1);
    gzp_wport_coins(&w, &c);
    CHECK(c.state == GZP_COINS_INCOMPLETE && c.reason && !strcmp(c.reason, "address_refused") &&
          c.error && !strcmp(c.error, "rejected") && c.attempts == 3);
    CHECK(w.n_coins == 1);
    gzp_wport_close(&w);
}

/* L-3 (third review of PR 88): too_many_coins drops only coins smaller than
 * the 256 kept, so "not enough" is exact there: can_plan answers 0
 * (funds_short), not -1. Only an address left out makes it unknown. */
static void test_too_many_short_is_exact(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    gzp_wport_coins_t c;
    uint64_t have;
    size_t n;
    open_w(&w);
    w.gap = 1;
    dust_view(&w, &f, &view, 0, 0, GZP_WPORT_COINS + 44);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    gzp_wport_coins(&w, &c);
    CHECK(c.state == GZP_COINS_INCOMPLETE && c.reason && !strcmp(c.reason, "too_many_coins"));
    CHECK(w.port.can_plan(w.port.ctx, 900000, 100, &have, &n) == 0);
    gzp_wport_close(&w);
}

/* Third review of PR 88 (optional): change not yet buried, and coins above
 * the tip, never make the list, so they are left out before the 256 largest
 * are chosen: 300 larger unburied change outputs do not push out 255 buried
 * receive coins and a real one, and the list is complete. */
static void test_unburied_change_not_ranked(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    gzp_wport_coins_t c;
    gzt_coin k, ch;
    open_w(&w);
    w.gap = 2;
    dust_view(&w, &f, &view, 0, 0, GZP_WPORT_COINS - 1);   /* 255 x 330 sat, buried */
    k = coin(&w, 0, 1, 500000, 0xec);
    fk_add(&f, &k, 100);
    ch = coin(&w, 1, 0, 1, 0xed);
    memcpy(f.dust2_script, ch.script, 34);
    f.dust2_n = 300;
    f.dust2_value = 10000;
    f.dust2_height = 109;                                  /* 2 deep at 110: not buried at B = 3 */
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.n_coins == GZP_WPORT_COINS);
    gzp_wport_coins(&w, &c);
    /* not incomplete: no coin was left out. What made the 300 is not known, and that alone is told (D-walletow-3) */
    CHECK(c.state == GZP_COINS_SCANNING && c.reason && !strcmp(c.reason, "coin_spent"));
    gzp_wport_close(&w);
}

/* The host's speed-up setting (owner decision 17c; Slice 1.5 P9): whether a
 * plan must have change, its speed-up handle; every plan prefers change; a
 * plan with no handle asks the servers' minimum fee once and warns within
 * twice the higher of it and the floor; the funds check agrees with the plan. */
static int mm_answered, mm_calls;
static uint64_t mm_value;
static int fake_mm(void *ctx, uint64_t *out)
{
    (void)ctx;
    mm_calls++;
    *out = mm_answered > 0 ? mm_value : 0;
    return mm_answered;
}

static int plan_at(gzp_wport_t *w, uint64_t amount, uint64_t feerate, uint8_t *tx, size_t *len)
{
    gz_fund_prevout_t prev[GZ_FUND_MAX_INPUTS];
    size_t n_prev = 0;
    return w->port.plan(w->port.ctx, amount, factory, feerate, NULL, tx, GZ_FUND_MAX_TX, len, prev, GZ_FUND_MAX_INPUTS,
                        &n_prev);
}

/* one coin of 300,000, and a second of `extra` when not 0 */
static void speedup_wallet_with(gzp_wport_t *w, int setting, uint64_t extra)
{
    static fake_chain f;
    static gz_chain view;
    gzt_coin k;
    open_w(w);
    w->gap = 20;
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    k = coin(w, 0, 0, 300000, 0xa7);
    fk_add(&f, &k, 100);
    if (extra) {
        k = coin(w, 0, 1, extra, 0xa8);
        fk_add(&f, &k, 100);
    }
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_view(w, &view) == 1);
    w->speedup = setting;
    w->mempool_min = fake_mm;
    mm_calls = 0;
    mm_answered = 1;
    mm_value = 100;
}

static void speedup_wallet(gzp_wport_t *w, int setting)
{
    speedup_wallet_with(w, setting, 0);
}

/* The speed-up setting (owner decision 17c; H16) and the round-2 reviews of
 * PR 156: a handle is change that can pay a child (B M-1); the setting only
 * says when one is wanted, and a funding without one is warned about, never
 * refused, under every setting (B M-2). */
static void test_speedup_setting(void)
{
    static gzp_wport_t w;
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len, nc;
    uint64_t have, least;
    gzt_feerate ceil1 = {1000};
    /* one coin of 300,000; 62 sat over the amount at 0.1 sat/vB: no change possible.
     * Every setting plans the same one-output funding; each warns */
    for (int s = GZ_FUND_SPEEDUP_AUTO; s <= GZ_FUND_SPEEDUP_NEVER; s++) {
        speedup_wallet(&w, s);
        CHECK(w.port.can_plan(w.port.ctx, 300000 - 62, 100, &have, &nc) == 1 && have == 300000);
        CHECK(plan_at(&w, 300000 - 62, 100, tx, &len) == 1 && w.used[0]);
        CHECK(!w.plans[0].info.has_change && w.plans[0].priv_tx.n_out == 1 && w.plans[0].info.fee == 62);
        CHECK(w.plans[0].priv_tx.out[0].value == 300000 - 62 && memcmp(w.plans[0].priv_tx.out[0].script, factory, 34) == 0);
        CHECK(w.last_handle == 0 && w.last_warning == 1 && mm_calls == 1);   /* warned, not refused */
        CHECK(w.port.adopt(w.port.ctx, tx, len, factory, 300000 - 62) == 1);  /* held again, without change */
        gzp_wport_close(&w);
    }
    /* 200 left at 0.1 sat/vB: too little for change, too much for the fee (the ceiling pays 111):
     * the plan refuses it, and the funds check says short, not coins_unknown (L-1, review B) */
    speedup_wallet(&w, GZ_FUND_SPEEDUP_NEVER);
    CHECK(w.port.can_plan(w.port.ctx, 300000 - 200, 100, &have, &nc) == 0 && have == 300000);
    CHECK(plan_at(&w, 300000 - 200, 100, tx, &len) == 0 && !w.used[0]);
    gzp_wport_close(&w);
    /* auto above 1 sat/vB: no handle wanted; 400 sat left at 2 sat/vB (change needs 638) */
    speedup_wallet(&w, GZ_FUND_SPEEDUP_AUTO);
    mm_value = 1500;
    CHECK(w.port.can_plan(w.port.ctx, 300000 - 400, 2000, &have, &nc) == 1);
    CHECK(plan_at(&w, 300000 - 400, 2000, tx, &len) == 1 && !w.plans[0].info.has_change && w.plans[0].info.fee == 400);
    CHECK(w.last_warning == 1 && mm_calls == 1);       /* 2,000 is within twice 1,500 */
    gzp_wport_close(&w);
    speedup_wallet(&w, GZ_FUND_SPEEDUP_AUTO);
    mm_answered = 0;                                   /* no server answered: the floor alone */
    CHECK(plan_at(&w, 300000 - 400, 2000, tx, &len) == 1 && !w.plans[0].info.has_change);
    CHECK(w.last_warning == 0 && mm_calls == 1);
    gzp_wport_close(&w);
    /* always at that rate: a handle wanted, none possible: planned and warned, whatever the servers say */
    speedup_wallet(&w, GZ_FUND_SPEEDUP_ALWAYS);
    mm_answered = 0;
    CHECK(w.port.can_plan(w.port.ctx, 300000 - 400, 2000, &have, &nc) == 1);
    CHECK(plan_at(&w, 300000 - 400, 2000, tx, &len) == 1 && !w.plans[0].info.has_change && w.plans[0].info.fee == 400);
    CHECK(w.last_handle == 0 && w.last_warning == 1);
    gzp_wport_close(&w);
    /* never, with change possible: change all the same (preferred), no warning and no server asked */
    speedup_wallet(&w, GZ_FUND_SPEEDUP_NEVER);
    CHECK(plan_at(&w, 100000, 100, tx, &len) == 1 && w.plans[0].info.has_change && w.plans[0].priv_tx.n_out == 2);
    CHECK(w.last_handle == 1 && w.last_warning == 0 && mm_calls == 0);
    gzp_wport_close(&w);
    /* an unknown setting: a handle wanted (fail closed: the warning), never a refusal */
    speedup_wallet(&w, 7);
    mm_answered = 0;
    CHECK(plan_at(&w, 300000 - 400, 2000, tx, &len) == 1 && w.last_handle == 0 && w.last_warning == 1);
    gzp_wport_close(&w);

    /* B M-1: change too small to pay a child is no handle. At 0.1 sat/vB the ceiling is
     * 1 sat/vB; a one-input funding with change is 154 vB and pays 16, so the least
     * handle is 330 + (154 + 111) - 16 = 579 */
    least = gzt_funding_handle_min(ceil1, 154, 16);
    CHECK(least == 579);
    for (int s = GZ_FUND_SPEEDUP_AUTO; s <= GZ_FUND_SPEEDUP_NEVER; s++) {
        /* 578 of change: change all the same (the coins' own), but no handle, and warned */
        speedup_wallet(&w, s);
        CHECK(plan_at(&w, 300000 - 16 - (least - 1), 100, tx, &len) == 1);
        CHECK(w.plans[0].info.has_change && w.plans[0].info.change == least - 1 && w.plans[0].info.vsize == 154 &&
              w.plans[0].info.fee == 16);
        CHECK(w.last_handle == 0 && w.last_warning == 1);
        gzp_wport_close(&w);
        /* 579: a handle, no warning, and no server asked */
        speedup_wallet(&w, s);
        CHECK(plan_at(&w, 300000 - 16 - least, 100, tx, &len) == 1);
        CHECK(w.plans[0].info.has_change && w.plans[0].info.change == least);
        CHECK(w.last_handle == 1 && w.last_warning == 0 && mm_calls == 0);
        gzp_wport_close(&w);
    }
    /* with a second coin, a wanted handle takes it: 578 alone, so auto adds the 5,000 coin */
    speedup_wallet_with(&w, GZ_FUND_SPEEDUP_AUTO, 5000);
    CHECK(plan_at(&w, 300000 - 16 - (least - 1), 100, tx, &len) == 1);
    CHECK(w.plans[0].info.selection.n_selected == 2 && w.plans[0].info.has_change && w.last_handle == 1 &&
          w.last_warning == 0);
    CHECK(w.plans[0].info.change ==
          300000 + 5000 - (300000 - 16 - (least - 1)) - w.plans[0].info.fee && w.plans[0].info.change >= least);
    gzp_wport_close(&w);
    /* never wants none: the first selection that leaves change, one coin, no handle, and warned */
    speedup_wallet_with(&w, GZ_FUND_SPEEDUP_NEVER, 5000);
    CHECK(plan_at(&w, 300000 - 16 - (least - 1), 100, tx, &len) == 1);
    CHECK(w.plans[0].info.selection.n_selected == 1 && w.plans[0].info.change == least - 1 && w.last_handle == 0 &&
          w.last_warning == 1);
    gzp_wport_close(&w);
}

/* The servers' answer comes later (GZP_WPORT_LATER): the plan stands at once, and its warning is given with the
 * answer, once, by the same rule as before; an answer nobody waits for says nothing. */
static void test_speedup_warning_later(void)
{
    static gzp_wport_t w;
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    speedup_wallet(&w, GZ_FUND_SPEEDUP_AUTO);
    mm_answered = GZP_WPORT_LATER;
    gzp_wport_mempool_answer(&w, 1, 1500);              /* no plan yet */
    CHECK(w.last_warning == 0);
    CHECK(plan_at(&w, 300000 - 400, 2000, tx, &len) == 1 && w.last_handle == 0);
    CHECK(w.last_warning == 0 && w.warn_waits == 1 && mm_calls == 1);
    gzp_wport_mempool_answer(&w, 1, 1500);
    CHECK(w.last_warning == 1 && w.warn_waits == 0);    /* 2,000 is within twice 1,500 */
    w.last_warning = 0;
    gzp_wport_mempool_answer(&w, 1, 1500);
    CHECK(w.last_warning == 0);                         /* once */
    gzp_wport_close(&w);
    speedup_wallet(&w, GZ_FUND_SPEEDUP_AUTO);
    mm_answered = GZP_WPORT_LATER;
    CHECK(plan_at(&w, 300000 - 400, 2000, tx, &len) == 1);
    gzp_wport_mempool_answer(&w, 0, 1500);              /* no server answered: the floor alone */
    CHECK(w.last_warning == 0 && w.warn_waits == 0);
    gzp_wport_close(&w);
}

/* N-2 (review of PR 90): a plan's change, confirmed, is the wallet's own coin
 * after a restart, and the next plan takes another change index. */
static void test_change_seen_after_restart(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    gzt_coin k, ch, c1;
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    uint64_t change_value;
    open_w(&w);
    w.gap = 20;
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    k = coin(&w, 0, 0, 500000, 0xf5);
    fk_add(&f, &k, 100);
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(plan(&w, 300000, tx, &len) == 1);
    CHECK(w.plans[0].info.has_change && w.plans[0].priv_tx.n_out == 2);
    ch = coin(&w, 1, 0, 1, 0);
    CHECK(memcmp(w.plans[0].priv_tx.out[1].script, ch.script, 34) == 0);   /* the lowest unused change index */
    /* the funding confirms: its change is a coin of the wallet's, buried */
    change_value = w.plans[0].priv_tx.out[1].value;
    memset(&ch, 0, sizeof ch);
    memcpy(ch.txid, w.plans[0].info.txid, 32);
    ch.vout = 1;
    ch.amount = change_value;
    memcpy(ch.script, w.plans[0].priv_tx.out[1].script, 34);
    gzp_wport_close(&w);
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 120;
    fk_add(&f, &ch, 112);
    /* the program starts again */
    open_w(&w);
    w.gap = 20;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.n_coins == 1 && w.coins[0].change == 1 && w.coins[0].index == 0 && w.coins[0].amount == change_value);
    CHECK(plan(&w, 100000, tx, &len) == 1);
    c1 = coin(&w, 1, 1, 1, 0);
    CHECK(w.plans[0].info.has_change && memcmp(w.plans[0].priv_tx.out[1].script, c1.script, 34) == 0);
    gzp_wport_close(&w);
}

/* N-2: the change chain is read until 20 unused addresses in a row (a gap
 * limit), not a fixed 0 to 19, and next_change goes past the highest used. */
static void test_change_gap_limit(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    open_w(&w);
    w.gap = 20;
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    for (uint32_t j = 0; j <= 30; j += 10) {
        gzt_coin c = coin(&w, 1, j, 10000 + j, (uint8_t)(0x80 + j));
        fk_add(&f, &c, 100);
    }
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.n_coins == 4);
    CHECK(w.next_change == 31);
    gzp_wport_close(&w);
}

/* N-2: a change output still in the mempool is not a coin, but its index is
 * used: the next change index goes past it. */
static void test_unconfirmed_change_counts(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    gzt_coin c;
    open_w(&w);
    w.gap = 20;
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    c = coin(&w, 1, 5, 40000, 0x95);
    fk_add(&f, &c, 100);
    f.out[f.n - 1].confirmed = false;
    f.out[f.n - 1].height = 0;
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.n_coins == 0);
    CHECK(w.next_change == 6);
    gzp_wport_close(&w);
}

/* A change mark kept in memory, as the sealed file keeps it across restarts. */
typedef struct {
    uint32_t v;
    int fail, saves, wide;
    int wv, cleared;   /* the last save's wide flag; saves with it 0 */
} mark_store;

static int ms_load(void *ctx, uint32_t *mark, int *wide)
{
    *mark = ((mark_store *)ctx)->v;
    *wide = ((mark_store *)ctx)->wide;
    return 0;
}

static int ms_save(void *ctx, uint32_t mark, int wide)
{
    mark_store *s = ctx;
    if (s->fail) return -1;
    s->v = mark;
    s->wv = wide;
    if (!wide) s->cleared++;
    s->saves++;
    return 0;
}

/* The plan in slot 0 signed: from here its change index may be on the chain. */
static int sign0(gzp_wport_t *w)
{
    static uint8_t out[GZ_FUND_MAX_TX];
    size_t n = 0;
    return w->port.sign_plan(w->port.ctx, w->plans[0].info.txid, out, sizeof out, &n);
}

static void open_marked(gzp_wport_t *w, mark_store *ms)
{
    gzp_wport_marks_t m = {ms_load, ms_save, ms};
    open_w(w);
    w->gap = 20;
    CHECK(gzp_wport_set_marks(w, &m) == 0);
}

/* The change of a plan, as the coin it becomes once its funding confirms. */
static gzt_coin change_of(const gzt_funding *p, uint32_t index)
{
    gzt_coin c;
    memset(&c, 0, sizeof c);
    memcpy(c.txid, p->info.txid, 32);
    c.vout = 1;
    c.amount = p->priv_tx.out[1].value;
    c.change = 1;
    c.index = index;
    memcpy(c.script, p->priv_tx.out[1].script, 34);
    return c;
}

/* M-3 (review of PR 91): 20 plans released unfunded take 20 change indexes;
 * the funded one after them takes the 21st. After a restart its change must
 * be listed: the kept mark says how far the change chain was handed out. */
static void test_change_after_released_plans(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    gzt_coin k, ch;
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    memset(&ms, 0, sizeof ms);
    open_marked(&w, &ms);
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    k = coin(&w, 0, 0, 500000, 0xf6);
    fk_add(&f, &k, 100);
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    for (int i = 0; i < 20; i++) {
        CHECK(plan(&w, 300000, tx, &len) == 1);
        CHECK(sign0(&w) == 1);   /* signed and never funded (a broadcast that failed): the index stays taken */
        w.port.release(w.port.ctx, tx, len);
    }
    CHECK(plan(&w, 300000, tx, &len) == 1);   /* the one that is funded */
    ch = change_of(&w.plans[0], 20);
    CHECK(ms.v == 21);
    gzp_wport_close(&w);
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 120;
    fk_add(&f, &ch, 112);
    open_marked(&w, &ms);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.n_coins == 1 && w.coins[0].change == 1 && w.coins[0].amount == ch.amount);
    CHECK(w.next_change == 21);
    gzp_wport_close(&w);
}

/* M-3: 21 fundings in a row, each spending the change of the one before, so
 * every earlier change address is spent and looks unused to the unspent-
 * outputs lookup. After a restart the live change must be listed. */
static void test_chained_change_after_restart(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    gzt_coin cur;
    uint32_t h = 100;
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    memset(&ms, 0, sizeof ms);
    open_marked(&w, &ms);
    cur = coin(&w, 0, 0, 2000000, 0xf7);
    for (uint32_t i = 0; i < 21; i++) {
        CHECK(gzp_wport_publish(&w, &cur, &h, 1, 110) == 0);
        CHECK(plan(&w, 20000, tx, &len) == 1);
        cur = change_of(&w.plans[0], i);
        CHECK(sign0(&w) == 1);
        w.port.release(w.port.ctx, tx, len);   /* broadcast and done: the plan is no longer held */
    }
    gzp_wport_close(&w);
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 130;
    fk_add(&f, &cur, 120);   /* only the last change is unspent */
    view.ctx = &f;
    view.ops = &fk_ops;
    open_marked(&w, &ms);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.n_coins == 1 && w.coins[0].change == 1 && w.coins[0].index == 20);
    gzp_wport_close(&w);
}

/* M-3: the mark is kept before its index is used: a plan whose mark cannot
 * be saved is refused, and takes no index. */
static void test_mark_saved_before_use(void)
{
    static gzp_wport_t w;
    mark_store ms;
    gzt_coin k;
    uint32_t h = 100;
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    memset(&ms, 0, sizeof ms);
    open_marked(&w, &ms);
    k = coin(&w, 0, 0, 500000, 0xf8);
    CHECK(gzp_wport_publish(&w, &k, &h, 1, 110) == 0);
    ms.fail = 1;
    CHECK(plan(&w, 300000, tx, &len) == 0);
    CHECK(w.next_change == 0 && ms.v == 0);
    ms.fail = 0;
    CHECK(plan(&w, 300000, tx, &len) == 1);
    CHECK(ms.v == 1 && ms.saves == 1 && w.next_change == 1);
    gzp_wport_close(&w);
}

/* Follow-up of the review of PR 91: a change index that never left the port
 * (its plan refused inside it) is handed back, so 20 refused plans do not push
 * the next change 20 addresses on; the mark is saved once. A plan released
 * unsigned keeps its index: its address was shown to the lobby's members in
 * the proposal (L-2, review B of PR 93). */
static void test_unsent_index_handed_back(void)
{
    static gzp_wport_t w;
    mark_store ms;
    gzt_coin k;
    uint32_t h = 100;
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    memset(&ms, 0, sizeof ms);
    open_marked(&w, &ms);
    k = coin(&w, 0, 0, 500000, 0xe2);
    CHECK(gzp_wport_publish(&w, &k, &h, 1, 110) == 0);
    for (int i = 0; i < 20; i++)
        CHECK(plan(&w, 5000000, tx, &len) == 0);   /* refused: more than the wallet holds */
    CHECK(w.next_change == 0);
    CHECK(plan(&w, 300000, tx, &len) == 1);
    CHECK(w.plans[0].info.change_index == 0);
    CHECK(ms.v == 1 && ms.saves == 1 && w.next_change == 1);
    w.port.release(w.port.ctx, tx, len);   /* never signed, but shown to the lobby */
    CHECK(plan(&w, 300000, tx, &len) == 1);
    CHECK(w.plans[0].info.change_index == 1);
    gzp_wport_close(&w);
}

/* A signed plan's change index is never handed back, released or not. */
static void test_sent_index_kept(void)
{
    static gzp_wport_t w;
    mark_store ms;
    gzt_coin k;
    uint32_t h = 100;
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    memset(&ms, 0, sizeof ms);
    open_marked(&w, &ms);
    k = coin(&w, 0, 0, 500000, 0xe3);
    CHECK(gzp_wport_publish(&w, &k, &h, 1, 110) == 0);
    CHECK(plan(&w, 300000, tx, &len) == 1);
    CHECK(sign0(&w) == 1);
    w.port.release(w.port.ctx, tx, len);
    CHECK(plan(&w, 300000, tx, &len) == 1);
    CHECK(w.plans[0].info.change_index == 1);
    gzp_wport_close(&w);
}

/* Follow-up of the review of PR 91: a host's port with no kept mark plans
 * nothing (its change index could be handed out again after a restart). */
static void test_no_marks_refused(void)
{
    static gzp_wport_t w;
    mark_store ms;
    gzp_wport_marks_t m = {ms_load, ms_save, &ms};
    gzt_coin k;
    uint32_t h = 100;
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    memset(&ms, 0, sizeof ms);
    open_w(&w);
    gzp_wport_require_marks(&w);
    k = coin(&w, 0, 0, 500000, 0xe4);
    CHECK(gzp_wport_publish(&w, &k, &h, 1, 110) == 0);
    CHECK(plan(&w, 300000, tx, &len) == 0);
    CHECK(w.next_change == 0);
    CHECK(gzp_wport_set_marks(&w, &m) == 0);
    CHECK(plan(&w, 300000, tx, &len) == 1);
    CHECK(ms.v == 1);
    gzp_wport_close(&w);
}

/* Follow-up of the review of PR 91, the restore case: with no mark (a restore
 * from the words into a new folder, or the file lost) the change chain is read
 * wide, so change past 20 unused addresses, spent ones between, is still
 * found; the mark is then saved past it, and the next start is not wide. */
static void test_wide_scan_without_mark(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    gzt_coin c;
    memset(&ms, 0, sizeof ms);
    ms.wide = 1;
    open_marked(&w, &ms);
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    c = coin(&w, 1, 300, 40000, 0xe5);
    fk_add(&f, &c, 100);
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.n_coins == 1 && w.coins[0].change == 1 && w.coins[0].index == 300);
    CHECK(ms.v == 301 && w.next_change == 301 && w.wide == 0);
    gzp_wport_close(&w);
}

static int coins_json_has(gzp_wport_t *w, const char *want)
{
    gzp_wport_coins_t c;
    char js[512];
    gzp_wport_coins(w, &c);
    return gzp_wport_coins_json(&c, js, sizeof js) > 0 && has(js, want);
}

/* H-1 (review B of PR 93): a wide read asks each change address's history,
 * spent outputs too. Change 0 to 39 all spent (chained fundings), none left:
 * the next change is 40, and the mark is kept there, the read settled. */
static void test_wide_reads_spent_change(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    memset(&ms, 0, sizeof ms);
    ms.wide = 1;
    open_marked(&w, &ms);
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    for (uint32_t j = 0; j < 40; j++) {
        gzt_coin c = coin(&w, 1, j, 1, 0);
        memcpy(f.spent[f.n_spent++], c.script, 34);
    }
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.next_change == 40);
    CHECK(ms.v == 40 && ms.wv == 0 && w.wide == 0);
    CHECK(coins_json_has(&w, "\"change_mark\":\"kept\""));
    gzp_wport_close(&w);
}

/* H-1: a server that refuses one change address's history, again and again:
 * the address counts as used, but the read is not settled: no mark kept with
 * the wide read cleared, the wide read still pending, and no plan. */
static void test_wide_history_refused(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    gzt_coin k, b;
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    memset(&ms, 0, sizeof ms);
    ms.wide = 1;
    open_marked(&w, &ms);
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    for (uint32_t j = 0; j < 10; j++) {
        gzt_coin c = coin(&w, 1, j, 1, 0);
        memcpy(f.spent[f.n_spent++], c.script, 34);
    }
    b = coin(&w, 1, 5, 1, 0);
    memcpy(f.hist_script, b.script, 34);
    f.hist_as = GZ_CHAIN_REJECTED;
    f.hist_left = 1000000;
    k = coin(&w, 0, 0, 500000, 0xe8);
    fk_add(&f, &k, 100);
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_view(&w, &view) == 0);   /* refused once, twice: asked again */
    CHECK(gzp_wport_scan_view(&w, &view) == 0);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);   /* three in a row: left out, counted as used */
    CHECK(w.next_change >= 10);
    CHECK(w.wide_reach == 1200);   /* how far the pass read (P97-2) */
    CHECK(ms.cleared == 0 && w.wide == 1);
    CHECK(coins_json_has(&w, "\"change_mark\":\"history_refused\""));   /* the cause, not "reading" (P97-1) */
    CHECK(plan(&w, 100000, tx, &len) == 0);
    gzp_wport_close(&w);
}

/* D-chainwire-2: a source that no longer has the data (a pruned node's GZ_CHAIN_NEEDS_OTHER_SOURCE) is no answer,
 * never "never used" or "no coins": for a receive address's history, a change address's history in a wide read,
 * and an address's outputs, nothing is published, the error says needs_other_source (never not_found), and the
 * list is published once a source answers. Asked a hundred times, it is never settled by the refusal count that
 * a REJECTED reaches after three. */
static void test_needs_other_source(void)
{
    for (int k = 0; k < 3; k++) {
        static gzp_wport_t w;
        mark_store ms;
        fake_chain f;
        gz_chain view;
        gzt_coin c, b;
        gzp_wport_coins_t cl;
        memset(&ms, 0, sizeof ms);
        ms.wide = k == 1;
        open_marked(&w, &ms);
        w.gap = 1;
        memset(&f, 0, sizeof f);
        f.tip_before = f.tip_later = 110;
        c = coin(&w, 0, 0, 500000, 0xd1);
        fk_add(&f, &c, 100);
        b = k == 1 ? coin(&w, 1, 0, 1, 0) : c;
        if (k == 2) {
            f.outputs_fails = 100;
            f.fail_as = GZ_CHAIN_NEEDS_OTHER_SOURCE;
        } else {
            memcpy(f.hist_script, b.script, 34);
            f.hist_as = GZ_CHAIN_NEEDS_OTHER_SOURCE;
            f.hist_left = 100;
        }
        view.ctx = &f;
        view.ops = &fk_ops;
        for (int i = 0; i < 100; i++) CHECK(gzp_wport_scan_view(&w, &view) == 0);
        CHECK(w.published == 0 && w.n_coins == 0);
        gzp_wport_coins(&w, &cl);
        CHECK(cl.state == GZP_COINS_SCANNING && cl.error && !strcmp(cl.error, "needs_other_source"));
        CHECK(coins_json_has(&w, "\"error\":\"needs_other_source\"") && !coins_json_has(&w, "not_found"));
        CHECK(gzp_wport_scan_view(&w, &view) == 1 && w.n_coins == 1);   /* a source that answers: published */
        gzp_wport_close(&w);
    }
    /* the coin list's words for every code: 16 has its own, and none but NOT_FOUND says not_found */
#define GZT_NAME(code) CHECK(strcmp(gzp_wport_result_name(code), "not_found") != 0 || (code) == GZ_CHAIN_NOT_FOUND);
    GZ_CHAIN_RESULT_LIST(GZT_NAME)
#undef GZT_NAME
    CHECK(!strcmp(gzp_wport_result_name(GZ_CHAIN_NEEDS_OTHER_SOURCE), "needs_other_source"));
}

/* H-1: the servers disagree about an address's history: nothing is published,
 * the wide read stays pending, and no plan is made even from coins known. */
static void test_wide_history_disagree(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    gzt_coin k, b;
    uint32_t h = 100;
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    memset(&ms, 0, sizeof ms);
    ms.wide = 1;
    open_marked(&w, &ms);
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    b = coin(&w, 1, 0, 1, 0);
    memcpy(f.hist_script, b.script, 34);
    f.hist_as = GZ_CHAIN_DISAGREE;
    f.hist_left = 1000000;
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_view(&w, &view) == 0);
    CHECK(ms.cleared == 0 && w.wide == 1);
    k = coin(&w, 0, 0, 500000, 0xe9);
    CHECK(gzp_wport_publish(&w, &k, &h, 1, 110) == 0);
    CHECK(plan(&w, 100000, tx, &len) == 0);
    CHECK(w.next_change == 0);
    gzp_wport_close(&w);
}

/* M-3 (review B of PR 93; A's M1): a change address left out (more outputs
 * than the chain port's cap) counts as used. */
static void test_left_out_change_counts_used(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    memset(&ms, 0, sizeof ms);
    open_marked(&w, &ms);
    dust_view(&w, &f, &view, 1, 3, 1025);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.next_change == 4);
    gzp_wport_close(&w);
}

/* A's M1: dust past the cap on the last change address, then a restore: the
 * wide read knows the address was used, so the mark is kept above it. */
static void test_dust_past_cap_after_restore(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    memset(&ms, 0, sizeof ms);
    ms.wide = 1;
    open_marked(&w, &ms);
    dust_view(&w, &f, &view, 1, 40, 1025);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.next_change == 41);
    CHECK(ms.v == 41 && ms.wv == 0 && w.wide == 0);
    gzp_wport_close(&w);
}

/* M-3: past index 256 too, one refusal is asked again, not left out at once. */
static void test_refusal_past_256_asked_again(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    gzt_coin b;
    memset(&ms, 0, sizeof ms);
    ms.v = 290;   /* change handed out to 289 */
    open_marked(&w, &ms);
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    b = coin(&w, 1, 300, 1, 0);
    memcpy(f.bad_script, b.script, 34);
    f.bad_as = GZ_CHAIN_NOT_FOUND;
    f.bad_limited = 1;
    f.bad_left = 1;
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_view(&w, &view) == 0);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(coins_json_has(&w, "\"state\":\"complete\""));
    gzp_wport_close(&w);
}

/* M-4 (review B of PR 93): a plan in the journal, adopted after a restart
 * whose change mark was lost, raises the mark past its change index. */
static void test_adopt_raises_mark(void)
{
    static gzp_wport_t a, b;
    mark_store ma, mb;
    gzt_coin k;
    uint32_t h = 100;
    static uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    memset(&ma, 0, sizeof ma);
    memset(&mb, 0, sizeof mb);
    open_marked(&a, &ma);
    k = coin(&a, 0, 0, 500000, 0xea);
    CHECK(gzp_wport_publish(&a, &k, &h, 1, 110) == 0);
    a.next_change = 50;
    CHECK(plan(&a, 300000, tx, &len) == 1);
    CHECK(a.plans[0].info.change_index == 50);
    gzp_wport_close(&a);
    open_marked(&b, &mb);
    CHECK(b.port.adopt(b.port.ctx, tx, len, factory, 300000) == 0);   /* not this run's plan */
    CHECK(b.next_change == 51 && mb.v == 51);
    gzp_wport_close(&b);
}

/* L2 (review A of PR 93): a scan stopped by a failed key derivation keeps the
 * wide read pending and saves no mark. */
static void test_failed_derivation_keeps_wide(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    memset(&ms, 0, sizeof ms);
    ms.wide = 1;
    open_marked(&w, &ms);
    w.wnet = (gzw_network)77;   /* no such network: every derivation fails */
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    view.ctx = &f;
    view.ops = &fk_ops;
    (void)gzp_wport_scan_view(&w, &view);
    CHECK(ms.cleared == 0 && w.wide == 1);
    w.wnet = GZW_NET_SIGNET;
    gzp_wport_close(&w);
}

/* M-1 (review B of PR 93): a pending wide read is kept durably at once, and no
 * plan is made until it is done (a plan would write the file as if it were). */
static void test_wide_pending_kept_and_plans_refused(void)
{
    static gzp_wport_t w;
    mark_store ms;
    gzt_coin k;
    uint32_t h = 100;
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    memset(&ms, 0, sizeof ms);
    ms.wide = 1;
    open_marked(&w, &ms);
    CHECK(ms.saves == 1 && ms.wv == 1);
    k = coin(&w, 0, 0, 500000, 0xeb);
    CHECK(gzp_wport_publish(&w, &k, &h, 1, 110) == 0);
    CHECK(plan(&w, 100000, tx, &len) == 0);
    CHECK(w.next_change == 0 && ms.saves == 1 && ms.wv == 1);
    gzp_wport_close(&w);
}

/* M-2 (review B of PR 93; A's M2): a change.gzm that did not open is read as
 * missing (wide), and the person is told in status.coins. */
static void test_not_opened_told(void)
{
    static gzp_wport_t w;
    mark_store ms;
    memset(&ms, 0, sizeof ms);
    ms.wide = 2;
    open_marked(&w, &ms);
    CHECK(w.wide == 1);
    CHECK(coins_json_has(&w, "\"change_mark\":\"not_opened\""));
    gzp_wport_close(&w);
}

/* B2-2 (review B of PR 93): a spend-back is made while a wide read is
 * pending, at an index above what that read can collide with, kept as the
 * mark with the read still pending. (Today only a plan this run made can be
 * spent back, and plans are refused while a read is pending, so the test sets
 * the pending read by hand after the plan.) */
static void test_spend_back_during_pending_read(void)
{
    static gzp_wport_t w;
    mark_store ms;
    gzt_coin k;
    uint32_t h = 100;
    static uint8_t tx[GZ_FUND_MAX_TX], sb[GZ_FUND_MAX_TX];
    size_t len, sbl = 0;
    memset(&ms, 0, sizeof ms);
    open_marked(&w, &ms);
    k = coin(&w, 0, 0, 500000, 0xec);
    CHECK(gzp_wport_publish(&w, &k, &h, 1, 110) == 0);
    CHECK(plan(&w, 300000, tx, &len) == 1);
    w.wide = 1;
    /* no pass of the read yet: where the chain is used is not known (P97-2);
     * status says so (L-2, review B of PR 101) */
    CHECK(w.port.spend_back(w.port.ctx, w.plans[0].info.txid, 0, 200, sb, sizeof sb, &sbl) == 0);
    CHECK(coins_json_has(&w, "\"refused\":\"spend_back_before_first_pass\""));
    w.wide_reach = 1350;   /* a pass read the change chain to index 1,349 */
    CHECK(w.port.spend_back(w.port.ctx, w.plans[0].info.txid, 0, 200, sb, sizeof sb, &sbl) == 1);
    CHECK(ms.v == 1351 && ms.wv == 1 && w.next_change == 1351);
    gzp_wport_close(&w);
}

/* B2-2: a wide read that cannot settle is asked again while it is pending,
 * not only at the next start: three refusals, then answers. */
static void test_pending_read_asked_again(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    gzt_coin b;
    memset(&ms, 0, sizeof ms);
    ms.wide = 1;
    open_marked(&w, &ms);
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    b = coin(&w, 1, 5, 1, 0);
    memcpy(f.hist_script, b.script, 34);
    f.hist_as = GZ_CHAIN_REJECTED;
    f.hist_left = 3;
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_until(&w, &view, 1) == 1);
    CHECK(w.wide == 0 && ms.cleared == 1 && ms.wv == 0);
    gzp_wport_close(&w);
}

/* B2-3 (review B of PR 93): a spend-back in the journal, not in any mempool,
 * the mark lost, then a restore: the spend-back raises the mark, and the next
 * plan does not pay its change address again. */
static void test_journaled_spend_back_raises_mark(void)
{
    static gzp_wport_t a, b;
    mark_store ma, mb;
    fake_chain f;
    gz_chain view;
    gzt_coin k;
    uint32_t h = 100;
    static uint8_t tx[GZ_FUND_MAX_TX], sb[GZ_FUND_MAX_TX], st[GZ_FUND_MAX_TX];
    size_t len, sbl = 0, stl = 0;
    memset(&ma, 0, sizeof ma);
    memset(&mb, 0, sizeof mb);
    open_marked(&a, &ma);
    k = coin(&a, 0, 0, 500000, 0xed);
    CHECK(gzp_wport_publish(&a, &k, &h, 1, 110) == 0);
    CHECK(plan(&a, 300000, tx, &len) == 1);   /* change 0 */
    CHECK(a.port.spend_back(a.port.ctx, a.plans[0].info.txid, 0, 200, sb, sizeof sb, &sbl) == 1);   /* change 1 */
    CHECK(gz_fund_tx_strip(sb, sbl, st, sizeof st, &stl));
    gzp_wport_close(&a);
    mb.wide = 1;   /* the mark lost: a restore */
    open_marked(&b, &mb);
    CHECK(b.port.note_tx != NULL);
    if (b.port.note_tx) b.port.note_tx(b.port.ctx, st, stl);
    CHECK(b.next_change == 2 && mb.v == 2 && mb.wv == 1);
    memset(&f, 0, sizeof f);   /* nothing on chain: the spend-back was never seen */
    f.tip_before = f.tip_later = 110;
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_view(&b, &view) == 1);
    CHECK(b.wide == 0 && mb.v == 2);
    k = coin(&b, 0, 0, 500000, 0xee);
    CHECK(gzp_wport_publish(&b, &k, &h, 1, 110) == 0);
    CHECK(plan(&b, 300000, tx, &len) == 1);
    CHECK(b.plans[0].info.change_index == 2);   /* not 1, the spend-back's */
    gzp_wport_close(&b);
}

/* B2-1 (review B of PR 93): a history of "never used" for an address that has
 * unspent outputs is a server that lies or lags: the address counts as used,
 * the read is not settled. Change address 3, and receive address 0. */
static void test_history_zero_with_outputs(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    gzt_coin c;
    for (int chain = 1; chain >= 0; chain--) {
        memset(&ms, 0, sizeof ms);
        ms.wide = 1;
        open_marked(&w, &ms);
        memset(&f, 0, sizeof f);
        f.tip_before = f.tip_later = 110;
        c = coin(&w, (uint32_t)chain, chain ? 3 : 0, 40000, 0xf1);
        fk_add(&f, &c, 100);
        memcpy(f.hist_script, c.script, 34);
        f.hist_as = GZ_CHAIN_OK;   /* answered with zero counts */
        f.hist_left = 1000000;
        view.ctx = &f;
        view.ops = &fk_ops;
        CHECK(gzp_wport_scan_view(&w, &view) == 1);
        CHECK(w.wide == 1 && ms.cleared == 0);
        if (chain) CHECK(w.next_change >= 4);
        gzp_wport_close(&w);
    }
}

/* B2-4 (review B of PR 93): while a wide read is pending, can_plan cannot
 * tell (coins_unknown), and status.coins says why; a server with no history
 * call says that, not "reading" for ever (review A, round 2). */
static void test_can_plan_while_pending(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    gzt_coin k;
    uint32_t h = 100;
    uint64_t have;
    size_t n;
    memset(&ms, 0, sizeof ms);
    ms.wide = 1;
    open_marked(&w, &ms);
    k = coin(&w, 0, 0, 500000, 0xf2);
    CHECK(gzp_wport_publish(&w, &k, &h, 1, 110) == 0);
    CHECK(w.port.can_plan(w.port.ctx, 100000, 100, &have, &n) == -1);
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    view.ctx = &f;
    view.ops = &fk_ops_nohist;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.wide == 1 && coins_json_has(&w, "\"change_mark\":\"no_history\""));
    gzp_wport_close(&w);
}

/* B2-5 (review B of PR 93): past index 1,000 a wide read goes 200 past the
 * highest used address, so 20 or more abandoned lobbies in a row do not hide
 * the change after them. Change used at 1,150 only. */
static void test_wide_gap_past_1000(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    gzt_coin c;
    memset(&ms, 0, sizeof ms);
    ms.wide = 1;
    open_marked(&w, &ms);
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    c = coin(&w, 1, 1150, 40000, 0xf3);
    fk_add(&f, &c, 100);
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.next_change == 1151 && ms.v == 1151 && w.wide == 0);
    gzp_wport_close(&w);
}

static long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* M1 (review A of PR 97), P97-1 (review B): a wide read that does not settle
 * is asked again later and later: the base doubled each time, capped. */
static void test_retry_backs_off(void)
{
    CHECK(gzp_wport_retry_ms(15000, 0) == 15000);
    CHECK(gzp_wport_retry_ms(15000, 1) == 30000);
    CHECK(gzp_wport_retry_ms(15000, 2) == 60000);
    CHECK(gzp_wport_retry_ms(15000, 5) == 480000);
    CHECK(gzp_wport_retry_ms(15000, 6) == GZP_WPORT_RETRY_CAP_MS);
    CHECK(gzp_wport_retry_ms(15000, 1000) == GZP_WPORT_RETRY_CAP_MS);
}

/* P97-1: a history refused: scan_until backs off between the reads; after
 * GZP_WPORT_UNSETTLED_MAX of them it asks again only slowly (R2-3, review B
 * of PR 97), and settles once the refusals stop. */
static void test_refused_for_good_backs_off_and_stops(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    gzt_coin b;
    long t0, dt;
    memset(&ms, 0, sizeof ms);
    ms.wide = 1;
    open_marked(&w, &ms);
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    b = coin(&w, 1, 5, 1, 0);
    memcpy(f.hist_script, b.script, 34);
    f.hist_as = GZ_CHAIN_REJECTED;
    f.hist_left = GZP_WPORT_UNSETTLED_MAX + 3;   /* refused through the tenth read and one slow one */
    f.stop_w = &w;
    f.stop_after = 40;   /* a time limit */
    view.ctx = &f;
    view.ops = &fk_ops;
    w.slow_retry_ms = 300;
    t0 = now_ms();
    CHECK(gzp_wport_scan_until(&w, &view, 2) == 1);
    dt = now_ms() - t0;
    /* two refusals asked again 2 and 4 ms apart (R2-1), GZP_WPORT_UNSETTLED_MAX
     * reads that did not settle 2, 4, ... 512 ms apart, then slowly (300 ms
     * here, an hour in the program), until the read settles */
    CHECK(f.tip_calls == GZP_WPORT_UNSETTLED_MAX + 4);
    if (dt < 1600) fprintf(stderr, "scan_until took %ld ms, want at least 1600 (the backoff)\n", dt);
    CHECK(dt >= 1600);   /* the waits alone; each read itself takes a while (1,200 addresses) */
    CHECK(w.wide == 0 && ms.cleared == 1);
    CHECK(coins_json_has(&w, "\"change_mark\":\"kept\""));
    gzp_wport_close(&w);
}

/* P97-1: with no history call the read cannot settle: scan_until stops after
 * the first read and says so (no_history), plans still refused. */
static void test_no_history_stops_asking(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    memset(&ms, 0, sizeof ms);
    ms.wide = 1;
    open_marked(&w, &ms);
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    f.stop_w = &w;
    f.stop_after = 6;
    view.ctx = &f;
    view.ops = &fk_ops_nohist;
    CHECK(gzp_wport_scan_until(&w, &view, 1) == 1);
    CHECK(f.tip_calls == 1 && w.wide == 1);
    CHECK(coins_json_has(&w, "\"change_mark\":\"no_history\""));
    gzp_wport_close(&w);
}

/* P97-4 (review B of PR 97): a server without the history route (404) is
 * no_history too, not a lookup failure asked again for ever. */
static void test_history_route_missing(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    memset(&ms, 0, sizeof ms);
    ms.wide = 1;
    open_marked(&w, &ms);
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    f.hist_unsupported = 1;
    f.stop_w = &w;
    f.stop_after = 6;
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_until(&w, &view, 1) == 1);
    CHECK(f.tip_calls == 1 && w.wide == 1);
    CHECK(coins_json_has(&w, "\"change_mark\":\"no_history\""));
    gzp_wport_close(&w);
}

/* P97-1: a failed key derivation cannot settle either: one read, then stop. */
static void test_failed_derivation_stops_asking(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    memset(&ms, 0, sizeof ms);
    ms.wide = 1;
    open_marked(&w, &ms);
    w.wnet = (gzw_network)77;
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    f.stop_w = &w;
    f.stop_after = 6;
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_until(&w, &view, 1) == 1);
    CHECK(f.tip_calls == 1 && w.wide == 1 && ms.cleared == 0);
    CHECK(coins_json_has(&w, "\"change_mark\":\"derivation_failed\""));
    w.wnet = GZW_NET_SIGNET;
    gzp_wport_close(&w);
}

/* P97-5 (review B of PR 97): change handed out near the end of what a scan
 * reads (a journaled index of 4,076 or above) settles the read with a warning,
 * too_many_addresses, rather than leaving it pending for good: the mark is
 * kept, so nothing below it is handed out again. */
static void test_mark_near_the_end_settles(void)
{
    static gzp_wport_t w;
    mark_store ms;
    fake_chain f;
    gz_chain view;
    memset(&ms, 0, sizeof ms);
    ms.wide = 1;
    ms.v = 4080;
    open_marked(&w, &ms);
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    view.ctx = &f;
    view.ops = &fk_ops;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.wide == 0 && ms.cleared == 1 && ms.v == 4080);
    CHECK(coins_json_has(&w, "\"change_mark\":\"too_many_addresses\""));
    gzp_wport_close(&w);
}

/* R2-1 (review B of PR 97): a read that publishes nothing (an unreachable
 * server, a 5xx, a malformed answer) is asked again later and later too. */
static void test_lookup_failures_back_off(void)
{
    static gzp_wport_t w;
    fake_chain f;
    gz_chain view;
    long t0, dt;
    open_w(&w);
    w.gap = 2;
    memset(&f, 0, sizeof f);
    f.tip_before = f.tip_later = 110;
    f.outputs_fails = 1000000;
    f.stop_w = &w;
    f.stop_after = 8;
    view.ctx = &f;
    view.ops = &fk_ops;
    t0 = now_ms();
    CHECK(gzp_wport_scan_until(&w, &view, 2) == -1);   /* stopped by the test's limit */
    dt = now_ms() - t0;
    CHECK(f.tip_calls == 8);
    /* seven waits, 2, 4, ... 128 ms (a flat 2 ms each before) */
    if (dt < 250) fprintf(stderr, "scan_until took %ld ms, want at least 250 (the backoff)\n", dt);
    CHECK(dt >= 250);
    gzp_wport_close(&w);
}

/* R2-2 (review B of PR 97): no change index near the end of what a scan
 * reads is handed out: the plan is refused, and status says why. */
static void test_change_chain_full(void)
{
    static gzp_wport_t w;
    mark_store ms;
    gzt_coin k;
    uint32_t h = 100;
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    memset(&ms, 0, sizeof ms);
    open_marked(&w, &ms);
    k = coin(&w, 0, 0, 500000, 0xf5);
    CHECK(gzp_wport_publish(&w, &k, &h, 1, 110) == 0);
    w.next_change = GZP_WPORT_CHANGE_MAX - 20;   /* 20: the gap a scan reads past the mark */
    CHECK(plan(&w, 100000, tx, &len) == 0);
    CHECK(w.next_change == GZP_WPORT_CHANGE_MAX - 20);
    /* beside the change mark's own state, not over it (L3, review A of PR 101) */
    CHECK(coins_json_has(&w, "\"change_mark\":\"kept\"") && coins_json_has(&w, "\"refused\":\"change_chain_full\""));
    gzp_wport_close(&w);
}

/* P97-3 (review B of PR 97): after a restart the engine gives back a plan
 * from its journal with the outputs its inputs spend; the wallet holds it
 * again, so a spend-back (and the signing) can be made for it. */
static void test_spend_back_after_restart_adopted(void)
{
    static gzp_wport_t a, b;
    mark_store ma, mb;
    gzt_coin k;
    uint32_t h = 100;
    static uint8_t tx[GZ_FUND_MAX_TX], sb[GZ_FUND_MAX_TX], sig[GZ_FUND_MAX_TX];
    gz_fund_prevout_t prev[GZ_FUND_MAX_INPUTS];
    size_t len = 0, n_prev = 0, sbl = 0, sl = 0;
    uint8_t txid[32];
    memset(&ma, 0, sizeof ma);
    memset(&mb, 0, sizeof mb);
    open_marked(&a, &ma);
    k = coin(&a, 0, 0, 500000, 0xf6);
    CHECK(gzp_wport_publish(&a, &k, &h, 1, 110) == 0);
    CHECK(a.port.plan(a.port.ctx, 300000, factory, 100, NULL, tx, sizeof tx, &len, prev, GZ_FUND_MAX_INPUTS, &n_prev) ==
          1);
    memcpy(txid, a.plans[0].info.txid, 32);
    gzp_wport_close(&a);
    open_marked(&b, &mb);   /* the restart */
    k = coin(&b, 0, 0, 500000, 0xf6);
    CHECK(gzp_wport_publish(&b, &k, &h, 1, 110) == 0);
    CHECK(b.port.spend_back(b.port.ctx, txid, 0, 200, sb, sizeof sb, &sbl) == 0);   /* not held yet */
    CHECK(b.port.adopt_plan != NULL);
    if (b.port.adopt_plan) CHECK(b.port.adopt_plan(b.port.ctx, tx, len, prev, n_prev, factory, 300000, 100) == 1);
    CHECK(memcmp(b.plans[0].info.txid, txid, 32) == 0);
    CHECK(b.port.spend_back(b.port.ctx, txid, 0, 200, sb, sizeof sb, &sbl) == 1);
    CHECK(b.port.sign_plan(b.port.ctx, txid, sig, sizeof sig, &sl) == 1);
    CHECK(held_by_txid_tag(&b, 0xf6) == 1);   /* its coin is held again */
    gzp_wport_close(&b);
}

/* A plan through the port, with the outputs its inputs spend. */
static int plan_prev(gzp_wport_t *w, uint64_t amount, uint8_t *tx, size_t *len, gz_fund_prevout_t *prev, size_t *n_prev)
{
    return w->port.plan(w->port.ctx, amount, factory, 100, NULL, tx, GZ_FUND_MAX_TX, len, prev, GZ_FUND_MAX_INPUTS,
                        n_prev);
}

/* n coins of 500,000 sat on the first n receive addresses, published. */
static void many_coins(gzp_wport_t *w, int n, uint8_t tag)
{
    static gzt_coin cs[32];
    static uint32_t hs[32];
    for (int i = 0; i < n; i++) {
        cs[i] = coin(w, 0, (uint32_t)i, 500000, (uint8_t)(tag + i));
        hs[i] = 100;
    }
    CHECK(gzp_wport_publish(w, cs, hs, (size_t)n, 110) == 0);
}

/* M-1 (review B of PR 101): as many plans as the engine has factories, 16:
 * a ninth funding in one run is planned. */
static void test_nine_fundings_one_run(void)
{
    static gzp_wport_t w;
    mark_store ms;
    static uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    memset(&ms, 0, sizeof ms);
    open_marked(&w, &ms);
    many_coins(&w, 9, 0x90);
    for (int i = 0; i < 9; i++) CHECK(plan(&w, 100000, tx, &len) == 1);
    gzp_wport_close(&w);
}

/* M-1: a finished factory frees its plan's slot and coins (forget), so a run
 * can fund more than 16 factories. */
static void test_forget_frees_slot(void)
{
    static gzp_wport_t w;
    mark_store ms;
    static uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    memset(&ms, 0, sizeof ms);
    open_marked(&w, &ms);
    many_coins(&w, 1, 0xa0);
    CHECK(w.port.forget != NULL);
    for (int i = 0; i < 20; i++) {
        CHECK(plan(&w, 100000, tx, &len) == 1);
        CHECK(held_by_txid_tag(&w, 0xa0) != 0);
        static const uint8_t none[GZ_FUND_MAX_INPUTS];
        if (w.port.forget) w.port.forget(w.port.ctx, tx, len, none, 1);   /* failed: the coin is free again */
        CHECK(held_by_txid_tag(&w, 0xa0) == 0);
    }
    gzp_wport_close(&w);
}

/* M-1: nine plans from the journal are all held again at a resume. */
static void test_nine_adoptions_at_resume(void)
{
    static gzp_wport_t a, b;
    mark_store ma, mb;
    static uint8_t tx[9][GZ_FUND_MAX_TX];
    static gz_fund_prevout_t prev[9][GZ_FUND_MAX_INPUTS];
    size_t len[9], np[9];
    memset(&ma, 0, sizeof ma);
    memset(&mb, 0, sizeof mb);
    open_marked(&a, &ma);
    many_coins(&a, 9, 0xb0);
    for (int i = 0; i < 9; i++) CHECK(plan_prev(&a, 100000, tx[i], &len[i], prev[i], &np[i]) == 1);
    gzp_wport_close(&a);
    open_marked(&b, &mb);
    many_coins(&b, 9, 0xb0);
    for (int i = 0; i < 9; i++)
        CHECK(b.port.adopt_plan && b.port.adopt_plan(b.port.ctx, tx[i], len[i], prev[i], np[i], factory, 100000, 100) == 1);
    gzp_wport_close(&b);
}

/* M1 (review A of PR 101): a funding without change (its change was dust)
 * is held again after a restart and can be spent back from. */
static void test_adopt_without_change(void)
{
    static gzp_wport_t b;
    mark_store mb;
    static gzt_funding f;
    gzt_funding_request r;
    gzt_coin k;
    uint8_t aux[32];
    static uint8_t tx[GZ_FUND_MAX_TX], sb[GZ_FUND_MAX_TX];
    gz_fund_prevout_t prev[1];
    size_t len = 0, sl = 0, sbl = 0;
    memset(&mb, 0, sizeof mb);
    open_marked(&b, &mb);
    k = coin(&b, 0, 0, 500000, 0xc0);
    memset(&r, 0, sizeof r);
    r.net = GZT_NET_SIGNET;
    r.funding_script = factory;
    r.funding_script_len = 34;
    r.amount = 500000 - 100;   /* what is left after the fee is below dust: no change */
    r.change_index = 7;
    r.fee.rate.sat_per_kvb = 100;
    r.fee.ceiling.sat_per_kvb = 1000;   /* the port's own policy: ten times the rate (adopt checks it) */
    memset(aux, 3, 32);
    {
        gzw_xprv m;   /* the test seed's master: the port keeps none */
        uint8_t sd[64];
        memset(sd, 0x42, 64);
        CHECK(gzw_bip32_master(secp, sd, 64, &m, NULL) == 1);
        CHECK(gzt_funding_build(secp, &m, &r, &k, 1, aux, &f) == GZT_OK && !f.info.has_change);
        gzw_wipe(&m, sizeof m);
    }
    CHECK(gzt_funding_unsigned(&f, tx, sizeof tx, &len) == GZT_OK);
    prev[0].amount = k.amount;
    prev[0].script_len = 34;
    memcpy(prev[0].script, k.script, 34);
    {
        uint32_t hh = 100;
        CHECK(gzp_wport_publish(&b, &k, &hh, 1, 110) == 0);   /* the coin list: adoption checks against it */
    }
    CHECK(b.port.adopt_plan && b.port.adopt_plan(b.port.ctx, tx, len, prev, 1, factory, 500000 - 100, 100) == 1);
    CHECK(b.port.spend_back(b.port.ctx, f.info.txid, 0, 200, sb, sizeof sb, &sbl) == 1);
    (void)sl;
    gzt_funding_wipe(&f);
    gzp_wport_close(&b);
}

/* L-5 (review B of PR 101): the port refuses a plan that is not this
 * wallet's: a foreign input, a P2WSH script with this wallet's key, foreign
 * change, output 0 or its amount not the engine's, and no free slot. */
static void test_adopt_refusals(void)
{
    static gzp_wport_t a, b;
    mark_store ma, mb;
    static uint8_t tx[GZ_FUND_MAX_TX], bad[GZ_FUND_MAX_TX], other[34];
    gz_fund_prevout_t prev[GZ_FUND_MAX_INPUTS], p2[GZ_FUND_MAX_INPUTS];
    size_t len = 0, np = 0;
    gz_tx_info_t info;
    uint64_t amt;
    const uint8_t *scr = NULL;
    size_t sl;
    memset(&ma, 0, sizeof ma);
    memset(&mb, 0, sizeof mb);
    open_marked(&a, &ma);
    many_coins(&a, 1, 0xd0);
    CHECK(plan_prev(&a, 100000, tx, &len, prev, &np) == 1);
    gzp_wport_close(&a);
    open_marked(&b, &mb);
    many_coins(&b, 1, 0xd0);   /* the coin list: adoption checks the journal against it */
    CHECK(b.port.adopt_plan != NULL);
    if (!b.port.adopt_plan) {
        gzp_wport_close(&b);
        return;
    }
    memcpy(p2, prev, sizeof prev);
    p2[0].script[10] ^= 1;   /* a foreign input */
    CHECK(b.port.adopt_plan(b.port.ctx, tx, len, p2, np, factory, 100000, 100) == 0);
    memcpy(p2, prev, sizeof prev);
    p2[0].script[0] = 0x00;   /* P2WSH, this wallet's key bytes */
    CHECK(b.port.adopt_plan(b.port.ctx, tx, len, p2, np, factory, 100000, 100) == 0);
    memcpy(bad, tx, len);   /* foreign change: output 1's key changed */
    CHECK(gz_tx_parse(bad, len, &info) && gz_tx_output(bad, len, &info, 1, &amt, &scr, &sl) && sl == 34);
    if (scr) bad[(size_t)(scr - bad) + 10] ^= 1;
    CHECK(b.port.adopt_plan(b.port.ctx, bad, len, prev, np, factory, 100000, 100) == 0);
    memcpy(other, factory, 34);
    other[5] ^= 1;
    CHECK(b.port.adopt_plan(b.port.ctx, tx, len, prev, np, other, 100000, 100) == 0);   /* output 0 not the engine's */
    CHECK(b.port.adopt_plan(b.port.ctx, tx, len, prev, np, factory, 100001, 100) == 0);  /* nor its amount */
    {
        static uint8_t t2[GZ_FUND_MAX_TX];
        size_t l2;
        many_coins(&b, (int)GZP_WPORT_PLANS, 0x40);   /* every slot taken */
        for (int i = 0; i < (int)GZP_WPORT_PLANS; i++) CHECK(plan(&b, 100000, t2, &l2) == 1);
        CHECK(b.port.adopt_plan(b.port.ctx, tx, len, prev, np, factory, 100000, 100) == 0);
    }
    gzp_wport_close(&b);
}

/* L-4 (review B of PR 101): with no wide read pending, a scan that published
 * nothing is asked again at most 2 minutes apart, not 10. */
static void test_failed_retry_caps(void)
{
    CHECK(gzp_wport_failed_retry_ms(15000, 1, 0) == 30000);
    CHECK(gzp_wport_failed_retry_ms(15000, 5, 0) == GZP_WPORT_RETRY_CAP_PLAIN_MS);
    CHECK(gzp_wport_failed_retry_ms(15000, 5, 1) == 480000);
    CHECK(gzp_wport_failed_retry_ms(15000, 50, 1) == GZP_WPORT_RETRY_CAP_MS);
}

/* F-1 (review B of PR 101, round 2): a factory gone live spent its plan's
 * coins: forget drops them from the list, so the next plan cannot pick a
 * spent coin (its broadcast would be refused, missing inputs). */
static void test_forget_live_drops_coins(void)
{
    static gzp_wport_t w;
    mark_store ms;
    static uint8_t tx[GZ_FUND_MAX_TX], t2[GZ_FUND_MAX_TX];
    gz_fund_prevout_t prev[GZ_FUND_MAX_INPUTS];
    size_t len = 0, l2 = 0, np = 0;
    uint8_t spent[GZ_FUND_MAX_INPUTS];
    memset(&ms, 0, sizeof ms);
    open_marked(&w, &ms);
    many_coins(&w, 2, 0xe0);   /* 0xe0 at receive 0, 0xe1 at receive 1 */
    CHECK(plan_prev(&w, 100000, tx, &len, prev, &np) == 1 && np == 1);
    int first = held_by_txid_tag(&w, 0xe0) ? 0xe0 : 0xe1;
    memset(spent, 1, sizeof spent);
    if (w.port.forget) w.port.forget(w.port.ctx, tx, len, spent, np);   /* live */
    CHECK(held_by_txid_tag(&w, (uint8_t)first) == -1);   /* gone from the list */
    CHECK(plan(&w, 100000, t2, &l2) == 1);
    CHECK(held_by_txid_tag(&w, (uint8_t)(first ^ 1)) == 1);   /* the other coin */
    gzp_wport_close(&w);
}

/* F-1: a dead factory: the input spent elsewhere leaves the list, the others
 * are the wallet's again. */
static void test_forget_dead_mix(void)
{
    static gzp_wport_t w;
    mark_store ms;
    static uint8_t tx[GZ_FUND_MAX_TX], t2[GZ_FUND_MAX_TX];
    gz_fund_prevout_t prev[GZ_FUND_MAX_INPUTS];
    size_t len = 0, l2 = 0, np = 0;
    uint8_t spent[GZ_FUND_MAX_INPUTS];
    gzt_tx parsed;
    int a, b;
    memset(&ms, 0, sizeof ms);
    open_marked(&w, &ms);
    many_coins(&w, 2, 0xf0);
    CHECK(plan_prev(&w, 700000, tx, &len, prev, &np) == 1 && np == 2);   /* both coins */
    CHECK(gzt_tx_parse(tx, len, &parsed) == GZT_OK);
    a = parsed.in[0].prev_txid[0];   /* input 0: spent elsewhere */
    b = parsed.in[1].prev_txid[0];
    memset(spent, 0, sizeof spent);
    spent[0] = GZ_FUND_SPENT_ELSEWHERE;
    if (w.port.forget) w.port.forget(w.port.ctx, tx, len, spent, np);   /* dead */
    CHECK(held_by_txid_tag(&w, (uint8_t)a) == -1);   /* gone */
    CHECK(held_by_txid_tag(&w, (uint8_t)b) == 0);    /* the wallet's again, free */
    CHECK(plan(&w, 100000, t2, &l2) == 1 && held_by_txid_tag(&w, (uint8_t)b) == 1);
    gzp_wport_close(&w);
}

/* The boundary review of PR 101: a journaled plan changed to pay a dear fee
 * (its change lowered) is not adopted: nothing is held, so nothing is signed. */
static void test_adopt_refuses_dear_fee(void)
{
    static gzp_wport_t a, b;
    mark_store ma, mb;
    static uint8_t tx[GZ_FUND_MAX_TX];
    gz_fund_prevout_t prev[GZ_FUND_MAX_INPUTS];
    size_t len = 0, np = 0;
    gz_tx_info_t info;
    uint64_t amt, v = 0;
    const uint8_t *scr = NULL;
    size_t sl = 0;
    memset(&ma, 0, sizeof ma);
    memset(&mb, 0, sizeof mb);
    open_marked(&a, &ma);
    many_coins(&a, 1, 0xd8);
    CHECK(plan_prev(&a, 100000, tx, &len, prev, &np) == 1);
    gzp_wport_close(&a);
    CHECK(gz_tx_parse(tx, len, &info) && gz_tx_output(tx, len, &info, 1, &amt, &scr, &sl) && sl == 34 && scr);
    if (scr) {   /* output 1's value: the 8 bytes before its script's length */
        uint8_t *p = (uint8_t *)(uintptr_t)(scr - 9);
        for (int i = 7; i >= 0; i--) v = (v << 8) | p[i];
        v -= 50000;
        for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i));
    }
    open_marked(&b, &mb);
    many_coins(&b, 1, 0xd8);   /* the coin list: the refusal is the fee's, not the list's */
    CHECK(b.port.adopt_plan && b.port.adopt_plan(b.port.ctx, tx, len, prev, np, factory, 100000, 100) == 0);
    for (int k = 0; k < (int)GZP_WPORT_PLANS; k++) CHECK(!b.used[k]);
    gzp_wport_close(&b);
}

/* The boundary re-review of PR 101: a fee rate so large that ten times it
 * wraps does not open the ceiling: a dear funding is still refused, and
 * nothing is held. */
static void test_adopt_huge_feerate_refused(void)
{
    static gzp_wport_t a, b;
    mark_store ma, mb;
    static uint8_t tx[GZ_FUND_MAX_TX];
    gz_fund_prevout_t prev[GZ_FUND_MAX_INPUTS];
    size_t len = 0, np = 0;
    gz_tx_info_t info;
    uint64_t amt, v = 0;
    const uint8_t *scr = NULL;
    size_t sl = 0;
    gzt_coin k;
    uint32_t h = 100;
    memset(&ma, 0, sizeof ma);
    memset(&mb, 0, sizeof mb);
    open_marked(&a, &ma);
    k = coin(&a, 0, 0, 50000000, 0xd9);   /* 0.5 coin: change large enough to lower a lot */
    CHECK(gzp_wport_publish(&a, &k, &h, 1, 110) == 0);
    CHECK(plan_prev(&a, 100000, tx, &len, prev, &np) == 1);
    gzp_wport_close(&a);
    CHECK(gz_tx_parse(tx, len, &info) && gz_tx_output(tx, len, &info, 1, &amt, &scr, &sl) && sl == 34 && scr);
    if (scr) {   /* the change 20,000,000 sat lower: above any ceiling a fee rate can give */
        uint8_t *p = (uint8_t *)(uintptr_t)(scr - 9);
        for (int i = 7; i >= 0; i--) v = (v << 8) | p[i];
        v -= 20000000;
        for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i));
    }
    open_marked(&b, &mb);
    k = coin(&b, 0, 0, 50000000, 0xd9);
    CHECK(gzp_wport_publish(&b, &k, &h, 1, 110) == 0);   /* the coin list: the refusal is the fee's */
    /* 2^61: ten times it wraps to 2^62, past the library's limit */
    CHECK(b.port.adopt_plan && b.port.adopt_plan(b.port.ctx, tx, len, prev, np, factory, 100000, UINT64_C(1) << 61) == 0);
    for (int i = 0; i < (int)GZP_WPORT_PLANS; i++) CHECK(!b.used[i]);
    gzp_wport_close(&b);
}

/* F2 (the boundary review of PR 101): a journaled plan whose input amount
 * was raised (one that is not spent back) is not held: its inputs are
 * checked against the coin list from the chain; nothing is signed. And
 * before the list is known the plan waits, then is checked. */
static void test_adopt_checks_coin_amounts(void)
{
    static gzp_wport_t a, b, c;
    mark_store ma, mb, mc;
    static uint8_t tx[GZ_FUND_MAX_TX], sb[GZ_FUND_MAX_TX];
    gz_fund_prevout_t prev[GZ_FUND_MAX_INPUTS], bad[GZ_FUND_MAX_INPUTS];
    size_t len = 0, np = 0, sbl = 0;
    uint8_t txid[32];
    memset(&ma, 0, sizeof ma);
    memset(&mb, 0, sizeof mb);
    memset(&mc, 0, sizeof mc);
    open_marked(&a, &ma);
    many_coins(&a, 2, 0x70);
    CHECK(plan_prev(&a, 700000, tx, &len, prev, &np) == 1 && np == 2);
    memcpy(txid, a.plans[0].info.txid, 32);
    gzp_wport_close(&a);
    memcpy(bad, prev, sizeof prev);
    bad[1].amount += 100000;   /* input 1 worth more than it is: the funding's fee would look larger */
    open_marked(&b, &mb);
    many_coins(&b, 2, 0x70);
    CHECK(b.port.adopt_plan && b.port.adopt_plan(b.port.ctx, tx, len, bad, np, factory, 700000, 100) == 0);
    for (int k = 0; k < (int)GZP_WPORT_PLANS; k++) CHECK(!b.used[k]);
    CHECK(b.port.spend_back(b.port.ctx, txid, 0, 200, sb, sizeof sb, &sbl) == 0);
    CHECK(b.port.adopt_plan && b.port.adopt_plan(b.port.ctx, tx, len, prev, np, factory, 700000, 100) == 1);
    gzp_wport_close(&b);
    /* before the coin list: waits, then is checked when it comes */
    open_marked(&c, &mc);
    CHECK(c.port.adopt_plan && c.port.adopt_plan(c.port.ctx, tx, len, bad, np, factory, 700000, 100) == 1);
    many_coins(&c, 2, 0x70);
    for (int k = 0; k < (int)GZP_WPORT_PLANS; k++) CHECK(!c.used[k]);
    CHECK(c.port.spend_back(c.port.ctx, txid, 0, 200, sb, sizeof sb, &sbl) == 0);
    gzp_wport_close(&c);
    open_marked(&c, &mc);
    CHECK(c.port.adopt_plan && c.port.adopt_plan(c.port.ctx, tx, len, prev, np, factory, 700000, 100) == 1);
    many_coins(&c, 2, 0x70);
    CHECK(c.port.spend_back(c.port.ctx, txid, 0, 200, sb, sizeof sb, &sbl) == 1);
    gzp_wport_close(&c);
}

/* F2: the port's spend-back fee ceiling comes from the rate the plan was
 * made at, not the fee asked: a fee far above it is refused, nothing signed. */
static void test_spend_back_fee_capped(void)
{
    static gzp_wport_t w;
    mark_store ms;
    static uint8_t tx[GZ_FUND_MAX_TX], sb[GZ_FUND_MAX_TX];
    size_t len, sbl = 7;
    memset(&ms, 0, sizeof ms);
    open_marked(&w, &ms);
    many_coins(&w, 1, 0x78);
    CHECK(plan(&w, 100000, tx, &len) == 1);
    CHECK(w.port.spend_back(w.port.ctx, w.plans[0].info.txid, 0, 300000, sb, sizeof sb, &sbl) == 0);
    CHECK(sbl == 0);
    CHECK(w.port.spend_back(w.port.ctx, w.plans[0].info.txid, 0, 200, sb, sizeof sb, &sbl) == 1);
    gzp_wport_close(&w);
}

/* ---- the receive mark (storage 10.5; local-api.md 18) ---------------------------- */

/* A receive mark kept in memory, as receive.gzm keeps it across restarts. */
typedef struct {
    uint32_t v;
    int fail, saves, missing;
} rmark_store;

static int rs_load(void *ctx, uint32_t *mark, int *missing)
{
    *mark = ((rmark_store *)ctx)->v;
    *missing = ((rmark_store *)ctx)->missing;
    return 0;
}

static int rs_save(void *ctx, uint32_t mark)
{
    rmark_store *s = ctx;
    if (s->fail) return -1;
    s->v = mark;
    s->saves++;
    return 0;
}

static void open_rmarked(gzp_wport_t *w, rmark_store *rs)
{
    gzp_wport_rmarks_t m = {rs_load, rs_save, rs};
    open_w(w);
    CHECK(gzp_wport_set_receive_marks(w, &m) == 0);
}

static int is_receive(gzp_wport_t *w, const char *a, uint32_t j)
{
    gzw_bip86_output o;
    gzw_reason why;
    CHECK(gzw_bip86_output_from_xpub(secp, &w->account, GZW_NET_SIGNET, 0, 0, j, &o, &why) == 1);
    return strcmp(o.address, a) == 0;
}

/* The receive chain read by a scan over a fake chain: its outputs (confirmed or
 * not), its spent addresses (history only), with history. 1 when published. */
static int read_chain(gzp_wport_t *w, fake_chain *f)
{
    gz_chain view;
    f->tip_before = f->tip_later = 110;
    view.ctx = f;
    view.ops = &fk_ops;
    return gzp_wport_scan_view(w, &view);
}

static void fk_add_mempool(fake_chain *f, const gzt_coin *c)
{
    fk_add(f, c, 0);
    f->out[f->n - 1].confirmed = false;
}

/* Index 0 is the program's own; each address is the next index, kept before it is given;
 * nothing before the receive chain has been read. */
static void test_receive_mark_kept_before_use(void)
{
    static gzp_wport_t w;
    rmark_store rs;
    fake_chain f;
    char a[GZW_ADDRESS_MAX], b[GZW_ADDRESS_MAX], c[GZW_ADDRESS_MAX];
    memset(&rs, 0, sizeof rs);
    memset(&f, 0, sizeof f);
    rs.v = 1;   /* as set-up keeps it */
    open_rmarked(&w, &rs);
    w.gap = 20;
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_BUSY);   /* not read yet */
    CHECK(rs.saves == 0);
    CHECK(read_chain(&w, &f) == 1);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_OK);
    CHECK(is_receive(&w, a, 1) && rs.v == 2 && rs.saves == 1);
    CHECK(!is_receive(&w, a, 0));
    CHECK(gzp_wport_new_address(&w, b, sizeof b) == GZP_ADDR_OK);
    CHECK(is_receive(&w, b, 2) && rs.v == 3 && strcmp(a, b) != 0);
    rs.fail = 1;   /* not kept: nothing given, nothing moved */
    CHECK(gzp_wport_new_address(&w, c, sizeof c) == GZP_ADDR_NOT_KEPT);
    CHECK(rs.v == 3 && w.rmark == 3);
    rs.fail = 0;
    CHECK(gzp_wport_new_address(&w, c, sizeof c) == GZP_ADDR_OK);
    CHECK(is_receive(&w, c, 3) && rs.v == 4);
    CHECK(gzp_wport_new_address(&w, c, 8) == GZP_ADDR_NOT_KEPT);   /* no room for it: not given */
    CHECK(rs.v == 4);
    gzp_wport_close(&w);
}

/* Even a mark of 0 (a set-up before index 0 was reserved) never gives index 0. */
static void test_receive_never_index_0(void)
{
    static gzp_wport_t w;
    rmark_store rs;
    fake_chain f;
    char a[GZW_ADDRESS_MAX];
    memset(&rs, 0, sizeof rs);
    memset(&f, 0, sizeof f);
    open_rmarked(&w, &rs);
    w.gap = 20;
    CHECK(read_chain(&w, &f) == 1);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_OK);
    CHECK(is_receive(&w, a, 1) && rs.v == 2);
    gzp_wport_close(&w);
}

/* A restart reads the kept mark: no index given before is given again. */
static void test_receive_mark_across_restart(void)
{
    static gzp_wport_t w;
    rmark_store rs;
    fake_chain f;
    char a[GZW_ADDRESS_MAX];
    memset(&rs, 0, sizeof rs);
    memset(&f, 0, sizeof f);
    rs.v = 1;
    open_rmarked(&w, &rs);
    w.gap = 20;
    CHECK(read_chain(&w, &f) == 1);
    for (int i = 0; i < 3; i++) CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_OK);
    gzp_wport_close(&w);
    open_rmarked(&w, &rs);   /* the same store: the program started again */
    w.gap = 20;
    CHECK(w.rmark == 4);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_BUSY);   /* read again first, at every load */
    memset(&f, 0, sizeof f);
    CHECK(read_chain(&w, &f) == 1);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_OK);
    CHECK(is_receive(&w, a, 4) && rs.v == 5);
    gzp_wport_close(&w);
}

/* No place to keep the mark: no address. */
static void test_receive_without_marks_refused(void)
{
    static gzp_wport_t w;
    char a[GZW_ADDRESS_MAX];
    open_w(&w);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_NOT_KEPT);
    gzp_wport_close(&w);
}

/* A lost mark, read by the real scan: a confirmed coin at 4, a payment in the
 * mempool at 6, an address paid and spent at 9 (history only). The read goes on
 * by its gap past each; the next address is 10. */
static void test_receive_mark_lost(void)
{
    static gzp_wport_t w;
    rmark_store rs;
    fake_chain f;
    gzt_coin c4, c6, c9;
    char a[GZW_ADDRESS_MAX];
    memset(&rs, 0, sizeof rs);
    memset(&f, 0, sizeof f);
    rs.missing = 1;
    open_rmarked(&w, &rs);
    w.gap = 5;
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_BUSY);
    CHECK(rs.saves == 0);
    c4 = coin(&w, 0, 4, 500000, 0x91);
    c6 = coin(&w, 0, 6, 10000, 0x92);
    c9 = coin(&w, 0, 9, 10000, 0x97);
    fk_add(&f, &c4, 100);
    fk_add_mempool(&f, &c6);
    memcpy(f.spent[f.n_spent++], c9.script, 34);
    CHECK(read_chain(&w, &f) == 1);
    CHECK(w.n_coins == 1);                 /* the confirmed coin only is offered */
    CHECK(w.recv_used == 10);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_OK);
    CHECK(is_receive(&w, a, 10) && rs.v == 11);
    gzp_wport_close(&w);
}

/* A kept mark below a paid address (an older copy of the file): the next is past the paid one. */
static void test_receive_past_paid(void)
{
    static gzp_wport_t w;
    rmark_store rs;
    fake_chain f;
    gzt_coin k;
    char a[GZW_ADDRESS_MAX];
    memset(&rs, 0, sizeof rs);
    memset(&f, 0, sizeof f);
    rs.v = 2;
    open_rmarked(&w, &rs);
    w.gap = 20;
    k = coin(&w, 0, 7, 500000, 0x93);
    fk_add(&f, &k, 100);
    CHECK(read_chain(&w, &f) == 1);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_OK);
    CHECK(is_receive(&w, a, 8) && rs.v == 9);
    gzp_wport_close(&w);
}

/* The scan reads the receive chain to the mark plus the gap, so a coin paid
 * to a given address past the first gap addresses is seen. */
static void test_scan_reads_past_receive_mark(void)
{
    static gzp_wport_t w;
    rmark_store rs;
    fake_chain f;
    gzt_coin c;
    for (int kept = 0; kept < 2; kept++) {
        memset(&rs, 0, sizeof rs);
        rs.v = kept ? 6 : 0;
        open_rmarked(&w, &rs);
        w.gap = 3;
        memset(&f, 0, sizeof f);
        c = coin(&w, 0, 7, 500000, 0x94);   /* past 3; within 6 + 3 */
        fk_add(&f, &c, 100);
        CHECK(read_chain(&w, &f) == 1);
        CHECK(w.n_coins == (size_t)(kept ? 1 : 0));
        gzp_wport_close(&w);
    }
}

/* B H-1, the floor rule pinned: no address below the payout floor (one past the
 * highest payout index in the journal or the guard), with a lost mark or an older
 * one, whatever the coins; and the scan reads the gap past the floor. */
static void test_receive_payout_floor(void)
{
    static gzp_wport_t w;
    rmark_store rs;
    fake_chain f;
    gzt_coin c2, c52;
    char a[GZW_ADDRESS_MAX];
    for (int lost = 0; lost < 2; lost++) {
        memset(&rs, 0, sizeof rs);
        memset(&f, 0, sizeof f);
        rs.missing = lost;
        rs.v = lost ? 0 : 3;   /* lost, or an older copy of the file */
        open_rmarked(&w, &rs);
        w.gap = 3;
        gzp_wport_set_payout_floor(&w, 50);
        c2 = coin(&w, 0, 2, 500000, 0x98);
        c52 = coin(&w, 0, 52, 70000, 0x99);   /* paid within the gap past the floor */
        fk_add(&f, &c2, 100);
        fk_add(&f, &c52, 100);
        CHECK(read_chain(&w, &f) == 1);
        CHECK(w.n_coins == 2);
        CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_OK);
        CHECK(is_receive(&w, a, 53) && rs.v == 54);
        gzp_wport_close(&w);
    }
    /* and with nothing paid past it: the floor itself */
    memset(&rs, 0, sizeof rs);
    memset(&f, 0, sizeof f);
    rs.missing = 1;
    open_rmarked(&w, &rs);
    w.gap = 3;
    gzp_wport_set_payout_floor(&w, 50);
    CHECK(read_chain(&w, &f) == 1);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_OK);
    CHECK(is_receive(&w, a, 50) && rs.v == 51);
    gzp_wport_close(&w);
}

/* rev286a M-1: an import or a restore on a new device lost receive.gzm, and the guard's payout_high (41) is past
 * every receive index the chain shows. No address before the node told the floor at load; a read made before it
 * stopped short of the floor plus the gap, so none until the chain is read again to there; then one past the
 * coin paid within the gap past the floor, never an index promised as a payout script. */
static void test_receive_floor_told_at_load(void)
{
    static gzp_wport_t w;
    rmark_store rs;
    fake_chain f;
    gzt_coin c2, c43;
    char a[GZW_ADDRESS_MAX];
    memset(&rs, 0, sizeof rs);
    memset(&f, 0, sizeof f);
    rs.missing = 1;
    open_rmarked(&w, &rs);
    w.gap = 3;
    gzp_wport_wait_payout_floor(&w);
    c2 = coin(&w, 0, 2, 500000, 0x9b);
    c43 = coin(&w, 0, 43, 70000, 0x9c);
    fk_add(&f, &c2, 100);
    fk_add(&f, &c43, 100);
    CHECK(read_chain(&w, &f) == 1);           /* read before the floor is known: 0 plus the gap */
    CHECK(w.n_coins == 1);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_BUSY);   /* was index 3 */
    CHECK(rs.saves == 0);
    w.rescan = 0;
    gzp_wport_payout_floor_known(&w, 42);
    CHECK(w.payout_floor == 42 && w.rescan == 1);   /* the read asked for again, to 42 plus the gap */
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_BUSY);
    CHECK(rs.saves == 0);
    CHECK(read_chain(&w, &f) == 1);
    CHECK(w.n_coins == 2);                     /* the coin at 43 is seen */
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_OK);
    CHECK(is_receive(&w, a, 44) && rs.v == 45);
    gzp_wport_close(&w);

    /* told before the read: the read reaches it at once, the floor itself is given */
    memset(&rs, 0, sizeof rs);
    memset(&f, 0, sizeof f);
    rs.missing = 1;
    open_rmarked(&w, &rs);
    w.gap = 3;
    gzp_wport_wait_payout_floor(&w);
    gzp_wport_payout_floor_known(&w, 42);
    CHECK(w.rescan == 0);
    CHECK(read_chain(&w, &f) == 1);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_OK);
    CHECK(is_receive(&w, a, 42) && rs.v == 43);
    gzp_wport_close(&w);

    /* a kept mark past the floor: the read made before it was told stands */
    memset(&rs, 0, sizeof rs);
    memset(&f, 0, sizeof f);
    rs.v = 6;
    open_rmarked(&w, &rs);
    w.gap = 20;
    gzp_wport_wait_payout_floor(&w);
    CHECK(read_chain(&w, &f) == 1);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_BUSY);
    w.rescan = 0;
    gzp_wport_payout_floor_known(&w, 4);
    CHECK(w.rescan == 0);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_OK);
    CHECK(is_receive(&w, a, 6) && rs.v == 7);
    gzp_wport_close(&w);
}

/* B M-2: a receive address left out of the read (refused again and again) hides
 * how far the chain is used: no address. */
static void test_receive_left_out_busy(void)
{
    static gzp_wport_t w;
    rmark_store rs;
    fake_chain f;
    gzt_coin c;
    char a[GZW_ADDRESS_MAX];
    memset(&rs, 0, sizeof rs);
    memset(&f, 0, sizeof f);
    rs.v = 1;
    open_rmarked(&w, &rs);
    w.gap = 3;
    c = coin(&w, 0, 1, 1000, 0x9a);
    memcpy(f.hist_script, c.script, 34);
    f.hist_as = GZ_CHAIN_REJECTED;
    f.hist_left = 100;
    CHECK(read_chain(&w, &f) == 1);
    CHECK(w.recv_left_out == 1);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_BUSY);
    CHECK(rs.saves == 0);
    gzp_wport_close(&w);
}

/* B H-2: no more than the gap of unpaid addresses past the highest used, so a
 * restore's read by its gap always reaches the next paid one. */
static void test_receive_unpaid_limit(void)
{
    static gzp_wport_t w;
    rmark_store rs;
    fake_chain f;
    gzt_coin c;
    char a[GZW_ADDRESS_MAX];
    memset(&rs, 0, sizeof rs);
    memset(&f, 0, sizeof f);
    rs.v = 1;
    open_rmarked(&w, &rs);
    w.gap = 20;
    CHECK(read_chain(&w, &f) == 1);
    for (int i = 0; i < 20; i++) CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_OK);
    CHECK(is_receive(&w, a, 20) && rs.v == 21);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_UNPAID);
    CHECK(rs.v == 21);
    c = coin(&w, 0, 20, 30000, 0x9b);   /* the last one paid */
    fk_add(&f, &c, 100);
    CHECK(read_chain(&w, &f) == 1);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_OK);
    CHECK(is_receive(&w, a, 21));
    gzp_wport_close(&w);
}

/* No address within the gap of the end of what a scan reads. */
static void test_receive_chain_full(void)
{
    static gzp_wport_t w;
    rmark_store rs;
    fake_chain f;
    char a[GZW_ADDRESS_MAX];
    memset(&rs, 0, sizeof rs);
    memset(&f, 0, sizeof f);
    open_rmarked(&w, &rs);
    w.gap = GZP_WPORT_RECEIVE_GAP;
    gzp_wport_set_payout_floor(&w, GZP_WPORT_GAP_MAX - GZP_WPORT_RECEIVE_GAP - 1);
    f.stop_after = 0;
    CHECK(read_chain(&w, &f) == 1);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_OK);
    CHECK(gzp_wport_new_address(&w, a, sizeof a) == GZP_ADDR_FULL);
    CHECK(rs.v == GZP_WPORT_GAP_MAX - GZP_WPORT_RECEIVE_GAP);
    gzp_wport_close(&w);
}

/* A M4: a request made while a plan is live is kept, and served once none is. */
static void test_rescan_kept_while_deferred(void)
{
    static gzp_wport_t w;
    gzt_coin k;
    uint32_t h = 100;
    uint8_t tx[GZ_FUND_MAX_TX];
    size_t len;
    open_w(&w);
    k = coin(&w, 0, 0, 500000, 0x9c);
    CHECK(gzp_wport_publish(&w, &k, &h, 1, 110) == 0);
    CHECK(gzp_wport_request_rescan(&w) == 0);   /* no scan thread: nothing reads */
    w.th_on = 1;                                 /* as if the scan thread ran */
    CHECK(gzp_wport_rescan_due(&w, 0) == 0);
    CHECK(plan(&w, 300000, tx, &len) == 1);
    CHECK(gzp_wport_request_rescan(&w) == -1);  /* told: held while the plan is live */
    CHECK(gzp_wport_rescan_due(&w, 0) == 2 && w.rescan == 1);
    CHECK(gzp_wport_rescan_due(&w, 1) == 2 && w.rescan == 1);   /* a new block too */
    w.port.release(w.port.ctx, tx, len);
    CHECK(gzp_wport_rescan_due(&w, 0) == 1 && w.rescan == 0);   /* served once none is */
    CHECK(gzp_wport_rescan_due(&w, 0) == 0);
    CHECK(gzp_wport_request_rescan(&w) == 1);
    CHECK(gzp_wport_rescan_due(&w, 0) == 1);
    w.th_on = 0;
    gzp_wport_close(&w);
}

/* A L2: a forget keeps each coin's block beside it. */
static void test_forget_keeps_heights(void)
{
    static gzp_wport_t w;
    gzt_coin cs[2], out[4];
    uint32_t hs[2] = {100, 105}, ho[4], tip;
    uint8_t held[4], tx[GZ_FUND_MAX_TX], spent[4] = {1, 1, 1, 1};
    size_t len, n;
    int pub, gone;
    open_w(&w);
    cs[0] = coin(&w, 0, 0, 500000, 0x9d);
    cs[1] = coin(&w, 0, 1, 400000, 0x9e);
    CHECK(gzp_wport_publish(&w, cs, hs, 2, 110) == 0);
    CHECK(plan(&w, 300000, tx, &len) == 1);
    gone = held_by_txid_tag(&w, 0x9d) > 0 ? 0x9d : 0x9e;
    w.port.forget(w.port.ctx, tx, len, spent, 4);
    n = gzp_wport_snapshot(&w, out, ho, held, 4, &tip, &pub, NULL);
    CHECK(n == 2 && out[0].txid[0] != gone);         /* the other coin, and the funding's change */
    CHECK(held[0] == GZP_HELD_NOT && held[1] == GZP_HELD_BURIAL && ho[1] == 0);
    CHECK(ho[0] == (out[0].txid[0] == 0x9d ? 100u : 105u));
    gzp_wport_close(&w);
}

/* GET /wallet's figures: each listed coin with its block and its hold. */
static void test_snapshot(void)
{
    static gzp_wport_t w;
    gzt_coin cs[2], out[4];
    uint32_t hs[2] = {100, 105}, ho[4], tip = 0;
    uint8_t held[4], tx[GZ_FUND_MAX_TX];
    size_t len;
    int pub = 1;
    open_w(&w);
    CHECK(gzp_wport_snapshot(&w, out, ho, held, 4, &tip, &pub, NULL) == 0 && pub == 0);
    cs[0] = coin(&w, 0, 0, 500000, 0x95);
    cs[1] = coin(&w, 0, 1, 400000, 0x96);
    CHECK(gzp_wport_publish(&w, cs, hs, 2, 110) == 0);
    CHECK(plan(&w, 300000, tx, &len) == 1);
    CHECK(gzp_wport_snapshot(&w, out, ho, held, 4, &tip, &pub, NULL) == 2 && pub == 1 && tip == 110);
    CHECK(ho[0] == 100 && ho[1] == 105);
    CHECK(held[0] + held[1] == 1);
    gzp_wport_close(&w);
}

/* local-api.md 18, unconfirmed_sat: what the last read found in the mempool, of both chains, never a listed coin; and a
 * reorganisation that takes a coin back moves it there, and then out of both (D-memwallet-4). */
static void test_unconfirmed_sum(void)
{
    static gzp_wport_t w, shut;
    static fake_chain f;
    gz_chain view = {.ctx = &f, .ops = &fk_ops};
    gzt_coin c[3], out[4];
    uint32_t ho[4], tip;
    uint8_t held[4];
    gzp_wport_sums_t un = {7, 7};
    int pub;
    memset(&f, 0, sizeof f);
    open_w(&w);
    w.gap = 2;
    CHECK(gzp_wport_snapshot(&w, out, ho, held, 4, &tip, &pub, &un) == 0 && pub == 0 && un.unconfirmed == 0);
    un.unconfirmed = un.waiting = 7;
    CHECK(gzp_wport_snapshot(&shut, out, ho, held, 4, &tip, &pub, &un) == 0 && un.unconfirmed == 0 && un.waiting == 0);   /* never opened. Kills mw-unconfirmed-unset */
    c[0] = coin(&w, 0, 0, 500000, 0xa1);
    c[1] = coin(&w, 0, 1, 6619, 0xa2);
    c[2] = coin(&w, 1, 0, 1000, 0xa3);
    f.tip_before = f.tip_later = 110;
    f.n = 3;
    for (int i = 0; i < 3; i++) {
        memcpy(f.script[i], c[i].script, 34);
        memcpy(f.out[i].txid, c[i].txid, 32);
        f.out[i].value = c[i].amount;
    }
    f.out[0].confirmed = true;
    f.out[0].height = 100;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(gzp_wport_snapshot(&w, out, ho, held, 4, &tip, &pub, &un) == 1 && pub == 1 && out[0].amount == 500000);
    CHECK(un.unconfirmed == 7619);                              /* kills mw-unconfirmed-dropped, mw-unconfirmed-one, mw-unconfirmed-not-published */
    f.out[1].confirmed = true;                      /* mined: listed, and no longer among them */
    f.out[1].height = 111;
    f.tip_before = f.tip_later = 111;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(gzp_wport_snapshot(&w, out, ho, held, 4, &tip, &pub, &un) == 2 && un.unconfirmed == 1000);   /* kills mw-unconfirmed-kept */
    f.out[1].confirmed = false;                     /* its block taken back */
    f.out[1].height = 0;
    f.tip_before = f.tip_later = 110;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(gzp_wport_snapshot(&w, out, ho, held, 4, &tip, &pub, &un) == 1 && un.unconfirmed == 7619);
    f.n = 1;                                        /* and double-spent */
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(gzp_wport_snapshot(&w, out, ho, held, 4, &tip, &pub, &un) == 1 && un.unconfirmed == 0);
    gzp_wport_close(&w);
}

/* What GET /wallet answers, and what the status says of the money, for the wallet `a` shows: 1 if the answer holds `want`. */
static int shown(gzp_api_t *a, const char *want, gz_api_status_facts *f)
{
    gz_jw w;
    int r;
    gz_jw_init(&w);
    r = gzp_api_wallet_json(a, &w) == 200 && strstr(w.buf, want) != NULL;
    if (!r) fprintf(stderr, "GET /wallet: %s\n", w.buf);
    gz_jw_free(&w);
    memset(f, 0, sizeof *f);
    gzp_api_wallet_facts(a, f);
    return r;
}

/* local-api.md 18 and 11.2 in the program's own code: before the wallet is open, before its first read, and after. */
static void test_shown_wallet(void)
{
    static const char NO_FIGURE[] = "\"free_sat\":null,\"unconfirmed_sat\":null,\"set_aside_sat\":null,\"waiting_sat\":null,"
                                    "\"set_aside_for\":[],\"coins\":[],\"as_of_height\":null";
    static gzp_api_t a;
    static gzp_wport_t w;
    gz_api_status_facts f;
    gzt_coin cs[2];
    uint32_t hs[2] = {100, 105};
    uint8_t tx[GZ_FUND_MAX_TX];
    char want[256];
    size_t len;
    memset(&a, 0, sizeof a);
    snprintf(want, sizeof want, "{\"state\":\"not_open\",%s", NO_FIGURE);
    CHECK(shown(&a, want, &f));                     /* kills mw-not-open-unsaid, mw-height-zero, mw-status-zero, mw-waiting-zero */
    CHECK(f.on_chain_free_sat == -1 && f.set_aside_sat == -1 && f.coins_json == NULL && f.nattention == 0);
    open_w(&w);
    a.payout_wport = &w;
    snprintf(want, sizeof want, "{\"state\":\"scanning\",%s", NO_FIGURE);
    CHECK(shown(&a, want, &f));                     /* open, and nothing read. Kills mw-unread-known, mw-state-fixed, mw-host-alone */
    CHECK(f.on_chain_free_sat == -1 && f.set_aside_sat == -1 && f.coins_json && has(f.coins_json, "\"scanning\""));
    cs[0] = coin(&w, 0, 0, 500000, 0xb1);
    cs[1] = coin(&w, 0, 1, 400000, 0xb2);
    w.unconfirmed_read = 77;
    CHECK(gzp_wport_publish(&w, cs, hs, 2, 110) == 0);
    w.coin_list.state = GZP_COINS_COMPLETE;
    CHECK(shown(&a, "{\"state\":\"complete\",\"free_sat\":900000,\"unconfirmed_sat\":77,\"set_aside_sat\":0,", &f));
    CHECK(f.on_chain_free_sat == 900000 && f.set_aside_sat == 0 && f.nattention == 0);   /* kills mw-status-free-unset */
    CHECK(shown(&a, "\"amount_sat\":500000,\"confirmations\":11,", &f) && shown(&a, "\"confirmations\":6,", &f));
    CHECK(shown(&a, "\"as_of_height\":110,", &f));
    w.coin_list.state = GZP_COINS_INCOMPLETE;
    CHECK(shown(&a, "{\"state\":\"incomplete\",\"free_sat\":900000,", &f) && f.nattention == 1);
    w.coin_list.state = GZP_COINS_SCANNING;         /* asked again: the last read's figures stay */
    CHECK(shown(&a, "{\"state\":\"scanning\",\"free_sat\":900000,", &f) && f.on_chain_free_sat == 900000);
    a.payout_wport = NULL;                          /* the same wallet as a host's, a plan holding one coin */
    a.wport = &w;
    CHECK(plan(&w, 300000, tx, &len) == 1);
    CHECK(shown(&a, "\"held_for\":\"lobby\"", &f) && f.set_aside_sat > 0 && f.on_chain_free_sat + f.set_aside_sat == 900000);
    /* kills mw-member-alone, mw-held-free, mw-status-aside-free */
    CHECK(f.on_chain_free_sat == (held_by_txid_tag(&w, 0xb1) > 0 ? 400000 : 500000));
    gzp_wport_close(&w);
}

/* local-api.md 18: a funding's change is owned from its first confirmation, and shown from there on. Until it is B deep
 * the wallet may not use it: it is set aside, held for its burial, and free only after (M-1 of the first review). What a
 * plan may use is the same at every depth as before. */
/* A transaction spending `in`, whose output `vout` is `c` (the others pay elsewhere): c's txid is its own, and the server
 * gives its bytes. With no input given it spends one that is not the wallet's. */
static void fk_make(fake_chain *f, gzt_coin *c, uint32_t vout, const gzt_coin *in, uint32_t n_in)
{
    static gzt_tx t;
    size_t len = 0;
    memset(&t, 0, sizeof t);
    t.version = 2;
    t.n_in = n_in ? n_in : 1;
    memset(t.in[0].prev_txid, 0x99, 32);
    for (uint32_t i = 0; i < n_in; i++) {
        memcpy(t.in[i].prev_txid, in[i].txid, 32);
        t.in[i].prev_vout = in[i].vout;
    }
    t.n_out = vout + 1;
    for (uint32_t i = 0; i <= vout; i++) {
        t.out[i].value = i == vout ? c->amount : 1000;
        memcpy(t.out[i].script, i == vout ? c->script : factory, 34);
        t.out[i].script_len = 34;
    }
    c->vout = vout;
    CHECK(f->n_raw < 2);
    CHECK(gzt_tx_serialize(&t, GZT_SER_NO_WITNESS, f->raw[f->n_raw].tx, sizeof f->raw[0].tx, &len) == GZT_OK);
    f->raw[f->n_raw].len = len;
    gz_tx_txid(f->raw[f->n_raw].tx, len, c->txid);
    memcpy(f->raw[f->n_raw++].txid, c->txid, 32);
}

static void txid_shown(const uint8_t txid[32], unsigned vout, char out[100])
{
    size_t n = (size_t)sprintf(out, "\"coins\":[{\"txid\":\"");
    for (int i = 31; i >= 0; i--) n += (size_t)sprintf(out + n, "%02x", txid[i]);
    sprintf(out + n, "\",\"vout\":%u,", vout);
}

static void test_change_not_deep(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    static fake_chain f;
    gz_chain view = {.ctx = &f, .ops = &fk_ops};
    gz_api_status_facts st;
    gzt_coin c;
    gzt_coin out[40];
    uint32_t ho[40], tip_at;
    uint8_t held[40];
    char id[100];
    int pub;
    uint64_t have;
    size_t n;
    memset(&a, 0, sizeof a);
    memset(&f, 0, sizeof f);
    open_w(&w);
    w.gap = 2;
    a.wport = &w;
    CHECK(w.burial == 3);
    c = coin(&w, 1, 0, 90000, 0);
    fk_make(&f, &c, 3, NULL, 0);
    fk_add(&f, &c, 110);
    txid_shown(c.txid, 3, id);
    for (uint32_t tip = 109; tip <= 112; tip++) {
        f.tip_before = f.tip_later = tip;
        CHECK(gzp_wport_scan_view(&w, &view) == 1);
        if (tip == 109) {                           /* mined above the block the read stands at: not confirmed there */
            /* what made it is not known to the program, so it may have spent a coin counted too (D-walletow-3) */
            CHECK(shown(&a, "{\"state\":\"scanning\",\"free_sat\":0,\"unconfirmed_sat\":90000,\"set_aside_sat\":0,\"waiting_sat\":0,", &st));
            CHECK(shown(&a, "\"coins\":[],", &st) && st.set_aside_sat == 0);   /* kills mw-above-tip */
        } else if (tip < 112) {                     /* 1 and 2 deep */
            CHECK(shown(&a, "{\"state\":\"complete\",\"free_sat\":0,\"unconfirmed_sat\":0,\"set_aside_sat\":90000,\"waiting_sat\":90000,", &st));
            /* kills mw-waiting-dropped, mw-waiting-kept, mw-waiting-not-read, mw-waiting-not-published, mw-waiting-not-told,
             * mw-waiting-twice, mw-waiting-not-aside, mw-waiting-free, mw-waiting-field, mw-waiting-not-apart */
            CHECK(shown(&a, id, &st));
            /* kills mw-waiting-unlisted, mw-waiting-no-txid, mw-waiting-no-vout, mw-waiting-no-coin */
            CHECK(shown(&a, tip == 110 ? "\"amount_sat\":90000,\"confirmations\":1,\"received_at\":null,\"held_for\":\"burial\"}]"
                                       : "\"amount_sat\":90000,\"confirmations\":2,\"received_at\":null,\"held_for\":\"burial\"}]", &st));
            /* kills mw-waiting-no-amount, mw-waiting-no-height, mw-waiting-height-untold, mw-burial-said-lobby */
            CHECK(st.on_chain_free_sat == 0 && st.set_aside_sat == 90000);
        } else {                                    /* B deep: free */
            CHECK(shown(&a, "{\"state\":\"complete\",\"free_sat\":90000,\"unconfirmed_sat\":0,\"set_aside_sat\":0,\"waiting_sat\":0,", &st));
            CHECK(shown(&a, "\"confirmations\":3,\"received_at\":null,\"held_for\":null}]", &st));
            CHECK(st.on_chain_free_sat == 90000 && st.set_aside_sat == 0);
        }
        CHECK(w.n_coins == (tip == 112 ? 1u : 0u));  /* what it may spend: nothing before B */
        CHECK(w.port.can_plan(w.port.ctx, 50000, 1000, &have, &n) == (tip == 112) && have == (tip == 112 ? 90000u : 0u));
    }
    f.out[0].height = 0;                            /* said confirmed, at no height: not taken as confirmed */
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(shown(&a, "{\"state\":\"scanning\",\"free_sat\":0,\"unconfirmed_sat\":90000,\"set_aside_sat\":0,\"waiting_sat\":0,", &st));   /* kills mw-no-height */
    /* more of them than are listed one by one: the sums hold them all */
    f.n = 0;
    c = coin(&w, 1, 0, 1000, 0xc7);
    memcpy(f.dust2_script, c.script, 34);
    f.dust2_n = GZP_WPORT_WAITING + 2;
    f.dust2_value = 1000;
    f.dust2_height = 110;
    c = coin(&w, 0, 0, 500, 0xc2);
    fk_add(&f, &c, 110);
    f.tip_before = f.tip_later = 110;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    /* 34 transactions whose bytes it does not give: the sums as found, and not called complete */
    CHECK(shown(&a, "{\"state\":\"scanning\",\"free_sat\":500,\"unconfirmed_sat\":0,\"set_aside_sat\":34000,\"waiting_sat\":34000,", &st));   /* kills mw-waiting-one */
    CHECK(shown(&a, "\"amount_sat\":500,\"confirmations\":1,\"received_at\":null,\"held_for\":null},{", &st));   /* the usable ones first */
    CHECK(w.n_coins == 1);
    CHECK(gzp_wport_snapshot(&w, out, ho, held, 40, &tip_at, &pub, NULL) == 1 + GZP_WPORT_WAITING);   /* kills mw-waiting-over */
    CHECK(held[0] == GZP_HELD_NOT && held[1] == GZP_HELD_BURIAL && held[GZP_WPORT_WAITING] == GZP_HELD_BURIAL);
    CHECK(gzp_wport_snapshot(&w, out, ho, held, 1, &tip_at, &pub, NULL) == 1);   /* kills mw-waiting-past-max */
    gzp_wport_close(&w);
}

/* ---- one figure for every coin, at every event (local-api.md 18) ------------------------------------------------- */

/* The program's own answer, as figures. */
typedef struct {
    char state[16], reason[24];
    long long free_sat, unconfirmed, aside, waiting, listed;   /* listed: the sum of `coins` */
    int n_listed;
} figures_t;

static long long num_after(const char *s, const char *key)
{
    const char *p = strstr(s, key);
    return p ? strtoll(p + strlen(key), NULL, 10) : -1;
}

static figures_t figures(gzp_api_t *a)
{
    figures_t f;
    gz_api_status_facts st;
    gz_jw j;
    const char *p;
    memset(&f, 0, sizeof f);
    gz_jw_init(&j);
    CHECK(gzp_api_wallet_json(a, &j) == 200);
    CHECK(sscanf(j.buf, "{\"state\":\"%15[a-z_]\"", f.state) == 1);
    f.free_sat = num_after(j.buf, "\"free_sat\":");
    f.unconfirmed = num_after(j.buf, "\"unconfirmed_sat\":");
    f.aside = num_after(j.buf, "\"set_aside_sat\":");
    f.waiting = num_after(j.buf, "\"waiting_sat\":");
    for (p = j.buf; (p = strstr(p, "\"amount_sat\":")) != NULL; p++, f.n_listed++) f.listed += num_after(p, "\"amount_sat\":");
    gz_jw_free(&j);
    memset(&st, 0, sizeof st);
    gzp_api_wallet_facts(a, &st);                   /* the status says the same */
    CHECK(st.on_chain_free_sat == f.free_sat && st.set_aside_sat == f.aside && st.nattention == 0);
    if (st.coins_json && (p = strstr(st.coins_json, "\"reason\":\"")) != NULL) (void)sscanf(p, "\"reason\":\"%23[a-z_]", f.reason);
    return f;
}

/* One row: after the event `what`, the three figures add up to `owned`, `coins` holds what is confirmed, and the state
 * (and its reason, or "") is this one. 1 if all of it holds. */
static int row(gzp_api_t *a, const char *what, long long owned, long long aside, const char *state, const char *reason)
{
    figures_t f = figures(a);
    int ok = f.free_sat + f.unconfirmed + f.aside == owned && f.aside == aside && f.listed == f.free_sat + f.aside &&
             f.waiting <= f.aside && strcmp(f.state, state) == 0 && strcmp(f.reason, reason) == 0;
    if (!ok)
        fprintf(stderr, "row \"%s\": free %lld + unconfirmed %lld + set aside %lld (waiting %lld), owned %lld; listed %lld; "
                "state %s (%s)\n", what, f.free_sat, f.unconfirmed, f.aside, f.waiting, owned, f.listed, f.state, f.reason);
    return ok;
}

/* A wallet of a host with `n` coins of 500,000 sat at receive 0.., read at block 110 through the chain `f`. */
static void ev_open(gzp_api_t *a, gzp_wport_t *w, fake_chain *f, gz_chain *view, mark_store *ms, int n)
{
    memset(a, 0, sizeof *a);
    memset(f, 0, sizeof *f);
    memset(ms, 0, sizeof *ms);
    view->ctx = f;
    view->ops = &fk_ops;
    f->tip_before = f->tip_later = 110;
    open_marked(w, ms);
    w->gap = 4;
    for (int i = 0; i < n; i++) {
        gzt_coin c = coin(w, 0, (uint32_t)i, 500000, (uint8_t)(0xd1 + i));
        fk_add(f, &c, 100);
    }
    a->wport = w;
    CHECK(gzp_wport_scan_view(w, view) == 1);
}

static void fk_drop(fake_chain *f, const uint8_t txid[32], uint32_t vout)
{
    for (int i = 0; i < f->n; i++)
        if (f->out[i].vout == vout && memcmp(f->out[i].txid, txid, 32) == 0) {
            f->n--;
            memmove(&f->out[i], &f->out[i + 1], (size_t)(f->n - i) * sizeof f->out[0]);
            memmove(f->script[i], f->script[i + 1], (size_t)(f->n - i) * sizeof f->script[0]);
            return;
        }
}

/* The server has this transaction (without witnesses) and gives it when asked; the oldest goes when there is no room. */
static void fk_give(fake_chain *f, const uint8_t *tx, size_t len)
{
    CHECK(len <= sizeof f->raw[0].tx);
    if (f->n_raw == 2) f->raw[0] = f->raw[--f->n_raw];
    memcpy(f->raw[f->n_raw].tx, tx, len);
    f->raw[f->n_raw].len = len;
    gz_tx_txid(tx, len, f->raw[f->n_raw++].txid);
}

/* The chain takes the funding of plan `k`: its inputs go, its change comes, at `height` (0: in the mempool). */
static gzt_coin fk_fund(fake_chain *f, const gzt_funding *p, uint32_t height)
{
    gzt_coin ch = change_of(p, p->info.change_index);
    uint8_t bytes[GZ_FUND_MAX_TX];
    size_t len = 0;
    CHECK(gzt_funding_unsigned(p, bytes, sizeof bytes, &len) == GZT_OK);
    fk_give(f, bytes, len);
    for (uint32_t i = 0; i < p->priv_tx.n_in; i++) fk_drop(f, p->priv_tx.in[i].prev_txid, p->priv_tx.in[i].prev_vout);
    fk_add(f, &ch, height);
    f->out[f->n - 1].confirmed = height != 0;
    return ch;
}

static const uint8_t ALL_SPENT[GZ_FUND_MAX_INPUTS] = {1, 1, 1, 1, 1, 1, 1, 1};

/* Own fundings going live: alone, beside another lobby's live plan, and the read that waits for it. */
static void test_figures_funding_live(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    static fake_chain f;
    gz_chain view;
    mark_store ms;
    static uint8_t tx[GZ_FUND_MAX_TX], t2[GZ_FUND_MAX_TX];
    size_t len = 0, l2 = 0, n;
    gzt_coin ch, c2, in;
    uint64_t have;
    int64_t owned;
    ev_open(&a, &w, &f, &view, &ms, 1);
    w.th_on = 1;                                     /* as if the scan thread ran */
    CHECK(row(&a, "read", 500000, 0, "complete", ""));
    CHECK(plan(&w, 100000, tx, &len) == 1);
    CHECK(row(&a, "planned", 500000, 500000, "complete", ""));
    ch = fk_fund(&f, &w.plans[0], 111);              /* mined at 111, and buried at 113 */
    f.tip_before = f.tip_later = 113;
    CHECK(row(&a, "mined, its plan live: the coin it spends stands for it", 500000, 500000, "complete", ""));
    w.port.forget(w.port.ctx, tx, len, ALL_SPENT, 1);
    CHECK(row(&a, "live, before the next read", (long long)ch.amount, (long long)ch.amount, "complete", ""));
    /* kills fig-live-change-lost, fig-live-change-sum, fig-live-change-unlisted */
    CHECK(w.waiting.n == 1 && w.waiting.coin[0].vout == ch.vout && memcmp(w.waiting.coin[0].txid, ch.txid, 32) == 0);   /* kills fig-live-change-vout */
    CHECK(figures(&a).waiting == (long long)ch.amount);
    CHECK(w.n_coins == 0 && w.port.can_plan(w.port.ctx, 50000, 100, &have, &n) == 0 && have == 0);   /* a plan may not use it */
    CHECK(w.rescan == 1 && gzp_wport_rescan_due(&w, 0) == 1);   /* a read is asked for. Kills fig-live-no-read */
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(row(&a, "live, read again", (long long)ch.amount, 0, "complete", ""));
    w.th_on = 0;
    gzp_wport_close(&w);

    /* the same while another lobby's plan puts the read off */
    ev_open(&a, &w, &f, &view, &ms, 2);
    w.th_on = 1;
    CHECK(plan(&w, 100000, tx, &len) == 1 && plan(&w, 200000, t2, &l2) == 1);
    CHECK(row(&a, "two plans", 1000000, 1000000, "complete", ""));
    ch = fk_fund(&f, &w.plans[0], 111);
    f.tip_before = f.tip_later = 113;
    w.port.forget(w.port.ctx, tx, len, ALL_SPENT, 1);
    owned = 500000 + (int64_t)ch.amount;
    CHECK(row(&a, "one live, the other planned", owned, owned, "complete", ""));
    in = coin(&w, 0, 3, 7000, 0xe7);                 /* and a payment (a sweep or an exit of its own too) in block 112 */
    fk_add(&f, &in, 112);
    CHECK(gzp_wport_rescan_due(&w, 1) == 2);         /* a new block, its read put off: what it paid is not known */
    CHECK(row(&a, "a block not read", owned, owned, "scanning", "funding_plan_live"));   /* kills fig-put-off-unsaid */
    c2 = fk_fund(&f, &w.plans[1], 114);
    f.tip_before = f.tip_later = 116;
    w.port.forget(w.port.ctx, t2, l2, ALL_SPENT, 1);
    owned = (int64_t)(ch.amount + c2.amount);
    CHECK(row(&a, "both live", owned, owned, "scanning", "funding_plan_live"));   /* kills fig-live-change-one */
    CHECK(gzp_wport_rescan_due(&w, 1) == 1 && gzp_wport_scan_view(&w, &view) == 1);
    CHECK(row(&a, "the read put off is made", owned + 7000, 0, "complete", ""));
    w.th_on = 0;
    gzp_wport_close(&w);

    /* a read put off is told once; an incomplete list stays so; a wallet with no funding live says nothing of it */
    ev_open(&a, &w, &f, &view, &ms, 1);
    CHECK(gzp_wport_rescan_due(&w, 1) == 1);
    CHECK(row(&a, "a block, and no plan", 500000, 0, "complete", ""));
    CHECK(plan(&w, 100000, tx, &len) == 1 && gzp_wport_rescan_due(&w, 0) == 0);
    CHECK(row(&a, "a plan, and no block", 500000, 500000, "complete", ""));
    w.rescan = 1;
    CHECK(gzp_wport_rescan_due(&w, 0) == 2);
    CHECK(row(&a, "asked for, no block", 500000, 500000, "complete", ""));   /* kills fig-put-off-asked */
    w.coin_list.attempts = 7;
    CHECK(gzp_wport_rescan_due(&w, 1) == 2);
    CHECK(row(&a, "no failed read: no attention", 500000, 500000, "scanning", "funding_plan_live"));   /* kills fig-behind-attempts */
    w.coin_list.state = GZP_COINS_INCOMPLETE;
    w.coin_list.reason = "address_refused";
    CHECK(gzp_wport_rescan_due(&w, 1) == 2 && w.coin_list.state == GZP_COINS_INCOMPLETE);   /* kills fig-behind-incomplete */
    CHECK(strcmp(w.coin_list.reason, "address_refused") == 0);
    gzp_wport_close(&w);
}

/* A funding given up: its spend-back, a raised one, a spend of somebody else's, and inputs nobody watched. */
static void test_figures_funding_dead(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    static fake_chain f;
    gz_chain view;
    mark_store ms;
    static uint8_t tx[GZ_FUND_MAX_TX], sb[GZ_FUND_MAX_TX], bare[GZ_FUND_MAX_TX];
    uint8_t spent[GZ_FUND_MAX_INPUTS], back_txid[32];
    size_t len = 0, sbl = 0, bl = 0;
    gzt_coin back;
    for (int how = 0; how < 4; how++) {
        /* 0: the last spend-back; 1: one from the journal at a resume; 2: a transaction not known; 3: a spend-back with no record */
        ev_open(&a, &w, &f, &view, &ms, 1);
        CHECK(plan(&w, 100000, tx, &len) == 1);
        if (how < 2) {
            CHECK(w.port.spend_back(w.port.ctx, w.plans[0].info.txid, 0, 200, sb, sizeof sb, &sbl) == 1);
            CHECK(w.port.spend_back(w.port.ctx, w.plans[0].info.txid, 0, 250, sb, sizeof sb, &sbl) == 1);   /* raised */
            if (how == 1) {
                CHECK(gz_fund_tx_strip(sb, sbl, bare, sizeof bare, &bl));
                CHECK(w.port.spend_back(w.port.ctx, w.plans[0].info.txid, 0, 220, sb, sizeof sb, &sbl) == 1);
                w.next_change = 0;                   /* as a start that lost its mark: the index is found at once */
                w.port.note_tx(w.port.ctx, bare, bl);
            } else {
                CHECK(gz_fund_tx_strip(sb, sbl, bare, sizeof bare, &bl));
            }
            gz_tx_txid(bare, bl, back_txid);
        }
        CHECK(row(&a, "the spend-back sent: the coin it spends stands for it", 500000, 500000, "complete", ""));
        memset(spent, 0, sizeof spent);
        spent[0] = how == 2 ? GZ_FUND_SPENT_ELSEWHERE : GZ_FUND_SPENT_BACK;
        w.port.forget(w.port.ctx, tx, len, spent, 1);
        if (how < 2) {
            gzt_coin out[4];
            uint32_t ho[4], tip;
            uint8_t held[4];
            int pub;
            CHECK(row(&a, how ? "its spend-back buried, known from the journal" : "its spend-back buried", 499750, 499750, "complete", ""));
            /* kills fig-back-lost, fig-back-not-replaced, fig-back-not-noted */
            CHECK(gzp_wport_snapshot(&w, out, ho, held, 4, &tip, &pub, NULL) == 1 && memcmp(out[0].txid, back_txid, 32) == 0);   /* kills fig-back-no-txid */
            CHECK(w.n_coins == 0 && held[0] == GZP_HELD_BURIAL);
            back = coin(&w, 1, 2, 499750, 0);        /* and the read finds the same one */
            memcpy(back.txid, back_txid, 32);
            f.n = 0;
            fk_add(&f, &back, 111);
            f.tip_before = f.tip_later = 113;
            CHECK(gzp_wport_scan_view(&w, &view) == 1);
            CHECK(row(&a, "its spend-back read", 499750, 0, "complete", ""));
        } else {                                     /* what the wallet got of it is not known: said so, until it is read */
            CHECK(row(&a, how == 2 ? "an input spent elsewhere" : "a spend-back with no record", 0, 0, "scanning", "coin_spent"));
            /* kills fig-foreign-unsaid, fig-foreign-counted */
            CHECK(w.rescan == 1);
            f.n = 0;
            CHECK(gzp_wport_scan_view(&w, &view) == 1);
            CHECK(row(&a, "read again", 0, 0, "complete", ""));
        }
        gzp_wport_close(&w);
    }
    for (int known = 0; known < 2; known++) {        /* three inputs, two of them watched */
        ev_open(&a, &w, &f, &view, &ms, 4);
        CHECK(plan(&w, 1200000, tx, &len) == 1 && w.plans[0].priv_tx.n_in == 3);
        CHECK(w.port.spend_back(w.port.ctx, w.plans[0].info.txid, 0, 200, sb, sizeof sb, &sbl) == 1);
        memset(spent, 0, sizeof spent);
        spent[0] = known ? GZ_FUND_SPENT_BACK : GZ_FUND_SPENT_ELSEWHERE;
        spent[2] = GZ_FUND_SPENT_UNSEEN;
        w.port.forget(w.port.ctx, tx, len, spent, 3);
        CHECK(w.n_coins == 2);                       /* not offered, as before */
        if (known)                                   /* the spend-back took one input: the unwatched one is the wallet's still */
            CHECK(row(&a, "an input nobody watched, after a spend-back", 500000 * 3 + 499800, 500000 + 499800, "complete", ""));
        else
            CHECK(row(&a, "an input nobody watched, after another's spend", 500000 * 2, 0, "scanning", "coin_spent"));
        /* kills fig-unseen-lost, fig-unseen-claimed */
        if (known) {
            gz_api_status_facts st;
            CHECK(shown(&a, "\"amount_sat\":500000,\"confirmations\":11,\"received_at\":null,\"held_for\":\"burial\"", &st));   /* kills fig-unseen-height */
        }
        gzp_wport_close(&w);
    }
    ev_open(&a, &w, &f, &view, &ms, 1);              /* more given up in one run than spend-backs are kept: each is known while its plan lives */
    for (int i = 0; i < GZP_WPORT_PLANS + 2; i++) {
        uint32_t h = 100;
        gzt_coin c = coin(&w, 0, 0, 500000, (uint8_t)(0x21 + i));
        CHECK(gzp_wport_publish(&w, &c, &h, 1, 110) == 0);
        memset(&w.waiting, 0, sizeof w.waiting);
        w.coin_list.state = GZP_COINS_COMPLETE;
        CHECK(plan(&w, 100000, tx, &len) == 1);
        if (i % 2 == 0)                              /* every other one raised, so its slot serves one that is not */
            CHECK(w.port.spend_back(w.port.ctx, w.plans[0].info.txid, 0, 190, sb, sizeof sb, &sbl) == 1);
        CHECK(w.port.spend_back(w.port.ctx, w.plans[0].info.txid, 0, 200, sb, sizeof sb, &sbl) == 1);
        spent[0] = GZ_FUND_SPENT_BACK;
        w.port.forget(w.port.ctx, tx, len, spent, 1);
        CHECK(row(&a, "one of many given up", 499800, 499800, "complete", ""));   /* kills own-back-raised-kept */
    }
    gzp_wport_close(&w);
    ev_open(&a, &w, &f, &view, &ms, 1);              /* never sent: nothing was spent */
    CHECK(plan(&w, 100000, tx, &len) == 1);
    memset(spent, 0, sizeof spent);
    w.port.forget(w.port.ctx, tx, len, spent, 1);
    CHECK(row(&a, "given up before it was sent", 500000, 0, "complete", "") && w.rescan == 0);   /* kills fig-none-spent */
    gzp_wport_close(&w);
}

/* A reorganisation, and a read asked for while a plan is live. */
static void test_figures_reorg_rescan(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    static fake_chain f;
    gz_chain view;
    mark_store ms;
    static uint8_t tx[GZ_FUND_MAX_TX];
    size_t len = 0;
    gzt_coin ch;
    ev_open(&a, &w, &f, &view, &ms, 1);
    w.th_on = 1;
    CHECK(plan(&w, 100000, tx, &len) == 1);
    CHECK(gzp_wport_request_rescan(&w) == -1);
    CHECK(row(&a, "a read asked for, a plan live", 500000, 500000, "complete", ""));
    ch = fk_fund(&f, &w.plans[0], 111);
    f.tip_before = f.tip_later = 113;
    w.port.forget(w.port.ctx, tx, len, ALL_SPENT, 1);
    CHECK(gzp_wport_rescan_due(&w, 0) == 1 && gzp_wport_scan_view(&w, &view) == 1);
    CHECK(row(&a, "served once it is over", (long long)ch.amount, 0, "complete", ""));
    f.out[0].confirmed = false;                      /* the funding's block taken back */
    f.out[0].height = 0;
    f.tip_before = f.tip_later = 112;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(row(&a, "its block taken back: the wallet has let that funding go, so its change is a stranger's", (long long)ch.amount, 0,
              "scanning", "coin_spent"));
    f.out[0].confirmed = true;                       /* mined again */
    f.out[0].height = 113;
    f.tip_before = f.tip_later = 113;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(row(&a, "mined again", (long long)ch.amount, (long long)ch.amount, "complete", ""));
    w.th_on = 0;
    gzp_wport_close(&w);

    /* an input that is change, no longer deep enough after a reorganisation, and its funding then live */
    ev_open(&a, &w, &f, &view, &ms, 0);
    ch = coin(&w, 1, 0, 500000, 0);
    fk_make(&f, &ch, 0, NULL, 0);
    fk_add(&f, &ch, 108);
    CHECK(gzp_wport_scan_view(&w, &view) == 1 && w.n_coins == 1);
    CHECK(plan(&w, 100000, tx, &len) == 1);
    f.tip_before = f.tip_later = 109;
    CHECK(gzp_wport_scan_view(&w, &view) == 1 && w.n_coins == 0);
    CHECK(row(&a, "a planned coin less deep than it was", 500000, 500000, "complete", ""));
    ch = fk_fund(&f, &w.plans[0], 110);
    w.port.forget(w.port.ctx, tx, len, ALL_SPENT, 1);
    CHECK(row(&a, "and its funding live", (long long)ch.amount, (long long)ch.amount, "complete", ""));
    /* kills fig-input-waiting-kept, fig-input-waiting-sum */
    gzp_wport_close(&w);
}

/* The program started again: nothing of the last run but the chain. The change keys it derived are the same wallet's, so
 * they are kept for every test that starts again (4,096 of them: seconds, and minutes under memcheck). */
static void started_again(gzp_wport_t *w, mark_store *lost)
{
    static uint8_t keys[GZP_WPORT_CHANGE_MAX][32];
    static uint32_t n;
    if (w->n_chg > n) {
        n = w->n_chg;
        memcpy(keys, w->chg, (size_t)n * sizeof keys[0]);
    }
    gzp_wport_close(w);
    memset(lost, 0, sizeof *lost);
    open_marked(w, lost);
    w->gap = 4;
    w->chg = malloc(sizeof keys);
    CHECK(w->chg != NULL);
    if (!w->chg) return;
    memcpy(w->chg, keys, sizeof keys);
    w->n_chg = n;
}

/* A restart, before and after the funding reaches the chain. */
static void test_figures_restart(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    static fake_chain f;
    gz_chain view;
    mark_store ms, lost;
    static uint8_t tx[GZ_FUND_MAX_TX];
    static gz_fund_prevout_t prev[GZ_FUND_MAX_INPUTS];
    gz_api_status_facts st;
    size_t len = 0, np = 0;
    gzt_coin ch;
    for (int sent = 0; sent < 2; sent++) {
        ev_open(&a, &w, &f, &view, &ms, 1);
        CHECK(plan_prev(&w, 100000, tx, &len, prev, &np) == 1);
        if (sent) ch = fk_fund(&f, &w.plans[0], 0);  /* in the mempool: its input is spent for the server already */
        else ch = change_of(&w.plans[0], 0);
        started_again(&w, &lost);                    /* its mark is gone too, raised again from the journal's plan */
        a.wport = &w;
        CHECK(shown(&a, "{\"state\":\"scanning\",\"free_sat\":null,\"unconfirmed_sat\":null,\"set_aside_sat\":null,", &st));
        CHECK(w.port.adopt_plan(w.port.ctx, tx, len, prev, np, factory, 100000, 100) == 1);   /* waits for the list */
        CHECK(shown(&a, "{\"state\":\"scanning\",\"free_sat\":null,", &st));
        CHECK(gzp_wport_scan_view(&w, &view) == 1);
        if (sent) CHECK(row(&a, "started again, the funding sent", (long long)ch.amount, 0, "complete", ""));
        else CHECK(row(&a, "started again, the plan held again", 500000, 500000, "complete", ""));
        w.port.forget(w.port.ctx, tx, len, ALL_SPENT, 1);
        CHECK(row(&a, "and then live", (long long)ch.amount, sent ? 0 : (long long)ch.amount, "complete", ""));
        CHECK(w.n_chg == GZP_WPORT_CHANGE_MAX);
        if (!sent) started_again(&w, &lost);         /* keeps the keys for the ones to come */
        gzp_wport_close(&w);
    }
    /* a read that saw the funding while its plan is live (a read begun before the plan, or asked again after a failure) */
    ev_open(&a, &w, &f, &view, &ms, 1);
    CHECK(plan(&w, 100000, tx, &len) == 1);
    ch = fk_fund(&f, &w.plans[0], 111);
    f.tip_before = f.tip_later = 111;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(row(&a, "read while its plan is live", (long long)ch.amount, (long long)ch.amount, "complete", ""));
    w.port.forget(w.port.ctx, tx, len, ALL_SPENT, 1);
    CHECK(row(&a, "and then live: once, not twice", (long long)ch.amount, (long long)ch.amount, "complete", ""));   /* kills fig-live-twice */
    gzp_wport_close(&w);
}

/* A funding sent, or live, while a read runs: what that read found is half of each, and is not shown. */
static gzp_wport_t *mid_w;
static uint8_t mid_tx[GZ_FUND_MAX_TX];
static size_t mid_len;
static gzt_coin mid_change;
static void mid_live(fake_chain *f)
{
    mid_change = fk_fund(f, &mid_w->plans[0], 111);
    mid_w->port.forget(mid_w->port.ctx, mid_tx, mid_len, ALL_SPENT, 1);
}
static void mid_sent(fake_chain *f) { mid_change = fk_fund(f, &mid_w->plans[0], 0); }
static void mid_back(fake_chain *f)
{
    static uint8_t sb[GZ_FUND_MAX_TX], bare[GZ_FUND_MAX_TX];
    size_t n = 0, bl = 0;
    const gzt_tx *t = &mid_w->plans[0].priv_tx;
    CHECK(mid_w->port.spend_back(mid_w->port.ctx, mid_w->plans[0].info.txid, 0, 200, sb, sizeof sb, &n) == 1);
    CHECK(gz_fund_tx_strip(sb, n, bare, sizeof bare, &bl));
    fk_drop(f, t->in[0].prev_txid, t->in[0].prev_vout);
    mid_change = coin(mid_w, 1, 1, 499800, 0);
    gz_tx_txid(bare, bl, mid_change.txid);
    fk_add(f, &mid_change, 111);
}

static void test_figures_read_running(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    static fake_chain f;
    gz_chain view;
    mark_store ms;
    static void (*const MID[])(fake_chain *) = {mid_live, mid_sent, mid_back};
    for (int i = 0; i < 3; i++) {
        long long before, after;
        ev_open(&a, &w, &f, &view, &ms, 1);
        mid_w = &w;
        CHECK(plan(&w, 100000, mid_tx, &mid_len) == 1);
        f.outputs_calls = 0;
        f.mid = MID[i];
        f.mid_at = 3;                                /* the coin is read, its change address not yet */
        f.tip_before = f.tip_later = i == 0 ? 110 : 111;
        CHECK(gzp_wport_scan_view(&w, &view) == 0);  /* kills fig-read-stale, fig-read-torn, own-plan */
        before = i == 0 ? (long long)mid_change.amount : 500000;
        CHECK(row(&a, "a funding goes its way while a read runs", before, before, "scanning", "coin_spent"));   /* kills fig-read-torn-untold */
        CHECK(held_by_txid_tag(&w, 0xd1) == (i == 0 ? -1 : 1));   /* and no plan is offered what was spent */
        f.tip_before = f.tip_later = 113;
        CHECK(gzp_wport_scan_view(&w, &view) == 1);
        after = (long long)mid_change.amount;
        CHECK(row(&a, "read again", after, 0, "complete", ""));
        gzp_wport_close(&w);
    }
}

/* ---- a read that one of the wallet's own transactions overtakes (each row of the walk: local-api.md 18) ---------------- */

static gz_fund_prevout_t ov_prev[GZ_FUND_MAX_INPUTS];
static size_t ov_np;
static gzt_funding ov_plan;                          /* the funding, as the journal and the server know it */
static uint8_t ov_sb[2][GZ_FUND_MAX_TX];             /* its spend-backs, without witnesses: the first, and a raised one */
static size_t ov_sbl[2];
static gzt_coin ov_back[2];

static void ov_adopt(void)                           /* kills pend-twice-refused, pend-wait-unsaid */
{
    CHECK(mid_w->port.adopt_plan(mid_w->port.ctx, mid_tx, mid_len, ov_prev, ov_np, factory, 100000, 100) == 1);
}
static void ov_sent(fake_chain *f) { mid_change = fk_fund(f, &ov_plan, 0); }
static void ov_resume(fake_chain *f) { ov_adopt(); ov_sent(f); }
/* The chain takes spend-back `i`: the coin, the funding's change and the other spend-back are gone from it. */
static void ov_backed(fake_chain *f, int i)
{
    fk_drop(f, ov_plan.priv_tx.in[0].prev_txid, ov_plan.priv_tx.in[0].prev_vout);
    fk_drop(f, ov_plan.info.txid, 1);
    fk_drop(f, ov_back[!i].txid, 0);
    fk_add(f, &ov_back[i], 0);
    f->out[f->n - 1].confirmed = false;
}
static void ov_back0(fake_chain *f) { ov_backed(f, 0); }
static void ov_back1(fake_chain *f) { ov_backed(f, 1); }
static void ov_note_back(fake_chain *f)
{
    mid_w->port.note_tx(mid_w->port.ctx, ov_sb[0], ov_sbl[0]);
    ov_backed(f, 0);
}
static void ov_make_back(int i, uint64_t fee)
{
    static uint8_t sb[GZ_FUND_MAX_TX];
    size_t n = 0;
    CHECK(mid_w->port.spend_back(mid_w->port.ctx, ov_plan.info.txid, 0, fee, sb, sizeof sb, &n) == 1);
    CHECK(gz_fund_tx_strip(sb, n, ov_sb[i], sizeof ov_sb[i], &ov_sbl[i]));
    ov_back[i] = coin(mid_w, 1, (uint32_t)(1 + i), 500000 - fee, 0);   /* the change after the funding's */
    gz_tx_txid(ov_sb[i], ov_sbl[i], ov_back[i].txid);
}
static void ov_make_back1(fake_chain *f) { ov_make_back(1, 250); ov_backed(f, 1); }
/* Planned, signed and sent, all while one read runs. */
static void ov_all_of_it(fake_chain *f)
{
    static uint8_t sig[GZ_FUND_MAX_SIGNED];
    size_t sl = 0;
    CHECK(plan_prev(mid_w, 100000, mid_tx, &mid_len, ov_prev, &ov_np) == 1);
    ov_plan = mid_w->plans[0];
    CHECK(mid_w->port.sign_plan(mid_w->port.ctx, ov_plan.info.txid, sig, sizeof sig, &sl) == 1);
    ov_sent(f);
}
/* The funding, or its spend-back, falls out of the mempool: the coin is unspent again. */
static void ov_fell_out(fake_chain *f)
{
    gzt_coin c = coin(mid_w, 0, 0, 500000, 0xd1);
    fk_drop(f, ov_plan.info.txid, 1);
    fk_drop(f, ov_back[0].txid, 0);
    fk_add(f, &c, 100);
}

/* A wallet of one coin of 500,000 and a funding of 100,000 of it, planned (change 399,984). */
static void ov_open(gzp_api_t *a, gzp_wport_t *w, fake_chain *f, gz_chain *view, mark_store *ms)
{
    ev_open(a, w, f, view, ms, 1);
    mid_w = w;
    CHECK(plan_prev(w, 100000, mid_tx, &mid_len, ov_prev, &ov_np) == 1);
    ov_plan = w->plans[0];
    CHECK(ov_plan.info.has_change && ov_plan.info.change == 399984);
}

static int ov_read(gzp_wport_t *w, fake_chain *f, const gz_chain *view, void (*mid)(fake_chain *), int at)
{
    int r;
    f->outputs_calls = 0;
    f->mid = mid;
    f->mid_at = at;
    r = gzp_wport_scan_view(w, view);
    CHECK(f->outputs_calls >= at);                   /* it did happen */
    f->mid = NULL;
    return r;
}

/* After a start the journal hands its funding back and sends it again, while the first read runs (rev466d, M-1). */
static void test_overtaken_at_start(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    static fake_chain f;
    gz_chain view;
    mark_store ms, lost;
    gz_api_status_facts st;
    int r;
    ov_open(&a, &w, &f, &view, &ms);
    ov_make_back(0, 200);
    for (int how = 0; how < 4; how++) {
        /* 0: handed back, then the read, then the server has it; 1: both while the read runs, the coin read already;
         * 2: given up, its spend-back noted from the journal and sent; 3: the same, noted while the read runs */
        static void (*const MID[])(fake_chain *) = {ov_sent, ov_resume, ov_back0, ov_note_back};
        long long owned = how < 2 ? 399984 : 499800;
        fake_chain before = f;
        started_again(&w, &lost);
        a.wport = &w;
        if (how != 1) ov_adopt();
        for (int twice = 0; how == 2 && twice < 2; twice++)   /* the same one, at two resumes. Kills own-back-again */
            w.port.note_tx(w.port.ctx, ov_sb[0], ov_sbl[0]);
        r = ov_read(&w, &f, &view, MID[how], 3);
        CHECK(r == 0);
        if (r) (void)row(&a, "overtaken at a start, and published", owned, 0, "complete", "");   /* says what it showed */
        /* kills own-pend, own-pend-no-txid, own-pend-inputs, own-adopt-unsaid, own-note-unsaid, own-back, own-list-empty,
         * own-unseen, own-unfound, own-in-no-txid, own-coin-not-in-sum */
        CHECK(shown(&a, "{\"state\":\"scanning\",\"free_sat\":null,\"unconfirmed_sat\":null,\"set_aside_sat\":null,", &st));
        CHECK(w.n_coins == 0 && !w.published);
        CHECK(gzp_wport_scan_view(&w, &view) == 1);  /* the next one holds one of the two: never stuck. Kills own-list-kept */
        CHECK(row(&a, "started again, overtaken, read again", owned, 0, "complete", ""));
        f = before;
    }
    started_again(&w, &lost);                        /* the server has it, and loses it while the first read runs */
    a.wport = &w;
    ov_adopt();
    ov_sent(&f);
    CHECK(ov_read(&w, &f, &view, ov_fell_out, 5) == 1);
    CHECK(row(&a, "started again, and the funding fell out", 0, 0, "scanning", "coin_spent"));   /* kills own-pend-pays */
    gzp_wport_close(&w);

    /* the journal gives back the raised spend-back alone; the one before it is at the server still, a stranger, and gives
     * way while the first read runs. Both are counted, and it is not called complete (D-fix466d-5) */
    ov_open(&a, &w, &f, &view, &ms);
    ov_make_back(0, 200);
    ov_make_back(1, 250);
    ov_back0(&f);
    started_again(&w, &lost);
    a.wport = &w;
    ov_adopt();
    w.port.note_tx(w.port.ctx, ov_sb[1], ov_sbl[1]);
    CHECK(ov_read(&w, &f, &view, ov_back1, 7) == 1);
    CHECK(row(&a, "a spend-back the journal no longer has", 499800 + 499750, 0, "scanning", "coin_spent"));   /* kills own-stranger, own-stranger-unsaid */
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(row(&a, "and read again", 499750, 0, "complete", ""));   /* kills own-stranger-always */
    /* the same, and the server gives its bytes: both spend the one coin, so that read is not shown (D-walletow-3) */
    fk_drop(&f, ov_back[1].txid, 0);
    ov_back0(&f);
    fk_give(&f, ov_sb[0], ov_sbl[0]);
    CHECK(ov_read(&w, &f, &view, ov_back1, 7) == 0);
    CHECK(row(&a, "a spend-back the journal no longer has, its bytes given", 499750, 0, "scanning", "coin_spent"));
    gzp_wport_close(&w);
}

/* The same in one run, and for every place a read counts the coin in: the list, not deep enough, not confirmed, or more
 * than are listed. */
static void test_overtaken_wherever_counted(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    static fake_chain f;
    gz_chain view;
    mark_store ms;
    gzt_coin c;
    for (int where = 0; where < 3; where++) {
        /* 0: change that a reorganisation made less deep than B (rev466d, L-1); 1: with more such change than is listed;
         * 2: its block taken back, so that it waits in the mempool */
        long long more = where == 1 ? 1000 * (GZP_WPORT_WAITING + 2) : 0;
        ev_open(&a, &w, &f, &view, &ms, 0);
        mid_w = &w;
        c = coin(&w, 1, 1, 500000, 0xe1);
        fk_add(&f, &c, 108);
        CHECK(gzp_wport_scan_view(&w, &view) == 1 && w.n_coins == 1);
        CHECK(plan_prev(&w, 100000, mid_tx, &mid_len, ov_prev, &ov_np) == 1);
        ov_plan = w.plans[0];
        CHECK(ov_plan.info.change_index == 2);
        f.tip_before = f.tip_later = 109;
        if (where == 1) {
            c = coin(&w, 1, 0, 1000, 0);
            memcpy(f.dust2_script, c.script, 34);
            f.dust2_n = GZP_WPORT_WAITING + 2;
            f.dust2_value = 1000;
            f.dust2_height = 108;
        } else if (where == 2) {
            f.out[0].confirmed = false;
            f.out[0].height = 0;
        }
        w.coin_list.attempts = 5;                    /* however often: no server failed, so no attention (figures()). Kills own-attention, own-attention-late */
        CHECK(ov_read(&w, &f, &view, ov_sent, where == 1 ? 8 : 7) == 0);   /* after change 1 is read, before change 2. Kills own-coin-uncounted */
        CHECK(row(&a, "overtaken: the figures before it stand", 500000, 500000, "scanning", "coin_spent"));
        CHECK(gzp_wport_scan_view(&w, &view) == 1);
        if (where != 1) CHECK(row(&a, "and read again", 399984, 0, "complete", ""));
        else CHECK(figures(&a).unconfirmed == 399984 && figures(&a).aside == more && figures(&a).free_sat == 0);
        gzp_wport_close(&w);
    }
    /* three coins, one of them read before the funding is sent: its last input, as the largest coin comes first */
    ev_open(&a, &w, &f, &view, &ms, 3);
    mid_w = &w;
    f.out[2].value = 600000;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    w.coin_list.attempts = 0;
    CHECK(plan_prev(&w, 1200000, mid_tx, &mid_len, ov_prev, &ov_np) == 1 && w.plans[0].priv_tx.n_in == 3);
    ov_plan = w.plans[0];
    CHECK(ov_plan.priv_tx.in[0].prev_txid[0] == 0xd3);
    for (int at = 2; at < 5; at++) {
        fake_chain before = f;
        CHECK(ov_read(&w, &f, &view, ov_sent, at) == 0);   /* kills own-one-input, own-plan-inputs */
        CHECK(row(&a, "some of its coins read before", 1600000, 1600000, "scanning", "coin_spent"));
        f = before;
        CHECK(gzp_wport_scan_view(&w, &view) == 1);
        w.coin_list.attempts = 0;
    }
    gzp_wport_close(&w);
    /* planned, signed and sent, all within one read */
    ev_open(&a, &w, &f, &view, &ms, 1);
    mid_w = &w;
    CHECK(ov_read(&w, &f, &view, ov_all_of_it, 3) == 0);   /* kills own-sign-unsaid */
    CHECK(row(&a, "a whole funding within one read", 500000, 500000, "scanning", "coin_spent"));
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(row(&a, "and read again", 399984, 0, "complete", ""));
    gzp_wport_close(&w);
}

/* Two of the wallet's own that spend the same coin, one in the other's place while a read runs; and one that falls out. */
static void test_overtaken_by_another(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    static fake_chain f;
    gz_chain view;
    mark_store ms;
    for (int how = 0; how < 3; how++) {
        /* 0: the funding's change is read, then its spend-back takes its place; 1: a spend-back, then the raised one, known
         * before the read; 2: the same, raised while it runs */
        ov_open(&a, &w, &f, &view, &ms);
        ov_make_back(0, 200);
        if (how == 1) ov_make_back(1, 250);
        if (how == 0) ov_sent(&f);
        else ov_back0(&f);
        CHECK(ov_read(&w, &f, &view, how == 0 ? ov_back0 : how == 1 ? ov_back1 : ov_make_back1, how == 0 ? 6 : 7) == 0);
        /* kills own-both-ways, own-back-replaced, own-raise-unsaid, own-one-slot */
        CHECK(row(&a, "one in the other's place", 500000, 500000, "scanning", "coin_spent"));
        CHECK(gzp_wport_scan_view(&w, &view) == 1);
        CHECK(row(&a, "and read again", how == 0 ? 499800 : 499750, 0, "complete", ""));
        gzp_wport_close(&w);
    }
    /* the coin's address is read while the funding (or its spend-back) waits in the mempool, its change's after it fell
     * out: neither is found */
    for (int how = 0; how < 2; how++) {
        ov_open(&a, &w, &f, &view, &ms);
        if (how) {
            ov_make_back(0, 200);
            ov_back0(&f);
        } else {
            ov_sent(&f);
        }
        CHECK(ov_read(&w, &f, &view, ov_fell_out, 5) == 1);
        CHECK(row(&a, "fallen out: less than is owned, and said", 0, 0, "scanning", "coin_spent"));
        /* kills own-neither, own-neither-unsaid, own-plan-pays, own-back-pays */
        CHECK(gzp_wport_scan_view(&w, &view) == 1);
        CHECK(row(&a, "and read again", 500000, 500000, "complete", ""));
        gzp_wport_close(&w);
    }
}

static int backs_kept(const gzp_wport_t *w)
{
    int n = 0;
    for (int i = 0; i < GZP_WPORT_BACKS; i++) n += w->back[i].used != 0;
    return n;
}

/* A spend-back raised more often than the table holds: the last one of each coin is known to the end. */
static void test_spend_back_raised_often(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    static fake_chain f;
    gz_chain view;
    mark_store ms;
    static uint8_t tx[GZ_FUND_MAX_TX], t2[GZ_FUND_MAX_TX], sb[GZ_FUND_MAX_TX];
    size_t len = 0, l2 = 0, n = 0;
    uint8_t spent[GZ_FUND_MAX_INPUTS];
    memset(spent, 0, sizeof spent);
    spent[0] = GZ_FUND_SPENT_BACK;
    ev_open(&a, &w, &f, &view, &ms, 2);
    CHECK(plan(&w, 100000, tx, &len) == 1 && plan(&w, 100000, t2, &l2) == 1);
    CHECK(w.port.spend_back(w.port.ctx, w.plans[1].info.txid, 0, 150, sb, sizeof sb, &n) == 1);
    for (int i = 0; i < GZP_WPORT_BACKS + 3; i++)
        CHECK(w.port.spend_back(w.port.ctx, w.plans[0].info.txid, 0, 180 + (uint64_t)i, sb, sizeof sb, &n) == 1);
    CHECK(backs_kept(&w) == GZP_WPORT_BACKS);
    w.port.forget(w.port.ctx, tx, len, spent, 1);
    CHECK(row(&a, "the last of many", 999820 - GZP_WPORT_BACKS - 2, 999820 - GZP_WPORT_BACKS - 2, "complete", ""));   /* kills own-back-full */
    CHECK(backs_kept(&w) == 1);                      /* kills fig-back-kept */
    w.port.forget(w.port.ctx, t2, l2, spent, 1);
    CHECK(row(&a, "and the other's", 999670 - GZP_WPORT_BACKS - 2, 999670 - GZP_WPORT_BACKS - 2, "complete", ""));   /* kills own-back-pushed-out */
    CHECK(backs_kept(&w) == 0);
    gzp_wport_close(&w);
}

/* A funding without change that has spent its coin: nothing is missing, and nothing is said. */
static void test_overtaken_no_change(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    static fake_chain f;
    gz_chain view;
    mark_store ms, lost;
    uint64_t amount = 499900;
    ev_open(&a, &w, &f, &view, &ms, 1);
    mid_w = &w;
    CHECK(plan_prev(&w, amount, mid_tx, &mid_len, ov_prev, &ov_np) == 1);
    CHECK(!w.plans[0].info.has_change);
    f.n = 0;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(row(&a, "all of the coin is in the factory", 0, 0, "complete", ""));   /* kills own-no-change-missed, own-plan-change */
    started_again(&w, &lost);
    a.wport = &w;
    CHECK(w.port.adopt_plan(w.port.ctx, mid_tx, mid_len, ov_prev, ov_np, factory, amount, 100) == 1);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(row(&a, "and after a start", 0, 0, "complete", ""));   /* kills own-pend-change */
    gzp_wport_close(&w);
    ev_open(&a, &w, &f, &view, &ms, 1);
    CHECK(plan_prev(&w, amount, mid_tx, &mid_len, ov_prev, &ov_np) == 1);
    w.port.forget(w.port.ctx, mid_tx, mid_len, ALL_SPENT, 1);
    CHECK(row(&a, "and live: no change to wait for", 0, 0, "complete", "") && w.waiting.n == 0);   /* kills fig-live-no-change */
    gzp_wport_close(&w);
}

/* A read that was overtaken is made again soon, not as after a server that failed. */
static void test_overtaken_read_again_soon(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    static fake_chain f;
    gz_chain view;
    mark_store ms;
    long t0;
    ov_open(&a, &w, &f, &view, &ms);
    f.outputs_calls = 0;
    f.mid = ov_sent;
    f.mid_at = 3;
    t0 = now_ms();
    CHECK(gzp_wport_scan_until(&w, &view, 20000) == 1);
    CHECK(now_ms() - t0 < 10000);                    /* kills own-again-late, own-again-slow */
    CHECK(row(&a, "made again", 399984, 0, "complete", ""));
    gzp_wport_close(&w);

    /* a server that keeps showing both is asked less and less often */
    ov_open(&a, &w, &f, &view, &ms);
    mid_change = change_of(&ov_plan, ov_plan.info.change_index);
    fk_add(&f, &mid_change, 0);
    f.tip_calls = 0;
    f.stop_w = &w;
    f.stop_after = 6;
    t0 = now_ms();
    CHECK(gzp_wport_scan_until(&w, &view, 100) == -1);
    CHECK(now_ms() - t0 >= 3000);                    /* 100 to 1,600, doubling: 3,100, not 500. Kills own-again-often */
    CHECK(w.overtaken == 0);                         /* stopped, so not for that */
    w.stop = 0;
    f.stop_w = NULL;
    w.coin_list.attempts = 0;
    for (unsigned i = 1; i <= 6; i++) {              /* three are not told; the sixth in a row asks for attention */
        CHECK(gzp_wport_scan_view(&w, &view) == 0 && w.overtaken == i);   /* kills own-in-a-row */
        CHECK(w.coin_list.attempts == (i > 3 ? i - 3 : 0));               /* kills own-attention-never */
        CHECK(gzp_wport_coins_attention(&w.coin_list) == (i == 6));
    }
    f.tip_fails = 1;
    CHECK(gzp_wport_scan_view(&w, &view) == 0 && w.overtaken == 0);   /* that one a server failed. Kills own-again-stuck */
    gzp_wport_close(&w);
}

static void ov_ended(fake_chain *f, uint8_t how)
{
    uint8_t spent[GZ_FUND_MAX_INPUTS];
    memset(spent, 0, sizeof spent);
    spent[0] = how;
    f->n = 0;
    mid_w->port.forget(mid_w->port.ctx, mid_tx, mid_len, spent, 1);
}
static void ov_ended_live(fake_chain *f) { ov_ended(f, GZ_FUND_SPENT_FUNDED); }
static void ov_ended_elsewhere(fake_chain *f) { ov_ended(f, GZ_FUND_SPENT_ELSEWHERE); }

static int pends_kept(const gzp_wport_t *w)
{
    int n = 0;
    for (int k = 0; k < GZP_WPORT_PLANS; k++) n += w->pend[k].used != 0;
    return n;
}

/* A plan of the journal whose lobby ends before the first coin list (rev466d, L-2): nothing holds its coins after that. */
static void test_journal_plan_ended_early(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    static fake_chain f;
    gz_chain view;
    mark_store ms, lost;
    static uint8_t t2[GZ_FUND_MAX_TX];
    static const uint8_t none[GZ_FUND_MAX_INPUTS];
    uint8_t spent[GZ_FUND_MAX_INPUTS];
    size_t l2 = 0;
    gzt_coin c;
    ev_open(&a, &w, &f, &view, &ms, 2);
    mid_w = &w;
    CHECK(plan_prev(&w, 100000, mid_tx, &mid_len, ov_prev, &ov_np) == 1);
    ov_plan = w.plans[0];
    ov_make_back(0, 200);
    for (int how = 0; how < 3; how++) {
        /* 0: never sent, its lobby ended; 1: released for the lobby's next attempt, which failed: held as before;
         * 2: given back at two resumes before the list */
        started_again(&w, &lost);
        a.wport = &w;
        ov_adopt();
        if (how == 2) ov_adopt();
        w.port.release(w.port.ctx, mid_tx, mid_len);
        if (how == 1) (void)w.port.adopt(w.port.ctx, mid_tx, mid_len, factory, 100000);
        if (how == 0) w.port.forget(w.port.ctx, mid_tx, mid_len, none, 1);
        CHECK(gzp_wport_scan_view(&w, &view) == 1);
        if (how == 0) {
            CHECK(row(&a, "its lobby ended before the first list", 1000000, 0, "complete", ""));   /* kills pend-kept */
            CHECK(gzp_wport_rescan_due(&w, 1) == 1);     /* and no later read waits for it */
            CHECK(plan(&w, 600000, t2, &l2) == 1);       /* both coins are to be used */
        } else {
            CHECK(row(&a, "its lobby lives: held", 1000000, 500000, "complete", ""));   /* kills pend-released */
            CHECK(gzp_wport_rescan_due(&w, 1) == 2);
            w.port.forget(w.port.ctx, mid_tx, mid_len, none, 1);
            CHECK(figures(&a).aside == 0 && gzp_wport_rescan_due(&w, 1) == 1);   /* kills pend-twice */
        }
    }
    gzp_wport_close(&w);

    /* its funding was buried, or its coin spent elsewhere: a read begun before that end may have the coin, and is dropped.
     * The funding has no change, so that read holds nothing else of it */
    ev_open(&a, &w, &f, &view, &ms, 1);
    mid_w = &w;
    CHECK(plan_prev(&w, 499900, mid_tx, &mid_len, ov_prev, &ov_np) == 1 && !w.plans[0].info.has_change);
    for (int how = 0; how < 2; how++) {
        fake_chain before = f;
        started_again(&w, &lost);
        a.wport = &w;
        CHECK(w.port.adopt_plan(w.port.ctx, mid_tx, mid_len, ov_prev, ov_np, factory, 499900, 100) == 1);
        CHECK(ov_read(&w, &f, &view, how ? ov_ended_elsewhere : ov_ended_live, 3) == 0);   /* kills pend-spent-unsaid, fig-read-spends */
        CHECK(!w.published && w.n_coins == 0);
        CHECK(gzp_wport_scan_view(&w, &view) == 1 && w.n_coins == 0);
        CHECK(row(&a, "ended while the first read ran", 0, 0, "complete", ""));
        f = before;
    }
    gzp_wport_close(&w);

    /* given up, its spend-back noted from the journal: that goes with it (rev466d, N-2) */
    ov_open(&a, &w, &f, &view, &ms);
    ov_make_back(0, 200);
    started_again(&w, &lost);
    a.wport = &w;
    ov_adopt();
    w.port.note_tx(w.port.ctx, ov_sb[0], ov_sbl[0]);
    CHECK(backs_kept(&w) == 1);
    memset(spent, 0, sizeof spent);
    spent[0] = GZ_FUND_SPENT_BACK;
    w.port.forget(w.port.ctx, mid_tx, mid_len, spent, 1);
    CHECK(backs_kept(&w) == 0);                      /* kills pend-not-read */
    gzp_wport_close(&w);

    /* refused by the list (its coin is change that a reorganisation made less deep than B): no later read waits for it, but
     * the engine sends it all the same, and a read it overtakes is not shown */
    ev_open(&a, &w, &f, &view, &ms, 0);
    mid_w = &w;
    c = coin(&w, 1, 1, 500000, 0);
    fk_make(&f, &c, 0, NULL, 0);
    fk_add(&f, &c, 108);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(plan_prev(&w, 100000, mid_tx, &mid_len, ov_prev, &ov_np) == 1);
    ov_plan = w.plans[0];
    for (int late = 0; late < 2; late++) {           /* given back before the list, or after it */
        fake_chain before = f;
        started_again(&w, &lost);
        a.wport = &w;
        f.tip_before = f.tip_later = 109;
        if (!late) ov_adopt();
        CHECK(gzp_wport_scan_view(&w, &view) == 1);
        if (late) CHECK(w.port.adopt_plan(w.port.ctx, mid_tx, mid_len, ov_prev, ov_np, factory, 100000, 100) == 0);
        CHECK(w.used[0] == 0 && row(&a, "refused by the list", 500000, 500000, "complete", ""));
        CHECK(gzp_wport_rescan_due(&w, 1) == 1);     /* kills pend-refused-waits, pend-late-waits */
        w.coin_list.attempts = 0;
        CHECK(ov_read(&w, &f, &view, ov_sent, 7) == 0);   /* kills pend-refused-lost */
        CHECK(row(&a, "and overtaken by it", 500000, 500000, "scanning", "coin_spent"));
        w.coin_list.state = GZP_COINS_COMPLETE;      /* its end, before another read: as of a plan that is held */
        w.coin_list.reason = NULL;
        w.port.forget(w.port.ctx, mid_tx, mid_len, ALL_SPENT, 1);
        CHECK(row(&a, "and live", 399984, 399984, "complete", ""));   /* kills pend-not-read */
        CHECK(pends_kept(&w) == 0);
        f = before;
    }
    /* refused, and held at a later resume once its coin is deep enough: one plan, and its end frees it */
    started_again(&w, &lost);
    a.wport = &w;
    f.tip_before = f.tip_later = 109;
    ov_adopt();
    CHECK(gzp_wport_scan_view(&w, &view) == 1 && pends_kept(&w) == 1);
    CHECK(w.port.adopt_plan(w.port.ctx, mid_tx, mid_len, ov_prev, ov_np, factory, 100000, 100) == 0);
    CHECK(pends_kept(&w) == 1);
    f.tip_before = f.tip_later = 110;
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(w.used[0] == 1 && pends_kept(&w) == 0);    /* the list has it now: held, and it can be signed. Kills pend-blocks-itself */

    /* refused, never sent, and its lobby's next attempt makes another plan: the engine only releases the first one */
    started_again(&w, &lost);
    a.wport = &w;
    f.tip_before = f.tip_later = 109;
    ov_adopt();
    CHECK(gzp_wport_scan_view(&w, &view) == 1 && pends_kept(&w) == 1);
    w.port.release(w.port.ctx, mid_tx, mid_len);
    f.tip_before = f.tip_later = 110;
    CHECK(gzp_wport_scan_view(&w, &view) == 1 && w.used[0] == 0);
    CHECK(plan(&w, 120000, t2, &l2) == 1);
    c = fk_fund(&f, &w.plans[0], 111);
    f.tip_before = f.tip_later = 113;
    w.port.forget(w.port.ctx, t2, l2, ALL_SPENT, 1);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(row(&a, "the next attempt's funding, and nothing of the first", (long long)c.amount, 0, "complete", ""));   /* kills pend-replaced-kept */
    gzp_wport_close(&w);
}

/* ---- HH-52: a chain server that shows, hides and shows again between two lookups of one read ---------------------------- */

static gzt_coin hh_new, hh_coin[2];                  /* what the transaction makes, and the coins it spends */
static uint32_t hh_height;
static void hh_show(fake_chain *f)                   /* the coins stay as they were answered: hidden is what spent them */
{
    fk_add(f, &hh_new, hh_height);
    f->out[f->n - 1].confirmed = hh_height != 0;
}
static void hh_move(fake_chain *f)                   /* an honest server: the coins go as it comes */
{
    for (int i = 0; i < 2; i++) fk_drop(f, hh_coin[i].txid, hh_coin[i].vout);
    hh_show(f);
}
static void hh_hide(fake_chain *f) { fk_drop(f, hh_new.txid, hh_new.vout); }

/* A transaction of the same wallet that the program does not know (a spend-back the journal no longer has; the wallet
 * restored elsewhere) spends coins while they are read: 500,000 and 399,984 were shown as owned, `complete`. */
static void test_hh52_shown_and_hidden(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    static fake_chain f;
    gz_chain view;
    mark_store ms, lost;
    gz_api_status_facts st;
    gzt_coin other;
    /* a: mined while the read runs; b: in the mempool; c, d: in a block put in another's place, at the read's tip and the one
     * before. Each spends one coin, or two of which the second alone is counted */
    static const uint32_t AT[] = {111, 0, 110, 109};
    ev_open(&a, &w, &f, &view, &ms, 1);
    hh_coin[0] = coin(&w, 0, 0, 500000, 0xd1);
    for (int k = 0; k < 4; k++)
        for (int how = 0; how < 4; how++) {          /* 0: its bytes are given; 1: not given; 2: others are; 3: by two inputs */
            fake_chain before = f;
            int dbl = how == 0 || how == 3;
            int known = AT[k] == 109 || (dbl && AT[k]);   /* at the next read: B deep, or its bytes say what it spent */
            hh_height = AT[k];
            hh_new = coin(&w, 1, 1, 399984, 0);
            other = coin(&w, 0, 3, 1, 0x77);
            hh_coin[1] = hh_coin[0];
            if (how == 3) hh_coin[0] = other;
            fk_make(&f, &hh_new, 1, hh_coin, how == 3 ? 2 : 1);
            hh_coin[0] = hh_coin[1];
            if (how == 1) f.n_raw = 0;
            if (how == 2) f.raw[0].tx[5] ^= 1;
            CHECK(ov_read(&w, &f, &view, hh_move, 3) == !dbl);   /* kills str-shallow, str-not-found, str-no-inputs, str-one-input, str-seen-lost, str-seen-none */
            if (dbl) CHECK(row(&a, "spent by one not known, both found", 500000, 0, "scanning", "coin_spent"));   /* as before it */
            else CHECK(row(&a, "the same, and its bytes not to be had", 899984, AT[k] && AT[k] <= 110 ? 399984 : 0, "scanning", "coin_spent"));   /* kills str-unknown-unsaid, str-any-bytes */
            f.tip_before = f.tip_later = 111;
            CHECK(gzp_wport_scan_view(&w, &view) == 1);
            /* kills own-stranger, str-shallow-told */
            CHECK(row(&a, "read again", 399984, AT[k] >= 110 ? 399984 : 0, known ? "complete" : "scanning", known ? "" : "coin_spent"));
            f.tip_before = f.tip_later = 113;
            f.out[f.n - 1].confirmed = true;
            if (!AT[k]) f.out[f.n - 1].height = 111;
            CHECK(gzp_wport_scan_view(&w, &view) == 1);
            CHECK(row(&a, "and B deep", 399984, 0, "complete", ""));
            f = before;
            CHECK(gzp_wport_scan_view(&w, &view) == 1);
            CHECK(row(&a, "the next round", 500000, 0, "complete", ""));
        }

    /* the server's order the other way: the transaction first, then the coin it spends, which is change itself */
    f.n = 0;
    hh_coin[0] = coin(&w, 1, 2, 500000, 0xd7);
    fk_add(&f, &hh_coin[0], 100);
    hh_height = 110;
    hh_new = coin(&w, 1, 1, 399984, 0);
    fk_make(&f, &hh_new, 0, hh_coin, 1);
    hh_show(&f);
    CHECK(gzp_wport_scan_view(&w, &view) == 0);      /* its input is found after it */
    CHECK(row(&a, "the spender first, then the coin", 500000, 0, "scanning", "coin_spent"));
    gzp_wport_close(&w);

    /* at a start nothing is shown before, so nothing is shown now */
    ev_open(&a, &w, &f, &view, &ms, 1);
    started_again(&w, &lost);
    a.wport = &w;
    hh_coin[0] = hh_coin[1] = coin(&w, 0, 0, 500000, 0xd1);
    hh_height = 111;
    hh_new = coin(&w, 1, 1, 399984, 0);
    fk_make(&f, &hh_new, 0, hh_coin, 1);
    CHECK(ov_read(&w, &f, &view, hh_move, 3) == 0);
    CHECK(shown(&a, "{\"state\":\"scanning\",\"free_sat\":null,\"unconfirmed_sat\":null,", &st) && !w.published);
    gzp_wport_close(&w);

    /* the wallet's own funding, known: shown beside its coin, hidden with it gone, shown again */
    ov_open(&a, &w, &f, &view, &ms);
    hh_coin[0] = hh_coin[1] = coin(&w, 0, 0, 500000, 0xd1);
    hh_new = change_of(&ov_plan, ov_plan.info.change_index);
    hh_height = 111;
    CHECK(ov_read(&w, &f, &view, hh_show, 3) == 0);
    CHECK(row(&a, "shown beside its coin", 500000, 500000, "scanning", "coin_spent"));
    fk_drop(&f, hh_coin[0].txid, 0);
    CHECK(ov_read(&w, &f, &view, hh_hide, 2) == 1);
    CHECK(row(&a, "and hidden, its coin gone", 0, 0, "scanning", "coin_spent"));
    f.tip_before = f.tip_later = 113;
    hh_show(&f);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(row(&a, "and shown again", 399984, 0, "complete", ""));
    CHECK(f.raw_calls == 0);                         /* its own are not asked for. */
    gzp_wport_close(&w);

    /* many of them, which anyone can make: so many are asked for, and no more */
    ev_open(&a, &w, &f, &view, &ms, 0);
    other = coin(&w, 1, 0, 1000, 0xc7);
    memcpy(f.dust2_script, other.script, 34);
    f.dust2_n = 20;
    f.dust2_value = 1000;
    f.dust2_height = 110;
    CHECK(gzp_wport_scan_view(&w, &view) == 1 && f.raw_calls == 8);   /* kills str-all-asked */
    CHECK(row(&a, "twenty not known", 20000, 20000, "scanning", "coin_spent"));
    f.dust2_height = 108;                            /* B deep: nothing asked, as before */
    CHECK(gzp_wport_scan_view(&w, &view) == 1 && f.raw_calls == 8);   /* kills str-deep-asked */
    CHECK(row(&a, "and B deep", 20000, 0, "complete", ""));
    /* more outputs read before it than are kept to compare: not known whether it spends one */
    other = coin(&w, 0, 0, 330, 0xd0);
    memcpy(f.dust_script, other.script, 34);
    f.dust2_n = 0;
    f.dust_n = 1023;
    hh_height = 110;
    hh_new = coin(&w, 1, 1, 399984, 0);
    fk_make(&f, &hh_new, 0, NULL, 0);
    hh_show(&f);
    CHECK(gzp_wport_scan_view(&w, &view) == 1 && f.raw_calls == 9);
    hh_hide(&f);
    f.dust_n = 1024;
    hh_show(&f);
    CHECK(gzp_wport_scan_view(&w, &view) == 1 && f.raw_calls == 9);   /* kills str-seen-full */
    gzp_wport_close(&w);
}

static void again(gzp_api_t *a, gzp_wport_t *w, mark_store *lost)
{
    started_again(w, lost);
    a->wport = w;
}

/* Started again with its funding in the mempool, the journal's plan is refused, and the funding falls out: its coin is for
 * no other lobby while the engine may send it, whatever moment the program is stopped at, and is free once the factory is
 * over (#466, "Owed"; D-walletow-2). */
static void test_refused_plan_keeps_its_coin(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    static fake_chain f;
    gz_chain view;
    mark_store ms, lost;
    static uint8_t t2[GZ_FUND_MAX_TX], sig[GZ_FUND_MAX_SIGNED];
    static const uint8_t none[GZ_FUND_MAX_INPUTS];
    uint8_t spent[GZ_FUND_MAX_INPUTS];
    size_t l2 = 0, n = 0, sl = 0;
    uint64_t have;
    ov_open(&a, &w, &f, &view, &ms);
    ov_sent(&f);
    for (int stop = 0; stop < 5; stop++) {           /* 0: no further stop; 1 to 4: stopped again after that step */
        fake_chain before = f;
        again(&a, &w, &lost);
        ov_adopt();
        CHECK(gzp_wport_scan_view(&w, &view) == 1);  /* step 1: refused, its coin is not in the list */
        CHECK(w.used[0] == 0 && pends_kept(&w) == 1 && row(&a, "refused", 399984, 0, "complete", ""));
        if (stop == 1) { again(&a, &w, &lost); ov_adopt(); CHECK(gzp_wport_scan_view(&w, &view) == 1); }
        ov_fell_out(&f);                             /* step 2: the server loses it */
        CHECK(w.port.can_plan(w.port.ctx, 300000, 100, &have, &n) == 0);
        if (stop == 2) { again(&a, &w, &lost); ov_adopt(); }
        CHECK(gzp_wport_scan_view(&w, &view) == 1);  /* step 3: the next list has the coin */
        if (stop == 3) { again(&a, &w, &lost); ov_adopt(); CHECK(gzp_wport_scan_view(&w, &view) == 1); }
        CHECK(row(&a, "fallen out: set aside, not free", 500000, 500000, "complete", ""));   /* kills pend-not-retried */
        CHECK(w.port.can_plan(w.port.ctx, 300000, 100, &have, &n) == 0 && have == 0 && n == 0);
        CHECK(plan(&w, 300000, t2, &l2) == 0);       /* another lobby */
        CHECK(w.used[0] == 1 && pends_kept(&w) == 0);
        CHECK(w.port.sign_plan(w.port.ctx, ov_plan.info.txid, sig, sizeof sig, &sl) == 1);   /* held: signed again, */
        CHECK(w.port.spend_back(w.port.ctx, ov_plan.info.txid, 0, 200, sig, sizeof sig, &sl) == 1);   /* or given up */
        if (stop == 4) {
            again(&a, &w, &lost);
            ov_adopt();
            CHECK(gzp_wport_scan_view(&w, &view) == 1 && plan(&w, 300000, t2, &l2) == 0);
        }
        w.port.forget(w.port.ctx, mid_tx, mid_len, none, 1);   /* the factory is over, its coin unspent */
        CHECK(row(&a, "over: free", 500000, 0, "complete", ""));
        CHECK(plan(&w, 300000, t2, &l2) == 1);
        f = before;
    }
    gzp_wport_close(&w);

    /* two coins, and only one comes back: the plan cannot be held, and that one is for no other lobby all the same */
    for (int how = 0; how < 4; how++) {              /* its end: 0 dead, 1 released. 2, 3: the same, handed back after the list */
        ev_open(&a, &w, &f, &view, &ms, 2);
        mid_w = &w;
        CHECK(plan_prev(&w, 600000, mid_tx, &mid_len, ov_prev, &ov_np) == 1 && ov_np == 2);
        ov_plan = w.plans[0];
        again(&a, &w, &lost);
        fk_drop(&f, ov_plan.priv_tx.in[1].prev_txid, ov_plan.priv_tx.in[1].prev_vout);
        if (how < 2) CHECK(w.port.adopt_plan(w.port.ctx, mid_tx, mid_len, ov_prev, ov_np, factory, 600000, 100) == 1);
        CHECK(gzp_wport_scan_view(&w, &view) == 1);
        if (how >= 2) CHECK(w.port.adopt_plan(w.port.ctx, mid_tx, mid_len, ov_prev, ov_np, factory, 600000, 100) == 0);
        CHECK(w.used[0] == 0 && pends_kept(&w) == 1);
        /* what spent the other one is told where the read could miss it: when the plan was handed back before it */
        CHECK(row(&a, "one of its two coins", 500000, 500000, how < 2 ? "scanning" : "complete", how < 2 ? "coin_spent" : ""));   /* kills pend-not-held */
        CHECK(plan(&w, 300000, t2, &l2) == 0);
        CHECK(gzp_wport_rescan_due(&w, 1) == 1);     /* no read waits for it, */
        CHECK(gzp_wport_scan_view(&w, &view) == 1 && plan(&w, 300000, t2, &l2) == 0);   /* and the next one holds it too */
        if (how % 2 == 0) {
            memset(spent, 0, sizeof spent);
            spent[1] = GZ_FUND_SPENT_ELSEWHERE;
            w.port.forget(w.port.ctx, mid_tx, mid_len, spent, 2);
        } else {
            w.port.release(w.port.ctx, mid_tx, mid_len);
        }
        CHECK(pends_kept(&w) == 0 && row(&a, "over: that one is free", 500000, 0, "scanning", "coin_spent"));   /* kills pend-held-for-good */
        CHECK(plan(&w, 300000, t2, &l2) == 1);
        gzp_wport_close(&w);
    }

    /* a coin that a live plan has is not taken by a plan handed back later; that one is held once the coin is free */
    ov_open(&a, &w, &f, &view, &ms);
    again(&a, &w, &lost);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(plan(&w, 300000, t2, &l2) == 1);
    CHECK(w.port.adopt_plan(w.port.ctx, mid_tx, mid_len, ov_prev, ov_np, factory, 100000, 100) == 0);   /* kills pend-takes-held, pend-late-free */
    CHECK(w.used[0] == 1 && w.used[1] == 0 && w.held[0] == 1 && pends_kept(&w) == 1);
    w.port.release(w.port.ctx, t2, l2);
    CHECK(w.held[0] > GZP_WPORT_PLANS);              /* and is nobody else's in between. */
    ov_adopt();
    CHECK(w.used[0] == 1 && w.held[0] == 1 && pends_kept(&w) == 0);   /* kills pend-held-twice */
    gzp_wport_close(&w);
}

/* What no transaction of the wallet's own makes, while a read runs: a payment in (a close's payout, a sweep, an exit), and
 * a reorganisation of one. Each is one output at one address, asked once: in one figure, or not seen before the next read. */
static void ov_paid(fake_chain *f)
{
    gzt_coin c = coin(mid_w, 0, 2, 7000, 0xe7);
    fk_add(f, &c, 0);
    f->out[f->n - 1].confirmed = false;
}
static void ov_taken_back(fake_chain *f)
{
    for (int i = 0; i < f->n; i++) {
        f->out[i].confirmed = false;
        f->out[i].height = 0;
    }
}
static void test_overtaken_by_payments(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    static fake_chain f;
    gz_chain view;
    mark_store ms;
    ev_open(&a, &w, &f, &view, &ms, 1);
    mid_w = &w;
    CHECK(ov_read(&w, &f, &view, ov_paid, 2) == 1);      /* before its address is asked */
    CHECK(row(&a, "paid out while it read, its address still to come", 507000, 0, "complete", "") && figures(&a).unconfirmed == 7000);   /* kills own-stranger-receive */
    f.n = 1;
    CHECK(ov_read(&w, &f, &view, ov_paid, 4) == 1);      /* and after */
    CHECK(row(&a, "paid out while it read, its address read before", 500000, 0, "complete", ""));
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(row(&a, "the next read has it", 507000, 0, "complete", ""));
    f.out[1].confirmed = true;
    f.out[1].height = 105;
    CHECK(ov_read(&w, &f, &view, ov_taken_back, 2) == 1);   /* the first coin is read already, the second is not */
    CHECK(row(&a, "a reorganisation while it read", 507000, 0, "complete", "") && figures(&a).unconfirmed == 7000);
    CHECK(gzp_wport_scan_view(&w, &view) == 1);
    CHECK(row(&a, "the next read has all of it", 507000, 0, "complete", "") && figures(&a).unconfirmed == 507000);
    gzp_wport_close(&w);
}

/* local-api.md 18: an address and a read asked for are a host's, with a member's own wallet open too (D-memwallet-3, -6). */
static void test_member_asks_refused(void)
{
    static gzp_api_t a;
    static gzp_wport_t w;
    gz_api_error err;
    gz_jw j;
    open_w(&w);
    memset(&a, 0, sizeof a);
    a.payout_wport = &w;
    for (int k = 0; k < 2; k++) {
        memset(&err, 0, sizeof err);
        gz_jw_init(&j);
        CHECK((k ? gzp_api_wallet_refresh(&a, &j, &err) : gzp_api_wallet_address(&a, &j, &err)) == 501);   /* kills mw-member-address, mw-member-refresh */
        CHECK(err.code && strcmp(err.code, "not_in_this_release") == 0 && j.len == 0);
        gz_jw_free(&j);
    }
    CHECK(w.rescan == 0 && w.recv_used == 0);
    a.wport = &w;                                   /* the same wallet as a host's: not refused so */
    memset(&err, 0, sizeof err);
    gz_jw_init(&j);
    CHECK(gzp_api_wallet_address(&a, &j, &err) == 500 && strcmp(err.code, "internal") == 0);   /* this one has nowhere to keep its mark */
    CHECK(gzp_api_wallet_refresh(&a, &j, &err) == 202);
    gz_jw_free(&j);
    gzp_wport_close(&w);
}

int main(void)
{
    secp = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    factory[0] = 0x51;
    factory[1] = 0x20;
    memset(factory + 2, 0xab, 32);
    test_master_not_kept();
    test_can_plan_before_and_after();
    test_can_plan_agrees_with_plan();
    test_holds_across_publish();
    test_unconfirmed_and_unburied();
    test_burial_from_config();
    test_hold_survives_a_gap();
    test_hold_survives_a_reorg();
    test_tip_read_first();
    test_tip_retried();
    test_lookup_retried();
    test_stop_is_atomic();
    test_unused_addresses_are_no_coins();
    test_lookup_failures_retried();
    test_needs_other_source();
    test_dust_33();
    test_dust_too_many();
    test_refusal_repeated();
    test_unreachable_told();
    test_too_many_coins();
    test_coins_before_and_invented();
    test_funds_error_codes();
    test_log_rate();
    test_dust_does_not_push_out_real_coins();
    test_incomplete_short_is_unknown();
    test_no_tip_is_unknown();
    test_electrs_utxo_limit();
    test_too_many_short_is_exact();
    test_unburied_change_not_ranked();
    test_change_seen_after_restart();
    test_speedup_setting();
    test_speedup_warning_later();
    test_change_gap_limit();
    test_unconfirmed_change_counts();
    test_change_after_released_plans();
    test_chained_change_after_restart();
    test_mark_saved_before_use();
    test_receive_mark_kept_before_use();
    test_receive_never_index_0();
    test_receive_mark_across_restart();
    test_receive_without_marks_refused();
    test_receive_mark_lost();
    test_receive_past_paid();
    test_scan_reads_past_receive_mark();
    test_receive_payout_floor();
    test_receive_floor_told_at_load();
    test_receive_left_out_busy();
    test_receive_unpaid_limit();
    test_receive_chain_full();
    test_rescan_kept_while_deferred();
    test_forget_keeps_heights();
    test_snapshot();
    test_unconfirmed_sum();
    test_shown_wallet();
    test_change_not_deep();
    test_figures_funding_live();
    test_figures_funding_dead();
    test_figures_reorg_rescan();
    test_figures_restart();
    test_figures_read_running();
    test_overtaken_at_start();
    test_overtaken_wherever_counted();
    test_overtaken_by_another();
    test_spend_back_raised_often();
    test_overtaken_no_change();
    test_overtaken_read_again_soon();
    test_overtaken_by_payments();
    test_journal_plan_ended_early();
    test_hh52_shown_and_hidden();
    test_refused_plan_keeps_its_coin();
    test_member_asks_refused();
    test_unsent_index_handed_back();
    test_sent_index_kept();
    test_no_marks_refused();
    test_wide_scan_without_mark();
    test_wide_reads_spent_change();
    test_wide_history_refused();
    test_wide_history_disagree();
    test_left_out_change_counts_used();
    test_dust_past_cap_after_restore();
    test_refusal_past_256_asked_again();
    test_adopt_raises_mark();
    test_failed_derivation_keeps_wide();
    test_wide_pending_kept_and_plans_refused();
    test_not_opened_told();
    test_spend_back_during_pending_read();
    test_pending_read_asked_again();
    test_journaled_spend_back_raises_mark();
    test_history_zero_with_outputs();
    test_can_plan_while_pending();
    test_wide_gap_past_1000();
    test_retry_backs_off();
    test_refused_for_good_backs_off_and_stops();
    test_no_history_stops_asking();
    test_history_route_missing();
    test_failed_derivation_stops_asking();
    test_mark_near_the_end_settles();
    test_lookup_failures_back_off();
    test_change_chain_full();
    test_spend_back_after_restart_adopted();
    test_nine_fundings_one_run();
    test_forget_frees_slot();
    test_nine_adoptions_at_resume();
    test_adopt_without_change();
    test_adopt_refusals();
    test_failed_retry_caps();
    test_forget_live_drops_coins();
    test_forget_dead_mix();
    test_adopt_refuses_dear_fee();
    test_adopt_huge_feerate_refused();
    test_adopt_checks_coin_amounts();
    test_spend_back_fee_capped();
    secp256k1_context_destroy(secp);
    printf("program_wport: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}

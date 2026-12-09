/* SPDX-License-Identifier: MIT */
/* The host's funding fault switches (test build only): see faults.h. */
#define _POSIX_C_SOURCE 200809L
#include "faults.h"

#ifdef GZP_TEST_BUILD
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/chain.h"
#include "gazpacho/envelope.h"
#include "gazpacho/tree.h"
#include "sweep.h"
#include "wport.h"

#define FT_FUNDINGS 16
#define FT_INPUTS 16

/* The fundings the wallet signed this run (by txid), and the inputs of
 * each, read from its signed bytes: a spend-back spends one of them. A
 * funding held for later (--test-fund-after-blocks) keeps its bytes. */
static struct {
    uint8_t txid[32];
    uint8_t plan_id[32];  /* the txid as the engine names the plan (sign_plan, spend_back) */
    int replaced;         /* --test-replace-funding: its replacement was queued */
    int packaged;         /* --test-funding-child: it was sent with its child */
    uint8_t in[FT_INPUTS][36];
    size_t n_in;
    uint8_t *held;        /* the signed bytes, while held */
    size_t held_len;
    int until_known;      /* the tip it goes out at is known */
    uint32_t until;
    int sent;             /* sent at last: it goes out as usual from now on */
} ft[FT_FUNDINGS];
static size_t n_ft;
static gz_wallet_port_t real_port, noting_port;
static int funding_rate;   /* --test-funding-rate, sat/kvB (0: the engine's) */

/* --test-replay-propose: the proposals sent, each with its recipient and the peers it was replayed to. */
#define RP_MAX 8
#define RP_BYTES 65536
#define RP_PEERS 8
static struct {
    uint8_t to[33];
    uint8_t scope[32];
    uint8_t rec[RP_BYTES];
    size_t len;
    uint8_t sent[RP_PEERS][33];
    size_t n_sent;
} rp[RP_MAX];
static size_t n_rp;

static void txid_hex(const uint8_t txid[32], char hex[65])
{
    gz_hash_to_hex(txid, hex);
}

/* The inputs' outpoints of a transaction (witness or not), at most `max`.
 * -1 if it does not parse. */
static int inputs_of(const uint8_t *tx, size_t len, uint8_t (*in)[36], size_t max)
{
    static uint8_t bare[GZ_TX_MAX_BYTES];
    gz_tx_info_t info;
    size_t n = 0, k;
    if (len > sizeof bare || !gz_fund_tx_strip(tx, len, bare, sizeof bare, &n) || !gz_tx_parse(bare, n, &info))
        return -1;
    for (k = 0; k < info.n_in && k < max; k++) {
        const uint8_t *op;
        size_t sl;
        uint32_t seq;
        if (!gz_tx_input(bare, n, &info, k, &op, &sl, &seq)) return -1;
        memcpy(in[k], op, 36);
    }
    return (int)k;
}

static int funding_of(const uint8_t txid[32])
{
    for (size_t i = 0; i < n_ft; i++)
        if (memcmp(ft[i].txid, txid, 32) == 0) return (int)i;
    return -1;
}

/* A spend-back: a transaction spending an input of a funding signed this run. */
static int spend_back_of(const uint8_t *tx, size_t len)
{
    uint8_t in[FT_INPUTS][36];
    int n = inputs_of(tx, len, in, FT_INPUTS);
    for (int k = 0; k < n; k++)
        for (size_t i = 0; i < n_ft; i++)
            for (size_t j = 0; j < ft[i].n_in; j++)
                if (memcmp(ft[i].in[j], in[k], 36) == 0) return (int)i;
    return -1;
}

static int noting_sign_plan(void *ctx, const uint8_t txid[32], uint8_t *out, size_t cap, size_t *out_len)
{
    uint8_t id[32];
    int ok = real_port.sign_plan(ctx, txid, out, cap, out_len);
    if (ok && *out_len <= cap && gz_txid_from_raw(out, *out_len, id) && funding_of(id) < 0 && n_ft < FT_FUNDINGS) {
        int n = inputs_of(out, *out_len, ft[n_ft].in, FT_INPUTS);
        memcpy(ft[n_ft].txid, id, 32);
        memcpy(ft[n_ft].plan_id, txid, 32);
        ft[n_ft].n_in = n > 0 ? (size_t)n : 0;
        n_ft++;
    }
    return ok;
}

/* --test-funding-rate: the plan, and the funds check's dry run, at the switch's rate. */
static int rate_plan(void *ctx, uint64_t amount, const uint8_t script[34], uint64_t feerate, const gz_outpoint_t *must,
                     uint8_t *tx, size_t cap, size_t *tx_len, gz_fund_prevout_t *prev, size_t max_prev, size_t *n_prev)
{
    gzp_log("test-funding-rate plan feerate=%d asked=%llu", funding_rate, (unsigned long long)feerate);
    return real_port.plan(ctx, amount, script, (uint64_t)funding_rate, must, tx, cap, tx_len, prev, max_prev, n_prev);
}

static int rate_can_plan(void *ctx, uint64_t amount, uint64_t feerate, uint64_t *have_sat, size_t *n_coins)
{
    (void)feerate;
    return real_port.can_plan(ctx, amount, (uint64_t)funding_rate, have_sat, n_coins);
}

const gz_wallet_port_t *gzp_fault_port(const gzp_options_t *o, const gz_wallet_port_t *real)
{
    if (!real || !(o->test_never_fund || o->test_fund_after_blocks || o->test_replace_funding || o->test_funding_rate ||
                   o->test_funding_child))
        return real;
    real_port = *real;
    noting_port = *real;
    noting_port.sign_plan = noting_sign_plan;
    if (o->test_funding_rate) {
        funding_rate = o->test_funding_rate;
        noting_port.plan = rate_plan;
        if (real->can_plan) noting_port.can_plan = rate_can_plan;
    }
    return &noting_port;
}

/* --test-funding-child: the funding and a child on its change, as one package,
 * through the loop thread's own client; the outcome of each written. */
static void package(gzp_chain_t *c, const gzp_options_t *o, int i, const uint8_t *tx, size_t len)
{
    static uint8_t bare[GZ_TX_MAX_BYTES];
    uint8_t child[1024], cid[32];
    size_t n = 0, clen = 0;
    gz_tx_info_t info;
    uint64_t amt;
    const uint8_t *scr;
    size_t sl;
    char spec[200], f[65], to[69], ch[65];
    gz_package_result r;
    gzp_wport_t *w = real_port.ctx;
    ft[i].packaged = 1;
    txid_hex(ft[i].txid, f);
    if (!gz_fund_tx_strip(tx, len, bare, sizeof bare, &n) || !gz_tx_parse(bare, n, &info) || info.n_out < 2 ||
        !gz_tx_output(bare, n, &info, 1, &amt, &scr, &sl) || sl != 34) {
        gzp_log("test-funding-child failed funding=%s why=no-change", f);
        return;
    }
    gzp_hex(scr, 34, to);
    snprintf(spec, sizeof spec, "%s:1:%llu:%s", f, (unsigned long long)amt, to);
    {
        gzp_spend_in_t in = {&w->unlock, (secp256k1_context *)w->secp, w->wnet, spec, scr, 34,
                             (uint64_t)o->test_funding_child, NULL};
        if (gzp_spend_make(&in, child, sizeof child, &clen) != 0 || !gz_txid_from_raw(child, clen, cid)) {
            gzp_log("test-funding-child failed funding=%s why=child", f);
            return;
        }
    }
    txid_hex(cid, ch);
    if (!c || !c->active || !c->lookup.view || !gz_network_is_test(c->network)) {
        gzp_log("test-funding-child package parent=%s child=%s outcome=not-sent why=no-chain", f, ch);
        return;
    }
    memset(&r, 0, sizeof r);
    gz_chain_broadcast_package(c->lookup.view, tx, len, child, clen, &r);
    gzp_log("test-funding-child package parent=%s child=%s outcome=%s result=%s parent-result=%s child-result=%s "
            "status=%ld reason=%s parent-reason=%s child-reason=%s",
            f, ch, r.result == GZ_CHAIN_OK ? "accepted" : r.result == GZ_CHAIN_REJECTED ? "refused" : "not-sent",
            gz_chain_result_name(r.result), gz_chain_result_name(r.parent.result), gz_chain_result_name(r.child.result),
            r.server_status, r.reason[0] ? r.reason : "-", r.parent.reason[0] ? r.parent.reason : "-",
            r.child.reason[0] ? r.child.reason : "-");
}

/* --test-fund-after-blocks: the funding held, with the tip it goes out at. */
static int fund_late(gzp_chain_t *c, const gzp_options_t *o, int i, const uint8_t *tx, size_t len, const char *hex)
{
    if (ft[i].sent) return 0;   /* sent already: a rebroadcast goes out as usual */
    if (!ft[i].held) {
        if (!(ft[i].held = malloc(len))) abort();
        memcpy(ft[i].held, tx, len);
        ft[i].held_len = len;
        ft[i].until_known = c && c->have_tip;
        ft[i].until = ft[i].until_known ? c->tip.height + (uint32_t)o->test_fund_after_blocks : 0;
        if (ft[i].until_known)
            gzp_log("test-fund-late held txid=%s tip=%u until=%u", hex, (unsigned)c->tip.height, (unsigned)ft[i].until);
        else
            gzp_log("test-fund-late held txid=%s tip=none until=first-tip+%d", hex, o->test_fund_after_blocks);
    }
    return 1;
}

int gzp_fault_broadcast(gzp_chain_t *c, const gzp_options_t *o, const uint8_t *tx, size_t len)
{
    uint8_t id[32];
    char hex[65];
    int i;
    if (!(o->test_never_fund || o->test_fund_after_blocks || o->test_funding_child) || !gz_txid_from_raw(tx, len, id))
        return 0;
    txid_hex(id, hex);
    if ((i = funding_of(id)) >= 0) {
        if (o->test_never_fund) {
            gzp_log("test-never-fund held txid=%s", hex);
            return 1;
        }
        if (o->test_fund_after_blocks) return fund_late(c, o, i, tx, len, hex);
        if (!ft[i].packaged) package(c, o, i, tx, len);   /* then alone, as usual */
        return 0;
    }
    if (!(o->test_never_fund || o->test_fund_after_blocks)) return 0;
    if ((i = spend_back_of(tx, len)) >= 0) {
        char f[65];
        txid_hex(ft[i].txid, f);
        gzp_log("%s held-spend-back txid=%s funding=%s", o->test_never_fund ? "test-never-fund" : "test-fund-late",
                hex, f);
        return 1;
    }
    return 0;
}

/* --test-replace-funding: the funding's input 0 spent back to the host by the
 * wallet's spend-back builder, at the switch's rate on its own size (asked
 * again until the fee matches, as the engine's make_spend_back does). */
static void replace(gzp_chain_t *c, const gzp_options_t *o, int i)
{
    static uint8_t tx[GZ_FUND_MAX_SPEND_BACK];
    size_t len = 0;
    uint64_t vsize = 111, fee = 0, need;
    uint8_t id[32];
    char hex[65], f[65];
    txid_hex(ft[i].txid, f);
    ft[i].replaced = 1;
    for (int round = 0; round < 4; round++) {
        need = (vsize * (uint64_t)o->test_replace_funding + 999) / 1000;
        if (need == fee) break;
        fee = need;
        if (!real_port.spend_back(real_port.ctx, ft[i].plan_id, 0, fee, tx, sizeof tx, &len) || len > sizeof tx ||
            !gz_fund_tx_vsize(tx, len, &vsize, NULL)) {
            gzp_log("test-replace-funding failed funding=%s why=spend-back", f);
            return;
        }
    }
    if ((vsize * (uint64_t)o->test_replace_funding + 999) / 1000 != fee || !gz_txid_from_raw(tx, len, id)) {
        gzp_log("test-replace-funding failed funding=%s why=fee", f);
        return;
    }
    txid_hex(id, hex);
    gzp_log("test-replace-funding sent txid=%s funding=%s fee=%llu vsize=%llu", hex, f, (unsigned long long)fee,
            (unsigned long long)vsize);
    if (gzp_chain_broadcast(c, tx, len, NULL) != 0) gzp_log("test-replace-funding not-queued txid=%s", hex);
}

void gzp_fault_after_broadcast(gzp_chain_t *c, const gzp_options_t *o, const uint8_t *tx, size_t len)
{
    uint8_t id[32];
    int i;
    if (!o->test_replace_funding || !gz_txid_from_raw(tx, len, id) || (i = funding_of(id)) < 0 || ft[i].replaced)
        return;
    replace(c, o, i);
}

void gzp_fault_chain(gzp_chain_t *c, const gzp_options_t *o, const gz_event_t *ev)
{
    if (!o->test_fund_after_blocks || ev->kind != GZ_EVENT_CHAIN || ev->u.chain.kind != GZ_CHAIN_NEW_TIP) return;
    for (size_t i = 0; i < n_ft; i++) {
        uint32_t h = ev->u.chain.height;
        char hex[65];
        if (!ft[i].held || ft[i].sent) continue;
        txid_hex(ft[i].txid, hex);
        if (!ft[i].until_known) {
            ft[i].until_known = 1;
            ft[i].until = h + (uint32_t)o->test_fund_after_blocks;
            gzp_log("test-fund-late held txid=%s tip=%u until=%u", hex, (unsigned)h, (unsigned)ft[i].until);
            continue;
        }
        if (h < ft[i].until) continue;
        ft[i].sent = 1;
        gzp_log("test-fund-late sent txid=%s tip=%u until=%u", hex, (unsigned)h, (unsigned)ft[i].until);
        if (gzp_chain_broadcast(c, ft[i].held, ft[i].held_len, NULL) != 0) gzp_log("test-fund-late not-queued txid=%s", hex);
        free(ft[i].held);
        ft[i].held = NULL;
    }
}

int gzp_fault_send(const gzp_options_t *o, const gz_link_t *link, uint16_t kind, const uint8_t scope[32],
                   const uint8_t *records, size_t len)
{
    if (o->test_withhold_ack && kind == 76) {   /* GZ_KIND_ROUND_ACK */
        gzp_log("test-withhold-ack dropped scope=%02x%02x%02x%02x", scope[0], scope[1], scope[2], scope[3]);
        return 1;
    }
    if (o->test_withhold_result && (kind == 74 || (kind == 72 && o->test_withhold_result == 1))) {
        /* GZ_KIND_ROUND_COMPLETE, GZ_KIND_ROUND_TIER_RESULT: the first sends and every resend alike */
        gzp_log("test-withhold-result dropped kind=%u scope=%02x%02x%02x%02x to=%016llx", (unsigned)kind, scope[0],
                scope[1], scope[2], scope[3], (unsigned long long)gzp_peer_id(link->remote.key));
        return 1;
    }
    if (o->test_replay_propose && kind == 64 && n_rp < RP_MAX && len <= RP_BYTES) {   /* GZ_KIND_ROUND_PROPOSE */
        for (size_t i = 0; i < n_rp; i++)
            if (memcmp(rp[i].scope, scope, 32) == 0 && memcmp(rp[i].to, link->remote.key, 33) == 0) return 0;
        memcpy(rp[n_rp].to, link->remote.key, 33);
        memcpy(rp[n_rp].scope, scope, 32);
        memcpy(rp[n_rp].rec, records, len);
        rp[n_rp].len = len;
        rp[n_rp].n_sent = 0;
        n_rp++;
        gzp_log("test-replay-propose kept scope=%02x%02x%02x%02x to=%016llx", scope[0], scope[1], scope[2], scope[3],
                (unsigned long long)gzp_peer_id(link->remote.key));
    }
    return 0;
}

void gzp_fault_connected(gzp_net_t *net, const gzp_options_t *o, const gz_link_t *link)
{
    int own = 0;
    if (!o->test_replay_propose) return;
    /* A peer that was a proposal's recipient (it connects again) gets its own proposals only;
     * a peer new to the host gets every proposal kept. */
    for (size_t i = 0; i < n_rp; i++) own |= memcmp(rp[i].to, link->remote.key, 33) == 0;
    for (size_t i = 0; i < n_rp; i++) {
        const uint8_t *s = rp[i].scope;
        size_t k;
        int r;
        if (own && memcmp(rp[i].to, link->remote.key, 33) != 0) continue;
        for (k = 0; k < rp[i].n_sent && memcmp(rp[i].sent[k], link->remote.key, 33) != 0; k++) {}
        if (k < rp[i].n_sent || rp[i].n_sent == RP_PEERS) continue;   /* sent to this peer already */
        memcpy(rp[i].sent[rp[i].n_sent++], link->remote.key, 33);
        r = gzp_net_send(net, link, 64, s, rp[i].rec, rp[i].len);
        gzp_log("test-replay-propose sent scope=%02x%02x%02x%02x to=%016llx ok=%d", s[0], s[1], s[2], s[3],
                (unsigned long long)gzp_peer_id(link->remote.key), r == 0);
    }
}

void gzp_fault_message(const gzp_options_t *o, const gz_link_t *link, uint16_t kind, const uint8_t *records,
                       size_t len)
{
    gz_bytes_t all, v;
    if (!o->test_replay_propose || kind != 78) return;   /* GZ_KIND_ROUND_ABORT */
    for (size_t i = 0; i < n_rp; i++)
        for (size_t k = 0; k < rp[i].n_sent; k++) {
            if (memcmp(rp[i].sent[k], link->remote.key, 33) != 0) continue;
            all.data = records;
            all.len = len;
            /* round_abort: 2 the round id, 4 the reason (u16) */
            gzp_log("test-replay-propose answer from=%016llx kind=78 reason=%d",
                    (unsigned long long)gzp_peer_id(link->remote.key),
                    gz_rec_find(all, 4, &v) == 1 && v.len == 2 ? (int)gz_get_u16(v.data) : -1);
            return;
        }
}

int gzp_fault_send_now(gzp_chain_t *c, const char *label, const uint8_t *tx, size_t len)
{
    gz_broadcast_result r;
    uint8_t id[32];
    char hex[65];
    if (!c || !c->active || !c->lookup.view) {
        gzp_log("%s-broadcast outcome=not-sent why=no-chain", label);
        return -1;
    }
    if (!gz_network_is_test(c->network)) {   /* never reached: options.c refuses mainnet */
        gzp_log("%s-broadcast outcome=not-sent why=mainnet", label);
        return -1;
    }
    if (len > GZ_TX_MAX_BYTES || !gz_txid_from_raw(tx, len, id)) {
        gzp_log("%s-broadcast outcome=not-sent why=not-a-transaction", label);
        return -1;
    }
    txid_hex(id, hex);
    memset(&r, 0, sizeof r);
    gz_chain_broadcast(c->lookup.view, tx, len, &r);
    gzp_log("%s-broadcast txid=%s outcome=%s result=%s reason=%s", label, hex,
            r.result == GZ_CHAIN_OK ? "accepted" : r.result == GZ_CHAIN_REJECTED ? "refused" : "not-sent",
            gz_chain_result_name(r.result), r.reason[0] ? r.reason : "-");
    return r.result == GZ_CHAIN_OK ? 1 : r.result == GZ_CHAIN_REJECTED ? 0 : -1;
}
#else
typedef int gzp_faults_release_empty;   /* the release program has no fault switches */
#endif

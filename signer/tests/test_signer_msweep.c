/* Signer purpose 0x0612, the member's sweep of its own delayed outputs
 * (signer/chan_sweep.c; docs/notes/signer-process.md 5.8; spec/exit.md 6.3
 * step 7), against the signer's own records. The purpose is OFF: this test
 * compiles the signer's sources with GZ_SWEEP_TEST_HOOK, the only way the
 * operation is reached; test_signer_msweep_off proves the shipped library
 * refuses. White box. Built on tentative owner decisions (2026-12-07).
 *
 * The channel is ch_world's: one member signer and one host signer over a
 * stand-in leaf, the member's own commitment completed by the real
 * operations. With "hostile": the requests a hacked program makes (part of
 * HH-21, docs/design-2026-12/THREAT-MODEL-2.md 5.2). */
#include "internal.h"
#include "gazpacho/wallet_sweep.h"
#include "check.h"
#include "ch_world.h"

#include <secp256k1.h>
#include <secp256k1_schnorrsig.h>
#include <stdlib.h>
#include <string.h>

#define POINTS 6
#define BAL 600000u
#define PAY_IN 20000u    /* the host offered the member: on the member's commitment an HTLC-success */
#define PAY_OUT 15000u   /* the member offered: an HTLC-timeout */
#define DELAY 144u       /* W_host of ch_world's states */

static secp256k1_context *ctx;
static chw_t W;
static uint8_t host_sec[POINTS][32], host_pt[POINTS][33];

typedef struct {
    gzs_item_t it[GZ_XSW_MAX_ITEMS];
    uint32_t n;
} items_t;

static sg_ch_t *chan(chw_party_t *p)
{
    int i;
    for (i = 0; i < (int)GZ_SG_CH_MAX; i++)
        if (p->sg->chans[i].used) return &p->sg->chans[i];
    printf("no bound channel\n");
    exit(2);
}

static void fresh_world(void)
{
    int i;
    chw_free(&W);
    if (!chw_init(&W, ctx)) {
        printf("world init failed\n");
        exit(2);
    }
    for (i = 0; i < POINTS; i++) CHECK(gz_sg_ch_host_secret(W.host.sg, host_sec[i], host_pt[i]) == GZ_SG_OK);
}

static void points(gz_ch_state_t *st, uint64_t n)
{
    CHECK(gz_sg_ch_point(W.member.sg, W.member.h, n, st->pcp_member) == GZ_SG_OK);
    memcpy(st->pcp_host, host_pt[n], 33);
}

/* The member signs the host's commitment n of `st`. */
static gz_sg_err_t sign_host(const gz_ch_state_t *st, uint64_t n)
{
    sg_ch_t *c = chan(&W.host);
    uint64_t done = c->own_done;
    gz_sg_ch_signed_t s;
    uint8_t vn[66];
    gz_sg_err_t e;
    c->own_done = GZ_SG_CH_NONE;
    e = gz_sg_ch_vnonce(W.host.sg, W.host.h, n, vn);
    c->own_done = done;
    if (e != GZ_SG_OK) return e;
    return gz_sg_ch_sign_other(W.member.sg, W.member.h, st, n, NULL, 0, vn, &s);
}

/* The member completes its own commitment n of `st`; the host's signer signs with its balance rule set aside. */
static gz_sg_err_t complete_own(const gz_ch_state_t *st, uint64_t n, uint8_t sig[64])
{
    sg_ch_t *c = chan(&W.host), keep = *c;
    gz_sg_ch_signed_t s;
    uint8_t vn[66], txid[32];
    gz_sg_err_t e = gz_sg_ch_vnonce(W.member.sg, W.member.h, n, vn);
    if (e != GZ_SG_OK) return e;
    c->own_done = c->other_n = GZ_SG_CH_NONE;
    if (n > 0) c->other_n = n - 1;
    c->other_st = *st;
    gz_sg_test_balance(W.host.sg, UINT64_MAX, 1);
    e = gz_sg_ch_sign_other(W.host.sg, W.host.h, st, n, NULL, 0, vn, &s);
    *c = keep;
    if (e != GZ_SG_OK) return e;
    return gz_sg_ch_complete(W.member.sg, W.member.h, st, n, NULL, 0, s.psig, sig, txid);
}

/* A fresh world whose member completed its own commitment 0: balance BAL and, with `pay`, the two payments. */
static void exited(gz_ch_state_t *st, int pay, uint8_t sig[64])
{
    fresh_world();
    chw_state(&W, st, BAL);
    points(st, 0);
    if (pay) {
        uint8_t pre[32];
        st->n_htlcs = 2;
        st->htlcs[0].amount = PAY_IN;
        st->htlcs[0].cltv_expiry = 1700;
        st->htlcs[0].offered_by_host = 1;
        memset(pre, 0x42, 32);
        gz_ch_sha256(pre, 32, st->htlcs[0].payment_hash);
        st->htlcs[1].amount = PAY_OUT;
        st->htlcs[1].cltv_expiry = 700;
        st->htlcs[1].offered_by_host = 0;
        memset(pre, 0x43, 32);
        gz_ch_sha256(pre, 32, st->htlcs[1].payment_hash);
    }
    CHECK(sign_host(st, 0) == GZ_SG_OK);
    CHECK(complete_own(st, 0, sig) == GZ_SG_OK);
    CHECK(chan(&W.member)->own_done == 0 && memcmp(&chan(&W.member)->own_st, st, sizeof *st) == 0);
}

/* The outputs of the member's own commitment of `st` that a sweep may spend, as the wallet computes them. */
static void items_of(const gz_ch_state_t *st, items_t *o)
{
    static gz_ch_commit_t own;
    static gz_ch_htlc_tx_t ht[GZ_CH_MAX_HTLC];
    uint32_t nh = 0;
    memset(o, 0, sizeof *o);
    CHECK(gz_ch_build_commitment(ctx, st, GZ_CH_SIDE_MEMBER, &own) == GZ_CH_OK);
    if (own.n_untrimmed) CHECK(gz_ch_build_htlc_txs(ctx, st, &own, ht, GZ_CH_MAX_HTLC, &nh) == GZ_CH_OK);
    CHECK(gzs_items(ctx, st, &own, ht, nh, o->it, GZ_XSW_MAX_ITEMS, &o->n) == GZS_OK);
}

static uint64_t vsize_of(const items_t *I, uint32_t mask)
{
    uint64_t w = GZ_XSW_BASE_WEIGHT;
    uint32_t i;
    for (i = 0; i < I->n; i++)
        if (mask & (1u << i)) w += I->it[i].core.weight;
    return (w + 3u) / 4u;
}

static uint64_t sum_of(const items_t *I, uint32_t mask)
{
    uint64_t s = 0;
    uint32_t i;
    for (i = 0; i < I->n; i++)
        if (mask & (1u << i)) s += I->it[i].core.value;
    return s;
}

/* The unsigned sweep of `mask` paying receive index `index` of the member's own wallet. */
static void sweep(const items_t *I, uint32_t mask, uint32_t index, uint64_t fee, gzt_tx *tx)
{
    static gzt_spent_output spent[GZ_XSW_MAX_ITEMS];
    static uint8_t sh[GZ_XSW_MAX_ITEMS][32];
    uint8_t dest[34];
    CHECK(sg_receive_script(W.member.sg, index, dest) == GZ_SG_OK);
    CHECK(gzs_build(I->it, I->n, mask, dest, fee, tx, spent, sh) == GZS_OK);
}

static gz_sg_err_t ask_at(gz_signer_t *sg, gz_sg_ch_t h, uint64_t n, const gzt_tx *tx, uint32_t index,
                          gz_sg_ch_sweep_t *out, int *why)
{
    static uint8_t raw[GZT_MAX_TX_BYTES];
    size_t len = 0;
    CHECK(gzt_tx_serialize(tx, GZT_SER_NO_WITNESS, raw, sizeof raw, &len) == GZT_OK);
    return gzst_sg_ch_sweep(sg, h, n, raw, len, index, out, why);
}

static gz_sg_err_t ask(uint64_t n, const gzt_tx *tx, uint32_t index, gz_sg_ch_sweep_t *out, int *why)
{
    return ask_at(W.member.sg, W.member.h, n, tx, index, out, why);
}

/* A request the signer must refuse with `want` and `why`, signing nothing and keeping its records as they were. */
static int refuses(uint64_t n, const gzt_tx *tx, uint32_t index, gz_sg_err_t want, int want_why)
{
    static sg_msweep_t before[SG_MSWEEP_MAX];
    static const gz_sg_ch_sweep_t zero;
    gz_sg_ch_sweep_t out;
    int why = -1, ok;
    gz_sg_err_t e;
    memcpy(before, W.member.sg->msweep, sizeof before);
    memset(&out, 0xee, sizeof out);
    e = ask(n, tx, index, &out, &why);
    ok = e == want && why == want_why && memcmp(&out, &zero, sizeof out) == 0 &&
         memcmp(before, W.member.sg->msweep, sizeof before) == 0;
    if (!ok) printf("  refusal: %d why %d, not %d why %d\n", (int)e, why, (int)want, want_why);
    return ok;
}

/* Every signature of `out` verifies for its input of `tx` under the key of that item's own delay leaf. */
static int verifies(const items_t *I, const gzt_tx *tx, const gz_sg_ch_sweep_t *out)
{
    gzt_spent_output spent[GZ_XSW_MAX_ITEMS];
    const gzs_item_t *of[GZ_XSW_MAX_ITEMS];
    uint32_t j, i;
    if (out->n != tx->n_in) return 0;
    for (j = 0; j < tx->n_in; j++) {
        of[j] = NULL;
        for (i = 0; i < I->n; i++)
            if (I->it[i].core.vout == tx->in[j].prev_vout && memcmp(I->it[i].core.txid, tx->in[j].prev_txid, 32) == 0)
                of[j] = &I->it[i];
        if (!of[j]) return 0;
        spent[j].amount = of[j]->core.value;
        spent[j].script_len = 34;
        memcpy(spent[j].script, of[j]->spk, 34);
    }
    for (j = 0; j < tx->n_in; j++) {
        secp256k1_xonly_pubkey x;
        uint8_t sh[32];
        if (gzs_sighash(tx, spent, j, of[j]->leaf_hash, sh) != GZS_OK ||
            !secp256k1_xonly_pubkey_parse(ctx, &x, of[j]->leaf.b + 1) ||
            !secp256k1_schnorrsig_verify(ctx, out->sig[j], sh, 32, &x))
            return 0;
    }
    return 1;
}

static const sg_msweep_t *record(void)
{
    uint32_t i, n = 0;
    const sg_msweep_t *r = NULL;
    for (i = 0; i < SG_MSWEEP_MAX; i++)
        if (W.member.sg->msweep[i].used) {
            r = &W.member.sg->msweep[i];
            n++;
        }
    return n == 1 ? r : NULL;
}

/* A slot's payout pin, as the slot's first round leaves it (round.c, P-4). */
static void payout_pin(uint32_t index)
{
    sg_slot_t *s = sg_find(W.member.sg, W.member.slot.scope);
    CHECK(s != NULL);
    if (!s) return;
    s->have_pin = 1;
    s->pin_index = index;
}

/* ---- the honest sweep: exact amounts, the signature, the record ---- */
static void honest(void)
{
    gz_ch_state_t st;
    items_t I;
    static gzt_tx tx;
    gz_sg_ch_sweep_t out;
    const sg_msweep_t *r;
    uint8_t sig[64], txid[32];
    uint64_t fee;
    int why = -1;
    exited(&st, 0, sig);
    items_of(&st, &I);
    CHECK(I.n == 1 && I.it[0].core.kind == GZ_XSW_TO_LOCAL && I.it[0].core.value == BAL && I.it[0].core.csv == DELAY);
    fee = (100u * vsize_of(&I, 1) + 999u) / 1000u;   /* 0.1 sat/vB */
    CHECK(vsize_of(&I, 1) == 138 && fee == 14);
    sweep(&I, 1, 0, fee, &tx);
    CHECK(tx.n_in == 1 && tx.n_out == 1 && tx.out[0].value == BAL - 14 && tx.in[0].sequence == DELAY);
    CHECK(gzst_sg_recv_mark(W.member.sg) == 0 && record() == NULL);
    CHECK(ask(0, &tx, 0, &out, &why) == GZ_SG_OK && why == GZS_WHY_NONE);
    CHECK(out.n == 1 && out.fee == 14 && verifies(&I, &tx, &out));   /* Kills sg-msweep-delayed-key */
    CHECK(gzt_tx_txid(&tx, txid) == GZT_OK && memcmp(txid, out.txid, 32) == 0);
    /* the record: the pin, the commitment, one sweep, its fee; the mark moved past the pin */
    r = record();
    CHECK(r && r->pin == 0 && r->n == 0 && r->count == 1 && r->fee == 14 && r->funding_vout == 0 &&
          memcmp(r->funding_txid, W.funding_txid, 32) == 0);
    CHECK(gzst_sg_recv_mark(W.member.sg) == 1);
    /* a second version at a higher fee (a re-fee): same pin, counted, the highest fee kept */
    sweep(&I, 1, 0, 151, &tx);
    CHECK(ask(0, &tx, 0, &out, &why) == GZ_SG_OK && out.fee == 151 && verifies(&I, &tx, &out));   /* Kills sg-msweep-record-n */
    sweep(&I, 1, 0, 20, &tx);
    CHECK(ask(0, &tx, 0, &out, &why) == GZ_SG_OK && out.fee == 20);
    r = record();
    CHECK(r && r->pin == 0 && r->count == 3 && r->fee == 151);   /* Kills sg-msweep-record-fee, sg-msweep-record-count */
    /* nothing of the request stays in the signer's scratch */
    {
        static const gzt_tx zero;
        CHECK(memcmp(&W.member.sg->ch_tx[0], &zero, sizeof zero) == 0);   /* Kills sg-msweep-scratch */
    }
}

/* ---- (a) the destination index: the signer's own cap, its own mark, never a reported one ---- */
static void destination(void)
{
    gz_ch_state_t st;
    items_t I;
    static gzt_tx tx;
    gz_sg_ch_sweep_t out;
    uint8_t sig[64];
    int why;
    /* a signer that pinned nothing: its mark is 0, so index 19 is the last it pays */
    exited(&st, 0, sig);
    items_of(&st, &I);
    CHECK(gzst_sg_recv_mark(W.member.sg) == 0);
    sweep(&I, 1, 20, 14, &tx);
    CHECK(refuses(0, &tx, 20, GZ_SG_E_SWEEP_DEST, GZS_WHY_INDEX));   /* Kills sg-msweep-index-own-mark, sg-msweep-gap-edge, sg-msweep-out-zeroes-first */
    sweep(&I, 1, 500, 14, &tx);
    CHECK(refuses(0, &tx, 500, GZ_SG_E_SWEEP_DEST, GZS_WHY_INDEX));
    sweep(&I, 1, 19, 14, &tx);
    CHECK(ask(0, &tx, 19, &out, &why) == GZ_SG_OK && verifies(&I, &tx, &out));
    CHECK(gzst_sg_recv_mark(W.member.sg) == 20);   /* Kills sg-msweep-mark-sweep-pins */
    /* the payout pin of a slot's round moves the signer's mark: 30 pinned, so up to 50 */
    exited(&st, 0, sig);
    items_of(&st, &I);
    payout_pin(30);
    CHECK(gzst_sg_recv_mark(W.member.sg) == 31);   /* Kills sg-msweep-mark-payout-pins */
    sweep(&I, 1, 51, 14, &tx);
    CHECK(refuses(0, &tx, 51, GZ_SG_E_SWEEP_DEST, GZS_WHY_INDEX));
    sweep(&I, 1, 50, 14, &tx);
    CHECK(ask(0, &tx, 50, &out, &why) == GZ_SG_OK && verifies(&I, &tx, &out));
    CHECK(gzst_sg_recv_mark(W.member.sg) == 51);
    /* a lower pin never lowers the mark */
    exited(&st, 0, sig);
    items_of(&st, &I);
    payout_pin(30);
    sweep(&I, 1, 3, 14, &tx);
    CHECK(ask(0, &tx, 3, &out, &why) == GZ_SG_OK);
    CHECK(gzst_sg_recv_mark(W.member.sg) == 31);   /* Kills sg-msweep-mark-highest */
    /* the index cap holds whatever the mark: 995 pinned, the cap 1,000 */
    exited(&st, 0, sig);
    items_of(&st, &I);
    payout_pin(995);
    CHECK(W.member.sg->cfg.sweep_index_cap == GZ_SG_SWEEP_INDEX_CAP_DEFAULT);
    sweep(&I, 1, 1000, 14, &tx);
    CHECK(refuses(0, &tx, 1000, GZ_SG_E_SWEEP_DEST, GZS_WHY_INDEX));   /* Kills sg-msweep-index-cap */
    sweep(&I, 1, 999, 14, &tx);
    CHECK(ask(0, &tx, 999, &out, &why) == GZ_SG_OK);
    /* the script is the signer's own derivation: the same index of another chain, or another script, is refused */
    exited(&st, 0, sig);
    items_of(&st, &I);
    sweep(&I, 1, 4, 14, &tx);
    CHECK(refuses(0, &tx, 5, GZ_SG_E_SWEEP_DEST, GZS_WHY_DEST));   /* a sweep paying index 4, asked as index 5. Kills sg-msweep-code-dest */
    tx.out[0].script[33] ^= 1;
    CHECK(refuses(0, &tx, 4, GZ_SG_E_SWEEP_DEST, GZS_WHY_DEST));
}

/* ---- (b) the record and the pin: within a life, through an unbind, and after a restart ---- */
static void record_and_pin(void)
{
    gz_ch_state_t st;
    items_t I;
    static gzt_tx tx;
    gz_sg_ch_sweep_t out;
    gz_sg_ch_bind_t b;
    gz_ch_state_t own, other;
    uint8_t sig[64], other_txid[32];
    int why;
    exited(&st, 0, sig);
    items_of(&st, &I);
    sweep(&I, 1, 5, 14, &tx);
    CHECK(ask(0, &tx, 5, &out, &why) == GZ_SG_OK);
    /* the first signature pinned index 5: no other index of the wallet, lower or higher */
    sweep(&I, 1, 6, 14, &tx);
    CHECK(refuses(0, &tx, 6, GZ_SG_E_SWEEP_DEST, GZS_WHY_INDEX));   /* Kills sg-msweep-pin */
    sweep(&I, 1, 0, 14, &tx);
    CHECK(refuses(0, &tx, 0, GZ_SG_E_SWEEP_DEST, GZS_WHY_INDEX));   /* Kills sg-msweep-pin-first */
    /* the record outlives the binding: unbound and bound again in this life, the pin holds */
    memset(&b, 0, sizeof b);
    own = chan(&W.member)->own_st;
    other = chan(&W.member)->other_st;
    memcpy(other_txid, chan(&W.member)->other_txid, 32);
    b.own_completed = 0;
    b.other_signed = 0;
    memcpy(b.other_txid, other_txid, 32);
    b.own_state = &own;
    b.own_sig = sig;
    b.other_state = &other;
    gz_sg_ch_unbind(W.member.sg, W.member.h);
    sweep(&I, 1, 5, 14, &tx);
    CHECK(refuses(0, &tx, 5, GZ_SG_E_SLOT, GZS_WHY_CHANNEL));   /* unbound: nothing signed. Kills sg-msweep-bound-channel */
    CHECK(chw_bind_from(&W, &W.member, &b) == GZ_SG_OK);
    sweep(&I, 1, 6, 14, &tx);
    CHECK(refuses(0, &tx, 6, GZ_SG_E_SWEEP_DEST, GZS_WHY_INDEX));   /* Kills sg-msweep-record-by-outpoint */
    sweep(&I, 1, 5, 20, &tx);
    CHECK(ask(0, &tx, 5, &out, &why) == GZ_SG_OK && record() && record()->count == 2);
    /* AFTER A RESTART, UNTIL PIECE A4 (MT-85): the signer's memory is gone. Its mark is 0 again and the pin is
     * forgotten: bound again from the journal, the channel can be swept to another index of the wallet's own
     * receive chain, below 20. Stated, not hidden: A4 seals the record in signer.gzs. */
    CHECK(chw_new_life(&W, &W.member));
    CHECK(record() == NULL && gzst_sg_recv_mark(W.member.sg) == 0);
    CHECK(chw_bind_from(&W, &W.member, &b) == GZ_SG_OK);
    sweep(&I, 1, 20, 14, &tx);
    CHECK(refuses(0, &tx, 20, GZ_SG_E_SWEEP_DEST, GZS_WHY_INDEX));
    sweep(&I, 1, 6, 14, &tx);
    CHECK(ask(0, &tx, 6, &out, &why) == GZ_SG_OK && verifies(&I, &tx, &out));   /* MT-85: a second index, the wallet's own */
    CHECK(record() && record()->pin == 6);
    /* no room for a new record: nothing is signed (the table holds SG_MSWEEP_MAX channels a life) */
    exited(&st, 0, sig);
    items_of(&st, &I);
    {
        uint32_t i;
        for (i = 0; i < SG_MSWEEP_MAX; i++) {
            W.member.sg->msweep[i].used = 1;
            W.member.sg->msweep[i].funding_vout = 7;   /* other channels' */
        }
        sweep(&I, 1, 0, 14, &tx);
        CHECK(refuses(0, &tx, 0, GZ_SG_E_SLOT, GZS_WHY_NONE));   /* Kills sg-msweep-record-room */
        memset(W.member.sg->msweep, 0, sizeof W.member.sg->msweep);
        CHECK(ask(0, &tx, 0, &out, &why) == GZ_SG_OK);
    }
}

/* ---- (c) the fee: the signer's own rate ceiling and its own absolute limit ---- */
static void fee_limits(void)
{
    gz_ch_state_t st;
    items_t I;
    static gzt_tx tx;
    gz_sg_ch_sweep_t out;
    uint8_t sig[64];
    uint64_t at_rate;
    int why;
    exited(&st, 0, sig);
    items_of(&st, &I);
    /* the defaults: 50 sat/vB and 10,000 sat, both the signer's */
    CHECK(W.member.sg->cfg.msweep_ceiling == GZ_SG_MSWEEP_CEILING_DEFAULT && GZ_SG_MSWEEP_CEILING_DEFAULT == 50000u);
    CHECK(W.member.sg->cfg.msweep_fee_max == GZ_SG_MSWEEP_FEE_DEFAULT && GZ_SG_MSWEEP_FEE_DEFAULT == 10000u);
    at_rate = (50000u * vsize_of(&I, 1) + 999u) / 1000u;
    CHECK(at_rate == 6900);
    sweep(&I, 1, 0, at_rate + 1, &tx);
    CHECK(refuses(0, &tx, 0, GZ_SG_E_FEE, GZS_WHY_FEE));   /* Kills sg-msweep-rate-own, sg-msweep-code-fee */
    sweep(&I, 1, 0, at_rate, &tx);
    CHECK(ask(0, &tx, 0, &out, &why) == GZ_SG_OK && out.fee == 6900);
    /* the absolute limit, with the rate ceiling far above it: 10,000 sat goes, 10,001 does not */
    exited(&st, 0, sig);
    items_of(&st, &I);
    W.member.sg->cfg.msweep_ceiling = GZ_SG_MSWEEP_CEILING_HARD_MAX;   /* 1,000 sat/vB: 138,000 sat on this sweep */
    sweep(&I, 1, 0, 10001, &tx);
    CHECK(refuses(0, &tx, 0, GZ_SG_E_FEE, GZS_WHY_FEE_ABS));   /* Kills sg-msweep-fee-abs-own */
    sweep(&I, 1, 0, 10000, &tx);
    CHECK(ask(0, &tx, 0, &out, &why) == GZ_SG_OK && out.fee == 10000);
    /* a lower setting is the limit: 500 sat */
    exited(&st, 0, sig);
    items_of(&st, &I);
    W.member.sg->cfg.msweep_fee_max = 500;
    sweep(&I, 1, 0, 501, &tx);
    CHECK(refuses(0, &tx, 0, GZ_SG_E_FEE, GZS_WHY_FEE_ABS));
    sweep(&I, 1, 0, 500, &tx);
    CHECK(ask(0, &tx, 0, &out, &why) == GZ_SG_OK);
    /* no fee at all (the output is the whole input) is not a sweep */
    tx.out[0].value = BAL;
    CHECK(refuses(0, &tx, 0, GZ_SG_E_FEE, GZS_WHY_FEE));
    /* the settings are fixed at the start, each under its compiled bound: one above is no signer at all */
    {
        gz_sg_config_t c = W.member.sg->cfg;
        gz_signer_t *t = malloc(gz_signer_size());
        CHECK(t != NULL);
        if (!t) return;
        c.msweep_ceiling = 0;
        c.msweep_fee_max = GZ_SG_MSWEEP_FEE_HARD_MAX + 1u;
        CHECK(gz_signer_init(t, gz_signer_size(), &c) == GZ_SG_E_ARG);   /* Kills sg-msweep-fee-hard-max */
        c.msweep_fee_max = GZ_SG_MSWEEP_FEE_HARD_MAX;
        CHECK(gz_signer_init(t, gz_signer_size(), &c) == GZ_SG_OK && t->cfg.msweep_fee_max == GZ_SG_MSWEEP_FEE_HARD_MAX &&
              t->cfg.msweep_ceiling == GZ_SG_MSWEEP_CEILING_DEFAULT);   /* Kills sg-msweep-ceiling-default */
        gz_signer_wipe(t);
        c.msweep_fee_max = 0;
        c.msweep_ceiling = GZ_SG_MSWEEP_CEILING_HARD_MAX + 1u;
        CHECK(gz_signer_init(t, gz_signer_size(), &c) == GZ_SG_E_ARG);   /* Kills sg-msweep-ceiling-hard-max */
        c.msweep_ceiling = 777;
        CHECK(gz_signer_init(t, gz_signer_size(), &c) == GZ_SG_OK && t->cfg.msweep_ceiling == 777 &&
              t->cfg.msweep_fee_max == GZ_SG_MSWEEP_FEE_DEFAULT);   /* Kills sg-msweep-fee-default */
        gz_signer_wipe(t);
        free(t);
    }
}

/* ---- (d) only this member's own delayed output of its own exit of this channel, at the signer's own delay ---- */
static void own_output(void)
{
    gz_ch_state_t st, st1, forged;
    items_t I, F;
    static gzt_tx tx;
    gz_sg_ch_sweep_t out;
    uint8_t sig[64];
    int why;
    exited(&st, 0, sig);
    items_of(&st, &I);
    sweep(&I, 1, 0, 14, &tx);
    /* another number than the one this signer completed last; an unknown channel */
    CHECK(refuses(1, &tx, 0, GZ_SG_E_NUMBER, GZS_WHY_CHANNEL));   /* Kills sg-msweep-own-record */
    CHECK(refuses(GZ_SG_CH_NONE, &tx, 0, GZ_SG_E_NUMBER, GZS_WHY_CHANNEL));
    CHECK(ask_at(W.member.sg, W.member.h + 1u, 0, &tx, 0, &out, &why) == GZ_SG_E_SLOT && why == GZS_WHY_CHANNEL);
    CHECK(ask_at(W.member.sg, 0, 0, &tx, 0, &out, &why) == GZ_SG_E_SLOT);
    CHECK(ask_at(W.member.sg, GZ_SG_CH_MAX + 1u, 0, &tx, 0, &out, &why) == GZ_SG_E_SLOT);
    /* the host's signer signs no member sweep */
    CHECK(ask_at(W.host.sg, W.host.h, 0, &tx, 0, &out, &why) == GZ_SG_E_KIND && out.n == 0);   /* Kills sg-msweep-member-only */
    /* a state the signer did not record: the same channel with 1 sat more is another commitment, another output */
    forged = st;
    forged.member_balance = BAL + 1u;
    items_of(&forged, &F);
    sweep(&F, 1, 0, 14, &tx);
    CHECK(refuses(0, &tx, 0, GZ_SG_E_OUTPOINT, GZS_WHY_INPUT));   /* Kills sg-msweep-code-outpoint */
    /* the host's commitment of the very state: its outputs are not the member's delayed ones */
    {
        static gz_ch_commit_t hc;
        CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &hc) == GZ_CH_OK);
        sweep(&I, 1, 0, 14, &tx);
        memcpy(tx.in[0].prev_txid, hc.txid, 32);
        CHECK(refuses(0, &tx, 0, GZ_SG_E_OUTPOINT, GZS_WHY_INPUT));
        sweep(&I, 1, 0, 14, &tx);
        tx.in[0].prev_vout ^= 1u;   /* another output of its own commitment (the host's, or an anchor) */
        CHECK(refuses(0, &tx, 0, GZ_SG_E_OUTPOINT, GZS_WHY_INPUT));
    }
    /* the delay is the signer's: one block less, one more, the disable flag, no delay at all */
    sweep(&I, 1, 0, 14, &tx);
    tx.in[0].sequence = DELAY - 1u;
    CHECK(refuses(0, &tx, 0, GZ_SG_E_SWEEP_SEQ, GZS_WHY_SEQUENCE));   /* Kills sg-msweep-code-seq */
    tx.in[0].sequence = DELAY + 1u;
    CHECK(refuses(0, &tx, 0, GZ_SG_E_SWEEP_SEQ, GZS_WHY_SEQUENCE));
    tx.in[0].sequence = DELAY | 0x80000000u;
    CHECK(refuses(0, &tx, 0, GZ_SG_E_SWEEP_SEQ, GZS_WHY_SEQUENCE));
    tx.in[0].sequence = 0xffffffffu;
    CHECK(refuses(0, &tx, 0, GZ_SG_E_SWEEP_SEQ, GZS_WHY_SEQUENCE));
    /* the shape */
    sweep(&I, 1, 0, 14, &tx);
    tx.locktime = 1;
    CHECK(refuses(0, &tx, 0, GZ_SG_E_SWEEP_LOCK, GZS_WHY_LOCKTIME));   /* Kills sg-msweep-code-lock */
    sweep(&I, 1, 0, 14, &tx);
    tx.version = 3;
    CHECK(refuses(0, &tx, 0, GZ_SG_E_ARG, GZS_WHY_VERSION));
    sweep(&I, 1, 0, 14, &tx);
    tx.n_out = 2;
    tx.out[1] = tx.out[0];
    tx.out[1].value = 1000;
    tx.out[0].value -= 1000;
    CHECK(refuses(0, &tx, 0, GZ_SG_E_ARG, GZS_WHY_SHAPE));
    sweep(&I, 1, 0, 14, &tx);
    tx.n_in = 2;
    tx.in[1] = tx.in[0];
    CHECK(refuses(0, &tx, 0, GZ_SG_E_OUTPOINT, GZS_WHY_TWICE));
    /* bytes that are no transaction; no bytes */
    {
        uint8_t junk[40];
        memset(junk, 0xff, sizeof junk);
        CHECK(gzst_sg_ch_sweep(W.member.sg, W.member.h, 0, junk, sizeof junk, 0, &out, &why) == GZ_SG_E_ARG);
        CHECK(gzst_sg_ch_sweep(W.member.sg, W.member.h, 0, NULL, 0, 0, &out, &why) == GZ_SG_E_ARG);
        CHECK(gzst_sg_ch_sweep(W.member.sg, W.member.h, 0, junk, 0, 0, &out, &why) == GZ_SG_E_ARG);
    }
    CHECK(record() == NULL);
    /* ONE EXIT A CHANNEL: a sweep of commitment 0 is signed; the channel then moves to commitment 1 (a hacked
     * program going on): commitment 0 is no longer the signer's last, and commitment 1 is not the one swept */
    sweep(&I, 1, 0, 14, &tx);
    CHECK(ask(0, &tx, 0, &out, &why) == GZ_SG_OK);
    st1 = st;
    points(&st1, 1);
    CHECK(sign_host(&st1, 1) == GZ_SG_OK);
    CHECK(complete_own(&st1, 1, sig) == GZ_SG_OK && chan(&W.member)->own_done == 1);
    CHECK(refuses(0, &tx, 0, GZ_SG_E_NUMBER, GZS_WHY_CHANNEL));
    items_of(&st1, &F);
    sweep(&F, 1, 0, 14, &tx);
    CHECK(refuses(1, &tx, 0, GZ_SG_E_NUMBER, GZS_WHY_CHANNEL));   /* Kills sg-msweep-one-exit */
    /* A record whose delayed key is not this signer's own. gz_sg_ch_complete never makes one (ch_state_ok
     * requires the signer's own basepoints), so the record is forced here: the outputs of that commitment do not
     * carry the key this signer derives, and it signs none of them. */
    exited(&st, 0, sig);
    chan(&W.member)->own_st.member.delayed[32] ^= 1;
    forged = chan(&W.member)->own_st;
    {
        static gz_ch_commit_t fc;
        if (gz_ch_build_commitment(ctx, &forged, GZ_CH_SIDE_MEMBER, &fc) == GZ_CH_OK) {
            items_of(&forged, &F);
            sweep(&F, 1, 0, 14, &tx);
            CHECK(refuses(0, &tx, 0, GZ_SG_E_INTERNAL, GZS_WHY_NONE));   /* Kills sg-msweep-own-key-leaf */
        } else {
            /* the flipped byte is no point: take the host's delayed basepoint instead */
            chan(&W.member)->own_st.member.delayed[32] ^= 1;
            memcpy(chan(&W.member)->own_st.member.delayed, st.host.delayed, 33);
            forged = chan(&W.member)->own_st;
            items_of(&forged, &F);
            sweep(&F, 1, 0, 14, &tx);
            CHECK(refuses(0, &tx, 0, GZ_SG_E_INTERNAL, GZS_WHY_NONE));   /* Kills sg-msweep-own-key-leaf */
        }
    }
    /* a frozen signer (a restore) signs none */
    exited(&st, 0, sig);
    items_of(&st, &I);
    sweep(&I, 1, 0, 14, &tx);
    W.member.sg->cfg.frozen = 1;
    CHECK(refuses(0, &tx, 0, GZ_SG_E_EPOCH, GZS_WHY_NONE));   /* Kills sg-msweep-frozen */
    W.member.sg->cfg.frozen = 0;
    CHECK(ask(0, &tx, 0, &out, &why) == GZ_SG_OK);
}

/* ---- the second stages: a payment's own delayed output, by the same rule ---- */
static void second_stage(void)
{
    gz_ch_state_t st, other;
    items_t I, F;
    static gzt_tx tx;
    gz_sg_ch_sweep_t out;
    uint8_t sig[64];
    uint64_t fee, sum;
    int why;
    exited(&st, 1, sig);
    items_of(&st, &I);
    CHECK(I.n == 3 && I.it[0].core.kind == GZ_XSW_TO_LOCAL && I.it[0].core.value == BAL);
    CHECK(I.it[1].core.kind + I.it[2].core.kind == GZ_XSW_SECOND_SUCCESS + GZ_XSW_SECOND_TIMEOUT);
    CHECK(I.it[1].core.value + I.it[2].core.value == PAY_IN + PAY_OUT && I.it[1].core.csv == DELAY &&
          I.it[2].core.csv == DELAY && I.it[1].core.vout == 0 && I.it[2].core.vout == 0);
    /* all three in one sweep, at 0.1 sat/vB */
    sum = sum_of(&I, 7);
    fee = (100u * vsize_of(&I, 7) + 999u) / 1000u;
    CHECK(sum == BAL + PAY_IN + PAY_OUT && vsize_of(&I, 7) == 289 && fee == 29);
    sweep(&I, 7, 0, fee, &tx);
    CHECK(tx.n_in == 3 && tx.out[0].value == BAL + PAY_IN + PAY_OUT - 29);
    CHECK(ask(0, &tx, 0, &out, &why) == GZ_SG_OK && out.n == 3 && out.fee == 29 && verifies(&I, &tx, &out));
    /* one payment's output alone, later, to the channel's pin */
    sweep(&I, 2, 0, 14, &tx);
    CHECK(ask(0, &tx, 0, &out, &why) == GZ_SG_OK && out.n == 1 && verifies(&I, &tx, &out));
    sweep(&I, 4, 1, 14, &tx);
    CHECK(refuses(0, &tx, 1, GZ_SG_E_SWEEP_DEST, GZS_WHY_INDEX));
    /* its delay is the signer's too */
    sweep(&I, 6, 0, 30, &tx);
    tx.in[1].sequence = DELAY - 1u;
    CHECK(refuses(0, &tx, 0, GZ_SG_E_SWEEP_SEQ, GZS_WHY_SEQUENCE));
    /* output 1 of an HTLC transaction (its anchor), and output 0 of the HTLC transaction of a state the signer
     * did not record (the same payments, 1 sat more balance: another commitment, so other HTLC transactions) */
    sweep(&I, 2, 0, 14, &tx);
    tx.in[0].prev_vout = 1;
    CHECK(refuses(0, &tx, 0, GZ_SG_E_OUTPOINT, GZS_WHY_INPUT));
    other = st;
    other.member_balance = BAL + 1u;
    items_of(&other, &F);
    sweep(&F, 2, 0, 14, &tx);
    CHECK(refuses(0, &tx, 0, GZ_SG_E_OUTPOINT, GZS_WHY_INPUT));
    /* the same second stage twice */
    sweep(&I, 6, 0, 30, &tx);
    tx.in[1] = tx.in[0];
    CHECK(refuses(0, &tx, 0, GZ_SG_E_OUTPOINT, GZS_WHY_TWICE));
    /* the absolute limit is on the whole sweep, however many outputs it returns */
    W.member.sg->cfg.msweep_fee_max = 28;
    sweep(&I, 7, 0, 29, &tx);
    CHECK(refuses(0, &tx, 0, GZ_SG_E_FEE, GZS_WHY_FEE_ABS));
}

int main(int argc, char **argv)
{
    int hostile = argc > 1 && strcmp(argv[1], "hostile") == 0;
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (!hostile) RUN_COUNTED(honest);
    RUN_COUNTED(destination);
    RUN_COUNTED(record_and_pin);
    RUN_COUNTED(fee_limits);
    RUN_COUNTED(own_output);
    RUN_COUNTED(second_stage);
    chw_free(&W);
    secp256k1_context_destroy(ctx);
    return check_done();
}

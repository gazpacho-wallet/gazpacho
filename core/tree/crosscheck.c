/* G43: the member's own cross-check of the end-date payouts (tree.h, "the
 * payout cross-check"; docs/MILESTONE-PLAN.md section 8, M4).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * Before a member signs a creation round, every payout it is asked to sign is
 * compared with one worked out here. This file calls nothing of the builder
 * (model.c, payout.c, shape.c, solo.c): a fault there cannot hide here. It
 * shares SHA-256 and the byte helpers (sha256.c, internal.h), the caller's
 * BIP 327 key aggregation and, A LIMIT, the decoder of the signed terms
 * (gz_terms_receive, gz_terms_parse_outer; terms.c): a wrong decode of
 * channel_sat, tree_feerate or a shape would mislead both computations alike.
 *
 * Its inputs. From the signed terms: the shapes, channel_sat, tree_feerate.
 * From the host's proposal: E and the spare's delay (within C8's bounds), the
 * factory keys, their order and number (C1), the funding outpoint (C1, C10)
 * and the other members' payout scripts (record 64). From the member's own
 * record: its own payout script. The leaf form is the caller's.
 *
 * It is also written the other way round, so the same slip is not made twice:
 *   the shape    m members over a widths: m / a each, one more for the first
 *                m mod a (the builder: repeated rounding up of what is left)
 *   the amounts  every member's channel is the same c, so a payout of n
 *                members pays each (value - fee - anchor) / n, the remainder
 *                to the fee, or to the first member of the distribution (the
 *                builder: capacities first, then a share of the rest)
 *   the bytes    compared field by field as they are read; no transaction or
 *                payout structure of the builder is looked at
 * The tree transactions are worked out only for their txids. Each has an
 * output some payout spends, so a tree that differs in any byte differs in a
 * payout's outpoint.
 *
 * Pure like the rest of the core: no allocation, no I/O. */
#include "gazpacho/tree.h"
#include "internal.h"

#include <string.h>

#define XC_ANCHOR 240u                  /* the keyless output's satoshis, on every transaction */
#define XC_SPARE_PAYS 546u              /* spare rule 1: what the spare's payout pays (terms.md 4.2a) */
#define XC_MOST_SAT 2100000000000000ull /* no channel above the money supply */
#define XC_WIDEST 15u                   /* the widest level (terms.md 4.1) */
#define XC_OUTPUTS_AT 47u               /* 4 version, 1 count, 36 outpoint, 1 no script, 4 sequence, 1 count */

static const uint8_t KEYLESS[4] = {0x51, 0x02, 0x4e, 0x73};

typedef struct {
    const gz_xc_in_t *in;
    gz_xc_item_fn item;
    void *ctx;
    uint32_t n, next;                   /* the payouts asked for; the one compared next */
    const gz_shape_entry_t *shape;
    uint64_t rate, chan, spare;         /* satoshis per 1,000 vbytes; c; the spare output (0: the solo tree) */
    uint8_t spare_leaf[32];
    gz_chk_t why;
} xc_t;

static int refuse(xc_t *x, gz_chk_t why)
{
    x->why = why;
    return 0;
}

/* ------------------------------------------------------------ the amounts */

/* What a transaction of k key outputs and the anchor leaves its input short
 * of: 81 + 43 k vbytes signed, rounded up to a satoshi, and the anchor. */
static uint64_t toll(const xc_t *x, uint32_t k)
{
    uint64_t milli = x->rate * (81u + 43u * (uint64_t)k);
    return milli / 1000 + (milli % 1000 != 0) + XC_ANCHOR;
}

/* The members under each child of a position of m members at depth d; 0 if
 * they do not split. No child is empty, and below the listed widths each has
 * fewer members than its parent, so worth() and walk() end. */
static uint32_t share_out(const xc_t *x, uint32_t m, uint32_t d, uint32_t part[XC_WIDEST])
{
    uint32_t w, j;
    if (d >= x->shape->n_interior) {    /* below the listed widths: halves, the smaller first; m is 2 or more */
        part[0] = m / 2;
        part[1] = m - m / 2;
        return 2;
    }
    w = x->shape->interior[d];
    if (w > XC_WIDEST || m <= w) return 0;          /* terms.md 4.3: more members than the width */
    for (j = 0; j < w; j++) part[j] = m / w + (j < m % w);
    return w;
}

/* The satoshis of the output that a position of m members at depth d takes.
 * One member is a leaf: under a listed width that is not the last, a sibling
 * of two or more members would not split, so there is no such tree. */
static int worth(const xc_t *x, uint32_t m, uint32_t d, uint64_t *sat)
{
    uint32_t part[XC_WIDEST], k, j;
    uint64_t one;
    if (m == 1) {
        *sat = x->chan + (x->spare ? x->spare + toll(x, 1) + toll(x, 2) : 0);
        return 1;
    }
    if ((k = share_out(x, m, d, part)) == 0) return 0;
    *sat = toll(x, k);
    for (j = 0; j < k; j++) {
        if (!worth(x, part[j], d + 1, &one)) return 0;
        *sat += one;                    /* at most 256 channels of 2.1e15: below 2^63 */
    }
    return 1;
}

/* ---------------------------------------------------------- keys and hashes */

/* The output script of the host and members [first, first + m). */
static int script_of(xc_t *x, uint32_t first, uint32_t m, const uint8_t *leaf, uint8_t script[34])
{
    uint8_t untweaked[32];
    script[0] = 0x51;
    script[1] = 0x20;
    if (x->in->crypto->agg_tweak(x->in->crypto->ctx, x->in->host_key, x->in->member_keys + first, m, leaf, untweaked,
                                 script + 2))
        return 1;
    return refuse(x, GZ_CHK_CRYPTO);
}

/* The spare's one leaf: <delay> CHECKSEQUENCEVERIFY DROP <host> CHECKSIG. */
static void spare_leaf(uint32_t delay, const uint8_t host[33], uint8_t leaf[32])
{
    uint8_t s[2 + 4 + 2 + 1 + 32 + 1];
    size_t n = 2, i;
    tr_sha256_t h;
    if (delay <= 16) {
        s[n++] = (uint8_t)(0x50 + delay);
    } else {
        /* the shortest little-endian number whose top bit is clear */
        size_t len = delay < 0x80 ? 1 : delay < 0x8000 ? 2 : 3;
        s[n++] = (uint8_t)len;
        for (i = 0; i < len; i++) s[n++] = (uint8_t)(delay >> (8 * i));
    }
    s[n++] = 0xb2;
    s[n++] = 0x75;
    s[n++] = 0x20;
    memcpy(s + n, host + 1, 32);
    n += 32;
    s[n++] = 0xac;
    s[0] = 0xc0;                        /* the leaf version, then the script's length */
    s[1] = (uint8_t)(n - 2);
    tr_tagged_init(&h, "TapLeaf");
    tr_sha256_write(&h, s, n);
    tr_sha256_done(&h, leaf);
}

/* The txid of the tree transaction spending from:vout into k outputs of
 * `sat` to `script`, then the anchor: version 3, nSequence 1, lock time 0. */
static void tree_txid(const uint8_t from[32], uint32_t vout, uint32_t k, const uint64_t *sat, uint8_t (*script)[34],
                      uint8_t txid[32])
{
    uint8_t b[36 + 1 + 4 + 1], once[32];
    uint32_t j;
    tr_sha256_t h;
    tr_sha256_init(&h);
    tr_le32(b, 3);
    b[4] = 1;
    tr_sha256_write(&h, b, 5);
    memcpy(b, from, 32);
    tr_le32(b + 32, vout);
    b[36] = 0;
    tr_le32(b + 37, 1);
    b[41] = (uint8_t)(k + 1);
    tr_sha256_write(&h, b, 42);
    for (j = 0; j < k; j++) {
        tr_le64(b, sat[j]);
        b[8] = 34;
        tr_sha256_write(&h, b, 9);
        tr_sha256_write(&h, script[j], 34);
    }
    tr_le64(b, XC_ANCHOR);
    b[8] = 4;
    memcpy(b + 9, KEYLESS, 4);
    tr_le32(b + 13, 0);
    tr_sha256_write(&h, b, 17);
    tr_sha256_done(&h, once);
    tr_sha256(once, 32, txid);
}

/* ------------------------------------------------------------- one payout */

typedef struct { const uint8_t *at; size_t left; int same; } reader_t;

/* After a difference `same` stays 0 and the reader where it was. */
static void expect(reader_t *r, const uint8_t *want, size_t n)
{
    if (r->left < n || !tr_eq(r->at, want, n)) { r->same = 0; return; }
    r->at += n;
    r->left -= n;
}

static void expect32(reader_t *r, uint32_t v) { uint8_t b[4]; tr_le32(b, v); expect(r, b, 4); }
static void expect64(reader_t *r, uint64_t v) { uint8_t b[8]; tr_le64(b, v); expect(r, b, 8); }
static void expect8(reader_t *r, uint32_t v) { uint8_t b = (uint8_t)v; expect(r, &b, 1); }

/* The BIP 341 message of a payout whose bytes were found right: key path,
 * SIGHASH_DEFAULT, one input. `out` is its outputs, `out_len` bytes. */
static void message(const xc_t *x, const uint8_t from[32], uint32_t vout, uint64_t value, const uint8_t script[34],
                    uint32_t seq, const uint8_t *out, size_t out_len, uint8_t msg[32])
{
    uint8_t b[36], part[32];
    tr_sha256_t h;
    tr_tagged_init(&h, "TapSighash");
    b[0] = b[1] = 0;
    tr_le32(b + 2, 3);
    tr_le32(b + 6, x->in->end_height);
    tr_sha256_write(&h, b, 10);
    memcpy(b, from, 32);
    tr_le32(b + 32, vout);
    tr_sha256(b, 36, part);
    tr_sha256_write(&h, part, 32);
    tr_le64(b, value);
    tr_sha256(b, 8, part);
    tr_sha256_write(&h, part, 32);
    b[0] = 34;
    memcpy(b + 1, script, 34);
    tr_sha256(b, 35, part);
    tr_sha256_write(&h, part, 32);
    tr_le32(b, seq);
    tr_sha256(b, 4, part);
    tr_sha256_write(&h, part, 32);
    tr_sha256(out, out_len, part);
    tr_sha256_write(&h, part, 32);
    memset(b, 0, 5);
    tr_sha256_write(&h, b, 5);
    tr_sha256_done(&h, msg);
}

/* The next payout asked for must be the one that spends from:vout, an output
 * of `value` to `script`, and pays members [first, first + m). */
static int payout(xc_t *x, const uint8_t from[32], uint32_t vout, uint64_t value, const uint8_t script[34],
                  const uint8_t *leaf, uint32_t first, uint32_t m)
{
    uint64_t pot = value - toll(x, m);  /* never below 0: every output is sized to pay this payout */
    uint32_t seq = 1, odd = 0, j;
    gz_xc_item_t it;
    reader_t r;
    uint8_t msg[32];
    if (m == x->in->n_members) {        /* the distribution, on the funding output */
        seq = 0xfffffffeu;
        odd = (uint32_t)(pot % m);
    }
    memset(&it, 0, sizeof it);
    if (x->next >= x->n || !x->item(x->ctx, x->next, &it) || !it.tx || !it.spent_script || !it.sighash)
        return refuse(x, GZ_CHK_C2_PAYOUT_CROSS_CHECK);
    r.at = it.tx;
    r.left = it.tx_len;
    r.same = 1;
    expect32(&r, 3);
    expect8(&r, 1);
    expect(&r, from, 32);
    expect32(&r, vout);
    expect8(&r, 0);
    expect32(&r, seq);
    expect8(&r, m + 1);                 /* at most 231: one byte */
    for (j = 0; j < m; j++) {
        uint32_t who = first + j;
        expect64(&r, pot / m + (j == 0 ? odd : 0));
        expect8(&r, 34);
        /* the member's own script from its own record, never from the proposal */
        expect(&r, who == x->in->own ? x->in->own_script : x->in->scripts[who], 34);
    }
    expect64(&r, XC_ANCHOR);
    expect8(&r, 4);
    expect(&r, KEYLESS, 4);
    expect32(&r, x->in->end_height);
    if (!r.same || r.left != 0) return refuse(x, GZ_CHK_C2_PAYOUT_CROSS_CHECK);
    message(x, from, vout, value, script, seq, it.tx + XC_OUTPUTS_AT, it.tx_len - XC_OUTPUTS_AT - 4, msg);
    /* and what is signed for: the spent output, its leaf, the signers, the message */
    if (it.spent_amount != value || !tr_eq(it.spent_script, script, 34) || !tr_eq(it.sighash, msg, 32)
        || (it.leaf != NULL) != (leaf != NULL) || (leaf && !tr_eq(it.leaf, leaf, 32)) || it.first != first
        || it.count != m)
        return refuse(x, GZ_CHK_C2_PAYOUT_CROSS_CHECK);
    x->next++;
    return 1;
}

/* ---------------------------------------------------------------- the walk */

/* A member's leaf pair (spare rule 1) under from:vout: the kickoff, whose
 * output into the leaf transaction has a payout, then the leaf transaction,
 * whose channel and spare have one each. */
static int leaf_pair(xc_t *x, uint32_t who, const uint8_t from[32], uint32_t vout)
{
    uint8_t txid[32], script[2][34];
    uint64_t sat[2];
    if (!script_of(x, who, 1, NULL, script[0]) || !script_of(x, who, 1, x->spare_leaf, script[1])) return 0;
    sat[0] = x->chan + x->spare + toll(x, 2);
    tree_txid(from, vout, 1, sat, script, txid);
    if (!payout(x, txid, 0, sat[0], script[0], NULL, who, 1)) return 0;
    sat[0] = x->chan;
    sat[1] = x->spare;
    tree_txid(txid, 0, 2, sat, script, txid);
    return payout(x, txid, 0, sat[0], script[0], NULL, who, 1)
        && payout(x, txid, 1, sat[1], script[1], x->spare_leaf, who, 1);
}

/* The tree transaction of members [first, first + m) at depth d, under
 * from:vout: a payout on each output, then each child in order. */
static int walk(xc_t *x, uint32_t first, uint32_t m, uint32_t d, const uint8_t from[32], uint32_t vout)
{
    uint8_t txid[32], script[XC_WIDEST][34];
    uint64_t sat[XC_WIDEST];
    uint32_t part[XC_WIDEST], k, j, who;
    if ((k = share_out(x, m, d, part)) == 0) return refuse(x, GZ_CHK_C2_PAYOUT_CROSS_CHECK);
    for (j = 0, who = first; j < k; who += part[j++]) {
        if (!worth(x, part[j], d + 1, &sat[j])) return refuse(x, GZ_CHK_C2_PAYOUT_CROSS_CHECK);
        if (!script_of(x, who, part[j], NULL, script[j])) return 0;
    }
    tree_txid(from, vout, k, sat, script, txid);
    for (j = 0, who = first; j < k; who += part[j++])
        if (!payout(x, txid, j, sat[j], script[j], NULL, who, part[j])) return 0;
    for (j = 0, who = first; j < k; who += part[j++]) {
        if (part[j] > 1) {
            if (!walk(x, who, part[j], d + 1, txid, j)) return 0;
        } else if (x->spare && !leaf_pair(x, who, txid, j)) {
            return 0;
        }
    }
    return 1;
}

gz_chk_t gz_tree_payout_cross_check(const gz_xc_in_t *in, gz_xc_item_fn item, void *ctx, uint32_t n, int32_t *at)
{
    xc_t x;
    uint64_t reserve, funding;
    uint8_t script[34];
    size_t i;
    int32_t dummy;
    if (!at) at = &dummy;
    *at = -1;
    if (!in || !item || !in->terms || !in->host_key || !in->member_keys || !in->scripts || !in->own_script
        || !in->funding_txid || !in->crypto || !in->crypto->agg_tweak || in->n_members < 3
        || in->n_members > GZ_PAYOUT_MAX_MEMBERS || in->own >= in->n_members || in->end_height == 0
        || in->end_height >= 500000000 || in->spare_delay == 0 || in->spare_delay > 0xffff
        || (in->leaf_form != GZ_TREE_LEAF_FORM_PAIR && in->leaf_form != GZ_TREE_LEAF_FORM_SOLO)
        || in->terms->tree_feerate == 0 || in->terms->channel_sat > XC_MOST_SAT)
        return GZ_CHK_ARGUMENT;
    memset(&x, 0, sizeof x);
    x.in = in;
    x.item = item;
    x.ctx = ctx;
    x.n = n;
    for (i = 0; i < in->terms->n_shapes && i < GZ_TERMS_MAX_SHAPES && !x.shape; i++)
        if (in->terms->shapes[i].max_members >= in->n_members) x.shape = &in->terms->shapes[i];
    if (!x.shape || x.shape->n_interior > GZ_TERMS_MAX_INTERIOR) return GZ_CHK_ARGUMENT;
    x.rate = in->terms->tree_feerate;   /* 32 bits: rate x vbytes stays far below 2^64 */
    /* a one-member payout's cost with room for a 65-byte signature: 125 vbytes, and its anchor */
    reserve = (x.rate + 7) / 8 + XC_ANCHOR;
    x.chan = in->terms->channel_sat + reserve;
    if (in->leaf_form == GZ_TREE_LEAF_FORM_PAIR) {
        x.spare = reserve + XC_SPARE_PAYS;
        spare_leaf(in->spare_delay, in->host_key, x.spare_leaf);
    }
    if (!worth(&x, in->n_members, 0, &funding)) return GZ_CHK_C2_PAYOUT_CROSS_CHECK;
    if (!script_of(&x, 0, in->n_members, NULL, script)
        || !payout(&x, in->funding_txid, in->funding_vout, funding, script, NULL, 0, in->n_members)
        || !walk(&x, 0, in->n_members, 0, in->funding_txid, in->funding_vout)) {
        *at = (int32_t)x.next;
        return x.why;
    }
    if (x.next != n) {                  /* a payout more than the end date owes */
        *at = (int32_t)x.next;
        return GZ_CHK_C2_PAYOUT_CROSS_CHECK;
    }
    return GZ_CHK_OK;
}

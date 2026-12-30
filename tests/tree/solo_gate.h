/* The zero-balance gate on a solo tree (piece P4; spec/safety-rule.md 3a, "The zero-balance gate (12) for a
 * solo-tree factory"; spec/exit.md 3.1a), part of test_tree_gate.c.
 *
 * A member may be credited only when it holds, fully signed and verified, its whole path: every tree
 * transaction of it, the distribution, every tree payout of it and its channel payout, for the attempt that is
 * live. The gate is never lifted: these tests show that it answers truly.
 *
 * Every world here is a solo tree built by the product builder from T1's terms with a shape of its own, every
 * item signed with the real MuSig2 signature of its signers (signer/tests/d2_sign.h: test signing lives under
 * signer/), and judged by a verifier written here (the witness taken off, BIP 341's key-path hash, BIP 340),
 * not by the node's.
 *
 * THE MODEL (sgt_model) is independent of the gate: it finds the member's channel by its script, KeyAgg(host,
 * member), walks from that transaction up to the funding output by the outpoints in the bytes, and names the
 * payouts by what they spend. The gate must need exactly the items the model names, and no other.
 *
 * THE KEYS ARE TEST KEYS. */
#ifndef GZ_TESTS_TREE_SOLO_GATE_H
#define GZ_TESTS_TREE_SOLO_GATE_H

#include "../../signer/tests/d2_sign.h"

#define SGT_E 300000u
#define SGT_MAX_MEMBERS 15u          /* d2_sign.h signs for at most 16 keys: the host and 15 members */
#define SGT_MAX_ITEMS 64u
#define SGT_TX 800u

typedef struct {
    uint32_t n, key_base;
    gz_tree_params_t prm;
    gz_tree_build_in_t bi;
    uint8_t host[33], mem[SGT_MAX_MEMBERS][33], scripts[SGT_MAX_MEMBERS][34];
    gz_tree_participant_t parts[SGT_MAX_MEMBERS + 1];
    uint16_t n_nodes, n_items;
    uint8_t item[SGT_MAX_ITEMS][SGT_TX];
    size_t item_len[SGT_MAX_ITEMS];
    uint8_t sig[SGT_MAX_ITEMS][64];
    uint8_t have[SGT_MAX_ITEMS];
    uint16_t first[SGT_MAX_ITEMS], count[SGT_MAX_ITEMS];      /* each item's signers, after the host */
} sgt_world_t;

/* The work space of one gate call: the caller's, as the node's is. */
typedef struct {
    gz_tree_t held, t2;
    gz_payouts_t ps2;
    uint8_t scripts[GZ_TREE_MAX_MEMBERS][34];
    uint8_t buf[GZ_PAYOUT_TX_MAX], work[GZ_PAYOUT_TX_MAX + 68];
    const uint8_t *held_tx[SGT_MAX_ITEMS + 1];
    size_t held_len[SGT_MAX_ITEMS + 1];
} sgt_space_t;

static sgt_world_t SGT_A, SGT_B;
static sgt_space_t SGT_S1, SGT_S2;
static gz_tree_t SGT_TREE;
static gz_payouts_t SGT_PAY;
static uint8_t SGT_BUF[GZ_PAYOUT_TX_MAX];
static unsigned SGT_VERIFIES;

/* The test's own verifier: `stx` is one transaction with one witness item of 64 bytes; its BIP 341 key-path
 * hash over (amount, script), and BIP 340 under the script's key. */
static int sgt_verify(void *ctx, const uint8_t *stx, size_t len, uint64_t amount, const uint8_t script[34])
{
    uint8_t utx[SGT_TX], sh[32];
    secp256k1_xonly_pubkey pk;
    size_t ul;
    (void)ctx;
    SGT_VERIFIES++;
    if (len < 78 || len - 68 > sizeof utx || stx[4] != 0 || stx[5] != 1) return 0;
    ul = len - 68;
    if (stx[ul - 2] != 1 || stx[ul - 1] != 64 || script[0] != 0x51 || script[1] != 0x20) return 0;
    memcpy(utx, stx, 4);
    memcpy(utx + 4, stx + 6, ul - 8);
    memcpy(utx + ul - 4, stx + ul + 64, 4);
    if (!gz_tx_sighash1(utx, ul, amount, script, 34, sh)) return 0;
    return secp256k1_xonly_pubkey_parse(test_ctx(), &pk, script + 2) &&
           secp256k1_schnorrsig_verify(test_ctx(), stx + ul, sh, 32, &pk);
}

/* A solo tree of n members under interior levels `lv` (nlv of them, then the leaf kind), at `rate`, channels of
 * `channel_sat` (0: T1's), keys from `key_base`, funded by the output named `fund`: built, every item's bytes
 * kept, every item signed by its signers. 1, or 0 when the rules give no such tree. */
static int sgt_make(sgt_world_t *w, uint32_t n, const uint8_t *lv, size_t nlv, uint64_t rate, uint64_t channel_sat,
                    uint32_t key_base, const char *fund)
{
    gz_terms_outer_t o;
    uint8_t internal[32], key[32], txid[32], sh[32], out[32];
    uint32_t idx[D2S_MAX];
    size_t len;
    if (n > SGT_MAX_MEMBERS) abort();
    memset(w, 0, sizeof *w);
    w->n = n;
    w->key_base = key_base;
    t1_terms(&o);
    o.tree_feerate = rate;
    if (channel_sat) o.channel_sat = channel_sat;
    o.target = (uint16_t)n;
    o.n_shapes = 1;
    o.shapes[0].max_members = (uint16_t)(n < 4 ? 4 : n);
    o.shapes[0].n_interior = (uint8_t)nlv;
    for (size_t i = 0; i < nlv && lv; i++) o.shapes[0].interior[i] = lv[i];
    o.shapes[0].leaf_kind = 3;
    if (gz_tree_params_solo(&o, n, &w->prm) != GZ_TREE_P_OK) return 0;
    if (!d2s_pub(test_ctx(), key_base, w->host)) abort();
    memcpy(w->parts[0].factory_key, w->host, 33);
    for (uint32_t i = 0; i < n; i++) {
        uint8_t pay[33];
        if (!d2s_pub(test_ctx(), key_base + 1 + i, w->mem[i]) || !d2s_pub(test_ctx(), key_base + 40 + i, pay)) abort();
        memcpy(w->parts[1 + i].factory_key, w->mem[i], 33);
        w->scripts[i][0] = 0x51;
        w->scripts[i][1] = 0x20;
        memcpy(w->scripts[i] + 2, pay + 1, 32);
    }
    memset(&w->bi, 0, sizeof w->bi);
    w->bi.profile = GZ_TREE_PROFILE_D2;
    w->bi.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    w->bi.spare_rule = GZ_TREE_SPARE_RULE_0;
    w->bi.capacity = w->prm.capacity;
    w->bi.levels = w->prm.levels;
    w->bi.n_levels = w->prm.n_levels;
    w->bi.fixed_levels = w->prm.D;
    w->bi.n_members = n;
    w->bi.host_key = w->host;
    w->bi.member_keys = (const uint8_t(*)[33])w->mem;
    w->bi.end_height = 0;
    w->bi.tree_feerate = rate;
    w->bi.lstock_csv = 144;
    tr_sha256((const uint8_t *)fund, strlen(fund), w->bi.funding_txid);
    w->bi.funding_vout = 0;
    w->bi.funding_amount = w->prm.funding_amount;
    if (!CR.agg_tweak(CR.ctx, w->host, (const uint8_t(*)[33])w->mem, n, NULL, internal, key)) abort();
    w->bi.funding_script[0] = 0x51;
    w->bi.funding_script[1] = 0x20;
    memcpy(w->bi.funding_script + 2, key, 32);
    if (gz_tree_build(&w->bi, &CR, &SGT_TREE) != GZ_TREE_B_OK) return 0;
    if (gz_tree_payouts(&SGT_TREE, SGT_E, rate, &SGT_PAY) != GZ_PAYOUT_OK) abort();
    if ((size_t)SGT_TREE.n_nodes + SGT_PAY.n > SGT_MAX_ITEMS) abort();
    w->n_nodes = SGT_TREE.n_nodes;
    w->n_items = (uint16_t)(SGT_TREE.n_nodes + SGT_PAY.n);
    for (uint16_t i = 0; i < w->n_items; i++) {
        const uint8_t *msg, *spent;
        if (i < w->n_nodes) {
            const gz_tree_node_t *nd = &SGT_TREE.node[i];
            if (nd->tx_len > SGT_TX || nd->has_merkle) abort();
            memcpy(w->item[i], nd->tx, nd->tx_len);
            w->item_len[i] = nd->tx_len;
            w->first[i] = nd->first;
            w->count[i] = nd->count;
            msg = nd->sighash;
            spent = nd->spent_script;
        } else {
            const gz_payout_t *q = &SGT_PAY.p[i - w->n_nodes];
            if (gz_payout_tx(&SGT_PAY, q, (const uint8_t(*)[34])w->scripts, SGT_BUF, sizeof SGT_BUF, &len, txid, sh) !=
                    GZ_PAYOUT_OK || len > SGT_TX || q->has_merkle)
                abort();
            memcpy(w->item[i], SGT_BUF, len);
            w->item_len[i] = len;
            w->first[i] = q->first;
            w->count[i] = q->count;
            msg = sh;
            spent = q->spent_script;
        }
        idx[0] = key_base;
        for (uint16_t k = 0; k < w->count[i]; k++) idx[1 + k] = key_base + 1u + w->first[i] + k;
        if (!d2s_sign(test_ctx(), idx, 1u + w->count[i], NULL, msg, w->sig[i], out) || memcmp(out, spent + 2, 32) != 0)
            abort();
    }
    return 1;
}

/* What member `own` holds once it acked: the final of every item it signs, and no other. */
static void sgt_hold(sgt_world_t *w, uint32_t own)
{
    for (uint16_t i = 0; i < w->n_items; i++) w->have[i] = own >= w->first[i] && own - w->first[i] < w->count[i];
}

/* ---- the model: the member's path from the bytes alone ---- */

typedef struct {
    uint32_t d;                            /* tree transactions on the path */
    uint8_t what[SGT_MAX_ITEMS];           /* GZ_ZB_ITEM_* of each item of the path; 0: not of the path */
    uint32_t n;                            /* items of the path */
} sgt_path_t;

static uint32_t sgt_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void sgt_model(const sgt_world_t *w, uint32_t own, sgt_path_t *m)
{
    uint8_t internal[32], key[32], want[36], txid[32];
    uint8_t spends[GZ_TREE_MAX_DEPTH + 2][36];
    size_t n_sp = 0;
    int at = -1;
    memset(m, 0, sizeof *m);
    if (!CR.agg_tweak(CR.ctx, w->host, &w->mem[own], 1, NULL, internal, key)) abort();
    /* the one transaction that pays the member's channel, and that output */
    for (uint16_t i = 0; i < w->n_nodes; i++) {
        gz_tx_info_t info;
        const uint8_t *script;
        size_t sl;
        uint64_t amount;
        if (!gz_tx_parse(w->item[i], w->item_len[i], &info)) abort();
        for (size_t o = 0; o < info.n_out; o++) {
            if (!gz_tx_output(w->item[i], w->item_len[i], &info, o, &amount, &script, &sl)) abort();
            if (sl == 34 && script[0] == 0x51 && script[1] == 0x20 && !memcmp(script + 2, key, 32)) {
                if (at >= 0) abort();                                  /* exactly one channel of its own */
                at = (int)i;
                gz_tx_txid(w->item[i], w->item_len[i], spends[n_sp]);
                spends[n_sp][32] = (uint8_t)o; spends[n_sp][33] = spends[n_sp][34] = spends[n_sp][35] = 0;
                n_sp++;
            }
        }
    }
    if (at < 0) abort();
    /* up to the funding output, by the outpoint each one spends (bytes 5 to 40 of a one-input transaction) */
    for (;;) {
        int up = -1;
        m->what[at] = GZ_ZB_ITEM_TREE_TX;
        m->d++;
        memcpy(want, w->item[at] + 5, 36);
        memcpy(spends[n_sp++], want, 36);
        if (!memcmp(want, w->bi.funding_txid, 32) && sgt_le32(want + 32) == w->bi.funding_vout) break;
        for (uint16_t i = 0; i < w->n_nodes; i++) {
            gz_tx_txid(w->item[i], w->item_len[i], txid);
            if (!memcmp(txid, want, 32)) up = (int)i;
        }
        if (up < 0 || m->d > GZ_TREE_MAX_DEPTH) abort();
        at = up;
    }
    /* the payouts, by what each spends: the channel's (spends[0]), the funding's (the last), the tree's between */
    for (uint16_t i = w->n_nodes; i < w->n_items; i++)
        for (size_t k = 0; k < n_sp; k++)
            if (!memcmp(w->item[i] + 5, spends[k], 36))
                m->what[i] = k == 0 ? GZ_ZB_ITEM_CHANNEL_PAYOUT : k == n_sp - 1 ? GZ_ZB_ITEM_DISTRIBUTION : GZ_ZB_ITEM_TREE_PAYOUT;
    for (uint16_t i = 0; i < w->n_items; i++) m->n += m->what[i] != 0;
}

/* ---- one call of the gate, as core/node's zbgate.c makes it ---- */

typedef struct {
    gz_zb_t answer;                        /* for a credit of 1 sat on a factory that owes nothing */
    gz_tree_profile_t profile;
    gz_zb_reason_t why;
} sgt_answer_t;

/* `sp` is the caller's work space, in any state (a start leaves it zeroed, an earlier call full). `n_held` items
 * of w are held; `own_script` is the member's own payout script; `live` whether its round is Live. */
static sgt_answer_t sgt_ask_as(const sgt_world_t *w, uint32_t own, size_t n_held, const uint8_t *own_script,
                               const gz_tree_build_in_t *bi, int live, sgt_space_t *sp)
{
    sgt_answer_t a;
    gz_tree_held_d2_t h;
    gz_tree_profile_in_t in;
    gz_tree_solo_signed_t g;
    int ok = 0;
    memset(&a, 0, sizeof a);
    a.why.why = GZ_ZBW_NOT_HELD;
    a.why.item = -1;
    for (size_t i = 0; i < n_held && i < SGT_MAX_ITEMS; i++) {
        sp->held_tx[i] = w->item[i];
        sp->held_len[i] = w->item_len[i];
    }
    /* the held tree, from the items' bytes and signers alone (zbgate.c zb_held_tree) */
    memset(&sp->held, 0, offsetof(gz_tree_t, node));
    sp->held.n_members = w->n;
    sp->held.n_nodes = w->n_nodes;
    for (uint16_t i = 0; i < w->n_nodes; i++) {
        gz_tree_node_t *n = &sp->held.node[i];
        memset(n, 0, sizeof *n);
        n->first = w->first[i];
        n->count = w->count[i];
        n->tx_len = (uint16_t)w->item_len[i];
        memcpy(n->tx, w->item[i], w->item_len[i]);
        gz_tx_txid(n->tx, n->tx_len, n->txid);
    }
    memset(&h, 0, sizeof h);
    h.bi = bi;
    h.crypto = &CR;
    h.end_height = SGT_E;
    h.own = own;
    h.own_script = own_script;
    h.held_tx = sp->held_tx;
    h.held_len = sp->held_len;
    h.n_held = n_held;
    h.t = &sp->t2;
    h.ps = &sp->ps2;
    h.scripts = sp->scripts;
    h.buf = sp->buf;
    h.cap = sizeof sp->buf;
    memset(&in, 0, sizeof in);
    in.t = &sp->held;
    in.participants = w->parts;
    in.n_participants = (size_t)w->n + 1;
    in.funding_txid = w->bi.funding_txid;
    in.funding_vout = w->bi.funding_vout;
    in.end_height = SGT_E;
    in.lstock_csv = GZ_TREE_LSTOCK_DEFAULT;
    in.crypto = &CR;
    in.n_payouts = n_held > w->n_nodes ? n_held - w->n_nodes : 0;
    in.design2_payouts = gz_tree_held_solo_payouts;
    in.design2_ctx = &h;
    a.profile = gz_tree_profile(&in);
    if (a.profile != GZ_PROFILE_SOLO) {
        a.profile = GZ_PROFILE_UNKNOWN;
        if (gz_tree_held_solo_check(&h, &a.why)) a.why.why = GZ_ZBW_PROFILE;
    } else {
        memset(&g, 0, sizeof g);
        g.held = &h;
        g.final_sig = (const uint8_t(*)[64])w->sig;
        g.have_final = w->have;
        g.verify = sgt_verify;
        g.work = sp->work;
        g.work_cap = sizeof sp->work;
        if (!gz_tree_solo_path_signed(&g, &a.why)) a.profile = GZ_PROFILE_UNKNOWN;
        else if (!live) a.why.why = GZ_ZBW_NOT_LIVE;
        else ok = 1;
    }
    a.answer = gz_tree_zb_decide_solo(a.profile, ok, 0, 1);
    return a;
}

static sgt_answer_t sgt_ask(const sgt_world_t *w, uint32_t own)
{
    return sgt_ask_as(w, own, w->n_items, w->scripts[own], &w->bi, 1, &SGT_S1);
}

static int sgt_credit(sgt_answer_t a)
{
    return a.answer == GZ_ZB_OK && a.profile == GZ_PROFILE_SOLO && a.why.why == GZ_ZBW_OK;
}

/* No credit, for this reason, naming this kind of item at this place. */
static int sgt_refused(sgt_answer_t a, gz_zb_why_t why, uint8_t what, int32_t item)
{
    int ok = a.answer == GZ_ZB_REFUSED && a.profile == GZ_PROFILE_UNKNOWN && a.why.why == why && a.why.what == what &&
             a.why.item == item;
    if (!ok)
        printf("  solo gate: answer %d profile %d why %d what %d item %d, wanted why %d what %d item %d\n", (int)a.answer,
               (int)a.profile, (int)a.why.why, (int)a.why.what, (int)a.why.item, (int)why, (int)what, (int)item);
    return ok;
}

/* The shapes: every depth the solo tree's dates are tabled for (exit.md 4.4a: d = 1 to 4), d the tree
 * transactions on a member's path; 4 is also the deepest path a tree of 15 members has, and 15 members are the
 * most the test's signer signs for. Interior levels (none: the split of the leaf level alone), then the members
 * and the depths the model must find. */
static const struct { uint8_t lv[2]; uint8_t nlv; uint8_t n; uint8_t d_min, d_max; } SGT_SHAPES[] = {
    {{0}, 0, 3, 1, 2},                     /* m1's channel on the root, m2 and m3 one node down */
    {{0}, 0, 4, 2, 2},                     /* T1-4: the root and two nodes */
    {{4}, 1, 5, 1, 2},                     /* three channels on the root */
    {{4}, 1, 7, 1, 2},
    {{0}, 0, 8, 3, 3},
    {{4}, 1, 13, 2, 3},
    {{0}, 0, 15, 3, 4},
};
#define SGT_N_SHAPES (sizeof SGT_SHAPES / sizeof SGT_SHAPES[0])

/* OUTCOME: at every depth: all held, a credit; each held item of the path removed in turn or damaged in turn,
 * no credit, and the reason names the item; an item that is not of the path is never held and never needed.
 * Every member of the small trees; of the larger ones the first, the middle and the last member and one at
 * the least and one at the greatest depth. The bytes of every item, of the path or not, are damaged once for
 * the first member taken, since the whole set must be the rules'. */
static void solo_gate_every_depth(void)
{
    unsigned seen_depth[6] = {0}, removed = 0, sig_damaged = 0, bytes_damaged = 0, spared = 0, members = 0;
    for (size_t s = 0; s < SGT_N_SHAPES; s++) {
        sgt_world_t *w = &SGT_A;
        sgt_path_t m;
        uint32_t lo = 0, hi = 0, d_lo = 99, d_hi = 0;
        int first = 1;
        CHECK(sgt_make(w, SGT_SHAPES[s].n, SGT_SHAPES[s].lv, SGT_SHAPES[s].nlv, 100, 0, 0, "gazpacho test solo gate A"));
        for (uint32_t own = 0; own < w->n; own++) {
            sgt_model(w, own, &m);
            CHECK(m.d >= SGT_SHAPES[s].d_min && m.d <= SGT_SHAPES[s].d_max && m.d < 6);
            CHECK(m.n == 2 * m.d + 1);     /* d tree transactions, the distribution, d - 1 tree payouts, its channel's */
            if (m.d < d_lo) { d_lo = m.d; lo = own; }
            if (m.d > d_hi) { d_hi = m.d; hi = own; }
        }
        CHECK(d_lo == SGT_SHAPES[s].d_min && d_hi == SGT_SHAPES[s].d_max);
        for (uint32_t own = 0; own < w->n; own++) {
            if (w->n > 5 && own != 0 && own != w->n / 2 && own != w->n - 1 && own != lo && own != hi) continue;
            sgt_model(w, own, &m);
            sgt_hold(w, own);
            members++;
            if (m.d < 6) seen_depth[m.d]++;
            /* all held: a credit. Kills solo-decide-never, solo-own-range, solo-payout-own-range, solo-verify-amount,
             * solo-verify-payout-script, solo-sig-other-item, solo-witness-short. */
            CHECK(sgt_credit(sgt_ask(w, own)));
            for (uint16_t i = 0; i < w->n_items; i++) {
                uint8_t what = m.what[i];
                uint8_t k = i < w->n_nodes ? GZ_ZB_ITEM_TREE_TX
                          : i == w->n_nodes ? GZ_ZB_ITEM_DISTRIBUTION
                          : SGT_PAY.p[i - w->n_nodes].kind == GZ_PAYOUT_CHANNEL ? GZ_ZB_ITEM_CHANNEL_PAYOUT
                                                                                : GZ_ZB_ITEM_TREE_PAYOUT;
                if (!what) {
                    /* not of its path: its final was never held (the credit above was made without it), and the
                     * model and the builder agree that the member is not among its signers */
                    CHECK(!w->have[i]);
                    spared++;
                } else {
                    CHECK(w->have[i] && what == k);
                    /* its final signature not held. Kills solo-unsigned-ok, solo-tree-tx-unchecked,
                     * solo-payout-unchecked, solo-unsigned-reason. */
                    w->have[i] = 0;
                    CHECK(sgt_refused(sgt_ask(w, own), GZ_ZBW_UNSIGNED, what, i));
                    w->have[i] = 1;
                    removed++;
                    /* its final signature damaged: one bit, at the front or at the back. Kills
                     * solo-signature-any. */
                    {
                        int at = (i + own) % 2 ? 63 : 0;
                        w->sig[i][at] ^= 1;
                        CHECK(sgt_refused(sgt_ask(w, own), GZ_ZBW_SIGNATURE, what, i));
                        w->sig[i][at] ^= 1;
                        sig_damaged++;
                    }
                }
                /* its bytes damaged: the amount of its first output, and for an item of the path a byte of its
                 * last output's script too. An amount in a transaction or payout that is not of the member's
                 * path is seen by nothing but the comparison with the rebuild. Kills solo-held-tree-bytes,
                 * solo-held-payout-bytes, solo-bytes-reason. */
                if (what || first) {
                    static const size_t from_end[2] = {0, 5};
                    for (int e = 0; e < (what ? 2 : 1); e++) {
                        size_t at = from_end[e] ? w->item_len[i] - from_end[e] : 50;
                        w->item[i][at] ^= 1;
                        CHECK(sgt_refused(sgt_ask(w, own), GZ_ZBW_BYTES, k, i));
                        w->item[i][at] ^= 1;
                        bytes_damaged++;
                    }
                }
            }
            first = 0;
            CHECK(sgt_credit(sgt_ask(w, own)));                        /* every edit undone */
        }
    }
    /* every depth of the table was there, and every kind of fault was made */
    for (unsigned d = 1; d <= 4; d++) CHECK(seen_depth[d] > 0);
    CHECK(members >= 25 && removed >= 140 && sig_damaged == removed && bytes_damaged > 350 && spared > 300);
    printf("solo gate: %u members (depth 1: %u, 2: %u, 3: %u, 4: %u), %u items removed, %u signatures damaged, %u bytes "
           "damaged, %u items not of the path\n", members, seen_depth[1], seen_depth[2], seen_depth[3], seen_depth[4],
           removed, sig_damaged, bytes_damaged, spared);
}

/* OUTCOME: a signature of another attempt, another member, another lobby or another amount: no credit. Each
 * is a real, valid signature of the same kind of item, put where the member's own should be. */
static void solo_gate_foreign_signatures(void)
{
    static const struct { const char *name; uint64_t rate, channel; uint32_t key_base; const char *fund; } other[] = {
        {"another attempt", 100, 0, 0, "gazpacho test solo gate A, attempt 2"},     /* the same lobby, another funding */
        {"another lobby", 100, 0, 100, "gazpacho test solo gate A"},                /* other keys, the same funding */
        {"another amount (rate)", 150, 0, 0, "gazpacho test solo gate A"},          /* every fee and amount another */
        {"another amount (channel)", 100, 100001, 0, "gazpacho test solo gate A"},  /* channels one satoshi larger */
    };
    sgt_world_t *w = &SGT_A, *x = &SGT_B;
    unsigned swapped = 0;
    CHECK(sgt_make(w, 8, NULL, 0, 100, 0, 0, "gazpacho test solo gate A"));
    for (size_t k = 0; k < sizeof other / sizeof other[0]; k++) {
        CHECK(sgt_make(x, 8, NULL, 0, other[k].rate, other[k].channel, other[k].key_base, other[k].fund));
        CHECK(x->n_items == w->n_items && x->n_nodes == w->n_nodes);
        for (uint32_t own = 0; own < w->n; own += 3) {
            sgt_path_t m;
            uint8_t keep[64];
            sgt_model(w, own, &m);
            sgt_hold(w, own);
            /* the other world credits its own member with its own signatures: they are good ones */
            sgt_hold(x, own);
            CHECK(sgt_credit(sgt_ask(x, own)));
            CHECK(sgt_credit(sgt_ask(w, own)));
            for (uint16_t i = 0; i < w->n_items; i++) {
                if (!m.what[i]) continue;
                CHECK(memcmp(w->sig[i], x->sig[i], 64) != 0);
                memcpy(keep, w->sig[i], 64);
                memcpy(w->sig[i], x->sig[i], 64);
                /* Kills solo-signature-any. */
                CHECK(sgt_refused(sgt_ask(w, own), GZ_ZBW_SIGNATURE, m.what[i], i));
                if (!sgt_refused(sgt_ask(w, own), GZ_ZBW_SIGNATURE, m.what[i], i)) printf("  %s, item %u\n", other[k].name, (unsigned)i);
                memcpy(w->sig[i], keep, 64);
                swapped++;
            }
            /* every signature of the path the other's at once */
            for (uint16_t i = 0; i < w->n_items; i++)
                if (m.what[i]) { memcpy(keep, w->sig[i], 64); memcpy(w->sig[i], x->sig[i], 64); memcpy(x->sig[i], keep, 64); }
            CHECK(sgt_ask(w, own).answer == GZ_ZB_REFUSED && sgt_ask(w, own).why.why == GZ_ZBW_SIGNATURE);
            for (uint16_t i = 0; i < w->n_items; i++)
                if (m.what[i]) { memcpy(keep, w->sig[i], 64); memcpy(w->sig[i], x->sig[i], 64); memcpy(x->sig[i], keep, 64); }
            CHECK(sgt_credit(sgt_ask(w, own)));
        }
    }
    /* another member: the neighbour's channel payout's signature for the member's own; the neighbour's node's
     * for its own node's; and one item's signature for another of its own path */
    for (uint32_t own = 0; own < w->n; own++) {
        sgt_path_t m, o;
        uint32_t nb = own ^ 1u;            /* the member beside it under the same last node */
        uint8_t keep[64];
        int mine = -1, theirs = -1, mine_tx = -1, far_tx = -1, dist = -1;
        sgt_model(w, own, &m);
        sgt_model(w, nb, &o);
        sgt_hold(w, own);
        for (uint16_t i = 0; i < w->n_items; i++) {
            if (m.what[i] == GZ_ZB_ITEM_CHANNEL_PAYOUT) mine = (int)i;
            if (o.what[i] == GZ_ZB_ITEM_CHANNEL_PAYOUT) theirs = (int)i;
            if (m.what[i] == GZ_ZB_ITEM_DISTRIBUTION) dist = (int)i;
            if (m.what[i] == GZ_ZB_ITEM_TREE_TX) mine_tx = (int)i;                 /* its last tree transaction */
            if (i < w->n_nodes && !m.what[i]) far_tx = (int)i;                     /* a tree transaction it does not sign */
        }
        CHECK(mine >= 0 && theirs >= 0 && mine != theirs && mine_tx >= 0 && far_tx >= 0 && dist >= 0);
        if (mine < 0 || theirs < 0 || mine_tx < 0 || far_tx < 0 || dist < 0) continue;
        memcpy(keep, w->sig[mine], 64);
        memcpy(w->sig[mine], w->sig[theirs], 64);
        CHECK(sgt_refused(sgt_ask(w, own), GZ_ZBW_SIGNATURE, GZ_ZB_ITEM_CHANNEL_PAYOUT, mine));
        memcpy(w->sig[mine], w->sig[dist], 64);                                    /* the distribution's, its own */
        CHECK(sgt_refused(sgt_ask(w, own), GZ_ZBW_SIGNATURE, GZ_ZB_ITEM_CHANNEL_PAYOUT, mine));
        memcpy(w->sig[mine], keep, 64);
        memcpy(keep, w->sig[mine_tx], 64);
        memcpy(w->sig[mine_tx], w->sig[far_tx], 64);
        CHECK(sgt_refused(sgt_ask(w, own), GZ_ZBW_SIGNATURE, GZ_ZB_ITEM_TREE_TX, mine_tx));
        memcpy(w->sig[mine_tx], keep, 64);
        /* held as another member: the neighbour's finals are not this member's path */
        sgt_hold(w, nb);
        CHECK(sgt_ask(w, own).answer == GZ_ZB_REFUSED && sgt_ask(w, own).why.why == GZ_ZBW_UNSIGNED);
        sgt_hold(w, own);
        CHECK(sgt_credit(sgt_ask(w, own)));
        swapped += 4;
    }
    CHECK(swapped > 60);
    printf("solo gate: %u foreign signatures refused, %u verifications by the test's verifier\n", swapped, SGT_VERIFIES);
}

/* The held set itself: not exactly the rules' items, another payout script, records that name another tree,
 * a round not live. Each refused with its reason; the leaf-pair tree's answers are not touched. */
static void solo_gate_held_set(void)
{
    sgt_world_t *w = &SGT_A;
    gz_tree_build_in_t bi;
    uint8_t other[34];
    uint32_t own = 2;
    sgt_answer_t a;
    CHECK(sgt_make(w, 4, NULL, 0, 100, 0, 0, "gazpacho test solo gate A"));
    CHECK(w->n_nodes == 3 && w->n_items == 10);       /* exit.md 3.1a: 10 items in T1-4 */
    sgt_hold(w, own);
    CHECK(sgt_credit(sgt_ask(w, own)));
    /* the round not Live (C11): no credit, the profile still SOLO, the reason said. Kills solo-decide-always. */
    a = sgt_ask_as(w, own, w->n_items, w->scripts[own], &w->bi, 0, &SGT_S1);
    CHECK(a.answer == GZ_ZB_REFUSED && a.profile == GZ_PROFILE_SOLO && a.why.why == GZ_ZBW_NOT_LIVE);
    /* one payout fewer at the end (m4's channel payout, not this member's): the set is not the rules'.
     * Kills solo-held-count. */
    a = sgt_ask_as(w, own, w->n_items - 1u, w->scripts[own], &w->bi, 1, &SGT_S1);
    CHECK(sgt_refused(a, GZ_ZBW_COUNT, GZ_ZB_ITEM_NONE, -1));
    /* one item more: a copy of the last */
    memcpy(w->item[w->n_items], w->item[w->n_items - 1], w->item_len[w->n_items - 1]);
    w->item_len[w->n_items] = w->item_len[w->n_items - 1];
    a = sgt_ask_as(w, own, w->n_items + 1u, w->scripts[own], &w->bi, 1, &SGT_S1);
    CHECK(sgt_refused(a, GZ_ZBW_COUNT, GZ_ZB_ITEM_NONE, -1));
    /* the tree's items alone, no payout */
    a = sgt_ask_as(w, own, w->n_nodes, w->scripts[own], &w->bi, 1, &SGT_S1);
    CHECK(sgt_refused(a, GZ_ZBW_COUNT, GZ_ZB_ITEM_NONE, -1));
    /* the last two payouts swapped: each is the rules', the order is not */
    {
        uint8_t tmp[SGT_TX];
        uint16_t p = (uint16_t)(w->n_items - 2), q = (uint16_t)(w->n_items - 1);
        for (int round = 0; round < 2; round++) {
            size_t lp = w->item_len[p], lq = w->item_len[q];
            memcpy(tmp, w->item[p], lp);
            memcpy(w->item[p], w->item[q], lq); w->item_len[p] = lq;
            memcpy(w->item[q], tmp, lp); w->item_len[q] = lp;
            a = sgt_ask(w, own);
            if (round == 0) CHECK(a.answer == GZ_ZB_REFUSED && a.why.why == GZ_ZBW_BYTES && a.why.item == p);
            else CHECK(sgt_credit(a));
        }
    }
    /* the member's own payout script is not the one the payouts pay it. Kills solo-held-own-script. */
    memcpy(other, w->scripts[own], 34);
    other[20] ^= 1;
    a = sgt_ask_as(w, own, w->n_items, other, &w->bi, 1, &SGT_S1);
    CHECK(sgt_refused(a, GZ_ZBW_OWN_SCRIPT, GZ_ZB_ITEM_DISTRIBUTION, w->n_nodes));
    a = sgt_ask_as(w, own, w->n_items, w->scripts[own ^ 1u], &w->bi, 1, &SGT_S1);    /* its neighbour's */
    CHECK(sgt_refused(a, GZ_ZBW_OWN_SCRIPT, GZ_ZB_ITEM_DISTRIBUTION, w->n_nodes));
    /* the records name another tree: the leaf pair (no record 54), spare rule 1, INTERIM. Kills solo-held-form,
     * solo-held-rule, solo-held-profile. */
    bi = w->bi;
    bi.leaf_form = GZ_TREE_LEAF_FORM_PAIR;
    a = sgt_ask_as(w, own, w->n_items, w->scripts[own], &bi, 1, &SGT_S1);
    CHECK(sgt_refused(a, GZ_ZBW_RECORDS, GZ_ZB_ITEM_NONE, -1));
    bi = w->bi;
    bi.spare_rule = GZ_TREE_SPARE_RULE_1;
    a = sgt_ask_as(w, own, w->n_items, w->scripts[own], &bi, 1, &SGT_S1);
    CHECK(sgt_refused(a, GZ_ZBW_RECORDS, GZ_ZB_ITEM_NONE, -1));
    bi = w->bi;
    bi.profile = GZ_TREE_PROFILE_INTERIM;
    a = sgt_ask_as(w, own, w->n_items, w->scripts[own], &bi, 1, &SGT_S1);
    CHECK(sgt_refused(a, GZ_ZBW_RECORDS, GZ_ZB_ITEM_NONE, -1));
    /* the saved proposal's funding amount one satoshi off, or another rate: the rules build no such tree */
    bi = w->bi;
    bi.funding_amount++;
    a = sgt_ask_as(w, own, w->n_items, w->scripts[own], &bi, 1, &SGT_S1);
    CHECK(sgt_refused(a, GZ_ZBW_REBUILD, GZ_ZB_ITEM_NONE, -1));
    bi = w->bi;
    bi.capacity++;
    a = sgt_ask_as(w, own, w->n_items, w->scripts[own], &bi, 1, &SGT_S1);
    CHECK(a.answer == GZ_ZB_REFUSED && a.profile == GZ_PROFILE_UNKNOWN && a.why.why != GZ_ZBW_OK);
    /* a capacity the funding was not computed from, one satoshi less too (rev453a L3), and rate 0, the one
     * input whose tree the builder gives and the tree check refuses (the payouts step refuses it as well) */
    bi = w->bi;
    bi.capacity--;
    a = sgt_ask_as(w, own, w->n_items, w->scripts[own], &bi, 1, &SGT_S1);
    CHECK(sgt_refused(a, GZ_ZBW_REBUILD, GZ_ZB_ITEM_NONE, -1));
    bi = w->bi;
    bi.tree_feerate = 0;
    CHECK(gz_tree_requirement_solo(bi.levels, bi.n_levels, w->n, bi.capacity, 0, &bi.funding_amount));
    CHECK(gz_tree_build(&bi, &CR, &SGT_TREE) == GZ_TREE_B_OK);
    a = sgt_ask_as(w, own, w->n_items, w->scripts[own], &bi, 1, &SGT_S1);
    CHECK(sgt_refused(a, GZ_ZBW_REBUILD, GZ_ZB_ITEM_NONE, -1));
    /* a member that is not in the tree */
    a = sgt_ask_as(w, w->n, w->n_items, w->scripts[own], &w->bi, 1, &SGT_S1);
    CHECK(a.answer == GZ_ZB_REFUSED && a.profile == GZ_PROFILE_UNKNOWN && a.why.why == GZ_ZBW_REBUILD);
    /* the verifier's own answer: only on the tree the profile read. Kills solo-adapter-tree. */
    {
        gz_tree_held_d2_t h;
        memset(&h, 0, sizeof h);
        for (uint16_t i = 0; i < w->n_items; i++) { SGT_S1.held_tx[i] = w->item[i]; SGT_S1.held_len[i] = w->item_len[i]; }
        h.bi = &w->bi; h.crypto = &CR; h.end_height = SGT_E; h.own = own; h.own_script = w->scripts[own];
        h.held_tx = SGT_S1.held_tx; h.held_len = SGT_S1.held_len; h.n_held = w->n_items;
        h.t = &SGT_S1.t2; h.ps = &SGT_S1.ps2; h.scripts = SGT_S1.scripts; h.buf = SGT_S1.buf; h.cap = sizeof SGT_S1.buf;
        CHECK(gz_tree_build(&w->bi, &CR, &SGT_TREE) == GZ_TREE_B_OK);
        CHECK(gz_tree_held_solo_payouts(&h, &SGT_TREE) == 1);
        SGT_TREE.node[2].tx[50] ^= 1;                                  /* another tree than the one held */
        CHECK(gz_tree_held_solo_payouts(&h, &SGT_TREE) == 0);
        SGT_TREE.node[2].tx[50] ^= 1;
        SGT_TREE.n_nodes = (uint16_t)(w->n_items + 1u);                /* more transactions than items held */
        CHECK(gz_tree_held_solo_payouts(&h, &SGT_TREE) == 0);
        SGT_TREE.n_nodes = w->n_nodes;
        CHECK(gz_tree_held_solo_payouts(&h, NULL) == 0);
        /* a work space too small for a payout: refused before anything is built */
        h.cap = GZ_PAYOUT_TX_MAX - 1;
        CHECK(gz_tree_held_solo_check(&h, NULL) == 0);
    }
    /* arguments: nothing held, nothing to verify with */
    {
        gz_zb_reason_t why = {GZ_ZBW_OK, 0, 0};
        gz_tree_solo_signed_t g;
        CHECK(gz_tree_held_solo_check(NULL, &why) == 0 && why.why == GZ_ZBW_REBUILD);
        CHECK(gz_tree_held_solo_check(NULL, NULL) == 0);
        CHECK(gz_tree_held_solo_payouts(NULL, &SGT_TREE) == 0);
        why.why = GZ_ZBW_OK;
        CHECK(gz_tree_solo_path_signed(NULL, &why) == 0 && why.why == GZ_ZBW_PATH);
        memset(&g, 0, sizeof g);
        CHECK(gz_tree_solo_path_signed(&g, NULL) == 0);
    }
    CHECK(sgt_credit(sgt_ask(w, own)));
}

/* OUTCOME: after a restart the answer is the same. A restart leaves the member the saved proposal (the rules'
 * inputs), the items' bytes and the final signatures; every work space starts empty. The credit and each
 * refusal, asked again from an empty work space and from one a different factory's call has filled. */
static void solo_gate_restart(void)
{
    sgt_world_t *w = &SGT_A, *x = &SGT_B;
    CHECK(sgt_make(w, 8, NULL, 0, 100, 0, 0, "gazpacho test solo gate A"));
    CHECK(sgt_make(x, 4, NULL, 0, 100, 0, 100, "gazpacho test solo gate B"));
    for (uint32_t own = 0; own < w->n; own++) {
        sgt_path_t m;
        sgt_model(w, own, &m);
        sgt_hold(w, own);
        for (int fault = -1; fault < (int)w->n_items; fault++) {
            sgt_answer_t before, after, beside;
            if (fault >= 0 && !m.what[fault]) continue;
            if (fault >= 0) w->have[fault] = 0;
            before = sgt_ask_as(w, own, w->n_items, w->scripts[own], &w->bi, 1, &SGT_S1);
            memset(&SGT_S2, 0, sizeof SGT_S2);                                     /* a start: nothing in memory */
            after = sgt_ask_as(w, own, w->n_items, w->scripts[own], &w->bi, 1, &SGT_S2);
            sgt_hold(x, 1);
            CHECK(sgt_credit(sgt_ask_as(x, 1, x->n_items, x->scripts[1], &x->bi, 1, &SGT_S2)));   /* another factory's call */
            beside = sgt_ask_as(w, own, w->n_items, w->scripts[own], &w->bi, 1, &SGT_S2);
            CHECK(fault < 0 ? sgt_credit(before) : sgt_refused(before, GZ_ZBW_UNSIGNED, m.what[fault], fault));
            CHECK(before.answer == after.answer && before.profile == after.profile && before.why.why == after.why.why &&
                  before.why.what == after.why.what && before.why.item == after.why.item);
            CHECK(before.answer == beside.answer && before.profile == beside.profile && before.why.why == beside.why.why &&
                  before.why.what == beside.why.what && before.why.item == beside.why.item);
            if (fault >= 0) w->have[fault] = 1;
        }
    }
}

/* The path check by itself (gz_tree_solo_path_signed), on a rebuilt tree and payouts that have been changed
 * after the held set's check: the function is public, and it does not trust the tree it is handed. `sp` holds
 * the rebuild of the last gate call for w. */
static int sgt_path_with(const sgt_world_t *w, uint32_t own, sgt_space_t *sp, size_t n_held, size_t work_cap,
                         gz_zb_reason_t *why)
{
    gz_tree_held_d2_t h;
    gz_tree_solo_signed_t g;
    memset(&h, 0, sizeof h);
    h.own = own;
    h.held_tx = sp->held_tx;
    h.held_len = sp->held_len;
    h.n_held = n_held;
    h.t = &sp->t2;
    h.ps = &sp->ps2;
    memset(&g, 0, sizeof g);
    g.held = &h;
    g.final_sig = (const uint8_t(*)[64])w->sig;
    g.have_final = w->have;
    g.verify = sgt_verify;
    g.work = sp->work;
    g.work_cap = work_cap;
    memset(why, 0xee, sizeof *why);
    return gz_tree_solo_path_signed(&g, why);
}

static int sgt_path_alone(const sgt_world_t *w, uint32_t own, sgt_space_t *sp, gz_zb_reason_t *why)
{
    return sgt_path_with(w, own, sp, w->n_items, sizeof sp->work, why);
}

static int sgt_why_is(const gz_zb_reason_t *r, gz_zb_why_t why, uint8_t what, int32_t item)
{
    int ok = r->why == why && r->what == what && r->item == item;
    if (!ok)
        printf("  solo path: why %d what %d item %d, wanted why %d what %d item %d\n", (int)r->why, (int)r->what,
               (int)r->item, (int)why, (int)what, (int)item);
    return ok;
}

static void solo_gate_path_alone(void)
{
    sgt_world_t *w = &SGT_A;
    sgt_space_t *sp = &SGT_S1;
    gz_tree_t *t = &sp->t2;
    gz_payouts_t *ps = &sp->ps2;
    gz_zb_reason_t why;
    uint32_t own = 0, seen = 0;
    int second = -1;
    CHECK(sgt_make(w, 8, NULL, 0, 100, 0, 0, "gazpacho test solo gate A"));
    sgt_hold(w, own);
    CHECK(sgt_credit(sgt_ask(w, own)));                                     /* leaves the rebuild in sp */
    CHECK(sgt_path_alone(w, own, sp, &why) == 1 && sgt_why_is(&why, GZ_ZBW_OK, GZ_ZB_ITEM_NONE, -1));
    /* a node of the path that does not spend the one before it: no chain. Kills solo-path-chain (without the
     * check the answer comes later, from the payout that finds no node, and names that instead). */
    for (uint32_t i = 1; i < t->n_nodes && second < 0; i++)
        if (own >= t->node[i].first && own - t->node[i].first < t->node[i].count) second = (int)i;
    CHECK(second > 0);
    if (second > 0) {
        int16_t keep = t->node[second].parent;
        t->node[second].parent = -1;
        CHECK(sgt_path_alone(w, own, sp, &why) == 0 && sgt_why_is(&why, GZ_ZBW_PATH, GZ_ZB_ITEM_NONE, -1));
        t->node[second].parent = keep;
    }
    CHECK(sgt_path_alone(w, own, sp, &why) == 1);
    /* a payout of the path that no longer names the member: one of its kind is missing, whatever else is
     * signed. Kills solo-path-counts (each of its three counts: without them these are credits). */
    for (uint32_t i = 0; i < ps->n; i++) {
        gz_payout_t *q = &ps->p[i], keep = *q;
        uint8_t what = q->kind == GZ_PAYOUT_DISTRIBUTION ? GZ_ZB_ITEM_DISTRIBUTION
                     : q->kind == GZ_PAYOUT_TREE ? GZ_ZB_ITEM_TREE_PAYOUT : GZ_ZB_ITEM_CHANNEL_PAYOUT;
        if (own < q->first || own - q->first >= q->count) continue;
        q->first = (uint16_t)(own + 1);
        q->count = 0;
        CHECK(sgt_path_alone(w, own, sp, &why) == 0 && sgt_why_is(&why, GZ_ZBW_PATH, what, -1));
        *q = keep;
        seen |= 1u << what;
        if (q->kind == GZ_PAYOUT_DISTRIBUTION) {
            /* a distribution said to be on a node's output: it spends the funding output alone. Kills
             * solo-path-dist, solo-path-dist-node (its signature is still good: without the test, a credit). */
            q->node = 0;
            CHECK(sgt_path_alone(w, own, sp, &why) == 0 &&
                  sgt_why_is(&why, GZ_ZBW_PATH, GZ_ZB_ITEM_DISTRIBUTION, (int32_t)(t->n_nodes + i)));
            *q = keep;
        }
        if (q->kind == GZ_PAYOUT_TREE) {
            /* a tree payout that names the member but is on no output into a node of its chain: another node, another
             * place among the node's outputs, another transaction, another output number. No signature check of
             * the payout reads any of the four: without the comparison each is a credit. Kills
             * solo-path-payout-nowhere (all four), solo-path-payout-node, solo-path-payout-place,
             * solo-path-payout-txid, solo-path-payout-vout (one each). */
            for (int f = 0; f < 4; f++) {
                if (f == 0) q->node = (int16_t)(t->n_nodes + 1);
                if (f == 1) q->vout ^= 1u;
                if (f == 2) q->spent_txid[0] ^= 1u;
                if (f == 3) q->spent_vout ^= 1u;
                CHECK(sgt_path_alone(w, own, sp, &why) == 0 &&
                      sgt_why_is(&why, GZ_ZBW_PATH, GZ_ZB_ITEM_TREE_PAYOUT, (int32_t)(t->n_nodes + i)));
                *q = keep;
            }
        }
        if (q->kind != GZ_PAYOUT_CHANNEL) continue;
        /* the channel payout that names the member spends another output than its channel: another output
         * number, another transaction, another amount. Kills solo-path-channel-outpoint (the output number
         * and the transaction id are in no signature check of this payout: without the comparison, credits). */
        q->spent_vout ^= 1u;
        CHECK(sgt_path_alone(w, own, sp, &why) == 0 &&
              sgt_why_is(&why, GZ_ZBW_PATH, GZ_ZB_ITEM_CHANNEL_PAYOUT, (int32_t)(t->n_nodes + i)));
        *q = keep;
        q->spent_txid[31] ^= 1u;
        CHECK(sgt_path_alone(w, own, sp, &why) == 0 &&
              sgt_why_is(&why, GZ_ZBW_PATH, GZ_ZB_ITEM_CHANNEL_PAYOUT, (int32_t)(t->n_nodes + i)));
        *q = keep;
        q->spent_amount += 1;
        CHECK(sgt_path_alone(w, own, sp, &why) == 0 &&
              sgt_why_is(&why, GZ_ZBW_PATH, GZ_ZB_ITEM_CHANNEL_PAYOUT, (int32_t)(t->n_nodes + i)));
        *q = keep;
        q->count = 2;                                                       /* a channel payout is one member's */
        CHECK(sgt_path_alone(w, own, sp, &why) == 0 &&
              sgt_why_is(&why, GZ_ZBW_PATH, GZ_ZB_ITEM_CHANNEL_PAYOUT, (int32_t)(t->n_nodes + i)));
        *q = keep;
    }
    CHECK(seen == (1u << GZ_ZB_ITEM_DISTRIBUTION | 1u << GZ_ZB_ITEM_TREE_PAYOUT | 1u << GZ_ZB_ITEM_CHANNEL_PAYOUT));
    CHECK(sgt_path_alone(w, own, sp, &why) == 1);
    /* the distribution not the first payout: moved to the last place, with its bytes and its signature, so that
     * every signature is still good. Kills solo-path-dist and solo-path-dist-place (without the test, a credit). */
    {
        static sgt_world_t moved;
        const uint32_t last = ps->n - 1u;
        const uint16_t a = t->n_nodes, b = (uint16_t)(t->n_nodes + last);
        gz_payout_t first_payout = ps->p[0];
        const uint8_t *tx_a = sp->held_tx[a], *tx_b = sp->held_tx[b];
        size_t len_a = sp->held_len[a], len_b = sp->held_len[b];
        moved = *w;
        memcpy(moved.sig[a], w->sig[b], 64); moved.have[a] = w->have[b];
        memcpy(moved.sig[b], w->sig[a], 64); moved.have[b] = w->have[a];
        ps->p[0] = ps->p[last]; ps->p[last] = first_payout;
        sp->held_tx[a] = tx_b; sp->held_len[a] = len_b;
        sp->held_tx[b] = tx_a; sp->held_len[b] = len_a;
        CHECK(sgt_path_alone(&moved, own, sp, &why) == 0 &&
              sgt_why_is(&why, GZ_ZBW_PATH, GZ_ZB_ITEM_DISTRIBUTION, (int32_t)b));
        ps->p[last] = ps->p[0]; ps->p[0] = first_payout;
        sp->held_tx[a] = tx_a; sp->held_len[a] = len_a;
        sp->held_tx[b] = tx_b; sp->held_len[b] = len_b;
        CHECK(sgt_path_alone(w, own, sp, &why) == 1);
    }
    /* the held items are not as many as the tree and its payouts: one more, one fewer (the last is another
     * member's, which no line of the walk reads). Kills solo-path-held-count. */
    CHECK(!w->have[w->n_items - 1]);
    CHECK(sgt_path_with(w, own, sp, w->n_items + 1u, sizeof sp->work, &why) == 0 &&
          sgt_why_is(&why, GZ_ZBW_PATH, GZ_ZB_ITEM_NONE, -1));
    CHECK(sgt_path_with(w, own, sp, w->n_items - 1u, sizeof sp->work, &why) == 0 &&
          sgt_why_is(&why, GZ_ZBW_PATH, GZ_ZB_ITEM_NONE, -1));
    /* a leaf-pair tree has no such path (solo-path-form: the channel's own lookup refuses it too) */
    t->leaf_form = GZ_TREE_LEAF_FORM_PAIR;
    CHECK(sgt_path_alone(w, own, sp, &why) == 0 && sgt_why_is(&why, GZ_ZBW_PATH, GZ_ZB_ITEM_NONE, -1));
    t->leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    /* a work space one byte too short for the longest item of the path: that item cannot be checked, so it is
     * refused, and nothing is written past the space's end. Exactly enough: a credit. Kills solo-path-work-cap. */
    {
        size_t longest = 0, at = 0;
        for (uint16_t i = 0; i < w->n_items; i++)
            if (w->have[i] && w->item_len[i] > longest) { longest = w->item_len[i]; at = i; }
        CHECK(longest + 68 < sizeof sp->work);
        sp->work[longest + 67] = 0xc3;
        CHECK(sgt_path_with(w, own, sp, w->n_items, longest + 67, &why) == 0 && why.why == GZ_ZBW_SIGNATURE &&
              why.item == (int32_t)at);
        CHECK(sp->work[longest + 67] == 0xc3);
        CHECK(sgt_path_with(w, own, sp, w->n_items, longest + 68, &why) == 1);
    }
    CHECK(sgt_path_alone(w, own, sp, &why) == 1);
    /* a node below the one that pays the member's channel also claims the member: the chain goes on past the
     * channel, so it does not end at it. Three members: one channel on the root, a node with the other two.
     * Kills solo-path-last (without it the answer comes from the count of tree payouts, and names those). */
    {
        sgt_path_t m;
        int below = -1;
        CHECK(sgt_make(w, 3, NULL, 0, 100, 0, 0, "gazpacho test solo gate A"));
        for (own = 0; own < w->n; own++) {
            sgt_model(w, own, &m);
            if (m.d == 1) break;
        }
        CHECK(own < w->n);
        if (own < w->n) {
            sgt_hold(w, own);
            CHECK(sgt_credit(sgt_ask(w, own)));
            for (uint32_t i = 1; i < t->n_nodes; i++)
                if (t->node[i].parent == 0) below = (int)i;
            CHECK(below > 0);
        }
        if (below > 0) {
            uint16_t kf = t->node[below].first, kc = t->node[below].count;
            for (uint16_t i = 0; i < w->n_items; i++) w->have[i] = 1;      /* every final held, the node's too */
            CHECK(sgt_path_alone(w, own, sp, &why) == 1);
            t->node[below].first = 0;
            t->node[below].count = (uint16_t)w->n;
            CHECK(sgt_path_alone(w, own, sp, &why) == 0 && sgt_why_is(&why, GZ_ZBW_PATH, GZ_ZB_ITEM_TREE_TX, below));
            t->node[below].first = kf;
            t->node[below].count = kc;
            CHECK(sgt_path_alone(w, own, sp, &why) == 1);
        }
    }
}

/* The decision: only a SOLO profile whose path is signed and live is new; every other answer is the old one. */
static void solo_gate_decision(void)
{
    static const gz_tree_profile_t all[] = {GZ_PROFILE_UNKNOWN, GZ_PROFILE_INTERIM, GZ_PROFILE_DESIGN2, GZ_PROFILE_SOLO};
    static const uint64_t owed[][2] = {{0, 0}, {0, 1}, {1, 1}, {1, 0}, {100000, 100500}, {5, 2}};
    /* SOLO, signed and live: every change may be made. Kills solo-decide-never. */
    for (size_t k = 0; k < sizeof owed / sizeof owed[0]; k++)
        CHECK(gz_tree_zb_decide_solo(GZ_PROFILE_SOLO, 1, owed[k][0], owed[k][1]) == GZ_ZB_OK);
    /* SOLO, not signed or not live: as UNKNOWN. Kills solo-decide-always. */
    CHECK(gz_tree_zb_decide_solo(GZ_PROFILE_SOLO, 0, 0, 1) == GZ_ZB_REFUSED);
    CHECK(gz_tree_zb_decide_solo(GZ_PROFILE_SOLO, 0, 1, 1) == GZ_ZB_GATE_FAILED);
    CHECK(gz_tree_zb_decide_solo(GZ_PROFILE_SOLO, 0, 1, 0) == GZ_ZB_GATE_FAILED);
    CHECK(gz_tree_zb_decide_solo(GZ_PROFILE_SOLO, 0, 0, 0) == GZ_ZB_OK);
    /* only the value 1 is "signed and live": Kills solo-decide-nonzero. */
    CHECK(gz_tree_zb_decide_solo(GZ_PROFILE_SOLO, 2, 0, 1) == GZ_ZB_REFUSED);
    CHECK(gz_tree_zb_decide_solo(GZ_PROFILE_SOLO, -1, 0, 1) == GZ_ZB_REFUSED);
    /* the bytes alone never credit a solo tree: the old decision is unchanged */
    CHECK(gz_tree_zb_decide(GZ_PROFILE_SOLO, 0, 1) == GZ_ZB_REFUSED);
    CHECK(gz_tree_zb_decide(GZ_PROFILE_SOLO, 1, 1) == GZ_ZB_GATE_FAILED);
    /* every other profile: the old answer, whatever the flag says. Kills solo-decide-any-profile. */
    for (size_t p = 0; p < 3; p++)
        for (size_t k = 0; k < sizeof owed / sizeof owed[0]; k++)
            for (int flag = 0; flag <= 1; flag++)
                CHECK(gz_tree_zb_decide_solo(all[p], flag, owed[k][0], owed[k][1]) ==
                      gz_tree_zb_decide(all[p], owed[k][0], owed[k][1]));
    CHECK(gz_tree_zb_decide_solo(GZ_PROFILE_UNKNOWN, 1, 0, 1) == GZ_ZB_REFUSED);
    CHECK(gz_tree_zb_decide_solo(GZ_PROFILE_INTERIM, 1, 0, 1) == GZ_ZB_REFUSED);
    CHECK(gz_tree_zb_decide_solo(GZ_PROFILE_DESIGN2, 0, 0, 1) == GZ_ZB_OK);
}

#endif

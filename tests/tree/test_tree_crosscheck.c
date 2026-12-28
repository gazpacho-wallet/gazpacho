/* G43: the member's own cross-check of the end-date payouts (core/tree/
 * crosscheck.c; docs/MILESTONE-PLAN.md section 8, M4).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 *   agreement   random valid terms (shapes, rates, channels, 3 to 64 members,
 *               the leaf pair and the solo tree): the member's computation
 *               equals the payouts the builder makes, exactly
 *   hostile     the hostile suite's HH-26 (docs/design-2026-12/
 *               THREAT-MODEL-2.md 5.2): a host that changes any payout, with
 *               a message that matches its change, is refused at that payout
 *   arguments   every input out of its bounds
 *
 * "Kills NAME" stands at the assertion that a mutant of tests/tree/mutants.d/
 * g43.txt fails, or crashes in; it may fail others as well.
 *
 * Usage: test_tree_crosscheck [hostile | short | agree N SEED]. The merged oracle's
 * payouts against the same computation: tests/oracle/test_oracle_payout.c.
 *
 * THE KEYS ARE TEST KEYS (terms.md section 11). */
#include "random_terms.h"
#include "tree_test.h"
#include "gazpacho/tree_import.h"

#include <sys/mman.h>
#include <unistd.h>

#define END 290400u
#define MOST 64u                        /* members in a random case */
#define ITEMS (GZ_TREE_MAX_NODES)       /* payouts of the largest case, with room */
#define TX_CAP (64 + 43 * (MOST + 2))

typedef struct {
    uint8_t tx[TX_CAP];
    size_t len;
    uint64_t amount;
    uint8_t script[34], leaf[32], sighash[32];
    int has_leaf;
    uint32_t first, count;
    uint8_t kind;
} held_t;

static gz_tree_crypto_t REAL, FAST;
static uint8_t HOST[33], MEM[MOST][33], PAYS[MOST][34];
static gz_terms_outer_t TERMS;
static gz_tree_params_t PRM;
static gz_tree_build_in_t BI;
static gz_tree_t TREE;
static gz_payouts_t PAY;
static held_t HELD[ITEMS], GOOD[ITEMS];
static uint32_t N_HELD, N_GOOD;
static int fail_after = -1;             /* agg_tweak calls until one fails; -1: none */

/* Stands in for BIP 327 in the thousands of cases: a hash of the same inputs
 * in the same order, so a wrong key, order, count or leaf still shows. */
static int fast_agg(void *ctx, const uint8_t first[33], const uint8_t (*rest)[33], size_t n, const uint8_t *merkle,
                    uint8_t internal[32], uint8_t output[32])
{
    static uint8_t b[33 * (MOST + 1) + 33];
    size_t len = 33;
    (void)ctx;
    if (fail_after == 0) return 0;
    if (fail_after > 0) fail_after--;
    memcpy(b, first, 33);
    memcpy(b + len, rest, 33 * n);
    len += 33 * n;
    tr_sha256(b, len, internal);
    b[len++] = merkle != NULL;
    if (merkle) { memcpy(b + len, merkle, 32); len += 32; }
    tr_sha256(b, len, output);
    return 1;
}

static void keys(void)
{
    char label[64];
    test_pub("host", HOST);
    for (uint32_t i = 0; i < MOST; i++) {
        uint8_t pub[33];
        snprintf(label, sizeof label, "member %u factory", i + 1);
        test_pub(label, MEM[i]);
        snprintf(label, sizeof label, "member %u payout", i + 1);
        test_pub(label, pub);
        PAYS[i][0] = 0x51; PAYS[i][1] = 0x20;
        memcpy(PAYS[i] + 2, pub + 1, 32);
    }
}

/* TERMS built for n members into HELD by the product's builder. 1, or 0 if
 * the builder makes no such tree. */
static int hold(void)
{
    uint8_t txid[32];
    for (N_HELD = 0; N_HELD < PAY.n; N_HELD++) {
        held_t *h = &HELD[N_HELD];
        const gz_payout_t *p = &PAY.p[N_HELD];
        if (N_HELD >= ITEMS) abort();
        if (gz_payout_tx(&PAY, p, (const uint8_t(*)[34])PAYS, h->tx, sizeof h->tx, &h->len, txid, h->sighash) != GZ_PAYOUT_OK)
            return 0;
        h->amount = p->spent_amount;
        memcpy(h->script, p->spent_script, 34);
        h->has_leaf = p->has_merkle;
        memcpy(h->leaf, p->merkle, 32);
        h->first = p->first;
        h->count = p->count;
        h->kind = p->kind;
    }
    return 1;
}

static int build(uint32_t n, uint8_t form, uint32_t delay, uint32_t vout, const gz_tree_crypto_t *cr)
{
    uint8_t internal[32];
    gz_tree_p_err_t e = form == GZ_TREE_LEAF_FORM_SOLO ? gz_tree_params_solo(&TERMS, n, &PRM)
                                                       : gz_tree_params_rule(&TERMS, n, GZ_TREE_PROFILE_D2, 1, &PRM);
    if (e != GZ_TREE_P_OK) return 0;
    memset(&BI, 0, sizeof BI);
    BI.profile = GZ_TREE_PROFILE_D2;
    BI.leaf_form = form;
    BI.spare_rule = form == GZ_TREE_LEAF_FORM_SOLO ? GZ_TREE_SPARE_RULE_0 : GZ_TREE_SPARE_RULE_1;
    BI.capacity = PRM.capacity;
    BI.levels = PRM.levels;
    BI.n_levels = PRM.n_levels;
    BI.fixed_levels = PRM.D;
    BI.n_members = n;
    BI.host_key = HOST;
    BI.member_keys = (const uint8_t(*)[33])MEM;
    BI.end_height = END;
    BI.tree_feerate = TERMS.tree_feerate;
    BI.lstock_csv = (uint16_t)delay;
    tr_sha256((const uint8_t *)"gazpacho test funding", 21, BI.funding_txid);
    BI.funding_vout = vout;
    BI.funding_amount = PRM.funding_amount;
    BI.funding_script[0] = 0x51; BI.funding_script[1] = 0x20;
    if (!cr->agg_tweak(cr->ctx, HOST, (const uint8_t(*)[33])MEM, n, NULL, internal, BI.funding_script + 2)) abort();
    if (gz_tree_build(&BI, cr, &TREE) != GZ_TREE_B_OK || gz_tree_payouts(&TREE, END, TERMS.tree_feerate, &PAY) != GZ_PAYOUT_OK)
        return 0;
    return hold();
}

static int item(void *ctx, uint32_t i, gz_xc_item_t *it)
{
    const held_t *h = &HELD[i];
    (void)ctx;
    if (i >= N_HELD) return 0;
    it->tx = h->tx;
    it->tx_len = h->len;
    it->spent_amount = h->amount;
    it->spent_script = h->script;
    it->leaf = h->has_leaf ? h->leaf : NULL;
    it->sighash = h->sighash;
    it->first = h->first;
    it->count = h->count;
    return 1;
}

static void inputs(uint32_t own, const gz_tree_crypto_t *cr, gz_xc_in_t *x)
{
    memset(x, 0, sizeof *x);
    x->terms = &TERMS;
    x->leaf_form = BI.leaf_form;
    x->n_members = BI.n_members;
    x->own = own;
    x->host_key = HOST;
    x->member_keys = (const uint8_t(*)[33])MEM;
    x->scripts = (const uint8_t(*)[34])PAYS;
    x->own_script = PAYS[own];
    x->funding_txid = BI.funding_txid;
    x->funding_vout = BI.funding_vout;
    x->end_height = END;
    x->spare_delay = BI.lstock_csv;
    x->crypto = cr;
}

/* ------------------------------------------------------------- agreement */

static void agree(uint32_t cases, uint64_t seed)
{
    static const uint32_t DELAYS[] = {1, 16, 17, 127, 128, 144, 255, 256, 2016, 32767, 32768, 65535};
    uint32_t done = 0, tried = 0, with64 = 0, solo = 0;
    uint64_t payouts = 0;
    rng_state = seed;
    while (done < cases && tried < 20 * cases) {
        gz_xc_in_t x;
        int32_t at = 99;
        const gz_tree_crypto_t *cr = done % 64 == 0 ? &REAL : &FAST;
        uint8_t form = below(4) == 0 ? GZ_TREE_LEAF_FORM_SOLO : GZ_TREE_LEAF_FORM_PAIR;
        uint32_t n, delay = below(2) ? 144 : DELAYS[below(sizeof DELAYS / sizeof *DELAYS)];
        gz_chk_t c;
        tried++;
        random_terms(&TERMS, MOST);
        n = below(6) == 0 ? TERMS.target : 3 + (uint32_t)below(TERMS.target - 2u);
        if (!build(n, form, delay, (uint32_t)below(3) * 200u, cr)) continue;
        inputs((uint32_t)below(n), cr, &x);
        c = gz_tree_payout_cross_check(&x, item, NULL, N_HELD, &at);
        /* Kills xc-fee-floor, xc-fee-base, xc-fee-output, xc-toll-no-anchor, xc-anchor-239, xc-spare-545,
         * xc-reserve-floor, xc-reserve-over, xc-reserve-no-anchor, xc-channel-no-reserve, xc-spare-no-reserve,
         * xc-leaf-no-spare, xc-leaf-no-kickoff, xc-leaf-no-leaf-fee, xc-solo-pays-leaf, xc-node-no-fee,
         * xc-node-child-dropped, xc-pot-no-fee, xc-odd-gone, xc-odd-everywhere, xc-odd-last, xc-odd-below,
         * xc-shape-last, xc-shape-above, xc-width-depth, xc-split-first, xc-split-one-more, xc-half-order,
         * xc-widest-14, xc-key-first, xc-key-count, xc-key-no-leaf, xc-delay-op16, xc-delay-op17, xc-delay-len1,
         * xc-delay-len1-127, xc-delay-len2, xc-delay-len2-max, xc-leaf-host-parity, xc-tree-lock, xc-tree-seq,
         * xc-tree-version, xc-tree-vout, xc-own-always, xc-seq-dist, xc-seq-tree, xc-no-next, xc-walk-no-payout,
         * xc-walk-no-child, xc-walk-no-leaf, xc-solo-leaf-pair, xc-kickoff-no-payout, xc-spare-no-payout,
         * xc-no-distribution. */
        CHECK(c == GZ_CHK_OK && at == -1);
        if (c != GZ_CHK_OK)
            printf("  case %u: n %u form %u rate %u channel %llu delay %u: %s at %d\n", tried, n, form, TERMS.tree_feerate,
                   (unsigned long long)TERMS.channel_sat, delay, gz_chk_name(c), at);
        done++;
        payouts += N_HELD;
        with64 += n == MOST;
        solo += form == GZ_TREE_LEAF_FORM_SOLO;
    }
    printf("agreement: %u random terms (%u refused by the builder), %u at %u members, %u solo, %llu payouts\n", done,
           tried - done, with64, MOST, solo, (unsigned long long)payouts);
    CHECK(done == cases);
    CHECK(cases < 1000 || (with64 > 0 && solo > 0));
}

/* --------------------------------------------------------------- hostile */

static void good(uint32_t n, uint8_t form)
{
    t1_terms(&TERMS);
    if (!build(n, form, 144, 1, &FAST)) abort();
    memcpy(GOOD, HELD, sizeof GOOD);
    N_GOOD = N_HELD;
}

static void restore(void)
{
    memcpy(HELD, GOOD, sizeof HELD);
    N_HELD = N_GOOD;
}

/* The host's message always fits what it asks: nothing here is refused only
 * because the host forgot to hash its own change. */
static void rehash(held_t *h)
{
    if (!gz_tx_sighash1(h->tx, h->len, h->amount, h->script, 34, h->sighash)) abort();
}

/* The same over bytes that are no transaction: the fixed places of one input,
 * the outputs whatever lies between them and the last 4 bytes, the lock time E. */
static void rehash_raw(held_t *h)
{
    static uint8_t b[TX_CAP];
    uint8_t m[1 + 1 + 4 + 4 + 5 * 32 + 5];
    memset(m, 0, sizeof m);
    memcpy(m + 2, h->tx, 4);
    for (int k = 0; k < 4; k++) m[6 + k] = (uint8_t)(END >> (8 * k));
    tr_sha256(h->tx + 5, 36, m + 10);
    for (int k = 0; k < 8; k++) b[k] = (uint8_t)(h->amount >> (8 * k));
    tr_sha256(b, 8, m + 42);
    b[0] = 34;
    memcpy(b + 1, h->script, 34);
    tr_sha256(b, 35, m + 74);
    tr_sha256(h->tx + 42, 4, m + 106);
    tr_sha256(h->tx + 47, h->len - 51, m + 138);
    if (!secp256k1_tagged_sha256(test_ctx(), h->sighash, (const uint8_t *)"TapSighash", 10, m, sizeof m)) abort();
}

static void refused_as_member(uint32_t own, uint32_t i, int line)
{
    gz_xc_in_t x;
    int32_t at = 99;
    gz_chk_t c;
    inputs(own, &FAST, &x);
    c = gz_tree_payout_cross_check(&x, item, NULL, N_HELD, &at);
    CHECK(c == GZ_CHK_C2_PAYOUT_CROSS_CHECK && at == (int32_t)i);
    if (c != GZ_CHK_C2_PAYOUT_CROSS_CHECK || at != (int32_t)i)
        printf("  line %d: payout %u, member %u: %s at %d\n", line, i, own, gz_chk_name(c), at);
}

/* Refused at payout i by every member, whoever is robbed; then restored. */
static void refused_at(uint32_t i, int line)
{
    for (uint32_t own = 0; own < BI.n_members; own++) refused_as_member(own, i, line);
    restore();
}
#define REFUSED(i) refused_at((i), __LINE__)

static size_t out_at(uint32_t j) { return 47 + 43 * (size_t)j; }
static uint64_t get64(const uint8_t *b)
{
    uint64_t v = 0;
    for (int k = 7; k >= 0; k--) v = v << 8 | b[k];
    return v;
}
static void add64(uint8_t *b, int64_t by)
{
    uint64_t v = get64(b) + (uint64_t)by;
    for (int k = 0; k < 8; k++) b[k] = (uint8_t)(v >> (8 * k));
}

static void hostile_form(uint32_t n, uint8_t form)
{
    good(n, form);
    N_HELD = 0; REFUSED(0);                         /* no payout at all */
    for (uint32_t i = 0; i < N_GOOD; i++) {
        held_t *h = &HELD[i];
        uint32_t k = h->count;
        size_t anchor = out_at(k), lock = anchor + 13;
        CHECK(h->len == lock + 4);
        for (uint32_t j = 0; j < k; j++) {
            /* a. underpays by 1 sat, the satoshi left to the fee; b. overpays (another's money or the fee's) */
            add64(h->tx + out_at(j), -1); rehash(h); REFUSED(i);   /* Kills xc-no-amount. */
            add64(h->tx + out_at(j), 1); rehash(h); REFUSED(i);
            /* c. the right sum in the wrong output */
            if (k > 1) {
                add64(h->tx + out_at(j), -1);
                add64(h->tx + out_at((j + 1) % k), 1);
                rehash(h); REFUSED(i);   /* Kills xc-reader-all. */
                /* d. two members' scripts swapped */
                memcpy(h->tx + out_at(j) + 9, GOOD[i].tx + out_at((j + 1) % k) + 9, 34);
                memcpy(h->tx + out_at((j + 1) % k) + 9, GOOD[i].tx + out_at(j) + 9, 34);
                rehash(h); REFUSED(i);
            }
            /* e. another's script, and one byte of the script wrong at either end */
            memcpy(h->tx + out_at(j) + 11, HOST + 1, 32); rehash(h); REFUSED(i);   /* Kills xc-no-script. */
            h->tx[out_at(j) + 9] ^= 1; rehash(h); REFUSED(i);
            h->tx[out_at(j) + 42] ^= 1; rehash(h); REFUSED(i);
            /* f. an output dropped, its value to the fee */
            memmove(h->tx + out_at(j), h->tx + out_at(j + 1), h->len - out_at(j + 1));
            h->len -= 43;
            h->tx[46]--;
            rehash(h); REFUSED(i);
        }
        /* g. an output added: the first member again, or the host, 1 sat */
        memmove(h->tx + out_at(k + 1), h->tx + anchor, h->len - anchor);
        memset(h->tx + anchor, 0, 8);
        h->tx[anchor] = 1;
        h->tx[anchor + 8] = 34;
        h->tx[anchor + 9] = 0x51; h->tx[anchor + 10] = 0x20;
        memcpy(h->tx + anchor + 11, HOST + 1, 32);
        h->len += 43;
        h->tx[46]++;
        rehash(h); REFUSED(i);
        /* h. the lock time a block sooner or later, or none */
        h->tx[lock]--; rehash(h); REFUSED(i);
        h->tx[lock]++; rehash(h); REFUSED(i);
        memset(h->tx + lock, 0, 4); rehash(h); REFUSED(i);
        h->tx[lock + 3] ^= 0x20; rehash(h); REFUSED(i);
        /* i. the fee split: the anchor a satoshi more or less, at the fee's cost; another anchor script */
        add64(h->tx + anchor, 1); rehash(h); REFUSED(i);   /* Kills xc-no-anchor. */
        add64(h->tx + anchor, -1); rehash(h); REFUSED(i);
        h->tx[anchor + 12] ^= 1; rehash(h); REFUSED(i);   /* Kills xc-no-anchor-script. */
        /* j. the version, the sequence, the output spent */
        h->tx[0] = 2; rehash(h); REFUSED(i);
        h->tx[42] ^= 3; rehash(h); REFUSED(i);
        h->tx[45] ^= 0x80; rehash(h); REFUSED(i);
        h->tx[5] ^= 1; rehash(h); REFUSED(i);
        h->tx[36] ^= 1; rehash(h); REFUSED(i);
        h->tx[37] ^= 1; rehash(h); REFUSED(i);
        h->tx[40] ^= 1; rehash(h); REFUSED(i);
        /* k. the bytes right, and what is signed for wrong */
        h->amount++; rehash(h); REFUSED(i);
        h->amount--; rehash(h); REFUSED(i);
        h->amount++; REFUSED(i);   /* Kills xc-no-spent-amount. */
        h->script[33] ^= 1; rehash(h); REFUSED(i);
        h->script[33] ^= 1; REFUSED(i);   /* Kills xc-no-spent-script. */
        h->sighash[0] ^= 1; REFUSED(i);   /* Kills xc-no-message. */
        h->sighash[31] ^= 1; REFUSED(i);
        h->has_leaf = !h->has_leaf; REFUSED(i);   /* Kills xc-no-leaf-present. */
        if (h->has_leaf) { h->leaf[31] ^= 1; REFUSED(i); }   /* Kills xc-no-leaf-hash. */
        h->first++; REFUSED(i);   /* Kills xc-no-first. */
        h->count++; REFUSED(i);   /* Kills xc-no-signers. */
        h->count--; REFUSED(i);
        /* the message of the right payout beside other bytes, and one that fits bytes no transaction has */
        /* Kills xc-no-version, xc-no-inputs, xc-no-outpoint, xc-no-vout, xc-no-scriptsig, xc-no-sequence,
         * xc-no-count, xc-no-locktime. */
        for (size_t b = 0; b < h->len; b++) { h->tx[b] ^= 1; refused_as_member(0, i, __LINE__); *h = GOOD[i]; }
        rehash_raw(h);
        CHECK(memcmp(h->sighash, GOOD[i].sighash, 32) == 0);
        /* Kills xc-no-script-length, xc-no-anchor-length. */
        for (uint32_t j = 0; j <= k; j++) { h->tx[out_at(j) + 8] ^= 1; rehash_raw(h); REFUSED(i); }
        /* l. bytes after the end, or missing */
        h->len++; rehash_raw(h); REFUSED(i);   /* Kills xc-no-left. */
        h->len++; REFUSED(i);
        h->len--; REFUSED(i);
        h->len = 0; REFUSED(i);   /* Kills xc-no-same. */
        h->len = 46; REFUSED(i);
        /* m. a payout left out, repeated, or in another's place */
        memmove(h, h + 1, (N_HELD - i - 1) * sizeof *h);
        N_HELD--;
        REFUSED(i);
        if (i + 1 < N_GOOD) {
            *h = GOOD[i + 1]; HELD[i + 1] = GOOD[i]; REFUSED(i);
            HELD[i + 1] = GOOD[i]; REFUSED(i + 1);
        }
        N_HELD = i; REFUSED(i);
    }
    HELD[N_HELD] = HELD[N_HELD - 1];               /* one too many */
    N_HELD++;
    REFUSED(N_GOOD);   /* Kills xc-no-end, xc-end-at. */
}

/* A host whose own builder is at fault: the tree and its payouts agree with
 * each other, and not with the terms. */
static void hostile_tree(void)
{
    static gz_tree_t t;
    uint32_t first_at;
    good(8, GZ_TREE_LEAF_FORM_PAIR);
    t = TREE;
    for (int i = 0; i < t.n_nodes; i++) {
        gz_tree_node_t *nd = &TREE.node[i];
        gz_tx_info_t info;
        TREE = t;
        if (!gz_tx_parse(nd->tx, nd->tx_len, &info)) abort();
        if (nd->out_amount[0] < 2000) continue;
        nd->out_amount[0] -= 1;                    /* one satoshi less in output 0, in struct and bytes */
        add64(nd->tx + info.out_at, -1);
        gz_tx_txid(nd->tx, nd->tx_len, nd->txid);
        if (gz_tree_payouts(&TREE, END, TERMS.tree_feerate, &PAY) != GZ_PAYOUT_OK) continue;   /* caught there already */
        if (!hold()) abort();
        for (first_at = 0; first_at < N_GOOD && memcmp(HELD[first_at].sighash, GOOD[first_at].sighash, 32) == 0; first_at++) {}
        CHECK(first_at < N_GOOD);
        refused_at(first_at, __LINE__);
    }
    TREE = t;
    /* other terms than the signed ones: a satoshi of channel, a higher rate (one satoshi per
     * 1,000 vbytes more rounds to the same fees here), another shape */
    TERMS.channel_sat--; refused_at(0, __LINE__);
    TERMS.channel_sat++;
    TERMS.tree_feerate += 10; refused_at(0, __LINE__);
    TERMS.tree_feerate -= 10;
    TERMS.shapes[1].interior[0] = 5; refused_at(0, __LINE__);
    TERMS.shapes[1].interior[0] = 4;
}

/* The member's own output goes by its own record of its script, whatever the
 * proposal says: a host that swaps the script in both is refused. */
static void hostile_own_script(void)
{
    gz_xc_in_t x;
    int32_t at = 99;
    uint8_t mine[34];
    good(4, GZ_TREE_LEAF_FORM_PAIR);
    for (uint32_t own = 0; own < 4; own++) {
        memcpy(mine, PAYS[own], 34);
        mine[33] ^= 1;
        inputs(own, &FAST, &x);
        CHECK(gz_tree_payout_cross_check(&x, item, NULL, N_HELD, &at) == GZ_CHK_OK && at == -1);
        x.own_script = mine;
        /* Kills xc-own-from-proposal. */
        CHECK(gz_tree_payout_cross_check(&x, item, NULL, N_HELD, &at) == GZ_CHK_C2_PAYOUT_CROSS_CHECK && at == 0);
    }
}

static void hostile(void)
{
    hostile_form(4, GZ_TREE_LEAF_FORM_PAIR);
    hostile_form(7, GZ_TREE_LEAF_FORM_PAIR);
    hostile_form(7, GZ_TREE_LEAF_FORM_SOLO);
    hostile_tree();
    hostile_own_script();
}

/* ------------------------------------------------------------- arguments */

static gz_chk_t ask(const gz_xc_in_t *x)
{
    int32_t at = 99;
    gz_chk_t c = gz_tree_payout_cross_check(x, item, NULL, N_HELD, &at);
    CHECK(c != GZ_CHK_ARGUMENT || at == -1);
    CHECK(gz_tree_payout_cross_check(x, item, NULL, N_HELD, NULL) == c);
    return c;
}

static int null_item(void *ctx, uint32_t i, gz_xc_item_t *it)
{
    int r = item(ctx, i, it);
    if (i == 0 && *(int *)ctx == 0) it->tx = NULL;
    if (i == 0 && *(int *)ctx == 1) it->spent_script = NULL;
    if (i == 0 && *(int *)ctx == 2) it->sighash = NULL;
    return r;
}

/* An item that says there is none, with its fields filled in all the same. */
static int none_item(void *ctx, uint32_t i, gz_xc_item_t *it)
{
    (void)item(ctx, i, it);
    return 0;
}

/* A payout cut short is never read past its end: its bytes end where the
 * next page may not be read. */
static const uint8_t *CUT;
static size_t CUT_LEN;
static int cut_item(void *ctx, uint32_t i, gz_xc_item_t *it)
{
    int r = item(ctx, i, it);
    if (i == 0) { it->tx = CUT; it->tx_len = CUT_LEN; }
    return r;
}
static void cut_short(const gz_xc_in_t *x)
{
    size_t page = (size_t)sysconf(_SC_PAGESIZE);
    uint8_t *two = mmap(NULL, 2 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (two == MAP_FAILED || mprotect(two + page, page, PROT_NONE) != 0) abort();
    for (CUT_LEN = 0; CUT_LEN <= HELD[0].len; CUT_LEN++) {
        CUT = memcpy(two + page - CUT_LEN, HELD[0].tx, CUT_LEN);
        /* Kills xc-reader-short. */
        CHECK(gz_tree_payout_cross_check(x, cut_item, NULL, N_HELD, NULL)
              == (CUT_LEN == HELD[0].len ? GZ_CHK_OK : GZ_CHK_C2_PAYOUT_CROSS_CHECK));
    }
    munmap(two, 2 * page);
}

static void arguments(void)
{
    gz_xc_in_t x, g;
    gz_terms_outer_t t;
    gz_tree_crypto_t none;
    int calls = 0;
    int32_t at = 99;
    good(4, GZ_TREE_LEAF_FORM_PAIR);
    inputs(1, &FAST, &g);
    CHECK(ask(&g) == GZ_CHK_OK);
#define BAD(change) do { x = g; t = TERMS; x.terms = &t; change; CHECK(ask(&x) == GZ_CHK_ARGUMENT); } while (0)
    CHECK(ask(NULL) == GZ_CHK_ARGUMENT);
    CHECK(gz_tree_payout_cross_check(&g, NULL, NULL, N_HELD, NULL) == GZ_CHK_ARGUMENT);   /* Kills xc-arg-item. */
    BAD(x.terms = NULL);   /* Kills xc-arg-terms. */
    BAD(x.host_key = NULL);   /* Kills xc-arg-host. */
    BAD(x.member_keys = NULL);   /* Kills xc-arg-members. */
    BAD(x.scripts = NULL);   /* Kills xc-arg-scripts. */
    BAD(x.own_script = NULL);   /* Kills xc-arg-own-script. */
    BAD(x.funding_txid = NULL);   /* Kills xc-arg-txid. */
    BAD(x.crypto = NULL);   /* Kills xc-arg-crypto. */
    none = FAST;
    none.agg_tweak = NULL;
    BAD(x.crypto = &none);   /* Kills xc-arg-agg. */
    BAD(x.n_members = 2);   /* Kills xc-arg-few. */
    BAD(x.n_members = GZ_PAYOUT_MAX_MEMBERS + 1; t.shapes[1].max_members = 1000);   /* Kills xc-arg-many. */
    BAD(x.own = 4);   /* Kills xc-arg-own. */
    BAD(x.end_height = 0);   /* Kills xc-arg-end-0. */
    BAD(x.end_height = 500000000);   /* Kills xc-arg-end-time. */
    BAD(x.spare_delay = 0);   /* Kills xc-arg-delay-0. */
    BAD(x.spare_delay = 0x10000);   /* Kills xc-arg-delay-max. */
    BAD(x.leaf_form = 2);   /* Kills xc-arg-form. */
    BAD(t.tree_feerate = 0);   /* Kills xc-arg-rate-0. */
    BAD(t.channel_sat = 2100000000000001ull);   /* Kills xc-arg-supply. */
    BAD(t.n_shapes = 0);   /* Kills xc-no-shape. */
    BAD(t.shapes[0].max_members = t.shapes[1].max_members = 3);     /* no shape covers 4 */
    BAD(t.shapes[0].n_interior = GZ_TERMS_MAX_INTERIOR + 1);   /* Kills xc-interior-read. */
    /* a shape the lobby's check refuses: refused here too, never read past */
    x = g; t = TERMS; x.terms = &t;
    /* Kills xc-worth-fail-root. */
    t.shapes[0].n_interior = 1; t.shapes[0].interior[0] = 16; CHECK(ask(&x) == GZ_CHK_C2_PAYOUT_CROSS_CHECK);
    t.shapes[0].interior[0] = 5; CHECK(ask(&x) == GZ_CHK_C2_PAYOUT_CROSS_CHECK);   /* Kills xc-narrow. */
    t.shapes[0].interior[0] = 0; CHECK(ask(&x) == GZ_CHK_C2_PAYOUT_CROSS_CHECK);
    /* ... nor a width no array holds */
    x = g; t = TERMS; x.terms = &t; x.n_members = 230;
    t.shapes[1].max_members = 230; t.shapes[1].n_interior = 1; t.shapes[1].interior[0] = 229;
    CHECK(ask(&x) == GZ_CHK_C2_PAYOUT_CROSS_CHECK);   /* Kills xc-wide-read. */
    /* as many members as the width, at the root or below it: terms.md 4.3 has no such tree */
    x = g; t = TERMS; x.terms = &t;
    t.shapes[0].n_interior = 1; t.shapes[0].interior[0] = 4;
    /* Kills xc-narrow-equal. */
    CHECK(gz_tree_payout_cross_check(&x, item, NULL, N_HELD, &at) == GZ_CHK_C2_PAYOUT_CROSS_CHECK && at == -1);
    x.n_members = 5;
    t.shapes[1].n_interior = 2; t.shapes[1].interior[0] = t.shapes[1].interior[1] = 4;
    /* Kills xc-worth-fail-child. */
    CHECK(gz_tree_payout_cross_check(&x, item, NULL, N_HELD, &at) == GZ_CHK_C2_PAYOUT_CROSS_CHECK && at == -1);
    /* fewer asked for than there are, and an item that says there is none */
    /* Kills xc-short-list, xc-refuse-at. */
    CHECK(gz_tree_payout_cross_check(&g, item, NULL, N_HELD - 1, &at) == GZ_CHK_C2_PAYOUT_CROSS_CHECK && at == (int32_t)N_HELD - 1);
    /* Kills xc-no-item. */
    CHECK(gz_tree_payout_cross_check(&g, none_item, NULL, N_HELD, &at) == GZ_CHK_C2_PAYOUT_CROSS_CHECK && at == 0);
    cut_short(&g);
    /* the bounds themselves are not refused as arguments */
    x = g; x.end_height = 499999999; CHECK(ask(&x) == GZ_CHK_C2_PAYOUT_CROSS_CHECK);   /* Kills xc-arg-end-max. */
    x = g; x.spare_delay = 0xffff; CHECK(ask(&x) == GZ_CHK_C2_PAYOUT_CROSS_CHECK);   /* Kills xc-arg-delay-65535. */
    x = g; x.own = 3; CHECK(ask(&x) == GZ_CHK_C2_PAYOUT_CROSS_CHECK);   /* Kills xc-arg-own-max. */
    /* Kills xc-arg-supply-max. */
    x = g; t = TERMS; x.terms = &t; t.channel_sat = 2100000000000000ull; CHECK(ask(&x) == GZ_CHK_C2_PAYOUT_CROSS_CHECK);
    for (int k = 0; k < 3; k++)
        /* Kills xc-null-tx, xc-null-script, xc-null-hash. */
        CHECK(gz_tree_payout_cross_check(&g, null_item, &k, N_HELD, NULL) == GZ_CHK_C2_PAYOUT_CROSS_CHECK);
    /* a key that cannot be aggregated is a refusal, at every call */
    for (;; calls++) {
        gz_chk_t c;
        fail_after = calls;
        c = gz_tree_payout_cross_check(&g, item, NULL, N_HELD, NULL);
        fail_after = -1;
        if (c == GZ_CHK_OK) break;
        CHECK(c == GZ_CHK_CRYPTO);   /* Kills xc-key-failed, xc-key-reason. */
        if (c != GZ_CHK_CRYPTO || calls > 100) break;
    }
    CHECK(calls == 15);                 /* the root, 2 halves, 4 members, and 2 scripts of each leaf pair */
}

int main(int argc, char **argv)
{
    gz_tree_secp_crypto(test_ctx(), &REAL);
    FAST = REAL;
    FAST.agg_tweak = fast_agg;
    keys();
    if (argc == 4 && strcmp(argv[1], "agree") == 0) {
        agree((uint32_t)strtoul(argv[2], NULL, 10), strtoull(argv[3], NULL, 10));
        return check_done();
    }
    if (argc == 2 && strcmp(argv[1], "hostile") == 0) {
        hostile();
        return check_done();
    }
    if (argc == 2 && strcmp(argv[1], "short") == 0) {       /* under memcheck: the hostile cases run by themselves */
        agree(100, 43);
        arguments();
        return check_done();
    }
    if (argc != 1) { printf("usage: %s [hostile | short | agree N SEED]\n", argv[0]); return 2; }
    agree(3000, 43);
    hostile();
    arguments();
    return check_done();
}

/* Experiment E2 (docs/notes/shared-leaf-slot.md 1.3, branch shared-leaf-slot,
 * PR #297; docs/notes/solo-leaf.md, branch solo-leaf-note).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. An EXPERIMENT for an owner decision, not an
 * implementation: no slot design is adopted by it, and nothing here is
 * product code.
 *
 * The claim under test. X (a shared slot of K members is K channel outputs
 * and a stock output, siblings on the slot's tree transaction, P2A last; a
 * solo slot is a bare channel output, S) is the import's capacity-mode tree
 * with every leaf kickoff dropped, every one-member leaf pair cut (E1), and
 * only named patches applied, byte for byte and in the same output order.
 *
 * Point 1 and 2. For each slot of K = 2, 3, 4 the import's K-member leaf
 *   state is compared with X's slot transaction. Patches: nSequence 1, the
 *   outpoint (re-pointed to X's parent output, through the import's own
 *   patched parent), the stock's script (the import's or(KeyAgg, L&CSV) is
 *   recomputed here, then replaced by X's key-path-only stock key), and the
 *   channel scripts (the import's MuSig(member, host) is recomputed here,
 *   then replaced by X's KeyAgg(host, member)).
 *   Two import builds per configuration, both unpatched in their amounts:
 *   build B (the upper tree) takes an input mapping so that each dropped
 *   leaf kickoff spends exactly X's slot input; build A (one per stock
 *   value) takes the exact capacities and stock, and gives the leaf states.
 * Point 3. Mixed trees: solo and shared slots side by side where the
 *   import's split rule puts them; the layouts the import can reach at all
 *   are enumerated, and the distribution is compared.
 * Point 4. Several slots on one last transaction: the import's only
 *   multi-slot shape (the k^2 pseudo-Spilman leaf) is probed.
 * Mutations of X are caught: the stock's amount and script, the output
 *   order, a missing partner key, nSequence; and one import byte.
 *
 * usage: test_tree_solo_e2 [-v] */
#include "tree_test.h"
#include "superscalar/factory.h"

#include <secp256k1_musig.h>

static int VERBOSE;

/* ------------------------------------------------ an independent SHA-256 */

typedef struct { uint32_t h[8]; uint8_t b[64]; size_t n; uint64_t len; } sh_t;

static const uint32_t SK[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

#define ROR(x, r) (((x) >> (r)) | ((x) << (32 - (r))))

static void sh_block(sh_t *s, const uint8_t *p)
{
    uint32_t w[64], a, b, c, d, e, f, g, h, t1, t2;
    int i;
    for (i = 0; i < 16; i++)
        w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (i = 16; i < 64; i++)
        w[i] = (ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10)) + w[i - 7]
             + (ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 16];
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3]; e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
    for (i = 0; i < 64; i++) {
        t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + SK[i] + w[i];
        t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}

static void sh_init(sh_t *s)
{
    static const uint32_t iv[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                   0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(s->h, iv, sizeof iv);
    s->n = 0;
    s->len = 0;
}

static void sh_write(sh_t *s, const uint8_t *p, size_t n)
{
    s->len += n;
    while (n) {
        size_t k = 64 - s->n < n ? 64 - s->n : n;
        memcpy(s->b + s->n, p, k);
        s->n += k; p += k; n -= k;
        if (s->n == 64) { sh_block(s, s->b); s->n = 0; }
    }
}

static void sh_done(sh_t *s, uint8_t out[32])
{
    uint64_t bits = s->len * 8;
    uint8_t pad = 0x80, z = 0, l[8];
    int i;
    sh_write(s, &pad, 1);
    while (s->n != 56) sh_write(s, &z, 1);
    for (i = 0; i < 8; i++) l[i] = (uint8_t)(bits >> (56 - 8 * i));
    sh_write(s, l, 8);
    for (i = 0; i < 8; i++) {
        out[4 * i] = (uint8_t)(s->h[i] >> 24); out[4 * i + 1] = (uint8_t)(s->h[i] >> 16);
        out[4 * i + 2] = (uint8_t)(s->h[i] >> 8); out[4 * i + 3] = (uint8_t)s->h[i];
    }
}

static void sh(const uint8_t *p, size_t n, uint8_t out[32])
{
    sh_t s;
    sh_init(&s);
    sh_write(&s, p, n);
    sh_done(&s, out);
}

static void sh_d(const uint8_t *p, size_t n, uint8_t out[32])
{
    uint8_t t[32];
    sh(p, n, t);
    sh(t, 32, out);
}

static void sh_tagged_init(sh_t *s, const char *tag)
{
    uint8_t t[32];
    sh((const uint8_t *)tag, strlen(tag), t);
    sh_init(s);
    sh_write(s, t, 32);
    sh_write(s, t, 32);
}

static void le32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void le64(uint8_t *p, uint64_t v) { le32(p, (uint32_t)v); le32(p + 4, (uint32_t)(v >> 32)); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) | (uint64_t)rd32(p + 4) << 32; }

/* ----------------------------------------------------- keys and scripts */


/* ----------------------------------------------------- keys and scripts */

#define MAXM 70
static uint8_t HOST[33], MEM[MAXM][33], STK[MAXM][33], PAY[MAXM][34], ATTACKER[33];

/* MuSig2 KeyAgg over the keys in the given order (unsorted); the untweaked
 * x-only aggregate. The only code shared with the import. */
static void keyagg_internal(const uint8_t (*keys)[33], size_t n, uint8_t internal[32])
{
    secp256k1_context *ctx = test_ctx();
    secp256k1_pubkey pks[MAXM + 2];
    const secp256k1_pubkey *pp[MAXM + 2];
    secp256k1_xonly_pubkey agg;
    size_t i;
    if (n > MAXM + 2) abort();
    for (i = 0; i < n; i++) {
        if (!secp256k1_ec_pubkey_parse(ctx, &pks[i], keys[i], 33)) abort();
        pp[i] = &pks[i];
    }
    if (!secp256k1_musig_pubkey_agg(ctx, NULL, &agg, NULL, pp, n)) abort();
    if (!secp256k1_xonly_pubkey_serialize(ctx, internal, &agg)) abort();
}

/* P2TR of an x-only internal key: BIP 86 (merkle NULL) or with a script tree
 * root. The tagged hash is this file's own. */
static void p2tr(const uint8_t internal[32], const uint8_t *merkle, uint8_t spk[34])
{
    secp256k1_context *ctx = test_ctx();
    secp256k1_xonly_pubkey x, out;
    secp256k1_pubkey tw;
    uint8_t tweak[32];
    sh_t s;
    if (!secp256k1_xonly_pubkey_parse(ctx, &x, internal)) abort();
    sh_tagged_init(&s, "TapTweak");
    sh_write(&s, internal, 32);
    if (merkle) sh_write(&s, merkle, 32);
    sh_done(&s, tweak);
    if (!secp256k1_xonly_pubkey_tweak_add(ctx, &tw, &x, tweak)) abort();
    if (!secp256k1_xonly_pubkey_from_pubkey(ctx, &out, NULL, &tw)) abort();
    spk[0] = 0x51; spk[1] = 0x20;
    if (!secp256k1_xonly_pubkey_serialize(ctx, spk + 2, &out)) abort();
}

/* KeyAgg(host, keys[0..n)) key path: every X node, channel and stock. */
static void host_first_spk(const uint8_t (*keys)[33], size_t n, uint8_t spk[34])
{
    uint8_t list[MAXM + 1][33], in[32];
    size_t i;
    memcpy(list[0], HOST, 33);
    for (i = 0; i < n; i++) memcpy(list[i + 1], keys[i], 33);
    keyagg_internal((const uint8_t(*)[33])list, n + 1, in);
    p2tr(in, NULL, spk);
}

/* The member's stock keys for a slot (reservation 6: apart from its
 * factory key), host first, slot members in member order. */
static void stock_spk(uint32_t first, uint32_t K, uint8_t spk[34])
{
    host_first_spk((const uint8_t(*)[33])STK + first, K, spk);
}

/* The import's own rules, recomputed here for the patch checks:
 * - a DW leaf's channel: MuSig(member, host), member FIRST, key path;
 * - its L-stock: internal key KeyAgg(host, slot members), script tree of the
 *   one leaf "<csv> OP_CSV OP_DROP <host x-only> OP_CHECKSIG" (no poison). */
static void import_channel_rule(uint32_t member, uint8_t spk[34])
{
    uint8_t list[2][33], in[32];
    memcpy(list[0], MEM[member], 33);
    memcpy(list[1], HOST, 33);
    keyagg_internal((const uint8_t(*)[33])list, 2, in);
    p2tr(in, NULL, spk);
}

#define STOCK_CSV 144u
static void import_stock_rule(uint32_t first, uint32_t K, uint8_t spk[34])
{
    uint8_t list[MAXM + 1][33], in[32], script[64], leaf[32], v = 0xc0, len;
    size_t i, p = 0;
    sh_t s;
    memcpy(list[0], HOST, 33);
    for (i = 0; i < K; i++) memcpy(list[i + 1], MEM[first + i], 33);
    keyagg_internal((const uint8_t(*)[33])list, K + 1, in);
    /* 144 as a minimal CScriptNum: 0x90 has its sign bit, so 90 00. */
    script[p++] = 0x02; script[p++] = STOCK_CSV & 0xff; script[p++] = 0x00;
    script[p++] = 0xb2;                            /* OP_CHECKSEQUENCEVERIFY */
    script[p++] = 0x75;                            /* OP_DROP */
    script[p++] = 0x20;
    memcpy(script + p, HOST + 1, 32); p += 32;     /* x-only: the compressed key without its prefix */
    script[p++] = 0xac;                            /* OP_CHECKSIG */
    len = (uint8_t)p;
    sh_tagged_init(&s, "TapLeaf");
    sh_write(&s, &v, 1);
    sh_write(&s, &len, 1);
    sh_write(&s, script, p);
    sh_done(&s, leaf);                             /* one leaf: the merkle root is its hash */
    p2tr(in, leaf, spk);
}

static void make_keys(void)
{
    uint32_t i;
    char label[64];
    uint8_t pk[33];
    test_pub("host", HOST);
    for (i = 0; i < MAXM; i++) {
        snprintf(label, sizeof label, "member %u factory", i + 1);
        test_pub(label, MEM[i]);
        snprintf(label, sizeof label, "soloe2 member %u stock", i + 1);
        test_pub(label, STK[i]);
        snprintf(label, sizeof label, "member %u payout", i + 1);
        test_pub(label, pk);
        {
            uint8_t x[32];
            secp256k1_pubkey p;
            secp256k1_xonly_pubkey xo;
            if (!secp256k1_ec_pubkey_parse(test_ctx(), &p, pk, 33)
                || !secp256k1_xonly_pubkey_from_pubkey(test_ctx(), &xo, NULL, &p)
                || !secp256k1_xonly_pubkey_serialize(test_ctx(), x, &xo)) abort();
            p2tr(x, NULL, PAY[i]);                               /* BIP 86 of the payout key alone */
        }
    }
    test_pub("soloe2 attacker", ATTACKER);
}

/* ------------------------------------------- the rules X is built from */

static const uint8_t P2A[4] = {0x51, 0x02, 0x4e, 0x73};
#define ANCHOR 240u
#define DUST 546u

/* terms.md 4.2: one key-path input, k P2TR outputs and the anchor: 81 + 43 k
 * vbytes; fee ceil(R x vsize / 1000). Without the anchor: 68 + 43 k. */
static uint64_t fee_k(uint64_t R, uint32_t k) { return (R * (81 + 43 * (uint64_t)k) + 999) / 1000; }
static uint64_t fee_k_noanchor(uint64_t R, uint32_t k) { return (R * (68 + 43 * (uint64_t)k) + 999) / 1000; }
static uint64_t reserve_P(uint64_t R) { return (R * 125 + 999) / 1000 + ANCHOR; }

#define MAXNODES 200
#define MAXOUT 16
#define CH (-1)
#define ST (-2)

typedef struct {
    int parent;
    uint32_t parent_vout, depth;
    uint32_t first, count;            /* members under it */
    int slot;                         /* -1: an upper node; else the slot this node is */
    uint32_t entry;                   /* the level entry it was planned at */
    uint32_t k;                       /* outputs before the anchor */
    int child[MAXOUT];                /* node, CH (a solo or slot channel), ST (the stock) */
    uint32_t term_member[MAXOUT];
    uint64_t out_amount[MAXOUT];
    uint8_t out_script[MAXOUT][34];
    uint64_t anchor;
    uint32_t nsequence, locktime;
    uint64_t spent_amount;
    uint8_t spent_script[34];
    uint8_t spent_txid[32];
    uint32_t spent_vout;
    uint8_t tx[1024];
    size_t tx_len;
    uint8_t txid[32], sighash[32];
} xnode_t;

typedef struct { uint32_t first, K, entry; uint64_t stock; int node; } xslot_t;

typedef struct {
    uint32_t n;
    uint64_t R, cap[MAXM];
    const uint64_t *stocks;           /* slot j's stock: stocks[j % n_stocks] */
    uint32_t n_stocks;
    uint32_t n_nodes, D, n_slots, n_solo, n_upper;
    xnode_t node[MAXNODES];
    xslot_t slot[MAXM];
    uint64_t funding_amount;
    uint8_t funding_script[34], funding_txid[32];
    int err;
} xtree_t;

/* X's split rule for mixed trees. No spec exists (D-soloe2-3); this is the
 * rule assumed here, written from the shape table, not from the import:
 *   entry 2 (a pair level): m <= 2 is a slot of m; else the left part takes
 *     the largest even count of at most half the pairs, rounded down
 *     (2 floor(ceil(m/2) / 2)), the right part the rest;
 *   entry 3: m = 1 is a solo slot; else floor(m/2) and the rest;
 *   entry a >= 4: m <= a is a slot of m; else up to a parts, part j taking
 *     ceil(r / (a - j)).
 * A part of one member is a solo channel output on this node (S); a part of
 * K >= 2 that is a slot is a node holding K channels, then the stock. */
static int x_plan(xtree_t *t, const uint8_t *lv, uint32_t nlev, uint32_t first, uint32_t m, int parent, uint32_t pvout,
                  uint32_t depth)
{
    uint32_t e = lv[depth < nlev ? depth : nlev - 1], sizes[MAXOUT], k = 0, j, off = first;
    int idx, is_slot;
    xnode_t *nd;
    if (m < 2 || t->n_nodes >= MAXNODES || depth > 20) { t->err = 1; return -1; }
    is_slot = (e == 2 && m <= 2) || (e >= 4 && m <= e);
    idx = (int)t->n_nodes++;
    nd = &t->node[idx];
    memset(nd, 0, sizeof *nd);
    nd->parent = parent; nd->parent_vout = pvout; nd->depth = depth;
    nd->first = first; nd->count = m; nd->entry = e;
    nd->anchor = ANCHOR; nd->nsequence = 1; nd->locktime = 0;
    if (is_slot) {
        xslot_t *sl = &t->slot[t->n_slots];
        if (m + 1 > MAXOUT - 1) { t->err = 3; return -1; }
        nd->slot = (int)t->n_slots;
        sl->first = first; sl->K = m; sl->entry = e; sl->node = idx;
        sl->stock = t->stocks[t->n_slots % t->n_stocks];
        t->n_slots++;
        for (j = 0; j < m; j++) { nd->child[j] = CH; nd->term_member[j] = first + j; }
        nd->child[m] = ST;
        nd->k = m + 1;
        if (depth > t->D) t->D = depth;
        return idx;
    }
    nd->slot = -1;
    t->n_upper++;
    if (e == 2) {
        sizes[0] = 2 * (((m + 1) / 2) / 2);
        if (sizes[0] > m) sizes[0] = m;
        sizes[1] = m - sizes[0]; k = 2;
    } else if (e == 3) {
        sizes[0] = m / 2; sizes[1] = m - m / 2; k = 2;
    } else if (e >= 4 && e <= 15) {
        uint32_t r = m;
        while (r > 0 && k < e) { sizes[k] = (r + (e - k) - 1) / (e - k); r -= sizes[k]; k++; }
    } else {
        t->err = 2;
        return -1;
    }
    nd->k = k;
    for (j = 0; j < k; j++) {
        if (sizes[j] == 1) {
            t->node[idx].child[j] = CH;
            t->node[idx].term_member[j] = off;
            t->n_solo++;
            if (depth + 1 > t->D) t->D = depth + 1;
        } else {
            int c = x_plan(t, lv, nlev, off, sizes[j], idx, j, depth + 1);
            if (c < 0) return -1;
            t->node[idx].child[j] = c;
        }
        off += sizes[j];
    }
    return idx;
}

static void x_scripts(xtree_t *t)
{
    uint32_t i, j;
    for (i = 0; i < t->n_nodes; i++)
        host_first_spk((const uint8_t(*)[33])MEM + t->node[i].first, t->node[i].count, t->node[i].spent_script);
    for (i = 0; i < t->n_nodes; i++) {
        xnode_t *nd = &t->node[i];
        for (j = 0; j < nd->k; j++) {
            if (nd->child[j] == CH) host_first_spk((const uint8_t(*)[33])MEM + nd->term_member[j], 1, nd->out_script[j]);
            else if (nd->child[j] == ST) stock_spk(nd->first, nd->count, nd->out_script[j]);
            else memcpy(nd->out_script[j], t->node[nd->child[j]].spent_script, 34);
        }
    }
}

/* Bottom-up: a channel output is c, a stock output its slot's stock; every
 * node's input is its outputs + fee(k) + 240 (one rule for both kinds). */
static void x_amounts(xtree_t *t)
{
    int i;
    uint32_t j;
    for (i = (int)t->n_nodes - 1; i >= 0; i--) {
        xnode_t *nd = &t->node[i];
        uint64_t sum = 0;
        for (j = 0; j < nd->k; j++) {
            if (nd->child[j] == CH) nd->out_amount[j] = t->cap[nd->term_member[j]];
            else if (nd->child[j] == ST) nd->out_amount[j] = t->slot[nd->slot].stock;
            else nd->out_amount[j] = t->node[nd->child[j]].spent_amount;
            sum += nd->out_amount[j];
        }
        nd->spent_amount = sum + fee_k(t->R, nd->k) + nd->anchor;
    }
}

/* BIP 341, SIGHASH_DEFAULT, key path, one input, no annex. */
static void sighash1(const uint8_t *tx, size_t len, size_t out_at, uint64_t amount, const uint8_t script[34],
                     uint8_t out[32])
{
    sh_t s;
    uint8_t h[32], b[9], z = 0;
    sh_tagged_init(&s, "TapSighash");
    sh_write(&s, &z, 1);
    sh_write(&s, &z, 1);
    sh_write(&s, tx, 4);
    sh_write(&s, tx + len - 4, 4);
    sh(tx + 5, 36, h); sh_write(&s, h, 32);
    le64(b, amount); sh(b, 8, h); sh_write(&s, h, 32);
    b[0] = 34;
    {
        sh_t x;
        sh_init(&x); sh_write(&x, b, 1); sh_write(&x, script, 34); sh_done(&x, h);
    }
    sh_write(&s, h, 32);
    sh(tx + 42, 4, h); sh_write(&s, h, 32);
    sh(tx + out_at, len - 4 - out_at, h); sh_write(&s, h, 32);
    sh_write(&s, &z, 1);
    le32(b, 0); sh_write(&s, b, 4);
    sh_done(&s, out);
}

static size_t ser_tx(uint8_t *p, const uint8_t txid[32], uint32_t vout, uint32_t seq, uint32_t n_out,
                     const uint64_t *amt, const uint8_t (*scr)[34], uint64_t anchor, uint32_t locktime, size_t *out_at)
{
    size_t i;
    uint32_t o;
    le32(p, 3); i = 4;
    p[i++] = 1;
    memcpy(p + i, txid, 32); i += 32;
    le32(p + i, vout); i += 4;
    p[i++] = 0;
    le32(p + i, seq); i += 4;
    p[i++] = (uint8_t)(n_out + 1);
    *out_at = i;
    for (o = 0; o < n_out; o++) {
        le64(p + i, amt[o]); i += 8;
        p[i++] = 34;
        memcpy(p + i, scr[o], 34); i += 34;
    }
    le64(p + i, anchor); i += 8;
    p[i++] = 4;
    memcpy(p + i, P2A, 4); i += 4;
    le32(p + i, locktime); i += 4;
    return i;
}

static void x_serialise(xtree_t *t)
{
    uint32_t i;
    for (i = 0; i < t->n_nodes; i++) {
        xnode_t *nd = &t->node[i];
        size_t out_at;
        if (nd->parent < 0) { memcpy(nd->spent_txid, t->funding_txid, 32); nd->spent_vout = 0; }
        else { memcpy(nd->spent_txid, t->node[nd->parent].txid, 32); nd->spent_vout = nd->parent_vout; }
        nd->tx_len = ser_tx(nd->tx, nd->spent_txid, nd->spent_vout, nd->nsequence, nd->k, nd->out_amount,
                            (const uint8_t(*)[34])nd->out_script, nd->anchor, nd->locktime, &out_at);
        sh_d(nd->tx, nd->tx_len, nd->txid);
        sighash1(nd->tx, nd->tx_len, out_at, nd->spent_amount, nd->spent_script, nd->sighash);
    }
}

/* Mutations of X, on the first slot node whose slot has K >= 2 (or a given
 * slot). Applied between sizing and serialising, then re-sized upward where
 * the mutation changes an input. */
enum { M_NONE, M_STOCK_PLUS1, M_STOCK_MOVE, M_STOCK_KEY, M_STOCK_ORDER, M_ORDER_STOCK, M_ORDER_CHAN, M_MISSING_KEY,
       M_NSEQ };
typedef struct { int kind; int node; } mut_t;

static void x_resize(xtree_t *t)
{
    int i;
    uint32_t j;
    for (i = (int)t->n_nodes - 1; i >= 0; i--) {
        xnode_t *nd = &t->node[i];
        uint64_t sum = 0;
        for (j = 0; j < nd->k; j++) {
            if (nd->child[j] >= 0) nd->out_amount[j] = t->node[nd->child[j]].spent_amount;
            sum += nd->out_amount[j];
        }
        nd->spent_amount = sum + fee_k(t->R, nd->k) + nd->anchor;
    }
}

static int x_build(xtree_t *t, uint32_t n, const uint8_t *lv, uint32_t nlev, uint64_t R, const uint64_t *cap,
                   const uint64_t *stocks, uint32_t n_stocks, mut_t *mu)
{
    uint32_t i;
    memset(t, 0, sizeof *t);
    t->n = n; t->R = R; t->stocks = stocks; t->n_stocks = n_stocks;
    for (i = 0; i < n; i++) t->cap[i] = cap[i];
    sh((const uint8_t *)"soloe2 funding", 14, t->funding_txid);
    if (x_plan(t, lv, nlev, 0, n, -1, 0, 0) < 0 || t->err) return 0;
    x_scripts(t);
    x_amounts(t);
    if (mu && mu->kind != M_NONE) {
        int L = -1;
        xnode_t *nd;
        uint32_t K;
        for (i = 0; i < t->n_nodes && L < 0; i++)
            if (t->node[i].slot >= 0) L = (int)i;
        if (L < 0) abort();
        mu->node = L;
        nd = &t->node[L];
        K = nd->count;
        switch (mu->kind) {
        case M_STOCK_PLUS1: nd->out_amount[K] += 1; x_resize(t); break;              /* every ancestor grows */
        case M_STOCK_MOVE: nd->out_amount[K] -= 1; nd->out_amount[0] += 1; break;      /* input unchanged */
        case M_STOCK_KEY: {
            uint8_t ks[MAXM][33];
            memcpy(ks, STK[nd->first], 33);
            for (i = 1; i < K; i++) memcpy(ks[i], STK[nd->first + i], 33);
            memcpy(ks[K - 1], ATTACKER, 33);                                           /* the last partner's stock key */
            host_first_spk((const uint8_t(*)[33])ks, K, nd->out_script[K]);
            break;
        }
        case M_STOCK_ORDER: {                                                          /* stock keys in reverse order */
            uint8_t ks[MAXM][33];
            for (i = 0; i < K; i++) memcpy(ks[i], STK[nd->first + K - 1 - i], 33);
            host_first_spk((const uint8_t(*)[33])ks, K, nd->out_script[K]);
            break;
        }
        case M_ORDER_STOCK: {                                                          /* stock before the last channel */
            uint8_t s[34];
            uint64_t a = nd->out_amount[K - 1];
            memcpy(s, nd->out_script[K - 1], 34);
            memcpy(nd->out_script[K - 1], nd->out_script[K], 34); nd->out_amount[K - 1] = nd->out_amount[K];
            memcpy(nd->out_script[K], s, 34); nd->out_amount[K] = a;
            break;
        }
        case M_ORDER_CHAN: {
            uint8_t s[34];
            uint64_t a = nd->out_amount[0];
            memcpy(s, nd->out_script[0], 34);
            memcpy(nd->out_script[0], nd->out_script[1], 34); nd->out_amount[0] = nd->out_amount[1];
            memcpy(nd->out_script[1], s, 34); nd->out_amount[1] = a;
            break;
        }
        case M_MISSING_KEY: {
            /* The slot's last member's key is left out of the slot's own key
             * (the parent's output into it, and the stock). */
            host_first_spk((const uint8_t(*)[33])MEM + nd->first, K - 1, nd->spent_script);
            stock_spk(nd->first, K - 1, nd->out_script[K]);
            if (nd->parent >= 0) memcpy(t->node[nd->parent].out_script[nd->parent_vout], nd->spent_script, 34);
            break;
        }
        case M_NSEQ: nd->nsequence = 0xfffffffeu; break;
        default: break;
        }
    }
    t->funding_amount = t->node[0].spent_amount;
    memcpy(t->funding_script, t->node[0].spent_script, 34);
    x_serialise(t);
    return 1;
}

/* X's distribution (no spec, D-soloe2-4): each member c, plus its slot's
 * stock share (floor(stock / K), the remainder to the slot's first member;
 * a solo member none), plus an equal share of the rest (budget - sum c -
 * sum stocks), its remainder to the first member; budget = funding -
 * fee(n) - 240; P2A last, nSequence 0xFFFFFFFE, lock time E. */
static size_t x_distribution(const xtree_t *t, uint32_t E, uint8_t *tx, uint8_t txid[32])
{
    uint64_t amt[MAXM], sum = 0, budget, per, rem;
    uint32_t i, j;
    size_t len, out_at;
    for (i = 0; i < t->n; i++) { amt[i] = t->cap[i]; sum += t->cap[i]; }
    for (j = 0; j < t->n_slots; j++) {
        const xslot_t *sl = &t->slot[j];
        for (i = 0; i < sl->K; i++) amt[sl->first + i] += sl->stock / sl->K + (i == 0 ? sl->stock % sl->K : 0);
        sum += sl->stock;
    }
    budget = t->funding_amount - fee_k(t->R, t->n) - ANCHOR;
    if (budget < sum) abort();
    per = (budget - sum) / t->n;
    rem = (budget - sum) - per * t->n;
    for (i = 0; i < t->n; i++) amt[i] += per + (i == 0 ? rem : 0);
    len = ser_tx(tx, t->funding_txid, 0, 0xfffffffeu, t->n, amt, (const uint8_t(*)[34])PAY, ANCHOR, E, &out_at);
    sh_d(tx, len, txid);
    return len;
}

/* --------------------------------------------------------- the import */

/* The import in signing-round.md 13's order (as core/tree/import), D2 (end
 * height 0), capacity mode, DW leaves (the last level entry 2 or >= 4).
 * NULL when the import refuses. */
static factory_t *imp_build(uint32_t n, const uint8_t *lv, uint32_t nlev, uint32_t D, uint64_t R, const uint64_t *capp,
                            uint64_t stock, const uint8_t txid[32], uint64_t amount, const uint8_t script[34],
                            uint64_t *need)
{
    secp256k1_pubkey pks[MAXM + 1];
    factory_t *f = calloc(1, sizeof *f);
    uint32_t i;
    int ok = 0;
    if (!f) abort();
    if (!secp256k1_ec_pubkey_parse(test_ctx(), &pks[0], HOST, 33)) abort();
    for (i = 0; i < n; i++)
        if (!secp256k1_ec_pubkey_parse(test_ctx(), &pks[i + 1], MEM[i], 33)) abort();
    factory_init_from_pubkeys(f, test_ctx(), pks, n + 1, GZ_TREE_SLICE1_STEP, GZ_TREE_SLICE1_STATES);
    if (!f->nodes || !f->pubkeys) abort();
    *need = 0;
    if (!factory_set_level_arity(f, lv, nlev)) goto done;
    factory_set_static_near_root(f, D);
    factory_set_ps_subfactory_arity(f, 1);
    factory_set_l_stock_csv(f, STOCK_CSV);
    if (!factory_set_placement_mode(f, PLACEMENT_SEQUENTIAL)) goto done;
    f->use_tree_anchor = 1;
    f->use_hashlock_poison = 0;
    f->tree_fee_rate = R;
    f->build_quiet = 1;
    f->cltv_timeout = 0;
    if (!factory_set_member_capacities(f, capp, n)) goto done;
    if (!factory_set_leaf_stock(f, stock)) goto done;
    if (!factory_capacity_funding_amount(f, need)) goto done;
    {
        uint8_t own[34];
        if (!script) {                                   /* the layout search: the import's own funding script */
            if (!factory_compute_funding_spk(f, own)) goto done;
            script = own;
        }
        if (!factory_set_funding(f, txid, 0, amount ? amount : *need, script, 34)) goto done;
    }
    if (!factory_build_tree(f)) goto done;
    if (!factory_check_tree_fees(f, NULL, 0)) goto done;
    ok = 1;
done:
    if (!ok) { factory_free(f); free(f); return NULL; }
    return f;
}

static void imp_free(factory_t *f) { if (f) { factory_free(f); free(f); } }

/* The import's slot leaf: the 2-member DW leaf (setup_leaf_outputs) carries
 * the anchor; every other K >= 2 leaf is the n-way leaf, which does not. */
static int imp_leaf_anchored(const xslot_t *sl) { return sl->entry == 2 && sl->K == 2; }

/* Build B's input mapping. Solo: E1's c' = c - S_B - fee(1) - fee(2) - 480.
 * Slot: the first member's capacity absorbs the difference so the leaf
 * kickoff's input is exactly X's slot input:
 *   sum caps = X_in - (fee(1) + 240) - leaf state cost - S_B. */
#define S_B DUST
static uint64_t imp_state_cost(uint64_t R, const xslot_t *sl)
{
    return imp_leaf_anchored(sl) ? fee_k(R, sl->K + 1) + ANCHOR : fee_k_noanchor(R, sl->K + 1);
}

static int map_b(const xtree_t *x, uint64_t *capp)
{
    uint32_t i, j;
    for (i = 0; i < x->n; i++) capp[i] = x->cap[i] - S_B - fee_k(x->R, 1) - fee_k(x->R, 2) - 2 * ANCHOR;
    for (j = 0; j < x->n_slots; j++) {
        const xslot_t *sl = &x->slot[j];
        uint64_t sum = 0, want = x->node[sl->node].spent_amount - (fee_k(x->R, 1) + ANCHOR) - imp_state_cost(x->R, sl) - S_B;
        for (i = 0; i < sl->K; i++) { capp[sl->first + i] = x->cap[sl->first + i]; sum += x->cap[sl->first + i]; }
        if (want < sum - x->cap[sl->first] + DUST) return 0;
        capp[sl->first] = want - (sum - x->cap[sl->first]);
    }
    return 1;
}

/* Build A for one stock value: every member's exact capacity and the stock.
 * Only A's slot leaf states are compared; its upper tree (larger by one leaf
 * kickoff per slot, and by each solo leaf's pair and stock) is not. */
static void map_a(const xtree_t *x, uint64_t stock, uint64_t *capp)
{
    uint32_t i;
    (void)stock;
    for (i = 0; i < x->n; i++) capp[i] = x->cap[i];
}

/* ------------------------------------------- the cut, patch and compare */

enum { F_OK, F_SHAPE, F_SLOT, F_COUNT, F_LINK, F_SIGNERS, F_SPENT, F_LEN, F_VERSION, F_OUTPOINT, F_NSEQ, F_NOUT,
       F_AMOUNT, F_SCRIPT, F_LOCKTIME, F_FEE, F_TXID, F_SIGHASH, F_FUNDING, F_DIST, F_RULE };
static const char *FNAME[] = {"ok", "shape", "slot", "count", "link", "signers", "spent", "length", "version",
                              "outpoint", "nsequence", "n_out", "amount", "script", "locktime", "fee", "txid",
                              "sighash", "funding", "distribution", "import rule"};

typedef struct {
    int field, node, out;
    uint32_t kept, dropped;
    /* n-way diagnostics: after the patches, outputs 0..K agree; and the
     * import's input minus X's */
    int prefix_equal;
    int64_t in_diff;
} cmp_t;

static int cmp_fail(cmp_t *r, int field, int node, int out) { r->field = field; r->node = node; r->out = out; return 0; }

static int cmp_tx(cmp_t *r, int node, const uint8_t *a, size_t al, uint64_t a_in, const uint8_t *b, size_t bl, uint64_t b_in,
                  uint64_t R)
{
    size_t i, oa = 47, ob = 47;
    uint32_t na, nb, o;
    uint64_t sa = 0, sb = 0;
    if (rd32(a) != rd32(b) || rd32(a) != 3) return cmp_fail(r, F_VERSION, node, -1);
    if (memcmp(a + 5, b + 5, 36)) return cmp_fail(r, F_OUTPOINT, node, -1);
    if (rd32(a + 42) != rd32(b + 42)) return cmp_fail(r, F_NSEQ, node, -1);
    na = a[46]; nb = b[46];
    if (na != nb) return cmp_fail(r, F_NOUT, node, -1);
    for (o = 0; o < na; o++) {
        uint64_t va = rd64(a + oa), vb = rd64(b + ob);
        size_t la = a[oa + 8], lb = b[ob + 8];
        if (va != vb) return cmp_fail(r, F_AMOUNT, node, (int)o);
        if (la != lb || memcmp(a + oa + 9, b + ob + 9, la)) return cmp_fail(r, F_SCRIPT, node, (int)o);
        sa += va; sb += vb;
        oa += 9 + la; ob += 9 + lb;
    }
    if (oa + 4 != al || ob + 4 != bl) return cmp_fail(r, F_LEN, node, -1);
    if (rd32(a + oa) != rd32(b + ob)) return cmp_fail(r, F_LOCKTIME, node, -1);
    if (a_in != b_in || a_in - sa != b_in - sb || a_in - sa != (R * (al + 17) + 999) / 1000)
        return cmp_fail(r, F_FEE, node, -1);
    for (i = 0; i < al; i++)
        if (a[i] != b[i]) return cmp_fail(r, F_LEN, node, (int)i);
    return 1;
}

static int is_leaf_kickoff(const factory_node_t *nd) { return nd->type == NODE_KICKOFF && !nd->is_static_only; }

/* Signers: the host, then members first.. first + count - 1 (participant
 * index = member + 1). */
static int signers_are(const factory_node_t *nd, uint32_t first, uint32_t count)
{
    size_t k;
    if (nd->n_signers != 1 + count || nd->signer_indices[0] != 0) return 0;
    for (k = 1; k < nd->n_signers; k++)
        if (nd->signer_indices[k] != first + k) return 0;
    return 1;
}

/* Build B against X's upper tree. Every leaf kickoff and leaf state is
 * dropped; each dropped kickoff must spend exactly X's output in that
 * position: a solo channel (E1) or a slot's input (script and amount).
 * Kept nodes are patched (outpoint, nSequence 1) top-down and compared.
 * xpat[x node] gets the patched txid of the import node mapped to it. */
static uint8_t XPAT[MAXNODES][32];
static int cut_compare_b(const factory_t *f, const xtree_t *x, cmp_t *r)
{
    static int xmap[4096];
    static uint8_t imp_txid[4096][32], pat_txid[4096][32];
    size_t i, kept = 0, dropped_ko = 0;
    memset(r, 0, sizeof *r);
    r->node = -1; r->out = -1;
    if (f->n_nodes > 4096 || f->n_nodes < 1) return cmp_fail(r, F_SHAPE, -1, -1);
    if (f->funding_amount_sats != x->funding_amount || f->nodes[0].input_amount != x->funding_amount
        || memcmp(f->nodes[0].spending_spk, x->funding_script, 34))
        return cmp_fail(r, F_FUNDING, -1, -1);
    for (i = 0; i < f->n_nodes; i++) {
        const factory_node_t *nd = &f->nodes[i];
        xmap[i] = -1;
        sh_d(nd->unsigned_tx.data, nd->unsigned_tx.len, imp_txid[i]);
        if (nd->type == NODE_KICKOFF && nd->is_static_only) {
            int xi;
            if (nd->parent_index < 0) xi = 0;
            else {
                int xp = xmap[nd->parent_index];
                if (xp < 0 || nd->parent_vout >= x->node[xp].k) return cmp_fail(r, F_SHAPE, -1, (int)i);
                xi = x->node[xp].child[nd->parent_vout];
            }
            if (xi < 0 || x->node[xi].slot >= 0) return cmp_fail(r, F_SHAPE, xi, (int)i);
            xmap[i] = xi;
            kept++;
            continue;
        }
        if (is_leaf_kickoff(nd)) {
            uint32_t K = (uint32_t)nd->n_signers - 1, first = nd->signer_indices[1] - 1;
            if (nd->n_signers < 2 || !signers_are(nd, first, K)) return cmp_fail(r, F_SHAPE, -1, (int)i);
            if (nd->parent_index < 0) {
                /* The whole tree is one slot. */
                if (x->node[0].slot < 0 || x->node[0].first != first || x->node[0].count != K
                    || memcmp(nd->spending_spk, x->node[0].spent_script, 34) || nd->input_amount != x->node[0].spent_amount)
                    return cmp_fail(r, F_SLOT, 0, -1);
            } else {
                const factory_node_t *p = &f->nodes[nd->parent_index];
                int xp = xmap[nd->parent_index];
                uint32_t o = nd->parent_vout;
                if (xp < 0 || o >= x->node[xp].k) return cmp_fail(r, F_SHAPE, -1, (int)i);
                if (K == 1) {
                    if (x->node[xp].child[o] != CH || x->node[xp].term_member[o] != first || nd->spending_spk_len != 34
                        || memcmp(nd->spending_spk, x->node[xp].out_script[o], 34)
                        || nd->input_amount != x->node[xp].out_amount[o] || p->outputs[o].amount_sats != nd->input_amount)
                        return cmp_fail(r, F_SLOT, xp, (int)o);
                } else {
                    int c = x->node[xp].child[o];
                    if (c < 0 || x->node[c].slot < 0 || x->node[c].first != first || x->node[c].count != K
                        || nd->spending_spk_len != 34 || memcmp(nd->spending_spk, x->node[xp].out_script[o], 34)
                        || memcmp(nd->spending_spk, x->node[c].spent_script, 34)
                        || nd->input_amount != x->node[xp].out_amount[o] || nd->input_amount != x->node[c].spent_amount
                        || p->outputs[o].amount_sats != nd->input_amount)
                        return cmp_fail(r, F_SLOT, xp, (int)o);
                }
            }
            dropped_ko++;
        } else if (nd->type != NODE_STATE || nd->parent_index < 0 || !is_leaf_kickoff(&f->nodes[nd->parent_index])
                   || nd->n_signers != f->nodes[nd->parent_index].n_signers) {
            return cmp_fail(r, F_SHAPE, -1, (int)i);
        }
    }
    r->kept = (uint32_t)kept; r->dropped = (uint32_t)dropped_ko;
    if (kept != x->n_upper || dropped_ko != x->n_slots + x->n_solo) return cmp_fail(r, F_COUNT, -1, -1);
    for (i = 0; i < f->n_nodes; i++) {
        const factory_node_t *nd = &f->nodes[i];
        const xnode_t *sn;
        uint8_t tx[1024], sig[32];
        size_t len = nd->unsigned_tx.len;
        int sp = xmap[i];
        if (sp < 0) continue;
        sn = &x->node[sp];
        if (len > sizeof tx || len < 51 || nd->unsigned_tx.data[4] != 1 || nd->unsigned_tx.data[41] != 0)
            return cmp_fail(r, F_LEN, sp, -1);
        memcpy(tx, nd->unsigned_tx.data, len);
        if (nd->parent_index < 0) {
            if (sn->parent != -1 || memcmp(tx + 5, x->funding_txid, 32) || rd32(tx + 37) != 0)
                return cmp_fail(r, F_LINK, sp, -1);
        } else {
            if (xmap[nd->parent_index] != sn->parent || nd->parent_vout != sn->parent_vout
                || memcmp(tx + 5, imp_txid[nd->parent_index], 32) || rd32(tx + 37) != nd->parent_vout)
                return cmp_fail(r, F_LINK, sp, -1);
            memcpy(tx + 5, pat_txid[nd->parent_index], 32);
        }
        le32(tx + 42, 1);
        sh_d(tx, len, pat_txid[i]);
        memcpy(XPAT[sp], pat_txid[i], 32);
        if (!signers_are(nd, sn->first, sn->count)) return cmp_fail(r, F_SIGNERS, sp, -1);
        if (nd->input_amount != sn->spent_amount || nd->spending_spk_len != 34 || memcmp(nd->spending_spk, sn->spent_script, 34))
            return cmp_fail(r, F_SPENT, sp, -1);
        if (!cmp_tx(r, sp, tx, len, nd->input_amount, sn->tx, sn->tx_len, sn->spent_amount, x->R)) return 0;
        if (len != sn->tx_len || memcmp(tx, sn->tx, len)) return cmp_fail(r, F_LEN, sp, -1);
        if (memcmp(pat_txid[i], sn->txid, 32)) return cmp_fail(r, F_TXID, sp, -1);
        sighash1(tx, len, 47, nd->input_amount, nd->spending_spk, sig);
        if (memcmp(sig, sn->sighash, 32)) return cmp_fail(r, F_SIGHASH, sp, -1);
    }
    return 1;
}

/* Build A's leaf state for slot j against X's slot transaction. Patches, in
 * order, each checked against the import's own rule first:
 *   P1 the outpoint: the import's own link to its leaf kickoff is checked,
 *      then replaced by X's parent output (the parent's txid as build B
 *      patched it; the funding outpoint for a whole-tree slot);
 *   P2 nSequence 1;
 *   P3 outputs 0..K-1: MuSig(member, host) checked, replaced by KeyAgg(host,
 *      member);
 *   P4 output K: the L-stock or(KeyAgg(host, slot), L&CSV 144) checked,
 *      replaced by KeyAgg(host, the slot's stock keys), key path only. */
static int slot_compare_a(const factory_t *f, const xtree_t *x, uint32_t j, cmp_t *r)
{
    const xslot_t *sl = &x->slot[j];
    const xnode_t *sn = &x->node[sl->node];
    const factory_node_t *ko = NULL, *st = NULL;
    uint8_t tx[1024], ko_txid[32], txid[32], sig[32];
    size_t i, len, oa;
    uint32_t o, K = sl->K, nout;
    memset(r, 0, sizeof *r);
    r->node = sl->node; r->out = -1;
    for (i = 0; i < f->n_nodes; i++)
        if (is_leaf_kickoff(&f->nodes[i]) && f->nodes[i].n_signers == K + 1 && f->nodes[i].signer_indices[1] == sl->first + 1) {
            ko = &f->nodes[i];
            if (i + 1 < f->n_nodes && f->nodes[i + 1].parent_index == (int)i) st = &f->nodes[i + 1];
            break;
        }
    if (!ko || !st || st->type != NODE_STATE) return cmp_fail(r, F_SHAPE, sl->node, -1);
    if (!signers_are(ko, sl->first, K) || !signers_are(st, sl->first, K)) return cmp_fail(r, F_SIGNERS, sl->node, -1);
    /* The slot's own key: the leaf state spends KeyAgg(host, slot members),
     * the import's own key; X's slot input script must be that. */
    if (st->spending_spk_len != 34 || memcmp(st->spending_spk, sn->spent_script, 34) || memcmp(ko->spending_spk, sn->spent_script, 34))
        return cmp_fail(r, F_SPENT, sl->node, -1);
    len = st->unsigned_tx.len;
    if (len > sizeof tx || len < 51 || st->unsigned_tx.data[4] != 1 || st->unsigned_tx.data[41] != 0)
        return cmp_fail(r, F_LEN, sl->node, -1);
    memcpy(tx, st->unsigned_tx.data, len);
    sh_d(ko->unsigned_tx.data, ko->unsigned_tx.len, ko_txid);
    if (memcmp(tx + 5, ko_txid, 32) || rd32(tx + 37) != 0) return cmp_fail(r, F_LINK, sl->node, -1);
    /* P1 */
    if (sn->parent < 0) { memcpy(tx + 5, x->funding_txid, 32); le32(tx + 37, 0); }
    else { memcpy(tx + 5, XPAT[sn->parent], 32); le32(tx + 37, sn->parent_vout); }
    /* P2 */
    le32(tx + 42, 1);
    /* P3, P4 */
    nout = tx[46];
    if (nout < K + 1) return cmp_fail(r, F_NOUT, sl->node, -1);
    for (o = 0, oa = 47; o <= K; o++, oa += 43) {
        uint8_t want_imp[34], want_x[34];
        if (tx[oa + 8] != 34) return cmp_fail(r, F_SCRIPT, sl->node, (int)o);
        if (o < K) {
            import_channel_rule(sl->first + o, want_imp);
            host_first_spk((const uint8_t(*)[33])MEM + sl->first + o, 1, want_x);
        } else {
            import_stock_rule(sl->first, K, want_imp);
            stock_spk(sl->first, K, want_x);
        }
        if (memcmp(tx + oa + 9, want_imp, 34)) return cmp_fail(r, F_RULE, sl->node, (int)o);
        memcpy(tx + oa + 9, want_x, 34);
    }
    /* Diagnostics for a failing shape: outputs 0..K after the patches. */
    r->prefix_equal = 1;
    for (o = 0, oa = 47; o <= K; o++, oa += 43)
        if (memcmp(tx + oa, sn->tx + oa, 43)) r->prefix_equal = 0;
    r->in_diff = (int64_t)st->input_amount - (int64_t)sn->spent_amount;
    if (!cmp_tx(r, sl->node, tx, len, st->input_amount, sn->tx, sn->tx_len, sn->spent_amount, x->R)) return 0;
    if (len != sn->tx_len || memcmp(tx, sn->tx, len)) return cmp_fail(r, F_LEN, sl->node, -1);
    sh_d(tx, len, txid);
    if (memcmp(txid, sn->txid, 32)) return cmp_fail(r, F_TXID, sl->node, -1);
    sighash1(tx, len, 47, st->input_amount, st->spending_spk, sig);
    if (memcmp(sig, sn->sighash, 32)) return cmp_fail(r, F_SIGHASH, sl->node, -1);
    return 1;
}

/* The import's capacity distribution (factory_compute_distribution_outputs_
 * balanced, no client amounts), payout scripts in place of factory-key
 * scripts, lock time E, against X's. */
static int dist_compare(factory_t *f, const xtree_t *x, uint32_t E, cmp_t *r)
{
    tx_output_t outs[MAXM];
    uint8_t stx[4096], stxid[32], itxid[32];
    size_t slen, i;
    if (factory_compute_distribution_outputs_balanced(f, outs, x->n, factory_distribution_fee(f, x->n), NULL, 0) != x->n)
        return cmp_fail(r, F_DIST, -1, -1);
    for (i = 0; i < x->n; i++) { memcpy(outs[i].script_pubkey, PAY[i], 34); outs[i].script_pubkey_len = 34; }
    if (!factory_build_distribution_tx_unsigned(f, outs, x->n, E)) return cmp_fail(r, F_DIST, -1, -1);
    slen = x_distribution(x, E, stx, stxid);
    sh_d(f->dist_unsigned_tx.data, f->dist_unsigned_tx.len, itxid);
    if (f->dist_unsigned_tx.len != slen || memcmp(f->dist_unsigned_tx.data, stx, slen)) {
        for (i = 0; i < x->n && f->dist_unsigned_tx.len == slen; i++)
            if (memcmp(f->dist_unsigned_tx.data + 47 + 43 * i, stx + 47 + 43 * i, 43)) return cmp_fail(r, F_DIST, -1, (int)i);
        return cmp_fail(r, F_DIST, -1, -1);
    }
    if (memcmp(itxid, stxid, 32)) return cmp_fail(r, F_DIST, -1, -2);
    return 1;
}

/* ------------------------------------------------------ points 1 to 3 */

typedef struct { const char *name; uint8_t lv[4]; uint32_t nlev; uint32_t n; } shape_t;
/* Anchored K = 2 slots (a pair level last): all shared when n is even, mixed
 * (pairs and solo channels) when the split leaves singles. */
static const shape_t PAIRS[] = {
    {"[2]", {2}, 1, 4},        {"[2]", {2}, 1, 8},         {"[4,2]", {4, 2}, 2, 8},   {"[3,2]", {3, 2}, 2, 8},
    {"[2]", {2}, 1, 23},       {"[8,2]", {8, 2}, 2, 23},   {"[4,2]", {4, 2}, 2, 23},  {"[2]", {2}, 1, 64},
    {"[4,2]", {4, 2}, 2, 64},  {"[4,4,2]", {4, 4, 2}, 3, 64}, {"[8,2]", {8, 2}, 2, 64}, {"[2]", {2}, 1, 3},
    /* mixed: pairs beside solo channels on one wide node (layouts 2111111,
     * 22211; 8 pairs and 7 solo channels on the root; and at 64) */
    {"[7,2]", {7, 2}, 2, 8},   {"[5,2]", {5, 2}, 2, 8},    {"[15,2]", {15, 2}, 2, 23}, {"[15,2]", {15, 2}, 2, 64},
};
/* n-way slots (a level entry >= 4 last): K = 2, 3, 4. */
static const shape_t NWAY[] = {
    {"[4]", {4}, 1, 4},        {"[4]", {4}, 1, 8},         {"[2,4]", {2, 4}, 2, 8},   {"[8,4]", {8, 4}, 2, 23},
    {"[6,4]", {6, 4}, 2, 23},  {"[4,4,4]", {4, 4, 4}, 3, 64}, {"[7,4]", {7, 4}, 2, 64}, {"[8,3]", {8, 3}, 2, 23},
};
static const uint64_t RATES[] = {100, 1000, 10000};
static const uint64_t STOCK_600[] = {600}, STOCK_50K[] = {50000}, STOCK_200K[] = {200000};
static const uint64_t STOCK_MIX[] = {600, 50000, 200000, 777};
typedef struct { const char *name; const uint64_t *v; uint32_t n; } stocks_t;
static const stocks_t STOCKS[] = {
    {"600", STOCK_600, 1}, {"50000", STOCK_50K, 1}, {"200000", STOCK_200K, 1}, {"mixed 600/50000/200000/777", STOCK_MIX, 4},
};
#define E_HEIGHT 290180u

static xtree_t XT;
static struct {
    uint32_t configs, upper_txs, slot_pass[5], slot_fail[5], solo, mixed_trees, dist_same, dist_differ, dist_skipped;
    uint32_t nway_prefix_equal, nway_fail_nout;
} TOT;

static void caps_for(uint32_t n, uint64_t R, int uneven, uint64_t *cap)
{
    uint32_t i;
    for (i = 0; i < n; i++) cap[i] = 100000 + reserve_P(R) + (uneven ? 7919ull * i + (i % 3) * 13 : 0);
}

/* One configuration. want_anchored: every K >= 2 slot must match (1) or every
 * one must fail exactly at the anchor (0). */
static void run_one(const shape_t *s, uint64_t R, int uneven, const stocks_t *sk, int want_anchored)
{
    uint64_t cap[MAXM], capp[MAXM], need, done_stock[8];
    uint32_t i, j, n_done = 0;
    factory_t *fb;
    cmp_t r;
    int ok_b;
    caps_for(s->n, R, uneven, cap);
    if (!x_build(&XT, s->n, s->lv, s->nlev, R, cap, sk->v, sk->n, NULL)) {
        CHECK(0);
        printf("X refused: n %u %s\n", s->n, s->name);
        return;
    }
    /* X's own invariants. */
    for (i = 0; i < XT.n_nodes; i++) {
        const xnode_t *nd = &XT.node[i];
        uint64_t sum = nd->anchor;
        uint32_t o;
        for (o = 0; o < nd->k; o++) sum += nd->out_amount[o];
        CHECK(nd->tx_len == 64 + 43 * nd->k);
        CHECK(nd->spent_amount - sum == (R * (nd->tx_len + 17) + 999) / 1000);
        CHECK(rd32(nd->tx + 42) == 1 && rd32(nd->tx + nd->tx_len - 4) == 0 && rd32(nd->tx) == 3);
        if (nd->slot >= 0) CHECK(nd->child[nd->k - 1] == ST && memcmp(nd->out_script[nd->k - 1], nd->spent_script, 34) != 0);
    }
    TOT.configs++;
    if (XT.n_solo && XT.n_slots) TOT.mixed_trees++;
    TOT.solo += XT.n_solo;
    /* Build B: the upper tree. */
    CHECK(map_b(&XT, capp));
    fb = imp_build(s->n, s->lv, s->nlev, XT.D, R, capp, S_B, XT.funding_txid, 0, XT.funding_script, &need);
    CHECK(fb != NULL);
    if (!fb) { printf("import B refused: n %u %s R %llu\n", s->n, s->name, (unsigned long long)R); return; }
    CHECK(need == XT.funding_amount);
    ok_b = cut_compare_b(fb, &XT, &r);
    CHECK(ok_b);
    if (!ok_b) {
        printf("B DIFFERS: n %u %s R %llu stocks %s: %s at X node %d out %d\n", s->n, s->name, (unsigned long long)R,
               sk->name, FNAME[r.field], r.node, r.out);
        imp_free(fb);
        return;
    }
    TOT.upper_txs += r.kept;
    /* Build A, once per stock value: every slot with that stock. */
    for (j = 0; j < XT.n_slots; j++) {
        uint64_t S = XT.slot[j].stock;
        uint32_t m;
        factory_t *fa;
        for (m = 0; m < n_done; m++) if (done_stock[m] == S) break;
        if (m < n_done) continue;
        done_stock[n_done++] = S;
        map_a(&XT, S, capp);
        fa = imp_build(s->n, s->lv, s->nlev, XT.D, R, capp, S, XT.funding_txid, 0, XT.funding_script, &need);
        CHECK(fa != NULL);
        if (!fa) { printf("import A refused: n %u %s R %llu stock %llu\n", s->n, s->name, (unsigned long long)R,
                          (unsigned long long)S); continue; }
        for (m = 0; m < XT.n_slots; m++) {
            const xslot_t *sl = &XT.slot[m];
            int ok;
            if (sl->stock != S) continue;
            ok = slot_compare_a(fa, &XT, m, &r);
            if (ok) TOT.slot_pass[sl->K]++;
            else TOT.slot_fail[sl->K]++;
            if (want_anchored) {
                CHECK(ok);
                if (!ok) printf("SLOT DIFFERS: n %u %s R %llu stock %llu K %u: %s at X node %d out %d\n", s->n, s->name,
                                (unsigned long long)R, (unsigned long long)S, sl->K, FNAME[r.field], r.node, r.out);
            } else {
                /* The n-way leaf: channels and stock agree after the patches,
                 * then the anchor is missing; the input is short by the
                 * anchor and its 13 vbytes of fee. */
                CHECK(!ok && r.field == F_NOUT && r.prefix_equal);
                CHECK(r.in_diff == -(int64_t)(ANCHOR + fee_k(R, sl->K + 1) - fee_k_noanchor(R, sl->K + 1)));
                if (ok || r.field != F_NOUT || !r.prefix_equal)
                    printf("N-WAY UNEXPECTED: n %u %s K %u: %s out %d prefix %d\n", s->n, s->name, sl->K, FNAME[r.field],
                           r.out, r.prefix_equal);
                if (r.prefix_equal) TOT.nway_prefix_equal++;
                if (r.field == F_NOUT) TOT.nway_fail_nout++;
            }
        }
        /* The distribution: only build A has X's exact capacities and stock;
         * its funding is larger by one leaf kickoff per slot, so build B's
         * funding (= X's, checked) is put into it (patch P5). One stock and
         * no solo member: must match. With solo members: the import credits
         * each solo member its single leaf's stock, X does not. */
        if (sk->n == 1) {
            uint64_t keep = fa->funding_amount_sats;
            int same;
            fa->funding_amount_sats = fb->funding_amount_sats;
            same = dist_compare(fa, &XT, E_HEIGHT, &r);
            fa->funding_amount_sats = keep;
            if (same) TOT.dist_same++;
            else TOT.dist_differ++;
            CHECK(same == (XT.n_solo == 0));
            if (same != (XT.n_solo == 0))
                printf("DISTRIBUTION: n %u %s R %llu stock %llu: %s (solo %u)\n", s->n, s->name, (unsigned long long)R,
                       (unsigned long long)S, same ? "same" : "differs", XT.n_solo);
        } else {
            TOT.dist_skipped++;
        }
        imp_free(fa);
    }
    if (VERBOSE) {
        char h[65];
        tohex(XT.node[0].txid, 32, h);
        printf("  n %2u %-8s R %5llu %s stocks %-28s: %2u upper, %2u slots, %2u solo, funding %llu, root txid(le) %s\n",
               s->n, s->name, (unsigned long long)R, uneven ? "uneven" : "equal ", sk->name, XT.n_upper, XT.n_slots,
               XT.n_solo, (unsigned long long)XT.funding_amount, h);
    }
    imp_free(fb);
}

static void points_1_to_3(void)
{
    size_t a, c, s;
    int u;
    for (a = 0; a < sizeof PAIRS / sizeof *PAIRS; a++)
        for (c = 0; c < sizeof RATES / sizeof *RATES; c++)
            for (u = 0; u < 2; u++)
                for (s = 0; s < sizeof STOCKS / sizeof *STOCKS; s++) run_one(&PAIRS[a], RATES[c], u, &STOCKS[s], 1);
    printf("point 1, K = 2 (the import's pair leaf): %u slot transactions identical, %u differ\n", TOT.slot_pass[2],
           TOT.slot_fail[2]);
    CHECK(TOT.slot_pass[2] > 0 && TOT.slot_fail[2] == 0);
    {
        uint32_t p2 = TOT.slot_pass[2], f2 = TOT.slot_fail[2];
        for (a = 0; a < sizeof NWAY / sizeof *NWAY; a++)
            for (c = 0; c < sizeof RATES / sizeof *RATES; c++)
                for (u = 0; u < 2; u++)
                    for (s = 0; s < sizeof STOCKS / sizeof *STOCKS; s++) run_one(&NWAY[a], RATES[c], u, &STOCKS[s], 0);
        CHECK(TOT.slot_pass[2] == p2);
        printf("point 1, n-way leaves: K = 2 %u, K = 3 %u, K = 4 %u slot transactions, every one differs (identical: "
               "%u, %u, %u): channels and stock equal after the patches in %u, then the import has no anchor (n_out) "
               "in %u\n",
               TOT.slot_fail[2] - f2, TOT.slot_fail[3], TOT.slot_fail[4], TOT.slot_pass[2] - p2, TOT.slot_pass[3],
               TOT.slot_pass[4], TOT.nway_prefix_equal, TOT.nway_fail_nout);
    }
    CHECK(TOT.slot_pass[3] == 0 && TOT.slot_pass[4] == 0 && TOT.slot_fail[3] > 0 && TOT.slot_fail[4] > 0);
    printf("points 1-3: %u configurations; every upper tree identical (%u upper tree transactions, build B); "
           "%u mixed trees, %u solo channels cut as in E1\n", TOT.configs, TOT.upper_txs, TOT.mixed_trees, TOT.solo);
    printf("point 3, distribution (one stock per tree): identical %u (no solo member), differs %u (solo members), "
           "not compared %u (A builds of trees with several stocks: the import has one leaf stock)\n", TOT.dist_same, TOT.dist_differ,
           TOT.dist_skipped);
}

/* The note's worked factory M4's figures under X (shape [3]-like: A, B
 * share a slot with a 200,000 stock; C, D solo on one node) are reproduced
 * by X's builder; no import shape has it (point 3's search below). */
static void m4_figures(void)
{
    static xtree_t m4;
    uint64_t cap[4], st = 200000;
    /* X's planner can't express "AB shared, CD solo" from one level vector
     * either: build it by hand. Root [N_AB, N_CD]. */
    caps_for(4, 100, 0, cap);
    memset(&m4, 0, sizeof m4);
    m4.n = 4; m4.R = 100; m4.stocks = &st; m4.n_stocks = 1;
    memcpy(m4.cap, cap, sizeof cap);
    sh((const uint8_t *)"soloe2 funding", 14, m4.funding_txid);
    m4.n_nodes = 3; m4.n_slots = 1; m4.n_solo = 2; m4.n_upper = 2;
    m4.node[0] = (xnode_t){.parent = -1, .first = 0, .count = 4, .slot = -1, .k = 2, .child = {1, 2}, .anchor = ANCHOR,
                           .nsequence = 1};
    m4.node[1] = (xnode_t){.parent = 0, .parent_vout = 0, .depth = 1, .first = 0, .count = 2, .slot = 0, .k = 3,
                           .child = {CH, CH, ST}, .term_member = {0, 1}, .anchor = ANCHOR, .nsequence = 1};
    m4.node[2] = (xnode_t){.parent = 0, .parent_vout = 1, .depth = 1, .first = 2, .count = 2, .slot = -1, .k = 2,
                           .child = {CH, CH}, .term_member = {2, 3}, .anchor = ANCHOR, .nsequence = 1};
    m4.slot[0] = (xslot_t){.first = 0, .K = 2, .entry = 2, .stock = st, .node = 1};
    x_scripts(&m4);
    x_amounts(&m4);
    m4.funding_amount = m4.node[0].spent_amount;
    x_serialise(&m4);
    CHECK(m4.node[1].tx_len + 17 == 210 && m4.node[2].tx_len + 17 == 167);
    CHECK(m4.node[0].out_amount[0] == 400767 && m4.funding_amount == 601787);
    printf("M4 (note 2): N_AB %zu vB, N_CD %zu vB, output into N_AB %llu (note: 400,767), funding %llu (note: 601,787)\n",
           m4.node[1].tx_len + 17, m4.node[2].tx_len + 17, (unsigned long long)m4.node[0].out_amount[0],
           (unsigned long long)m4.funding_amount);
}

/* Point 3: which slot layouts (slot widths in member order) can the import
 * build at all? Every level vector of length 1 to 3 over entries 2..8, built
 * in capacity mode; the layout is read from its leaf kickoffs. */
/* The layout, and whether every leaf of K >= 2 carries the P2A (X's form). */
static int layout_of(const factory_t *f, char *out, size_t cap)
{
    size_t i, p = 0;
    int anchored = 1;
    out[0] = 0;
    for (i = 0; i < f->n_nodes && p + 4 < cap; i++)
        if (is_leaf_kickoff(&f->nodes[i])) {
            const factory_node_t *st = &f->nodes[i + 1];
            p += (size_t)snprintf(out + p, cap - p, "%zu", f->nodes[i].n_signers - 1);
            if (f->nodes[i].n_signers > 2 && (st->n_outputs == 0 || st->outputs[st->n_outputs - 1].script_pubkey_len != 4))
                anchored = 0;
        }
    return anchored;
}

static void layout_search(uint32_t n, const char *const *want, const int *reach, size_t n_want, size_t want_distinct)
{
    char seen[512][24], from[512][16], afrom[512][16], l[64];
    int anch[512];
    size_t n_seen = 0, w, q;
    uint32_t len, a, b, c, built = 0;
    uint64_t cap[MAXM], need;
    uint8_t lv[3];
    caps_for(n, 100, 0, cap);
    for (len = 1; len <= 3; len++)
        for (a = 2; a <= 8; a++)
            for (b = 2; b <= (len > 1 ? 8u : 2u); b++)
                for (c = 2; c <= (len > 2 ? 8u : 2u); c++) {
                    factory_t *f;
                    lv[0] = (uint8_t)a; lv[1] = (uint8_t)b; lv[2] = (uint8_t)c;
                    f = imp_build(n, lv, len, 8, 100, cap, 600, XT.funding_txid, 0, NULL, &need);
                    if (!f) continue;
                    char v[16];
                    int an;
                    built++;
                    an = layout_of(f, l, sizeof l);
                    snprintf(v, sizeof v, len == 1 ? "[%u]" : len == 2 ? "[%u,%u]" : "[%u,%u,%u]", a, b, c);
                    for (q = 0; q < n_seen; q++) if (!strcmp(seen[q], l)) break;
                    if (q == n_seen && n_seen < 512 && strlen(l) < sizeof seen[0]) {
                        strcpy(from[n_seen], v);
                        afrom[n_seen][0] = 0;
                        anch[n_seen] = 0;
                        strcpy(seen[n_seen++], l);
                    }
                    if (q < n_seen && an && !anch[q]) { anch[q] = 1; strcpy(afrom[q], v); }
                    imp_free(f);
                }
    printf("point 3: %u members: %u level vectors built, %zu distinct slot layouts out of %u compositions:", n, built,
           n_seen, 1u << (n - 1));
    for (q = 0; q < n_seen && q < 12; q++)
        printf(" %s (by %s; %s%s)", seen[q], from[q], anch[q] ? "anchored by " : "n-way only", anch[q] ? afrom[q] : "");
    printf("%s\n", n_seen > 12 ? " ..." : "");
    CHECK(n_seen == want_distinct);
    for (w = 0; w < n_want; w++) {
        for (q = 0; q < n_seen; q++) if (!strcmp(seen[q], want[w])) break;
        printf("point 3:   layout %-10s %s\n", want[w],
               q == n_seen ? "NOT reachable by the import" : anch[q] ? "reachable, anchored" : "reachable only as n-way leaves (no P2A)");
        CHECK((q == n_seen ? 0 : anch[q] ? 2 : 1) == reach[w]);
    }
}

/* ------------------------------------------------------------ point 4 */

/* The import's only multi-slot shape: the k^2 pseudo-Spilman leaf. */
static void point4_probe(void)
{
    secp256k1_pubkey pks[5];
    factory_t *f = calloc(1, sizeof *f);
    uint8_t lv[1] = {3}, spk[34];
    uint64_t caps[4], need = 0;
    uint32_t i;
    int cap_ok, built;
    size_t s, n_sub = 0, sub_anchor = 0, leaf_anchor = 0;
    if (!f) abort();
    if (!secp256k1_ec_pubkey_parse(test_ctx(), &pks[0], HOST, 33)) abort();
    for (i = 0; i < 4; i++)
        if (!secp256k1_ec_pubkey_parse(test_ctx(), &pks[i + 1], MEM[i], 33)) abort();
    factory_init_from_pubkeys(f, test_ctx(), pks, 5, GZ_TREE_SLICE1_STEP, GZ_TREE_SLICE1_STATES);
    CHECK(factory_set_level_arity(f, lv, 1));
    factory_set_ps_subfactory_arity(f, 2);
    factory_set_static_near_root(f, 0);
    f->use_tree_anchor = 1; f->use_hashlock_poison = 0; f->tree_fee_rate = 100; f->build_quiet = 1; f->cltv_timeout = 0;
    caps_for(4, 100, 0, caps);
    CHECK(factory_set_member_capacities(f, caps, 4));
    CHECK(factory_set_leaf_stock(f, 200000));
    cap_ok = factory_capacity_funding_amount(f, &need);
    CHECK(!cap_ok);                                   /* capacity mode refuses the k^2 leaf */
    CHECK(factory_set_member_capacities(f, NULL, 0));
    CHECK(factory_compute_funding_spk(f, spk));
    CHECK(factory_set_funding(f, XT.funding_txid, 0, 1000000, spk, 34));
    built = factory_build_tree(f);
    if (built) {
        for (s = 0; s < f->n_nodes; s++) {
            const factory_node_t *nd = &f->nodes[s];
            int has_p2a = nd->n_outputs > 0 && nd->outputs[nd->n_outputs - 1].script_pubkey_len == 4;
            if (nd->type == NODE_PS_SUBFACTORY) { n_sub++; sub_anchor += (size_t)has_p2a; }
            else if (nd->n_subfactories > 0) leaf_anchor += (size_t)has_p2a;
        }
    }
    printf("point 4: k = 2 (4 members, [3]): capacity mode %s; built in equal-split mode: %s, %zu nodes, %zu sub-factory "
           "transactions (%zu with an anchor), the leaf state's anchor %zu: a slot is one transaction BELOW the node "
           "holding the slots, never a sibling group on it\n",
           cap_ok ? "accepts" : "refuses", built ? "yes" : "no", built ? f->n_nodes : 0, n_sub, sub_anchor, leaf_anchor);
    CHECK(built && n_sub == 2 && sub_anchor == 0);
    factory_free(f);
    free(f);
}

/* ---------------------------------------------------------- mutations */

static void expect_caught(const char *what, int kind, const shape_t *s, uint64_t R, int want_field, int want_at_slot)
{
    static xtree_t good;
    uint64_t cap[MAXM], capp[MAXM], need;
    static const uint64_t st[1] = {50000};
    mut_t mu = {kind, -1};
    factory_t *fb, *fa;
    cmp_t r;
    int ok;
    caps_for(s->n, R, 1, cap);
    CHECK(x_build(&good, s->n, s->lv, s->nlev, R, cap, st, 1, NULL));
    CHECK(x_build(&XT, s->n, s->lv, s->nlev, R, cap, st, 1, &mu));
    /* The import gets the honest inputs (the honest X's mapping). */
    CHECK(map_b(&good, capp));
    fb = imp_build(s->n, s->lv, s->nlev, good.D, R, capp, S_B, good.funding_txid, 0, good.funding_script, &need);
    map_a(&good, st[0], capp);
    fa = imp_build(s->n, s->lv, s->nlev, good.D, R, capp, st[0], good.funding_txid, 0, good.funding_script, &need);
    CHECK(fb && fa);
    if (!fb || !fa) { imp_free(fb); imp_free(fa); return; }
    CHECK(cut_compare_b(fb, &good, &r));
    CHECK(slot_compare_a(fa, &good, (uint32_t)good.node[mu.node].slot, &r));    /* the honest X passes */
    ok = cut_compare_b(fb, &XT, &r);
    if (ok) ok = slot_compare_a(fa, &XT, (uint32_t)XT.node[mu.node].slot, &r);
    CHECK(!ok);
    CHECK(r.field == want_field);
    if (want_at_slot) CHECK(r.node == mu.node);
    printf("mutation: %-48s caught: %s at X node %d out %d (n %u %s R %llu; mutated node %d)\n", what, FNAME[r.field],
           r.node, r.out, s->n, s->name, (unsigned long long)R, mu.node);
    imp_free(fb);
    imp_free(fa);
}

/* One byte of the import's own leaf state (the stock amount) is caught. */
static void import_side_caught(void)
{
    uint64_t cap[MAXM], capp[MAXM], need;
    static const uint64_t st[1] = {50000};
    const shape_t *s = &PAIRS[1];
    factory_t *fb, *fa;
    cmp_t r;
    size_t i;
    caps_for(s->n, 100, 0, cap);
    CHECK(x_build(&XT, s->n, s->lv, s->nlev, 100, cap, st, 1, NULL));
    CHECK(map_b(&XT, capp));
    fb = imp_build(s->n, s->lv, s->nlev, XT.D, 100, capp, S_B, XT.funding_txid, 0, XT.funding_script, &need);
    map_a(&XT, st[0], capp);
    fa = imp_build(s->n, s->lv, s->nlev, XT.D, 100, capp, st[0], XT.funding_txid, 0, XT.funding_script, &need);
    CHECK(fb && fa && cut_compare_b(fb, &XT, &r) && slot_compare_a(fa, &XT, 0, &r));
    for (i = 0; i < fa->n_nodes; i++)
        if (is_leaf_kickoff(&fa->nodes[i]) && fa->nodes[i].signer_indices[1] == XT.slot[0].first + 1) break;
    fa->nodes[i + 1].unsigned_tx.data[47 + 43 * 2] ^= 1;     /* output 2 (the stock): its amount's low bit */
    CHECK(!slot_compare_a(fa, &XT, 0, &r));
    CHECK(r.field == F_AMOUNT && r.out == 2);
    printf("mutation: %-48s caught: %s at X node %d out %d\n", "the import's own stock amount byte", FNAME[r.field], r.node,
           r.out);
    imp_free(fb);
    imp_free(fa);
}

static void mutations(void)
{
    const shape_t *p8 = &PAIRS[1], *p64 = &PAIRS[9];
    expect_caught("stock one sat more (every ancestor grows)", M_STOCK_PLUS1, p8, 100, F_FUNDING, 0);
    expect_caught("one sat moved from the stock to channel 0", M_STOCK_MOVE, p8, 100, F_AMOUNT, 1);
    expect_caught("one sat moved from the stock to channel 0", M_STOCK_MOVE, p64, 10000, F_AMOUNT, 1);
    expect_caught("stock script: the partner's stock key replaced", M_STOCK_KEY, p8, 100, F_SCRIPT, 1);
    expect_caught("stock script: stock keys in reverse order", M_STOCK_ORDER, p64, 1000, F_SCRIPT, 1);
    expect_caught("order: the stock before the last channel", M_ORDER_STOCK, p8, 100, F_AMOUNT, 1);
    expect_caught("order: the two channels swapped (uneven c)", M_ORDER_CHAN, p64, 10000, F_AMOUNT, 1);
    expect_caught("a missing partner key (slot key and stock)", M_MISSING_KEY, p8, 100, F_SLOT, 0);
    expect_caught("a missing partner key (slot key and stock)", M_MISSING_KEY, p64, 1000, F_SLOT, 0);
    expect_caught("the slot's nSequence 0xFFFFFFFE", M_NSEQ, p8, 100, F_NSEQ, 1);
    import_side_caught();
}

int main(int argc, char **argv)
{
    /* M4's layout (211) and its relatives at 4 members; at 8, a pair among
     * solo members at the start, at the end and in the middle. */
    static const char *const want4[] = {"211", "112", "31", "13", "121"};
    static const int reach4[] = {0, 0, 0, 0, 0};          /* 0 unreachable, 1 n-way only, 2 anchored */
    static const char *const want8[] = {"2111111", "1111112", "1121111", "22211", "11222"};
    static const int reach8[] = {2, 0, 0, 2, 0};
    VERBOSE = argc > 1 && !strcmp(argv[1], "-v");
    {
        uint8_t h[32];
        sh((const uint8_t *)"abc", 3, h);
        CHECK(eqhex(h, 32, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
        sh((const uint8_t *)"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, h);
        CHECK(eqhex(h, 32, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    }
    make_keys();
    points_1_to_3();
    m4_figures();
    layout_search(4, want4, reach4, sizeof want4 / sizeof *want4, 3);
    layout_search(8, want8, reach8, sizeof want8 / sizeof *want8, 7);
    point4_probe();
    mutations();
    return check_done();
}

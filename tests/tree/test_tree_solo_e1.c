/* Experiment E1 (docs/notes/solo-leaf.md 5.1 and 8, branch solo-leaf-note).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. An EXPERIMENT for an owner decision: candidate S
 * (a member's channel output directly on the last tree transaction) is not
 * adopted, and nothing here is product code.
 *
 * The claim under test: S's tree is exactly the top of the tree the imported
 * builder makes in capacity mode when each member's capacity is
 *   c' = c - stock - fee(leaf kickoff) - fee(leaf transaction) - 2 x 240,
 * once every one-member leaf pair (leaf kickoff and leaf state transaction)
 * is cut and design 2's nSequence and outpoint patch is applied, so that a
 * member's independent byte-for-byte check against the import survives.
 *
 * Part 1. S is built here by a small builder of its own, written from the
 *   rules (spec/terms.md 4.2 split rule and fee rule, 4.2a's bottom-up
 *   sizing with a channel output of exactly c in place of each leaf pair):
 *   its own SHA-256, serialiser, BIP 341 digest and amounts. It shares only
 *   libsecp256k1-zkp's MuSig2 KeyAgg with the import; it calls neither the
 *   import nor Gazpacho's tree builder. The import is driven directly (the
 *   glue in core/tree/import has no capacity mode on main). Every kept
 *   transaction is compared: bytes, txid, digest, every output's amount and
 *   script, nSequence, lock time, fee, parent link and signers; then the
 *   funding (amount and script) and the distribution transaction.
 * Part 2. The check fails: one amount, one key, one nSequence, one output
 *   order (and lock time, fee, distribution, the import's own bytes), each
 *   caught at the expected transaction and field.
 * Part 3. What the cut needs from the import is asserted, not assumed: every
 *   dropped node is a one-member leaf kickoff or its leaf state, each sits
 *   under a kept node, and its input is exactly the channel output S puts in
 *   that slot (script and amount). The capacity floor c' >= 546 is probed.
 * Part 4. By construction: can one slot of a last tree transaction hold a
 *   shared leaf's output instead of a channel with nothing else changing?
 * Part 5 (solo-2, SOLO-TREE.md 6). S against the PRODUCT: for every equal-
 *   capacity configuration of part 1 (the product builder takes one c), the
 *   product builder's solo tree (gz_tree_build, leaf form SOLO) equals S byte
 *   for byte, txid for txid; the product's own byte check passes it; and the
 *   product prefix check (the import in its solo capacity mode, c' and stock
 *   546, cut and compared) passes. Uneven capacities run against the import
 *   only, as in part 1.
 *
 * usage: test_tree_solo_e1 [-v] */
#include "tree_test.h"
#include "gazpacho/tree_import.h"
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

#define MAXM 70
static uint8_t HOST[33], MEM[MAXM][33], PAY[MAXM][34], OUTSIDER[33], ATTACKER[33];

/* P2TR, BIP 86: KeyAgg(host, keys in the given order, unsorted), then the
 * TapTweak of the internal key alone. The tagged hash is this file's own. */
static void keyagg_spk(const uint8_t host[33], const uint8_t (*keys)[33], size_t n, uint8_t spk[34])
{
    secp256k1_context *ctx = test_ctx();
    secp256k1_pubkey pks[MAXM + 1], tw;
    const secp256k1_pubkey *pp[MAXM + 1];
    secp256k1_xonly_pubkey agg, out;
    uint8_t internal[32], tweak[32];
    sh_t s;
    size_t i;
    if (n > MAXM || !secp256k1_ec_pubkey_parse(ctx, &pks[0], host, 33)) abort();
    for (i = 0; i < n; i++)
        if (!secp256k1_ec_pubkey_parse(ctx, &pks[i + 1], keys[i], 33)) abort();
    for (i = 0; i <= n; i++) pp[i] = &pks[i];
    if (!secp256k1_musig_pubkey_agg(ctx, NULL, &agg, NULL, pp, n + 1)) abort();
    if (!secp256k1_xonly_pubkey_serialize(ctx, internal, &agg)) abort();
    sh_tagged_init(&s, "TapTweak");
    sh_write(&s, internal, 32);
    sh_done(&s, tweak);
    if (!secp256k1_xonly_pubkey_tweak_add(ctx, &tw, &agg, tweak)) abort();
    if (!secp256k1_xonly_pubkey_from_pubkey(ctx, &out, NULL, &tw)) abort();
    spk[0] = 0x51; spk[1] = 0x20;
    if (!secp256k1_xonly_pubkey_serialize(ctx, spk + 2, &out)) abort();
}

/* A single key's BIP 86 P2TR (the member's payout script). */
static void single_spk(const uint8_t key[33], uint8_t spk[34])
{
    secp256k1_context *ctx = test_ctx();
    secp256k1_pubkey pk, tw;
    secp256k1_xonly_pubkey x, out;
    uint8_t ser[32], tweak[32];
    sh_t s;
    if (!secp256k1_ec_pubkey_parse(ctx, &pk, key, 33) || !secp256k1_xonly_pubkey_from_pubkey(ctx, &x, NULL, &pk)
        || !secp256k1_xonly_pubkey_serialize(ctx, ser, &x)) abort();
    sh_tagged_init(&s, "TapTweak");
    sh_write(&s, ser, 32);
    sh_done(&s, tweak);
    if (!secp256k1_xonly_pubkey_tweak_add(ctx, &tw, &x, tweak) || !secp256k1_xonly_pubkey_from_pubkey(ctx, &out, NULL, &tw))
        abort();
    spk[0] = 0x51; spk[1] = 0x20;
    if (!secp256k1_xonly_pubkey_serialize(ctx, spk + 2, &out)) abort();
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
        snprintf(label, sizeof label, "member %u payout", i + 1);
        test_pub(label, pk);
        single_spk(pk, PAY[i]);
    }
    test_pub("soloe1 outsider", OUTSIDER);
    test_pub("soloe1 attacker", ATTACKER);
}

/* ------------------------------------------- the rules S is built from */

static const uint8_t P2A[4] = {0x51, 0x02, 0x4e, 0x73};
#define ANCHOR 240u
#define DUST 546u

/* terms.md 4.2: a one-input key-path transaction with k P2TR outputs and
 * the anchor is 81 + 43 k vbytes; its fee is ceil(R x vsize / 1000). */
static uint64_t fee_k(uint64_t R, uint32_t k) { return (R * (81 + 43 * (uint64_t)k) + 999) / 1000; }
/* terms.md 4.4: P(R) = ceil(R x 125 / 1000) + 240. */
static uint64_t reserve_P(uint64_t R) { return (R * 125 + 999) / 1000 + ANCHOR; }

/* ------------------------------------------------------------ S's tree */

#define MAXNODES 160
#define MAXOUT 16

typedef struct {
    int parent;
    uint32_t parent_vout, depth;
    uint32_t first, count;            /* members under it: host + MEMBERS[first .. first + count) */
    uint32_t k;                       /* outputs before the anchor */
    int child[MAXOUT];                /* node index, or -1 for a terminal output */
    uint32_t term_member[MAXOUT];     /* a channel's member (a terminal) */
    uint64_t out_amount[MAXOUT];
    uint8_t out_script[MAXOUT][34];
    uint64_t anchor;                  /* 240, or a mutation */
    uint32_t nsequence, locktime;
    uint64_t spent_amount;
    uint8_t spent_script[34];
    uint8_t spent_txid[32];
    uint32_t spent_vout;
    uint8_t tx[1024];
    size_t tx_len;
    uint8_t txid[32], sighash[32];
} snode_t;

typedef struct {
    uint32_t n;                       /* members */
    const uint8_t (*keys)[33];        /* their factory keys, tree order */
    uint64_t R, cap[MAXM];            /* c per member: channel_sat + P(R) */
    uint32_t n_nodes, D;
    snode_t node[MAXNODES];
    uint64_t funding_amount;
    uint8_t funding_script[34], funding_txid[32];
    int err;
} stree_t;

/* terms.md 4.2's split rule: levels = interior || 3; the entry for depth d is
 * levels[d], or the last one. Entry 3: m = 1 is a leaf, else floor(m/2) and
 * the rest. Entry a >= 4: m must exceed a; up to a children, the next taking
 * ceil(r / (a - j)). Under S a one-member child is a channel output. */
static int s_plan(stree_t *t, const uint8_t *levels, uint32_t nlev, uint32_t first, uint32_t m, int parent,
                  uint32_t pvout, uint32_t depth)
{
    uint32_t a = levels[depth < nlev ? depth : nlev - 1], sizes[MAXOUT], k = 0, j, off = first;
    int idx;
    snode_t *nd;
    if (m < 2 || t->n_nodes >= MAXNODES || depth > 20) { t->err = 1; return -1; }
    if (a == 3) {
        sizes[0] = m / 2; sizes[1] = m - m / 2; k = 2;
    } else {
        uint32_t r = m;
        if (a < 4 || a > 15 || m <= a) { t->err = 2; return -1; }    /* invalid for this n (terms.md 4.3) */
        while (r > 0 && k < a) { sizes[k] = (r + (a - k) - 1) / (a - k); r -= sizes[k]; k++; }
    }
    idx = (int)t->n_nodes++;
    nd = &t->node[idx];
    memset(nd, 0, sizeof *nd);
    nd->parent = parent; nd->parent_vout = pvout; nd->depth = depth;
    nd->first = first; nd->count = m; nd->k = k;
    nd->anchor = ANCHOR; nd->nsequence = 1; nd->locktime = 0;
    for (j = 0; j < k; j++) {
        if (sizes[j] == 1) {
            t->node[idx].child[j] = -1;
            t->node[idx].term_member[j] = off;
            if (depth + 1 > t->D) t->D = depth + 1;
        } else {
            int c = s_plan(t, levels, nlev, off, sizes[j], idx, j, depth + 1);
            if (c < 0) return -1;
            t->node[idx].child[j] = c;
        }
        off += sizes[j];
    }
    return idx;
}

/* The script every node spends: P2TR of KeyAgg(host, its members). */
static void s_scripts(stree_t *t)
{
    uint32_t i, j;
    for (i = 0; i < t->n_nodes; i++) keyagg_spk(HOST, t->keys + t->node[i].first, t->node[i].count, t->node[i].spent_script);
    for (i = 0; i < t->n_nodes; i++)
        for (j = 0; j < t->node[i].k; j++)
            if (t->node[i].child[j] < 0) keyagg_spk(HOST, t->keys + t->node[i].term_member[j], 1, t->node[i].out_script[j]);
            else memcpy(t->node[i].out_script[j], t->node[t->node[i].child[j]].spent_script, 34);
}

/* Bottom-up (4.2a's shape, with c in place of a leaf pair): a channel output
 * is exactly c; a node's input is its outputs + fee(k) + 240. Children have
 * larger indices than their parent, so reverse order sizes them first. */
static void s_amounts(stree_t *t)
{
    int i;
    uint32_t j;
    for (i = (int)t->n_nodes - 1; i >= 0; i--) {
        snode_t *nd = &t->node[i];
        uint64_t sum = 0;
        for (j = 0; j < nd->k; j++) {
            if (nd->child[j] < 0) nd->out_amount[j] = t->cap[nd->term_member[j]];
            else nd->out_amount[j] = t->node[nd->child[j]].spent_amount;
            sum += nd->out_amount[j];
        }
        nd->spent_amount = sum + fee_k(t->R, nd->k) + ANCHOR;
    }
}

/* BIP 341, SIGHASH_DEFAULT, key path, one input, no annex. */
static void sighash1(const uint8_t *tx, size_t len, size_t out_at, uint64_t amount, const uint8_t script[34],
                     uint8_t out[32])
{
    sh_t s;
    uint8_t h[32], b[9], z = 0;
    sh_tagged_init(&s, "TapSighash");
    sh_write(&s, &z, 1);                           /* epoch */
    sh_write(&s, &z, 1);                           /* hash type */
    sh_write(&s, tx, 4);                           /* version */
    sh_write(&s, tx + len - 4, 4);                 /* lock time */
    sh(tx + 5, 36, h); sh_write(&s, h, 32);        /* sha_prevouts */
    le64(b, amount); sh(b, 8, h); sh_write(&s, h, 32);
    b[0] = 34;
    {
        sh_t x;
        sh_init(&x); sh_write(&x, b, 1); sh_write(&x, script, 34); sh_done(&x, h);
    }
    sh_write(&s, h, 32);                           /* sha_scriptpubkeys */
    sh(tx + 42, 4, h); sh_write(&s, h, 32);        /* sha_sequences */
    sh(tx + out_at, len - 4 - out_at, h); sh_write(&s, h, 32);
    sh_write(&s, &z, 1);                           /* spend type */
    le32(b, 0); sh_write(&s, b, 4);                /* input index */
    sh_done(&s, out);
}

static size_t ser_tx(uint8_t *p, const uint8_t txid[32], uint32_t vout, uint32_t seq, uint32_t n_out,
                     const uint64_t *amt, const uint8_t (*scr)[34], uint64_t anchor, uint32_t locktime, size_t *out_at)
{
    size_t i = 0;
    uint32_t o;
    le32(p, 3); i = 4;                              /* version 3 (TRUC) */
    p[i++] = 1;
    memcpy(p + i, txid, 32); i += 32;
    le32(p + i, vout); i += 4;
    p[i++] = 0;                                     /* empty scriptSig */
    le32(p + i, seq); i += 4;
    p[i++] = (uint8_t)(n_out + 1);
    *out_at = i;
    for (o = 0; o < n_out; o++) {
        le64(p + i, amt[o]); i += 8;
        p[i++] = 34;
        memcpy(p + i, scr[o], 34); i += 34;
    }
    le64(p + i, anchor); i += 8;                    /* the P2A, last */
    p[i++] = 4;
    memcpy(p + i, P2A, 4); i += 4;
    le32(p + i, locktime); i += 4;
    return i;
}

static void s_serialise(stree_t *t)
{
    uint32_t i;
    for (i = 0; i < t->n_nodes; i++) {
        snode_t *nd = &t->node[i];
        size_t out_at;
        if (nd->parent < 0) { memcpy(nd->spent_txid, t->funding_txid, 32); nd->spent_vout = 0; }
        else { memcpy(nd->spent_txid, t->node[nd->parent].txid, 32); nd->spent_vout = nd->parent_vout; }
        nd->tx_len = ser_tx(nd->tx, nd->spent_txid, nd->spent_vout, nd->nsequence, nd->k, nd->out_amount,
                            (const uint8_t(*)[34])nd->out_script, nd->anchor, nd->locktime, &out_at);
        sh_d(nd->tx, nd->tx_len, nd->txid);
        sighash1(nd->tx, nd->tx_len, out_at, nd->spent_amount, nd->spent_script, nd->sighash);
    }
}

/* Mutations of S (part 2): applied between sizing and serialising. */
enum { M_NONE, M_CAP_PLUS1, M_AMOUNT_MOVE, M_KEY, M_NSEQ, M_ORDER, M_LOCKTIME, M_FEE, M_DIST_MOVE };
typedef struct { int kind; int node; } mut_t;

static int last_node_with_two_channels(const stree_t *t)
{
    int i;
    for (i = (int)t->n_nodes - 1; i >= 0; i--)
        if (t->node[i].k >= 2 && t->node[i].child[0] < 0 && t->node[i].child[1] < 0) return i;
    return -1;
}

static int s_build(stree_t *t, uint32_t n, const uint8_t (*keys)[33], const uint8_t *levels, uint32_t nlev, uint64_t R,
                   const uint64_t *cap, mut_t *mu)
{
    uint32_t i;
    memset(t, 0, sizeof *t);
    t->n = n; t->keys = keys; t->R = R;
    for (i = 0; i < n; i++) t->cap[i] = cap[i];
    sh((const uint8_t *)"soloe1 funding", 14, t->funding_txid);
    if (s_plan(t, levels, nlev, 0, n, -1, 0, 0) < 0) return 0;
    if (mu && mu->kind == M_CAP_PLUS1) t->cap[n - 1] += 1;          /* one member gets one sat more */
    s_scripts(t);
    s_amounts(t);
    if (mu && mu->kind != M_NONE) {
        int L = last_node_with_two_channels(t);
        snode_t *nd = &t->node[L];
        mu->node = L;
        if (L < 0) abort();
        switch (mu->kind) {
        case M_AMOUNT_MOVE: nd->out_amount[0] -= 1; nd->out_amount[1] += 1; break;   /* the sum, so the fee, unchanged */
        case M_KEY: keyagg_spk(HOST, (const uint8_t(*)[33])ATTACKER, 1, nd->out_script[1]); break;
        case M_NSEQ: nd->nsequence = 0xfffffffeu; break;                             /* the import's own value */
        case M_ORDER: {
            uint8_t s[34];
            uint64_t a = nd->out_amount[0];
            memcpy(s, nd->out_script[0], 34);
            memcpy(nd->out_script[0], nd->out_script[1], 34); nd->out_amount[0] = nd->out_amount[1];
            memcpy(nd->out_script[1], s, 34); nd->out_amount[1] = a;
            break;
        }
        case M_LOCKTIME: nd->locktime = 1; break;
        case M_FEE: nd->anchor -= 1; break;                                         /* one sat more fee */
        default: break;
        }
    }
    t->funding_amount = t->node[0].spent_amount;
    memcpy(t->funding_script, t->node[0].spent_script, 34);
    s_serialise(t);
    return 1;
}

/* S's distribution transaction (exit.md 3.1 as payout.c reads it, with the
 * capacities c): each member c + (budget - sum c) / n, the remainder to the
 * first; budget = funding - fee(n outputs) - 240; the P2A last; nSequence
 * 0xFFFFFFFE; lock time E; version 3; the funding outpoint. */
static size_t s_distribution(const stree_t *t, uint32_t E, int move, uint8_t *tx, uint8_t txid[32], uint8_t sighash[32])
{
    uint64_t amt[MAXM], sum = 0, budget, per, rem;
    uint32_t i;
    size_t len, out_at;
    for (i = 0; i < t->n; i++) sum += t->cap[i];
    budget = t->funding_amount - fee_k(t->R, t->n) - ANCHOR;
    if (budget < sum) abort();
    per = (budget - sum) / t->n;
    rem = (budget - sum) - per * t->n;
    for (i = 0; i < t->n; i++) amt[i] = t->cap[i] + per + (i == 0 ? rem : 0);
    if (move) { amt[0] -= 1; amt[t->n - 1] += 1; }
    len = ser_tx(tx, t->funding_txid, 0, 0xfffffffeu, t->n, amt, (const uint8_t(*)[34])PAY, ANCHOR, E, &out_at);
    sh_d(tx, len, txid);
    sighash1(tx, len, out_at, t->funding_amount, t->funding_script, sighash);
    return len;
}

/* --------------------------------------------------------- the import */

static uint64_t imp_capacity(uint64_t c, uint64_t R, uint64_t stock)
{
    /* c' = c - stock - fee(leaf kickoff, 1 output) - fee(leaf transaction, 2 outputs) - 2 x 240 */
    return c - stock - fee_k(R, 1) - fee_k(R, 2) - 2 * ANCHOR;
}

/* The import in signing-round.md section 13's order (as core/tree/import),
 * D2 (end height 0), plus capacity mode: factory_set_member_capacities and
 * factory_set_leaf_stock, funded at factory_capacity_funding_amount. *need
 * is that amount. NULL when the import refuses. */
static factory_t *imp_build(uint32_t n, const uint8_t *levels, uint32_t nlev, uint32_t D, uint64_t R,
                            const uint64_t *capp, uint64_t stock, const uint8_t txid[32], uint64_t amount,
                            const uint8_t script[34], uint64_t *need)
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
    if (!factory_set_level_arity(f, levels, nlev)) goto done;
    factory_set_static_near_root(f, D);
    factory_set_ps_subfactory_arity(f, 1);
    factory_set_l_stock_csv(f, 144);
    if (!factory_set_placement_mode(f, PLACEMENT_SEQUENTIAL)) goto done;
    f->use_tree_anchor = 1;
    f->use_hashlock_poison = 0;
    f->tree_fee_rate = R;
    f->build_quiet = 1;
    f->cltv_timeout = 0;                                 /* design 2: no timeout leaf anywhere */
    if (!factory_set_member_capacities(f, capp, n)) goto done;
    if (!factory_set_leaf_stock(f, stock)) goto done;
    if (!factory_capacity_funding_amount(f, need)) goto done;
    if (!factory_set_funding(f, txid, 0, amount ? amount : *need, script, 34)) goto done;
    if (!factory_build_tree(f)) goto done;
    if (!factory_check_tree_fees(f, NULL, 0)) goto done;
    ok = 1;
done:
    if (!ok) { factory_free(f); free(f); return NULL; }
    return f;
}

static void imp_free(factory_t *f) { if (f) { factory_free(f); free(f); } }

/* ------------------------------------------- the cut, patch and compare */

enum { F_OK, F_SHAPE, F_SLOT, F_COUNT, F_LINK, F_SIGNERS, F_SPENT, F_LEN, F_VERSION, F_OUTPOINT, F_NSEQ,
       F_NOUT, F_AMOUNT, F_SCRIPT, F_LOCKTIME, F_FEE, F_TXID, F_SIGHASH, F_FUNDING, F_DIST };
static const char *FNAME[] = {"ok", "shape", "slot", "count", "link", "signers", "spent", "length", "version",
                              "outpoint", "nsequence", "n_out", "amount", "script", "locktime", "fee", "txid",
                              "sighash", "funding", "distribution"};

typedef struct { int field, node, out; uint32_t kept, dropped; } cmp_t;

static int cmp_fail(cmp_t *r, int field, int node, int out) { r->field = field; r->node = node; r->out = out; return 0; }

/* Field by field, on parsed bytes (a one-input tree transaction, 34-byte
 * P2TR outputs and the 4-byte P2A last). Fee: input - outputs, and the
 * agreed rate for the transaction's own size (vsize = len + 17). */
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
        if (a[i] != b[i]) return cmp_fail(r, F_LEN, node, (int)i);   /* never reached: every field compared */
    return 1;
}

/* The member's check under S, as the note proposes it: build the import in
 * capacity mode, drop every one-member leaf pair, patch nSequence to 1 and
 * re-link outpoints top-down, then compare every remaining transaction with
 * S's own build. Also asserts what the cut relies on (part 3). */
static int cut_compare(const factory_t *f, const stree_t *s, cmp_t *r)
{
    static int map[4096];
    static uint8_t imp_txid[4096][32], pat_txid[4096][32];
    size_t i, kept = 0, dropped = 0;
    memset(r, 0, sizeof *r);
    r->node = -1; r->out = -1;
    if (f->n_nodes > 4096 || f->n_nodes < 1) return cmp_fail(r, F_SHAPE, -1, -1);
    /* The funding: the import's funding amount, its root's input and script. */
    if (f->funding_amount_sats != s->funding_amount || f->nodes[0].input_amount != s->funding_amount
        || memcmp(f->nodes[0].spending_spk, s->funding_script, 34))
        return cmp_fail(r, F_FUNDING, -1, -1);
    for (i = 0; i < f->n_nodes; i++) {
        const factory_node_t *nd = &f->nodes[i];
        map[i] = -1;
        sh_d(nd->unsigned_tx.data, nd->unsigned_tx.len, imp_txid[i]);
        if (nd->type == NODE_KICKOFF && nd->is_static_only) {
            map[i] = (int)kept++;
            continue;
        }
        /* Dropped: a one-member leaf kickoff under a kept node, or its leaf state. */
        if (nd->n_signers != 2 || nd->signer_indices[0] != 0 || nd->parent_index < 0) return cmp_fail(r, F_SHAPE, -1, (int)i);
        if (nd->type == NODE_KICKOFF) {
            const factory_node_t *p = &f->nodes[nd->parent_index];
            int sp = map[nd->parent_index];
            uint32_t member = nd->signer_indices[1] - 1;
            if (sp < 0 || sp >= (int)s->n_nodes || nd->parent_vout >= s->node[sp].k) return cmp_fail(r, F_SHAPE, -1, (int)i);
            /* The slot: S has member's channel output exactly where the import's
             * leaf kickoff spends, with the same script and amount. */
            if (s->node[sp].child[nd->parent_vout] != -1 || s->node[sp].term_member[nd->parent_vout] != member
                || nd->spending_spk_len != 34 || memcmp(nd->spending_spk, s->node[sp].out_script[nd->parent_vout], 34)
                || nd->input_amount != s->node[sp].out_amount[nd->parent_vout]
                || p->outputs[nd->parent_vout].amount_sats != nd->input_amount)
                return cmp_fail(r, F_SLOT, sp, (int)nd->parent_vout);
            dropped++;
        } else if (nd->type != NODE_STATE || !nd->is_ps_leaf || f->nodes[nd->parent_index].type != NODE_KICKOFF
                   || f->nodes[nd->parent_index].is_static_only) {
            return cmp_fail(r, F_SHAPE, -1, (int)i);
        }
    }
    r->kept = (uint32_t)kept; r->dropped = (uint32_t)dropped;
    if (kept != s->n_nodes || dropped != s->n) return cmp_fail(r, F_COUNT, -1, -1);
    for (i = 0; i < f->n_nodes; i++) {
        const factory_node_t *nd = &f->nodes[i];
        const snode_t *sn;
        uint8_t tx[1024], sig[32];
        size_t len = nd->unsigned_tx.len, k;
        int sp = map[i];
        if (sp < 0) continue;
        sn = &s->node[sp];
        if (len > sizeof tx || len < 51 || nd->unsigned_tx.data[4] != 1 || nd->unsigned_tx.data[41] != 0)
            return cmp_fail(r, F_LEN, sp, -1);
        memcpy(tx, nd->unsigned_tx.data, len);
        /* Links: the import's own (unpatched) parent txid and index, then S's. */
        if (nd->parent_index < 0) {
            if (sn->parent != -1 || memcmp(tx + 5, s->funding_txid, 32) || rd32(tx + 37) != 0)
                return cmp_fail(r, F_LINK, sp, -1);
        } else {
            if (map[nd->parent_index] != sn->parent || nd->parent_vout != sn->parent_vout
                || memcmp(tx + 5, imp_txid[nd->parent_index], 32) || rd32(tx + 37) != nd->parent_vout)
                return cmp_fail(r, F_LINK, sp, -1);
            memcpy(tx + 5, pat_txid[nd->parent_index], 32);
        }
        le32(tx + 42, 1);                                       /* design 2's nSequence */
        sh_d(tx, len, pat_txid[i]);
        /* Signers: the host, then the node's members in order. */
        if (nd->n_signers != 1 + sn->count || nd->signer_indices[0] != 0) return cmp_fail(r, F_SIGNERS, sp, -1);
        for (k = 1; k < nd->n_signers; k++)
            if (nd->signer_indices[k] != sn->first + k) return cmp_fail(r, F_SIGNERS, sp, -1);
        if (nd->input_amount != sn->spent_amount || nd->spending_spk_len != 34 || memcmp(nd->spending_spk, sn->spent_script, 34))
            return cmp_fail(r, F_SPENT, sp, -1);
        if (!cmp_tx(r, sp, tx, len, nd->input_amount, sn->tx, sn->tx_len, sn->spent_amount, s->R)) return 0;
        if (len != sn->tx_len || memcmp(tx, sn->tx, len)) return cmp_fail(r, F_LEN, sp, -1);
        if (memcmp(pat_txid[i], sn->txid, 32)) return cmp_fail(r, F_TXID, sp, -1);
        sighash1(tx, len, 47, nd->input_amount, nd->spending_spk, sig);
        if (memcmp(sig, sn->sighash, 32)) return cmp_fail(r, F_SIGHASH, sp, -1);
    }
    return 1;
}

/* The import's distribution in capacity mode (factory_compute_distribution_
 * outputs_balanced, no client amounts: its capacity branch), each member's
 * payout script in place of its factory-key script, lock time E; compared
 * with S's, byte for byte, with both txids and both digests. */
static int dist_compare(factory_t *f, const stree_t *s, uint32_t E, int move, cmp_t *r)
{
    tx_output_t outs[MAXM];
    uint8_t stx[4096], stxid[32], ssig[32], itxid[32];
    size_t slen, i;
    if (factory_compute_distribution_outputs_balanced(f, outs, s->n, factory_distribution_fee(f, s->n), NULL, 0) != s->n)
        return cmp_fail(r, F_DIST, -1, -1);
    for (i = 0; i < s->n; i++) { memcpy(outs[i].script_pubkey, PAY[i], 34); outs[i].script_pubkey_len = 34; }
    if (!factory_build_distribution_tx_unsigned(f, outs, s->n, E)) return cmp_fail(r, F_DIST, -1, -1);
    slen = s_distribution(s, E, move, stx, stxid, ssig);
    sh_d(f->dist_unsigned_tx.data, f->dist_unsigned_tx.len, itxid);
    if (f->dist_unsigned_tx.len != slen || memcmp(f->dist_unsigned_tx.data, stx, slen)) {
        /* which output */
        for (i = 0; i < s->n && f->dist_unsigned_tx.len == slen; i++)
            if (memcmp(f->dist_unsigned_tx.data + 47 + 43 * i, stx + 47 + 43 * i, 43)) return cmp_fail(r, F_DIST, -1, (int)i);
        return cmp_fail(r, F_DIST, -1, -1);
    }
    if (memcmp(itxid, stxid, 32) || memcmp(f->dist_sighash, ssig, 32)) return cmp_fail(r, F_DIST, -1, -2);
    return 1;
}

/* ------------------------------------------------------------ part 1 */

typedef struct { const char *name; uint8_t lv[4]; uint32_t nlev; } shape_t;
static const shape_t SHAPES[] = {
    {"[3]", {3}, 1}, {"[4,3]", {4, 3}, 2}, {"[5,3]", {5, 3}, 2}, {"[6,3]", {6, 3}, 2}, {"[7,3]", {7, 3}, 2},
    {"[15,3]", {15, 3}, 2}, {"[4,4,3]", {4, 4, 3}, 3}, {"[5,4,3]", {5, 4, 3}, 3}, {"[8,4,3]", {8, 4, 3}, 3},
};
static const uint32_t NS[] = {2, 3, 4, 8, 23, 64};
static const uint64_t RATES[] = {100, 10000};
static const uint64_t STOCKS[] = {DUST, 799, 50000};
#define E_HEIGHT 290180u

static stree_t ST;                     /* large: static */
static uint32_t n_configs, n_txs, n_skipped;

static void caps_for(uint32_t n, uint64_t R, int uneven, uint64_t *cap)
{
    uint32_t i;
    for (i = 0; i < n; i++) cap[i] = 100000 + reserve_P(R) + (uneven ? 7919ull * i + (i % 3) * 13 : 0);
}

/* One configuration, every stock: S built once; the import built per stock
 * and compared. Returns 1 when it ran (the shape is valid for n). */
static int run_one(uint32_t n, const shape_t *sh_, uint64_t R, int uneven)
{
    uint64_t cap[MAXM], capp[MAXM];
    uint32_t si, i;
    caps_for(n, R, uneven, cap);
    if (!s_build(&ST, n, (const uint8_t(*)[33])MEM, sh_->lv, sh_->nlev, R, cap, NULL)) {
        n_skipped++;
        return 0;
    }
    /* S's own invariants, independent of the import. */
    for (i = 0; i < ST.n_nodes; i++) {
        const snode_t *nd = &ST.node[i];
        uint64_t sum = nd->anchor;
        uint32_t j;
        for (j = 0; j < nd->k; j++) sum += nd->out_amount[j];
        CHECK(nd->tx_len == 64 + 43 * nd->k);
        CHECK(nd->spent_amount - sum == (R * (nd->tx_len + 17) + 999) / 1000);
        CHECK(rd32(nd->tx + 42) == 1 && rd32(nd->tx + nd->tx_len - 4) == 0 && rd32(nd->tx) == 3);
    }
    for (si = 0; si < sizeof STOCKS / sizeof *STOCKS; si++) {
        uint64_t need = 0;
        factory_t *f;
        cmp_t r;
        for (i = 0; i < n; i++) capp[i] = imp_capacity(cap[i], R, STOCKS[si]);
        f = imp_build(n, sh_->lv, sh_->nlev, ST.D, R, capp, STOCKS[si], ST.funding_txid, 0, ST.funding_script, &need);
        CHECK(f != NULL);
        if (!f) { printf("import refused: n %u %s R %llu\n", n, sh_->name, (unsigned long long)R); continue; }
        CHECK(need == ST.funding_amount);
        if (!cut_compare(f, &ST, &r)) {
            CHECK(0);
            printf("DIFFERS: n %u %s R %llu stock %llu: %s at S node %d out %d\n", n, sh_->name, (unsigned long long)R,
                   (unsigned long long)STOCKS[si], FNAME[r.field], r.node, r.out);
        } else {
            CHECK(r.kept == ST.n_nodes && r.dropped == n);
            n_txs += r.kept;
        }
        if (!dist_compare(f, &ST, E_HEIGHT, 0, &r)) {
            CHECK(0);
            printf("DISTRIBUTION DIFFERS: n %u %s R %llu stock %llu: out %d\n", n, sh_->name, (unsigned long long)R,
                   (unsigned long long)STOCKS[si], r.out);
        }
        imp_free(f);
    }
    n_configs++;
    if (VERBOSE) {
        char h[65];
        tohex(ST.node[0].txid, 32, h);
        printf("  n %2u %-8s R %5llu %s: %3u tree txs, D %u, funding %llu, root txid(le) %s\n", n, sh_->name,
               (unsigned long long)R, uneven ? "uneven" : "equal ", ST.n_nodes, ST.D,
               (unsigned long long)ST.funding_amount, h);
    }
    return 1;
}

static void part1_prefix(void)
{
    size_t a, b, c;
    int u;
    for (a = 0; a < sizeof NS / sizeof *NS; a++)
        for (b = 0; b < sizeof SHAPES / sizeof *SHAPES; b++)
            for (c = 0; c < sizeof RATES / sizeof *RATES; c++)
                for (u = 0; u < 2; u++) run_one(NS[a], &SHAPES[b], RATES[c], u);
    printf("part 1: %u configurations, %u tree transactions compared (x %zu stocks), %u shape/size pairs invalid "
           "under terms.md 4.2 and skipped\n",
           n_configs, n_txs / (uint32_t)(sizeof STOCKS / sizeof *STOCKS), sizeof STOCKS / sizeof *STOCKS, n_skipped);
    /* The pinned figures of the note (T1-4, shape [3], 0.1 sat/vB): funding
     * 401,783, 3 tree transactions, channels 100,253. */
    {
        uint64_t cap[MAXM];
        caps_for(4, 100, 0, cap);
        CHECK(s_build(&ST, 4, (const uint8_t(*)[33])MEM, SHAPES[0].lv, 1, 100, cap, NULL));
        CHECK(ST.funding_amount == 401783);
        CHECK(ST.n_nodes == 3);
        CHECK(ST.node[1].out_amount[0] == 100253 && ST.node[2].out_amount[1] == 100253);
        CHECK(imp_capacity(100253, 100, 799) == 98944);   /* the note's c' (5.1) */
        printf("part 1: T1-4 at 0.1 sat/vB: S funding %llu (note: 401,783), %u tree transactions\n",
               (unsigned long long)ST.funding_amount, ST.n_nodes);
    }
}

/* The floors (part 3). Two bounds of the import hold the prefix check:
 *   (i)  it takes no capacity below 546, so c >= 546 + stock + fee(1) +
 *        fee(2) + 480 (with the stock at its 546 floor);
 *   (ii) factory_build_tree refuses a funding below 2 (2 n - 1) (fee(1) +
 *        240) + 1,092 n (terms.md 4.2, "the import's minimum"), sized for
 *        leaf pairs. S funds about 1,300 sat less per member, so (ii) can
 *        bind first. The floor is the smallest equal c that passes both;
 *        at it the import builds and matches S, one sat below it refuses. */
static uint64_t import_minimum(uint32_t n, uint64_t R)
{
    return 2 * (2 * (uint64_t)n - 1) * (fee_k(R, 1) + ANCHOR) + 1092 * (uint64_t)n;
}

static void floor_case(uint32_t n, const shape_t *sh_, uint64_t R)
{
    uint64_t c_cap = DUST + DUST + fee_k(R, 1) + fee_k(R, 2) + 2 * ANCHOR, c, cap[MAXM], capp[MAXM], need, fund0;
    uint32_t i;
    factory_t *f;
    cmp_t r;
    int k;
    /* S's funding is n c + a constant: find the constant at c = c_cap. */
    for (i = 0; i < n; i++) cap[i] = c_cap;
    CHECK(s_build(&ST, n, (const uint8_t(*)[33])MEM, sh_->lv, sh_->nlev, R, cap, NULL));
    fund0 = ST.funding_amount - n * c_cap;
    c = c_cap;
    if (fund0 + n * c < import_minimum(n, R)) c = (import_minimum(n, R) - fund0 + n - 1) / n;
    for (k = 0; k < 2; k++) {
        uint64_t cc = c - (uint64_t)k;                          /* at the floor, then one below */
        for (i = 0; i < n; i++) cap[i] = cc;
        CHECK(s_build(&ST, n, (const uint8_t(*)[33])MEM, sh_->lv, sh_->nlev, R, cap, NULL));
        for (i = 0; i < n; i++) capp[i] = cc >= c_cap - DUST + 1 ? imp_capacity(cc, R, DUST) : 0;
        f = capp[0] ? imp_build(n, sh_->lv, sh_->nlev, ST.D, R, capp, DUST, ST.funding_txid, 0, ST.funding_script, &need)
                    : NULL;
        if (k == 0) CHECK(f && cut_compare(f, &ST, &r));
        else CHECK(f == NULL);
        imp_free(f);
    }
    printf("part 3: n %u %s R %llu: floor c %llu (channel_sat %llu), bound %s; capacity bound alone %llu; "
           "S funding at the floor %llu, import minimum %llu; one sat below, the import refuses\n",
           n, sh_->name, (unsigned long long)R, (unsigned long long)c, (unsigned long long)(c - reserve_P(R)),
           c > c_cap ? "the import's minimum funding" : "capacity >= 546", (unsigned long long)c_cap,
           (unsigned long long)(fund0 + n * c), (unsigned long long)import_minimum(n, R));
}

static void part3_floor(void)
{
    size_t c;
    for (c = 0; c < sizeof RATES / sizeof *RATES; c++) {
        floor_case(2, &SHAPES[0], RATES[c]);
        floor_case(4, &SHAPES[0], RATES[c]);
        floor_case(64, &SHAPES[6], RATES[c]);
    }
}

/* ------------------------------------------------------------ part 2 */

static void expect_caught(const char *what, int kind, uint32_t n, const shape_t *sh_, uint64_t R, int want_field)
{
    uint64_t cap[MAXM], capp[MAXM], need;
    stree_t *good = calloc(1, sizeof *good);
    mut_t mu = {kind, -1};
    factory_t *f;
    cmp_t r;
    uint32_t i;
    int ok;
    if (!good) abort();
    caps_for(n, R, 0, cap);
    /* The import gets the honest inputs: the honest S's funding and caps. */
    CHECK(s_build(good, n, (const uint8_t(*)[33])MEM, sh_->lv, sh_->nlev, R, cap, NULL));
    CHECK(s_build(&ST, n, (const uint8_t(*)[33])MEM, sh_->lv, sh_->nlev, R, cap, &mu));
    for (i = 0; i < n; i++) capp[i] = imp_capacity(cap[i], R, 799);
    f = imp_build(n, sh_->lv, sh_->nlev, good->D, R, capp, 799, good->funding_txid, 0, good->funding_script, &need);
    CHECK(f != NULL);
    if (!f) { free(good); return; }
    CHECK(cut_compare(f, good, &r));                      /* the honest tree passes, same import */
    if (kind == M_DIST_MOVE) {
        CHECK(dist_compare(f, good, E_HEIGHT, 0, &r));
        ok = dist_compare(f, good, E_HEIGHT, 1, &r);
    } else {
        ok = cut_compare(f, &ST, &r);
    }
    CHECK(!ok);
    CHECK(r.field == want_field);
    if (kind != M_CAP_PLUS1 && kind != M_DIST_MOVE) CHECK(r.node == mu.node);
    printf("part 2: %-44s caught: %s at S node %d out %d (n %u %s R %llu)\n", what, FNAME[r.field], r.node, r.out, n,
           sh_->name, (unsigned long long)R);
    imp_free(f);
    free(good);
}

/* A mistake on the import's side is caught the same way. */
static void import_side_caught(void)
{
    uint64_t cap[MAXM], capp[MAXM], need;
    factory_t *f;
    cmp_t r;
    uint32_t i;
    size_t at;
    caps_for(8, 100, 0, cap);
    CHECK(s_build(&ST, 8, (const uint8_t(*)[33])MEM, SHAPES[1].lv, 2, 100, cap, NULL));
    for (i = 0; i < 8; i++) capp[i] = imp_capacity(cap[i], 100, 799);
    f = imp_build(8, SHAPES[1].lv, 2, ST.D, 100, capp, 799, ST.funding_txid, 0, ST.funding_script, &need);
    CHECK(f && cut_compare(f, &ST, &r));
    /* the last kept node's output 0 amount, one sat less */
    for (at = f->n_nodes; at-- > 0;)
        if (f->nodes[at].type == NODE_KICKOFF && f->nodes[at].is_static_only) break;
    f->nodes[at].unsigned_tx.data[47] ^= 1;
    CHECK(!cut_compare(f, &ST, &r));
    CHECK(r.field == F_SLOT || r.field == F_AMOUNT);
    printf("part 2: %-44s caught: %s at S node %d out %d\n", "the import's own byte (an amount)", FNAME[r.field], r.node,
           r.out);
    imp_free(f);
}

static void part2_mutations(void)
{
    const shape_t *s3 = &SHAPES[0], *s43 = &SHAPES[1], *s443 = &SHAPES[6];
    expect_caught("one member's c one sat more (funding)", M_CAP_PLUS1, 4, s3, 100, F_FUNDING);
    expect_caught("one sat moved between two channels", M_AMOUNT_MOVE, 8, s43, 100, F_SLOT);
    expect_caught("one sat moved between two channels", M_AMOUNT_MOVE, 64, s443, 10000, F_SLOT);
    expect_caught("one channel's key (another key)", M_KEY, 4, s3, 100, F_SLOT);
    expect_caught("one channel's key (another key)", M_KEY, 23, s43, 10000, F_SLOT);
    expect_caught("one nSequence 0xFFFFFFFE", M_NSEQ, 8, s43, 100, F_NSEQ);
    expect_caught("two channel outputs swapped", M_ORDER, 4, s3, 100, F_SLOT);
    expect_caught("two channel outputs swapped (uneven c)", M_ORDER, 23, s43, 10000, F_SLOT);
    expect_caught("lock time 1", M_LOCKTIME, 8, s43, 100, F_LOCKTIME);
    expect_caught("one sat from the anchor to the fee", M_FEE, 8, s43, 100, F_AMOUNT);
    expect_caught("distribution: one sat moved between members", M_DIST_MOVE, 8, s43, 100, F_DIST);
    import_side_caught();
}

/* ------------------------------------------------------------ part 4 */

/* Tree transactions of `b` that differ, byte for byte, from `a`'s (same node count). */
static uint32_t n_differ(const stree_t *a, const stree_t *b, int *only)
{
    uint32_t i, d = 0;
    *only = -1;
    if (a->n_nodes != b->n_nodes) abort();
    for (i = 0; i < a->n_nodes; i++)
        if (a->node[i].tx_len != b->node[i].tx_len || memcmp(a->node[i].tx, b->node[i].tx, a->node[i].tx_len)) {
            d++;
            *only = (int)i;
        }
    return d;
}

/* Re-size and re-serialise after editing node L's outputs. */
static void reseal(stree_t *t)
{
    int i;
    uint32_t j;
    for (i = (int)t->n_nodes - 1; i >= 0; i--) {
        snode_t *nd = &t->node[i];
        uint64_t sum = 0;
        for (j = 0; j < nd->k; j++) {
            if (nd->child[j] >= 0) nd->out_amount[j] = t->node[nd->child[j]].spent_amount;
            sum += nd->out_amount[j];
        }
        nd->spent_amount = sum + fee_k(t->R, nd->k) + nd->anchor;
    }
    t->funding_amount = t->node[0].spent_amount;
    memcpy(t->funding_script, t->node[0].spent_script, 34);
    s_serialise(t);
}

static void part4_slot(void)
{
    static stree_t base, x;
    static uint8_t keys2[MAXM + 1][33];
    uint64_t R = 100, cap[MAXM + 1];
    const shape_t *s3 = &SHAPES[0];
    uint32_t n = 8, i, d;
    int L, only;
    uint8_t ab[2][33];
    caps_for(n + 1, R, 0, cap);
    CHECK(s_build(&base, n, (const uint8_t(*)[33])MEM, s3->lv, 1, R, cap, NULL));
    L = last_node_with_two_channels(&base);
    CHECK(L > 0 && base.node[L].k == 2);

    /* (a) A one-member leaf's input in the slot (T's leaf kickoff): its
     * script is KeyAgg(host, m) BIP 86, the channel's. At amount c nothing
     * changes at all: that is E1 itself (part 1). */
    x = base;
    keyagg_spk(HOST, (const uint8_t(*)[33])MEM + base.node[L].term_member[1], 1, x.node[L].out_script[1]);
    reseal(&x);
    d = n_differ(&base, &x, &only);
    CHECK(d == 0);
    printf("part 4 (a): one-member leaf input, amount c, in a channel's slot: %u of %u tree txs differ\n", d, base.n_nodes);

    /* (b) A shared leaf {m, x} in m's slot, x a new member: the slot's script
     * is KeyAgg(host, m, x); the node and every ancestor gain a signer. */
    for (i = 0; i < n + 1; i++) memcpy(keys2[i], MEM[i], 33);
    {
        uint32_t m = base.node[L].term_member[1];
        for (i = n; i > m + 1; i--) memcpy(keys2[i], keys2[i - 1], 33);
        memcpy(keys2[m + 1], OUTSIDER, 33);
        /* same plan, member m's slot widened to {m, outsider}: rebuild on n+1
         * keys with the slot as one output (amount 2c + 200,000 stock + the
         * shared leaf's own fee and anchor, as a K = 2 leaf transaction). */
        x = base;
        x.keys = (const uint8_t(*)[33])keys2;
        for (i = 0; i < x.n_nodes; i++) {
            snode_t *nd = &x.node[i];
            uint32_t j;
            if (nd->first > m) nd->first++;
            else if (nd->first + nd->count > m) nd->count++;
            for (j = 0; j < nd->k; j++)
                if (nd->child[j] < 0 && nd->term_member[j] > m) nd->term_member[j]++;
        }
        s_scripts(&x);
        memcpy(ab[0], MEM[m], 33); memcpy(ab[1], OUTSIDER, 33);
        keyagg_spk(HOST, (const uint8_t(*)[33])ab, 2, x.node[L].out_script[1]);
        x.node[L].out_amount[1] = 2 * cap[0] + 200000 + fee_k(R, 3) + ANCHOR;
        reseal(&x);
        d = n_differ(&base, &x, &only);
        CHECK(d == base.n_nodes);
        CHECK(memcmp(x.funding_script, base.funding_script, 34) != 0);
        printf("part 4 (b): shared leaf {m, new member} in m's slot: %u of %u tree txs differ, funding script differs\n", d,
               base.n_nodes);
    }

    /* (c) Two channels of one last node merged into one shared leaf of the
     * same two members, its output = 2c + fee(k) - fee(k - 1): the node's
     * input is unchanged, so only that node's transaction differs (and so
     * the outpoint of every other output of it). */
    x = base;
    {
        snode_t *nd = &x.node[L];
        uint64_t keep = nd->spent_amount;
        memcpy(ab[0], MEM[nd->term_member[0]], 33); memcpy(ab[1], MEM[nd->term_member[1]], 33);
        keyagg_spk(HOST, (const uint8_t(*)[33])ab, 2, nd->out_script[0]);
        nd->out_amount[0] = nd->out_amount[0] + nd->out_amount[1] + fee_k(R, 2) - fee_k(R, 1);
        nd->k = 1;
        reseal(&x);
        CHECK(x.node[L].spent_amount == keep);
        d = n_differ(&base, &x, &only);
        CHECK(d == 1 && only == L);
        CHECK(x.funding_amount == base.funding_amount && !memcmp(x.funding_script, base.funding_script, 34));
        printf("part 4 (c): two channels of node %d merged into a shared leaf of the same members, amount 2c + %llu: "
               "%u of %u tree txs differ (only node %d)\n", L, (unsigned long long)(fee_k(R, 2) - fee_k(R, 1)), d,
               base.n_nodes, only);
    }

    /* (c') The same merge in a wide node that also has subtrees below it:
     * [15,3] at 23 members, whose root pays 8 two-member nodes and 7
     * channels. The funding is unchanged, but the root's txid changes, so
     * every transaction below it changes its outpoint. */
    {
        static stree_t b2, x2;
        uint64_t cap2[MAXM];
        snode_t *nd;
        uint32_t j, k0;
        caps_for(23, R, 0, cap2);
        CHECK(s_build(&b2, 23, (const uint8_t(*)[33])MEM, SHAPES[5].lv, 2, R, cap2, NULL));
        x2 = b2;
        nd = &x2.node[0];
        for (j = 0; j + 1 < nd->k; j++)
            if (nd->child[j] < 0 && nd->child[j + 1] < 0) break;
        CHECK(j + 1 < nd->k);
        k0 = nd->k;
        memcpy(ab[0], MEM[nd->term_member[j]], 33); memcpy(ab[1], MEM[nd->term_member[j + 1]], 33);
        keyagg_spk(HOST, (const uint8_t(*)[33])ab, 2, nd->out_script[j]);
        nd->out_amount[j] += nd->out_amount[j + 1] + fee_k(R, k0) - fee_k(R, k0 - 1);
        for (i = j + 1; i + 1 < k0; i++) {
            nd->child[i] = nd->child[i + 1]; nd->term_member[i] = nd->term_member[i + 1];
            nd->out_amount[i] = nd->out_amount[i + 1]; memcpy(nd->out_script[i], nd->out_script[i + 1], 34);
        }
        nd->k = k0 - 1;
        for (i = 1; i < x2.n_nodes; i++)            /* children after the merged slot move up one output */
            if (x2.node[i].parent == 0 && x2.node[i].parent_vout > j) x2.node[i].parent_vout--;
        reseal(&x2);
        d = n_differ(&b2, &x2, &only);
        CHECK(x2.funding_amount == b2.funding_amount);
        printf("part 4 (c'): the same merge on a 15-wide root (23 members): funding unchanged, %u of %u tree txs differ "
               "(the root, so every txid below it)\n", d, b2.n_nodes);
        CHECK(d == b2.n_nodes);
    }

    /* (d) The coordinator's candidate X: both channels kept and a stock of
     * the two members and the host added as a sibling output. The node grows
     * by one output, so its fee and input change, and so does every ancestor
     * and the funding. */
    x = base;
    {
        snode_t *nd = &x.node[L];
        memcpy(ab[0], MEM[nd->term_member[0]], 33); memcpy(ab[1], MEM[nd->term_member[1]], 33);
        keyagg_spk(HOST, (const uint8_t(*)[33])ab, 2, nd->out_script[2]);
        nd->out_amount[2] = 200000;
        nd->child[2] = -2;
        nd->k = 3;
        reseal(&x);
        d = n_differ(&base, &x, &only);
        CHECK(d == base.n_nodes && x.funding_amount != base.funding_amount);
        printf("part 4 (d): X (a stock added beside the two channels): %u of %u tree txs differ, funding %llu -> %llu\n",
               d, base.n_nodes, (unsigned long long)base.funding_amount, (unsigned long long)x.funding_amount);
    }

    /* (e) One channel's slot holding a shared leaf of {m, its sibling} while
     * the sibling's channel stays: the sibling would be in two slots; the
     * shared leaf's amount is not c, so every ancestor changes. */
    x = base;
    {
        snode_t *nd = &x.node[L];
        memcpy(ab[0], MEM[nd->term_member[0]], 33); memcpy(ab[1], MEM[nd->term_member[1]], 33);
        keyagg_spk(HOST, (const uint8_t(*)[33])ab, 2, nd->out_script[1]);
        nd->out_amount[1] = cap[0] + 200000 + fee_k(R, 3) + ANCHOR;
        reseal(&x);
        d = n_differ(&base, &x, &only);
        CHECK(d == base.n_nodes);
        printf("part 4 (e): one slot -> shared leaf at its own amount (not c): %u of %u tree txs differ\n", d, base.n_nodes);
        /* at amount exactly c, only the node: */
        x = base;
        keyagg_spk(HOST, (const uint8_t(*)[33])ab, 2, x.node[L].out_script[1]);
        reseal(&x);
        d = n_differ(&base, &x, &only);
        CHECK(d == 1 && only == L);
        printf("part 4 (e'): the same at amount exactly c: %u of %u differ (only node %d; the shared leaf must then fit "
               "2 members' channels and its stock into c)\n", d, base.n_nodes, only);
    }
}


/* ------------------------------------------------------------ part 5 */

static gz_tree_t PT;
static gz_tree_import_t PIM;

static void part5_product(void)
{
    gz_tree_crypto_t cr;
    uint32_t configs = 0, txs = 0;
    size_t a, b, c;
    gz_tree_secp_crypto(test_ctx(), &cr);
    for (a = 0; a < sizeof NS / sizeof *NS; a++)
        for (b = 0; b < sizeof SHAPES / sizeof *SHAPES; b++)
            for (c = 0; c < sizeof RATES / sizeof *RATES; c++) {
                uint64_t cap[MAXM];
                gz_tree_build_in_t bi;
                int32_t at;
                uint32_t i;
                caps_for(NS[a], RATES[c], 0, cap);
                if (!s_build(&ST, NS[a], (const uint8_t(*)[33])MEM, SHAPES[b].lv, SHAPES[b].nlev, RATES[c], cap, NULL))
                    continue;
                memset(&bi, 0, sizeof bi);
                bi.profile = GZ_TREE_PROFILE_D2;
                bi.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
                bi.levels = SHAPES[b].lv;
                bi.n_levels = SHAPES[b].nlev;
                bi.fixed_levels = (uint8_t)ST.D;
                bi.n_members = NS[a];
                bi.host_key = HOST;
                bi.member_keys = (const uint8_t(*)[33])MEM;
                bi.end_height = E_HEIGHT;
                bi.tree_feerate = RATES[c];
                bi.lstock_csv = 144;
                memcpy(bi.funding_txid, ST.funding_txid, 32);
                bi.funding_amount = ST.funding_amount;
                memcpy(bi.funding_script, ST.funding_script, 34);
                bi.capacity = cap[0];
                CHECK(gz_tree_build(&bi, &cr, &PT) == GZ_TREE_B_OK);
                CHECK(PT.n_nodes == ST.n_nodes);
                for (i = 0; i < PT.n_nodes && i < ST.n_nodes; i++) {
                    CHECK(PT.node[i].tx_len == ST.node[i].tx_len
                          && memcmp(PT.node[i].tx, ST.node[i].tx, ST.node[i].tx_len) == 0);
                    CHECK(memcmp(PT.node[i].txid, ST.node[i].txid, 32) == 0);
                    CHECK(memcmp(PT.node[i].sighash, ST.node[i].sighash, 32) == 0);
                    txs++;
                }
                CHECK(gz_tree_solo_tree_check(&PT, &bi, &cr, &at) == GZ_CHK_OK);
                /* the product's prefix check, where the import can build (n >= 2 under its minimum) */
                CHECK(gz_tree_import_build(test_ctx(), &bi, &PIM) == GZ_TREE_I_OK);
                CHECK(gz_tree_solo_prefix_check(&bi, &PT, &PIM, &at) == GZ_CHK_OK);
                if (VERBOSE) printf("  part 5: n %u %s R %llu: product = S, prefix check passes\n", NS[a], SHAPES[b].name,
                                    (unsigned long long)RATES[c]);
                configs++;
            }
    printf("part 5: %u equal-capacity configurations: product builder = S on %u tree transactions; "
           "product prefix check passes on each\n", configs, txs);
}

int main(int argc, char **argv)
{
    VERBOSE = argc > 1 && !strcmp(argv[1], "-v");
    /* This file's SHA-256 against FIPS 180-2 ("abc") and its two-block vector. */
    {
        uint8_t h[32];
        sh((const uint8_t *)"abc", 3, h);
        CHECK(eqhex(h, 32, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
        sh((const uint8_t *)"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, h);
        CHECK(eqhex(h, 32, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    }
    make_keys();
    part1_prefix();
    part3_floor();
    part2_mutations();
    part4_slot();
    part5_product();
    return check_done();
}

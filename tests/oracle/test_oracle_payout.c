/* Design 2's payouts built twice (docs/design-2026-12/DESIGN-2-BUILD.md 2.4 (c),
 * piece B5): core/tree/payout.c against upstream draft #508's
 * factory_payout.c at 6e79b537 (tests/oracle/, run as oracle_508).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * #508 differs from our decisions in three things a payout's bytes carry
 * (2.2): its tree transactions and payouts use nSequence 0xFFFFFFFE (the leaf
 * kickoff 0xFFFFFFFF), ours 1; its payouts pay each member's factory key
 * (BIP 86), ours the member's payout script; and so its payouts spend its
 * own tree's txids. Everything else must be the same bytes. So, for every
 * case, before comparing:
 *
 *   the tree, top-down in #508's node order: (1) each transaction's
 *   outpoint is checked to be its UNPATCHED parent's txid and output index
 *   (the funding outpoint for the root), proving #508's links; (2) its
 *   nSequence is checked to be #508's value for its kind, then set to 1;
 *   (3) its outpoint txid is rewritten to the rebuilt parent's txid; (4) its
 *   txid is recomputed. Then every byte equals the rules' tree (gz_tree_build).
 *
 *   each payout: its outpoint is checked to be the unpatched txid of the
 *   node it spends; its nSequence checked to be 0xFFFFFFFE, then set to 1;
 *   each member output's script checked to be BIP 86 of that member's
 *   factory key (computed here from the key, independently of both
 *   builders), then replaced by the member's payout script; the outpoint
 *   rewritten to the rebuilt tree's txid. Then every byte equals
 *   gz_payout_tx's, and #508's own sighash equals gz_tx_sighash1 over #508's
 *   unpatched bytes.
 *
 *   the distribution: the funding outpoint and nSequence 0xFFFFFFFE are the
 *   same in both (no rewrite); only the scripts are normalised as above.
 *
 * Amounts, member order, the anchor, the version, the lock time E and the
 * set of outputs that get a payout are never normalised: a difference there
 * is a finding, printed with its case and first differing byte.
 *
 * Cases: every T1 shape from 3 to 16 members at 100, 1,000 and 10,000
 * sat/kvB, and, at 100 and 10,000 sat/kvB with every interior level fixed,
 * the single level {3} from 1 to 27 members (depths 0 to 5) and {4, 3} and
 * {8, 3} up to 32 members; one member a leaf (K = 1) throughout, at
 * channel_sat 100,000 + P(R). Vectors X10 to X14 are owed (spec/exit.md
 * 11.5), not yet in tools/spec-vectors.py; when they land they are cases here.
 *
 * SCOPE: only what #508 models is compared. #508 at 6e79b537 builds no
 * payout on a leaf kickoff's output; core/tree/payout.c now builds the
 * KICKOFF PAYOUT there (B0-1; exit.md 3.1, owner OD-1 (a)), one per
 * one-member leaf. Those payouts have no second build here and are EXCLUDED,
 * by kind and position only (a TREE payout whose spent node is a leaf
 * kickoff): exactly n per case (K = 1), 2,923 over the 176 cases, both counts
 * checked, so the exclusion can neither grow nor hide any other payout. Every
 * other transaction (tree transactions, the distribution, and the tree,
 * channel and spare payouts) must still be equal byte for byte: one satoshi
 * off is a finding.
 * [MILESTONE-ONLY] As P-8 of docs/MILESTONE-TEMPORARY.md: the kickoff payout
 * exists for K = 1 leaves only. Real 1.0: a payout at E on the K > 1 leaf
 * kickoff's output (02 C-16), whose second build this oracle will need (no
 * upstream reference models it yet). Designed:
 * docs/full-scope/02-liquidity-sales.md 4.
 *
 * Rules off (the comparison is not vacuous): skipping any one normalisation
 * makes exactly the transactions it covers differ; one satoshi moved in our
 * payouts makes every compared payout differ; a payout with E - 1 differs;
 * a tree payout #508 does model, dropped from its answer, is a difference and
 * not excluded.
 *
 * THE MEMBER'S OWN COMPUTATION (G43; core/tree/crosscheck.c). `random N SEED`
 * asks #508 for the payouts of N random valid terms (3 to 64 members, spare
 * rule 1: its capacity mode), compares them with the builder as above, and
 * gives #508's normalised bytes, not the builder's, to the check a member
 * runs before it signs, which must accept them exactly. The kickoff payouts
 * #508 does not model are filled in from the builder. Then one satoshi moved
 * in one of #508's payouts is refused, at that payout.
 *
 * usage: test_oracle_payout <oracle_508> <work directory> [random N SEED]
 *
 * THE KEYS ARE TEST KEYS (terms.md section 11). */
#include "random_terms.h"
#include "tree_test.h"
#include "gazpacho/tree_import.h"

#include <errno.h>
#include <sys/stat.h>

#define FUND_LABEL "gazpacho test funding"
#define TIP 290000u
#define END (TIP + 144 + 36)
#define PAYOUT_TX_CAP (64 + 43 * (GZ_PAYOUT_MAX_MEMBERS + 1))

/* Normalisations a rules-off case leaves out, and faults it puts in our bytes. */
enum { SKIP_OUTPOINT = 1, SKIP_NSEQ = 2, SKIP_SCRIPT = 4, OUR_AMOUNT = 8, DROP_THEIR_TREE_PAYOUT = 16 };

static const char *ORACLE, *WORK;
static gz_tree_crypto_t CR;
static uint8_t HOST[33];
static uint8_t MEMBERS[GZ_TREE_MAX_MEMBERS][33];
static uint8_t SCRIPTS[GZ_TREE_MAX_MEMBERS][34];    /* payout scripts */
static uint8_t FKEY[GZ_TREE_MAX_MEMBERS][34];       /* BIP 86 of the factory keys: where #508 pays */
static gz_tree_t TREE;
static gz_payouts_t PAY;

/* #508's output, parsed. */
typedef struct {
    int parent;
    unsigned pvout;
    size_t len;
    uint8_t tx[GZ_TREE_MAX_TX];
} onode_t;
typedef struct {
    unsigned node, vout;
    int kind;                                   /* 1 tree, 2 channel, 3 stock */
    uint32_t n_m;
    uint32_t mem[GZ_PAYOUT_MAX_MEMBERS + 1];    /* participants: member m is m + 1 */
    uint64_t amount;
    uint8_t spk[34];
    size_t len;
    uint8_t tx[PAYOUT_TX_CAP];
    uint8_t sighash[32];
} opay_t;
static struct {
    int refused;
    size_t n_nodes, n_pay, dlen;
    onode_t node[GZ_TREE_MAX_NODES];
    opay_t pay[GZ_PAYOUT_MAX];
    uint8_t dist[PAYOUT_TX_CAP];
    uint8_t dsig[32];
} OR;

/* Totals over every case, printed at the end. */
static unsigned long CASES, NODES_EQ, PAYOUTS_EQ, DISTS_EQ, DIFFS, KICKOFF_EXCLUDED;
static int COUNTING;                                /* set by one_case only */
static unsigned long LAST_EXCLUDED;                 /* kickoff payouts excluded by the last compare() */
/* The kickoff payouts of the 176 cases: one per member (K = 1), so
 * 3 x (3 + ... + 16) + 2 x ((1 + ... + 27) + (17 + ... + 32) + (9 + ... + 32)). */
#define KICKOFF_EXCLUDED_TOTAL 2923ul

/* #508's payouts after normalisation, at the builder's places, for the
 * member's own check; filled by compare() when CAPTURE is set. */
typedef struct {
    uint8_t tx[PAYOUT_TX_CAP];
    size_t len;
    uint64_t amount;
    uint8_t script[34], leaf[32], sighash[32];
    int has_leaf, theirs;
    uint32_t first, count;
} held_t;
static held_t HELD[GZ_PAYOUT_MAX];
static int CAPTURE;

static void capture(size_t k, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t *script, uint32_t first,
                    uint32_t count, int theirs)
{
    held_t *h = &HELD[k];
    if (!CAPTURE) return;
    memcpy(h->tx, tx, len);
    h->len = len;
    h->amount = amount;
    memcpy(h->script, script, 34);
    h->has_leaf = PAY.p[k].has_merkle;              /* #508's payouts do not name the leaf */
    memcpy(h->leaf, PAY.p[k].merkle, 32);
    h->first = first;
    h->count = count;
    h->theirs = theirs;
    CHECK(gz_tx_sighash1(tx, len, amount, script, 34, h->sighash));
}

/* A payout #508 does not model: the kickoff payout, a TREE payout on a leaf
 * kickoff's output (B0-1). Decided from the rules' tree, never from #508's
 * answer. [MILESTONE-ONLY] see the file comment (P-8). */
static int kickoff_payout(const gz_payout_t *p)
{
    return p->kind == GZ_PAYOUT_TREE && p->node >= 0 && (size_t)p->node < TREE.n_nodes
           && TREE.node[p->node].kind == GZ_NODE_LEAF_KICKOFF;
}

static void keys(uint32_t n)
{
    uint32_t i;
    char label[64];
    test_pub("host", HOST);
    for (i = 0; i < n; i++) {
        uint8_t pub[33], tw[32];
        secp256k1_pubkey pk;
        secp256k1_xonly_pubkey x, q;
        snprintf(label, sizeof label, "member %u factory", i + 1);
        test_pub(label, MEMBERS[i]);
        snprintf(label, sizeof label, "member %u payout", i + 1);
        test_pub(label, pub);
        SCRIPTS[i][0] = 0x51; SCRIPTS[i][1] = 0x20;
        memcpy(SCRIPTS[i] + 2, pub + 1, 32);
        /* BIP 86 of the factory key: x-only, tweaked by TH("TapTweak", x). */
        if (!secp256k1_ec_pubkey_parse(test_ctx(), &pk, MEMBERS[i], 33)
            || !secp256k1_xonly_pubkey_from_pubkey(test_ctx(), &x, NULL, &pk)
            || !secp256k1_tagged_sha256(test_ctx(), tw, (const unsigned char *)"TapTweak", 8, MEMBERS[i] + 1, 32)
            || !secp256k1_xonly_pubkey_tweak_add(test_ctx(), &pk, &x, tw)
            || !secp256k1_xonly_pubkey_from_pubkey(test_ctx(), &q, NULL, &pk))
            abort();
        FKEY[i][0] = 0x51; FKEY[i][1] = 0x20;
        if (!secp256k1_xonly_pubkey_serialize(test_ctx(), FKEY[i] + 2, &q)) abort();
    }
}

/* Inputs for n members under `levels`, D fixed levels, at `rate`, funded for
 * channel_sat 100,000 + P(rate) (terms.md 4.4), in the D2 profile. */
static int inputs(const uint8_t *levels, size_t nl, uint8_t D, uint32_t n, uint64_t rate, gz_tree_build_in_t *in)
{
    uint8_t internal[32], q[32];
    keys(n);
    memset(in, 0, sizeof *in);
    in->profile = GZ_TREE_PROFILE_D2;
    in->levels = levels; in->n_levels = nl; in->fixed_levels = D; in->n_members = n;
    in->host_key = HOST; in->member_keys = (const uint8_t(*)[33])MEMBERS;
    in->end_height = END; in->tree_feerate = rate; in->lstock_csv = 144;
    if (!gz_tree_requirement(levels, nl, n, 100000 + gz_tree_payout_reserve(rate), rate, &in->funding_amount)) return 0;
    tr_sha256((const uint8_t *)FUND_LABEL, strlen(FUND_LABEL), in->funding_txid);
    in->funding_vout = 0;
    if (!CR.agg_tweak(CR.ctx, HOST, (const uint8_t(*)[33])MEMBERS, n, NULL, internal, q)) abort();
    in->funding_script[0] = 0x51; in->funding_script[1] = 0x20;
    memcpy(in->funding_script + 2, q, 32);
    return 1;
}

static void fhex(FILE *f, const uint8_t *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) fprintf(f, "%02x", b[i]);
}

static int hexto(const char *s, uint8_t *out, size_t cap, size_t *len)
{
    size_t n = strlen(s), i;
    if (n % 2 || n / 2 > cap) return 0;
    for (i = 0; i < n / 2; i++) {
        unsigned v;
        if (sscanf(s + 2 * i, "%2x", &v) != 1) return 0;
        out[i] = (uint8_t)v;
    }
    if (len) *len = n / 2;
    return 1;
}

/* Run #508 on `in` (end height E) and parse its output into OR. 1 on a
 * complete answer (built or refused), 0 on a broken run. */
static int run_oracle(const gz_tree_build_in_t *in, uint32_t E)
{
    char path[512], cmd[1200];
    static char line[2 * PAYOUT_TX_CAP + 4096];
    FILE *f, *p;
    size_t i;
    int done = 0;
    if (mkdir(WORK, 0700) != 0 && errno != EEXIST) return 0;
    snprintf(path, sizeof path, "%s/request.txt", WORK);
    if (!(f = fopen(path, "w"))) return 0;
    fprintf(f, "levels %zu", in->n_levels);
    for (i = 0; i < in->n_levels; i++) fprintf(f, " %u", in->levels[i]);
    fprintf(f, "\nfixed %u\ncsv %u\nrate %llu\nend %u\nfunding ", in->fixed_levels, in->lstock_csv,
            (unsigned long long)in->tree_feerate, E);
    fhex(f, in->funding_txid, 32);
    fprintf(f, " %u %llu ", in->funding_vout, (unsigned long long)in->funding_amount);
    fhex(f, in->funding_script, 34);
    if (in->spare_rule == GZ_TREE_SPARE_RULE_1)
        fprintf(f, "\ncapacity %llu %llu", (unsigned long long)in->capacity, (unsigned long long)gz_tree_spare_min(in->tree_feerate));
    fprintf(f, "\nhost ");
    fhex(f, in->host_key, 33);
    for (i = 0; i < in->n_members; i++) {
        fprintf(f, "\nmember ");
        fhex(f, in->member_keys[i], 33);
    }
    fprintf(f, "\n");
    if (fclose(f) != 0) return 0;
    snprintf(cmd, sizeof cmd, "'%s' '%s'", ORACLE, path);
    if (!(p = popen(cmd, "r"))) return 0;
    OR.refused = 0;
    OR.n_nodes = OR.n_pay = OR.dlen = 0;
    while (fgets(line, sizeof line, p)) {
        static char a[10][2 * PAYOUT_TX_CAP + 8];
        int k;
        line[strcspn(line, "\n")] = 0;
        k = sscanf(line, "%s %s %s %s %s %s %s %s %s", a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8]);
        if (k < 1) continue;
        if (!strcmp(a[0], "node") && k == 5 && OR.n_nodes < GZ_TREE_MAX_NODES) {
            onode_t *o = &OR.node[OR.n_nodes++];
            o->parent = atoi(a[2]);
            o->pvout = (unsigned)strtoul(a[3], NULL, 10);
            if ((size_t)atoi(a[1]) != OR.n_nodes - 1 || !hexto(a[4], o->tx, sizeof o->tx, &o->len)) break;
        } else if (!strcmp(a[0], "payout") && k == 9 && OR.n_pay < GZ_PAYOUT_MAX) {
            opay_t *o = &OR.pay[OR.n_pay++];
            char *s = a[4], *e;
            size_t sl;
            o->node = (unsigned)strtoul(a[1], NULL, 10);
            o->vout = (unsigned)strtoul(a[2], NULL, 10);
            o->kind = atoi(a[3]);
            for (o->n_m = 0; *s && o->n_m <= GZ_PAYOUT_MAX_MEMBERS; s = *e ? e + 1 : e)
                o->mem[o->n_m++] = (uint32_t)strtoul(s, &e, 10);
            o->amount = strtoull(a[5], NULL, 10);
            if (!hexto(a[6], o->spk, 34, &sl) || sl != 34 || !hexto(a[7], o->tx, sizeof o->tx, &o->len)
                || !hexto(a[8], o->sighash, 32, &sl) || sl != 32)
                break;
        } else if (!strcmp(a[0], "dist") && k == 3) {
            size_t sl;
            if (!hexto(a[1], OR.dist, sizeof OR.dist, &OR.dlen) || !hexto(a[2], OR.dsig, 32, &sl) || sl != 32) break;
        } else if (!strcmp(a[0], "refused")) {
            OR.refused = 1;
        } else if (!strcmp(a[0], "end") && k == 1) {
            done = 1;
        } else {
            printf("oracle_508: unexpected line: %.80s\n", line);
            break;
        }
    }
    {
        int st = pclose(p);
        if (OR.refused) return st != -1;
        return done && st == 0;
    }
}

/* Where input 0's outpoint, nSequence and output i's script sit in tx. */
static int in0(const uint8_t *tx, size_t len, size_t *op_at, size_t *seq_at, uint32_t *seq)
{
    gz_tx_info_t info;
    const uint8_t *op;
    size_t sl;
    if (!gz_tx_parse(tx, len, &info) || info.n_in != 1 || !gz_tx_input(tx, len, &info, 0, &op, &sl, seq)) return 0;
    *op_at = (size_t)(op - tx);
    *seq_at = *op_at + 36 + 1 + sl;
    return sl == 0;
}

static void le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

/* Replace each member output's BIP 86 factory-key script by the member's
 * payout script; members[j] is output j's participant (member + 1). */
static int norm_scripts(uint8_t *tx, size_t len, const uint32_t *members, uint32_t n)
{
    gz_tx_info_t info;
    uint32_t j;
    if (!gz_tx_parse(tx, len, &info) || info.n_out != (size_t)n + 1) return 0;
    for (j = 0; j < n; j++) {
        uint64_t a;
        const uint8_t *sc;
        size_t sl;
        uint32_t m = members[j];
        if (m < 1 || m > TREE.n_members || !gz_tx_output(tx, len, &info, j, &a, &sc, &sl) || sl != 34) return 0;
        CHECK(memcmp(sc, FKEY[m - 1], 34) == 0);            /* #508 pays the factory key (2.2) */
        memcpy(tx + (sc - tx), SCRIPTS[m - 1], 34);
    }
    return 1;
}

static size_t first_diff(const uint8_t *a, size_t la, const uint8_t *b, size_t lb)
{
    size_t i;
    for (i = 0; i < la && i < lb; i++)
        if (a[i] != b[i]) return i;
    return i;
}

static void report(const char *label, const char *what, long idx, const uint8_t *ours, size_t lo, const uint8_t *theirs,
                   size_t lt)
{
    char *h1 = malloc(2 * lo + 1), *h2 = malloc(2 * lt + 1);
    if (!h1 || !h2) abort();
    tohex(ours, lo, h1);
    tohex(theirs, lt, h2);
    printf("DIFF %s %s %ld: first difference at byte %zu (lengths %zu and %zu)\n  ours    %s\n  #508    %s\n", label, what,
           idx, first_diff(ours, lo, theirs, lt), lo, lt, h1, h2);
    free(h1);
    free(h2);
}

/* One case: both builds, the normalisation (less `flags`'s skipped steps),
 * then every byte. Returns the number of transactions that differ, or -1 if
 * a structural check failed (counted by CHECK). Prints each difference when
 * `verbose`. */
static long compare(const char *label, const gz_tree_build_in_t *in, unsigned flags, int verbose)
{
    static uint8_t raw_txid[GZ_TREE_MAX_NODES][32], new_txid[GZ_TREE_MAX_NODES][32];
    static uint8_t buf[PAYOUT_TX_CAP], ours[PAYOUT_TX_CAP];
    static int used[GZ_PAYOUT_MAX];
    long diffs = 0;
    size_t i, op_at, seq_at, len, n_kick = 0;
    uint32_t seq;
    uint8_t txid[32], sh[32];

    LAST_EXCLUDED = 0;
    if (gz_tree_build(in, &CR, &TREE) != GZ_TREE_B_OK) { CHECK(!"the rules build the tree"); return -1; }
    if (gz_tree_payouts(&TREE, END, in->tree_feerate, &PAY) != GZ_PAYOUT_OK) { CHECK(!"the rules build the payouts"); return -1; }
    if (!run_oracle(in, END) || OR.refused) { printf("%s: #508 %s\n", label, OR.refused ? "refused" : "did not run"); CHECK(0); return -1; }
    if (flags & DROP_THEIR_TREE_PAYOUT) {          /* rules off: #508 "forgets" its first tree payout */
        for (i = 0; i < OR.n_pay && OR.pay[i].kind != 1; i++) {}
        CHECK(i < OR.n_pay);
        if (i < OR.n_pay) { memmove(&OR.pay[i], &OR.pay[i + 1], (OR.n_pay - i - 1) * sizeof OR.pay[0]); OR.n_pay--; }
    }

    /* The tree, top-down. */
    CHECK(OR.n_nodes == TREE.n_nodes);
    if (OR.n_nodes != TREE.n_nodes) return -1;
    for (i = 0; i < OR.n_nodes; i++) {
        const onode_t *o = &OR.node[i];
        const gz_tree_node_t *t = &TREE.node[i];
        const uint8_t *want_txid = o->parent < 0 ? in->funding_txid : raw_txid[o->parent];
        uint32_t want_vout = o->parent < 0 ? in->funding_vout : o->pvout, want_seq;
        gz_tx_txid(o->tx, o->len, raw_txid[i]);
        if (!in0(o->tx, o->len, &op_at, &seq_at, &seq) || o->parent >= (int)i) { CHECK(!"a parent before its child"); return -1; }
        /* (1) #508's own link, before anything is changed */
        CHECK(memcmp(o->tx + op_at, want_txid, 32) == 0);
        CHECK(o->tx[op_at + 32] == (uint8_t)want_vout && o->tx[op_at + 33] == (uint8_t)(want_vout >> 8) && o->tx[op_at + 34] == 0
              && o->tx[op_at + 35] == 0);
        CHECK(o->parent == t->parent && o->pvout == t->parent_vout);
        /* (2) #508's nSequence for the kind (2.2), then ours */
        want_seq = t->kind == GZ_NODE_LEAF_KICKOFF ? 0xffffffffu : 0xfffffffeu;
        CHECK(seq == want_seq);
        memcpy(buf, o->tx, o->len);
        if (!(flags & SKIP_NSEQ)) le32(buf + seq_at, GZ_TREE_D2_NSEQUENCE);
        /* (3) the rebuilt parent's txid */
        if (!(flags & SKIP_OUTPOINT) && o->parent >= 0) memcpy(buf + op_at, new_txid[o->parent], 32);
        /* (4) */
        gz_tx_txid(buf, o->len, new_txid[i]);
        if (o->len != t->tx_len || memcmp(buf, t->tx, o->len) != 0) {
            diffs++;
            if (verbose) report(label, "tree node", (long)i, t->tx, t->tx_len, buf, o->len);
        } else {
            CHECK(memcmp(new_txid[i], t->txid, 32) == 0);
            NODES_EQ += !flags && COUNTING;
        }
    }

    /* Every payout of the tree: the same outputs, one each, nothing else,
     * except the kickoff payouts, which #508 does not build. */
    memset(used, 0, sizeof used);
    for (i = 1; i < PAY.n; i++) n_kick += (size_t)kickoff_payout(&PAY.p[i]);
    CHECK(OR.n_pay + 1 + n_kick == PAY.n || (flags & DROP_THEIR_TREE_PAYOUT));
    for (i = 0; i < OR.n_pay; i++) {
        opay_t *o = &OR.pay[i];
        const gz_payout_t *p = NULL;
        size_t k;
        uint32_t m;
        int kind = o->kind == 1 ? GZ_PAYOUT_TREE : o->kind == 2 ? GZ_PAYOUT_CHANNEL : o->kind == 3 ? GZ_PAYOUT_SPARE : 0;
        for (k = 1; k < PAY.n; k++)
            if (PAY.p[k].node == (int)o->node && PAY.p[k].vout == o->vout) { p = &PAY.p[k]; break; }
        if (!p || used[k] || o->node >= OR.n_nodes) {
            printf("DIFF %s payout of %u:%u: #508 builds one, the rules none\n", label, o->node, o->vout);
            CHECK(0);
            diffs++;
            continue;
        }
        used[k] = 1;
        CHECK(p->kind == kind);
        /* the members: the same, in member order */
        CHECK(o->n_m == p->count);
        for (m = 0; m < o->n_m && m < p->count; m++) CHECK(o->mem[m] == (uint32_t)p->first + m + 1);
        /* the spent output: the same amount and script (the trees are equal) */
        CHECK(o->amount == p->spent_amount && memcmp(o->spk, p->spent_script, 34) == 0);
        /* #508's sighash is BIP 341's over its own bytes, by our function */
        CHECK(gz_tx_sighash1(o->tx, o->len, o->amount, o->spk, 34, sh) && memcmp(sh, o->sighash, 32) == 0);
        /* normalise */
        if (!in0(o->tx, o->len, &op_at, &seq_at, &seq)) { CHECK(0); return -1; }
        CHECK(memcmp(o->tx + op_at, raw_txid[o->node], 32) == 0 && o->tx[op_at + 32] == (uint8_t)o->vout);
        CHECK(seq == 0xfffffffeu);
        memcpy(buf, o->tx, o->len);
        if (!(flags & SKIP_NSEQ)) le32(buf + seq_at, GZ_TREE_D2_NSEQUENCE);
        if (!(flags & SKIP_OUTPOINT)) memcpy(buf + op_at, new_txid[o->node], 32);
        if (!(flags & SKIP_SCRIPT) && !norm_scripts(buf, o->len, o->mem, o->n_m)) { CHECK(0); return -1; }
        capture(k, buf, o->len, o->amount, o->spk, o->mem[0] - 1, o->n_m, 1);
        /* ours */
        if (gz_payout_tx(&PAY, p, (const uint8_t(*)[34])SCRIPTS, ours, sizeof ours, &len, txid, sh) != GZ_PAYOUT_OK) {
            CHECK(0);
            return -1;
        }
        if (flags & OUR_AMOUNT) { ours[47]++; ours[47 + 43]--; }   /* one satoshi from output 1 (or the anchor) to output 0 */
        if (len != o->len || memcmp(ours, buf, len) != 0) {
            diffs++;
            if (verbose) report(label, "payout of node", (long)o->node * 100 + o->vout, ours, len, buf, o->len);
        } else if (!flags) {
            uint8_t h[32];
            CHECK(gz_tx_sighash1(buf, len, o->amount, o->spk, 34, h) && memcmp(h, sh, 32) == 0);
            PAYOUTS_EQ += COUNTING;
        }
    }
    for (i = 1; i < PAY.n; i++)
        if (!used[i] && kickoff_payout(&PAY.p[i])) {
            LAST_EXCLUDED++;                        /* out of scope: no second build (file comment) */
            if (CAPTURE) {
                CHECK(gz_payout_tx(&PAY, &PAY.p[i], (const uint8_t(*)[34])SCRIPTS, ours, sizeof ours, &len, txid, sh) == GZ_PAYOUT_OK);
                capture(i, ours, len, PAY.p[i].spent_amount, PAY.p[i].spent_script, PAY.p[i].first, PAY.p[i].count, 0);
            }
        } else if (!used[i]) {
            printf("DIFF %s payout of %d:%u: the rules build one, #508 none\n", label, PAY.p[i].node, PAY.p[i].vout);
            CHECK(flags & DROP_THEIR_TREE_PAYOUT);
            diffs++;
        }
    CHECK(LAST_EXCLUDED == n_kick);                 /* every kickoff payout unmatched: #508 builds none */

    /* The distribution: the funding outpoint and nSequence as they are. */
    {
        static uint32_t all[GZ_TREE_MAX_MEMBERS];
        const gz_payout_t *p = &PAY.p[0];
        uint32_t m;
        CHECK(p->kind == GZ_PAYOUT_DISTRIBUTION);
        CHECK(gz_tx_sighash1(OR.dist, OR.dlen, in->funding_amount, in->funding_script, 34, sh) && memcmp(sh, OR.dsig, 32) == 0);
        if (!in0(OR.dist, OR.dlen, &op_at, &seq_at, &seq)) { CHECK(0); return -1; }
        CHECK(memcmp(OR.dist + op_at, in->funding_txid, 32) == 0 && seq == GZ_PAYOUT_DIST_NSEQUENCE);
        memcpy(buf, OR.dist, OR.dlen);
        for (m = 0; m < in->n_members; m++) all[m] = m + 1;
        if (!(flags & SKIP_SCRIPT) && !norm_scripts(buf, OR.dlen, all, in->n_members)) { CHECK(0); return -1; }
        capture(0, buf, OR.dlen, in->funding_amount, in->funding_script, 0, in->n_members, 1);
        if (gz_payout_tx(&PAY, p, (const uint8_t(*)[34])SCRIPTS, ours, sizeof ours, &len, txid, sh) != GZ_PAYOUT_OK) {
            CHECK(0);
            return -1;
        }
        if (flags & OUR_AMOUNT) { ours[47]++; ours[47 + 43]--; }
        if (len != OR.dlen || memcmp(ours, buf, len) != 0) {
            diffs++;
            if (verbose) report(label, "distribution", 0, ours, len, buf, OR.dlen);
        } else if (!flags) {
            DISTS_EQ += COUNTING;
        }
    }
    return diffs;
}

static void one_case(const char *label, const gz_tree_build_in_t *in)
{
    long d;
    COUNTING = 1;
    d = compare(label, in, 0, 1);
    COUNTING = 0;
    CASES++;
    /* K = 1: exactly one kickoff payout per member is out of scope, no more */
    CHECK(d < 0 || LAST_EXCLUDED == in->n_members);
    KICKOFF_EXCLUDED += LAST_EXCLUDED;
    if (d != 0) {
        printf("FINDING %s: %ld transaction(s) differ between core/tree/payout.c and #508\n", label, d);
        DIFFS += d > 0 ? (unsigned long)d : 1;
    }
    CHECK(d == 0);
}

/* Every T1 shape from 3 to 16 members (terms.md section 11) at three rates. */
static void t1_shapes(void)
{
    static const uint64_t RATES[3] = {100, 1000, 10000};
    static gz_tree_params_t prm[3][17];
    gz_terms_outer_t t;
    uint32_t n;
    size_t r;
    t1_terms(&t);
    for (r = 0; r < 3; r++)
        for (n = 3; n <= 16; n++) {
            gz_tree_build_in_t in;
            char label[64];
            CHECK(gz_tree_params(&t, n, &prm[r][n]) == GZ_TREE_P_OK);
            CHECK(inputs(prm[r][n].levels, prm[r][n].n_levels, prm[r][n].D, n, RATES[r], &in));
            snprintf(label, sizeof label, "T1-%u R=%llu", n, (unsigned long long)RATES[r]);
            one_case(label, &in);
        }
}

/* Other shapes, every interior level fixed, one member a leaf (K = 1): the
 * single level {3} from 1 to 27 members (depths 0 to 5), and {4, 3} and
 * {8, 3} beyond T1's 16 members (to depths 4 and 3), at two rates. */
static void level_shapes(void)
{
    static const struct {
        uint8_t l[2];
        size_t nl;
        uint32_t nmin, nmax;
        uint8_t maxd;
    } S[3] = {{{3}, 1, 1, 27, 5}, {{4, 3}, 2, 17, 32, 4}, {{8, 3}, 2, 9, 32, 3}};
    static const uint64_t RATES[2] = {100, 10000};
    uint32_t n, i;
    size_t s, r;
    for (s = 0; s < 3; s++) {
        uint8_t maxd = 0;
        for (r = 0; r < 2; r++)
            for (n = S[s].nmin; n <= S[s].nmax; n++) {
                gz_tree_build_in_t in;
                uint8_t depths[GZ_TREE_MAX_MEMBERS], D = 0;
                char label[64];
                if (!gz_tree_split(S[s].l, S[s].nl, n, depths)) { CHECK(!"a valid split"); continue; }
                for (i = 0; i < n; i++) if (depths[i] > D) D = depths[i];
                if (D > maxd) maxd = D;
                CHECK(inputs(S[s].l, S[s].nl, D, n, RATES[r], &in));
                if (S[s].nl == 1) snprintf(label, sizeof label, "L{%u}-%u D=%u R=%llu", S[s].l[0], n, D, (unsigned long long)RATES[r]);
                else snprintf(label, sizeof label, "L{%u,%u}-%u D=%u R=%llu", S[s].l[0], S[s].l[1], n, D, (unsigned long long)RATES[r]);
                one_case(label, &in);
            }
        CHECK(maxd == S[s].maxd);           /* the depths the cases reach */
    }
}

/* T1-4 at 100 sat/kvB with one normalisation skipped, or a fault in ours. */
static void rules_off(void)
{
    static gz_tree_params_t prm;
    gz_terms_outer_t t;
    gz_tree_build_in_t in;
    size_t n_tree_tx, n_payouts, n_modelled;
    t1_terms(&t);
    CHECK(gz_tree_params(&t, 4, &prm) == GZ_TREE_P_OK);
    CHECK(inputs(prm.levels, prm.n_levels, prm.D, 4, 100, &in));
    CHECK(compare("T1-4 R=100", &in, 0, 0) == 0);
    n_tree_tx = TREE.n_nodes;
    n_payouts = PAY.n;                          /* the distribution and every tree payout */
    /* the distribution, 2 + 2 x 2 tree payouts, 4 kickoff payouts, 4 channels, 4 spares */
    CHECK(n_tree_tx == 11 && n_payouts == 1 + 6 + 4 + 4 + 4 && LAST_EXCLUDED == 4);
    n_modelled = n_payouts - LAST_EXCLUDED;     /* what #508 builds too */
    /* nSequence kept: every tree transaction and every tree payout differ;
     * the distribution (0xFFFFFFFE in both) does not. */
    CHECK(compare("T1-4 R=100 rules off: nSequence kept", &in, SKIP_NSEQ, 0) == (long)(n_tree_tx + n_modelled - 1));
    /* outpoints kept: every transaction below the root, and every tree payout */
    CHECK(compare("T1-4 R=100 rules off: outpoints kept", &in, SKIP_OUTPOINT, 0) == (long)(n_tree_tx - 1 + n_modelled - 1));
    /* #508's factory-key scripts kept: every payout, the distribution too */
    CHECK(compare("T1-4 R=100 rules off: scripts kept", &in, SKIP_SCRIPT, 0) == (long)n_modelled);
    /* one satoshi moved in ours: every payout #508 models */
    CHECK(compare("T1-4 R=100 rules off: one satoshi moved", &in, OUR_AMOUNT, 0) == (long)n_modelled);
    /* a tree payout #508 models but leaves out: one difference, not excluded */
    CHECK(compare("T1-4 R=100 rules off: a tree payout dropped", &in, DROP_THEIR_TREE_PAYOUT, 0) == 1);
    CHECK(LAST_EXCLUDED == 4);
    /* #508 at E - 1: every payout's lock time differs (compare() builds ours at E) */
    CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_OK);
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK);
    CHECK(run_oracle(&in, END - 1) && !OR.refused && OR.n_pay + 1 + 4 == PAY.n);
    {
        static uint8_t ours[PAYOUT_TX_CAP];
        uint8_t txid[32], sh[32];
        size_t len;
        CHECK(gz_payout_tx(&PAY, &PAY.p[0], (const uint8_t(*)[34])SCRIPTS, ours, sizeof ours, &len, txid, sh) == GZ_PAYOUT_OK);
        CHECK(len == OR.dlen && OR.dlen > 4 && memcmp(OR.dist + OR.dlen - 4, ours + len - 4, 4) != 0);
    }
}

static int held_item(void *ctx, uint32_t i, gz_xc_item_t *it)
{
    const held_t *h = &HELD[i];
    (void)ctx;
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

/* Random valid terms: #508, the builder and the member's own computation. */
static void member_check(uint32_t cases, uint64_t seed)
{
    static const uint32_t DELAYS[] = {1, 16, 17, 127, 128, 144, 255, 256, 2016};
    uint32_t done = 0, tried = 0, largest = 0;
    unsigned long theirs = 0;
    rng_state = seed;
    CAPTURE = 1;
    while (done < cases && tried < 20 * cases) {
        static gz_tree_params_t prm;
        gz_terms_outer_t t;
        gz_tree_build_in_t in;
        gz_xc_in_t x;
        char label[96];
        uint8_t q[32], internal[32];
        uint32_t n, k;
        int32_t at = 99;
        gz_chk_t c;
        tried++;
        random_terms(&t, 64);
        n = below(6) == 0 ? t.target : 3 + (uint32_t)below(t.target - 2u);
        if (gz_tree_params_rule(&t, n, GZ_TREE_PROFILE_D2, GZ_TREE_SPARE_RULE_1, &prm) != GZ_TREE_P_OK) continue;
        keys(n);
        memset(&in, 0, sizeof in);
        in.profile = GZ_TREE_PROFILE_D2;
        in.spare_rule = GZ_TREE_SPARE_RULE_1; in.capacity = prm.capacity;
        in.levels = prm.levels; in.n_levels = prm.n_levels; in.fixed_levels = prm.D; in.n_members = n;
        in.host_key = HOST; in.member_keys = (const uint8_t(*)[33])MEMBERS;
        in.end_height = END; in.tree_feerate = t.tree_feerate;
        in.lstock_csv = (uint16_t)DELAYS[below(sizeof DELAYS / sizeof *DELAYS)];
        tr_sha256((const uint8_t *)FUND_LABEL, strlen(FUND_LABEL), in.funding_txid);
        in.funding_vout = (uint32_t)below(3) * 200u;
        in.funding_amount = prm.funding_amount;
        if (!CR.agg_tweak(CR.ctx, HOST, (const uint8_t(*)[33])MEMBERS, n, NULL, internal, q)) abort();
        in.funding_script[0] = 0x51; in.funding_script[1] = 0x20;
        memcpy(in.funding_script + 2, q, 32);
        if (gz_tree_build(&in, &CR, &TREE) != GZ_TREE_B_OK) continue;      /* no such tree: nothing to compare */
        snprintf(label, sizeof label, "random %u: %u members R=%u c=%llu", tried, n, t.tree_feerate, (unsigned long long)in.capacity);
        memset(HELD, 0, sizeof HELD);
        if (compare(label, &in, 0, 1) != 0) { CHECK(!"#508 and the builder agree"); continue; }
        memset(&x, 0, sizeof x);
        x.terms = &t;
        x.leaf_form = GZ_TREE_LEAF_FORM_PAIR;
        x.n_members = n;
        x.own = (uint32_t)below(n);
        x.host_key = HOST; x.member_keys = (const uint8_t(*)[33])MEMBERS;
        x.scripts = (const uint8_t(*)[34])SCRIPTS; x.own_script = SCRIPTS[x.own];
        x.funding_txid = in.funding_txid; x.funding_vout = in.funding_vout;
        x.end_height = END; x.spare_delay = in.lstock_csv; x.crypto = &CR;
        c = gz_tree_payout_cross_check(&x, held_item, NULL, PAY.n, &at);
        CHECK(c == GZ_CHK_OK && at == -1);
        if (c != GZ_CHK_OK) printf("DIFF %s: the member's own computation: %s at %d\n", label, gz_chk_name(c), at);
        for (k = 0; k < PAY.n; k++) theirs += (unsigned long)HELD[k].theirs;
        /* and one satoshi more to one of #508's payouts, its message to match */
        do k = (uint32_t)below(PAY.n); while (!HELD[k].theirs);
        HELD[k].tx[47] ^= 1;
        CHECK(gz_tx_sighash1(HELD[k].tx, HELD[k].len, HELD[k].amount, HELD[k].script, 34, HELD[k].sighash));
        CHECK(gz_tree_payout_cross_check(&x, held_item, NULL, PAY.n, &at) == GZ_CHK_C2_PAYOUT_CROSS_CHECK && at == (int32_t)k);
        done++;
        if (n > largest) largest = n;
    }
    CAPTURE = 0;
    printf("MEMBER CHECK %u random terms (seed %llu), up to %u members: %lu of #508's payouts equal the member's own "
           "computation\n", done, (unsigned long long)seed, largest, theirs);
    CHECK(done == cases && largest <= 64 && (cases < 100 || largest == 64));
}

int main(int argc, char **argv)
{
    if (argc == 6 && strcmp(argv[3], "random") == 0) {
        ORACLE = argv[1];
        WORK = argv[2];
        gz_tree_secp_crypto(test_ctx(), &CR);
        member_check((uint32_t)strtoul(argv[4], NULL, 10), strtoull(argv[5], NULL, 10));
        return check_done();
    }
    if (argc != 3) {
        fprintf(stderr, "usage: test_oracle_payout <oracle_508> <work directory> [random N SEED]\n");
        return 2;
    }
    ORACLE = argv[1];
    WORK = argv[2];
    gz_tree_secp_crypto(test_ctx(), &CR);
    rules_off();
    t1_shapes();
    level_shapes();
    printf("ORACLE %lu cases: %lu tree transactions, %lu payouts and %lu distribution transactions equal byte for byte "
           "after normalisation; %lu differ\n", CASES, NODES_EQ, PAYOUTS_EQ, DISTS_EQ, DIFFS);
    printf("ORACLE out of scope: %lu kickoff payouts (B0-1), built by core/tree/payout.c, not modelled by #508 at "
           "6e79b537; not compared\n", KICKOFF_EXCLUDED);
    CHECK(CASES == 176 && KICKOFF_EXCLUDED == KICKOFF_EXCLUDED_TOTAL);
    return check_done();
}

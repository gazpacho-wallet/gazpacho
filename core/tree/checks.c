/* The creation checks: spec/safety-rule.md C1 to C11 for a member and H1 for
 * the host, with signing-round.md 4.1's table and messages.md 7.2's member
 * checks. The order is tree.h's (gz_tree_member_check). */
#include "gazpacho/tree.h"
#include "gazpacho/rules_ids.h"
#include "internal.h"

#include <string.h>

/* The rule of each check (spec/rules.md, tree range; docs/notes/diag-explain.md
 * 5.1): the generated list holds every value but GZ_CHK_OK, and the switch has
 * no default, so a new gz_chk_t without its row fails the build. */
uint16_t gz_rule_of_chk(gz_chk_t c)
{
    switch (c) {
    case GZ_CHK_OK: return GZ_RULE_TREE_CHECKS;
    GZ_RULES_MAP_CHK(GZ_RULES_CASE)
    }
    return GZ_RULE_TREE_ARGUMENT;
}

/* One source: the registry's Wire column (messages.md 7.9). */
uint16_t gz_tree_reason(gz_chk_t c)
{
    if (c == GZ_CHK_OK) return GZ_REASON_NONE;
    return gz_rule_wire_reason(gz_rule_of_chk(c));
}

/* Names, NUL-separated, in enum order (generated from tree.h; test_tree_checks
 * checks every one). A table of pointers would need relocations, which the
 * isolation check reads as writable data in a sanitizer build. */
static const char CHK_NAMES[] =
    "ok\0"
    "c8a_purpose\0"
    "c8a_version\0"
    "c8a_digest\0"
    "c8a_ready_outer\0"
    "c8a_terms_bounds\0"
    "c8a_frozen_values\0"
    "c8a_terms_record\0"
    "c8a_terms_differ\0"
    "c1_participants\0"
    "c1_duplicate_key\0"
    "c1_bad_key\0"
    "c1_host_key\0"
    "c1_funding_tx\0"
    "c1_funding_txid\0"
    "c1_funding_vout\0"
    "c1_funding_amount\0"
    "c1_funding_script_len\0"
    "c1_funding_script\0"
    "c1_not_aggregate\0"
    "c1_import_differs\0"
    "c1_import_failed\0"
    "binding\0"
    "c7_not_my_key\0"
    "c10_busy\0"
    "c7_other_tree\0"
    "c8_placement\0"
    "c8_anchors\0"
    "c8_k\0"
    "c8_layer_step\0"
    "c8_layer_states\0"
    "c8_hashes\0"
    "c8_distribution\0"
    "c8_deadlines\0"
    "c8_members_terms\0"
    "c8_members_own\0"
    "c8_no_shape\0"
    "c8_shape\0"
    "c8_fixed_levels\0"
    "c8_fee_rule\0"
    "c8_fee_ceiling\0"
    "c8_funding_rule\0"
    "c8_lstock_delay\0"
    "c8_end_zero\0"
    "c8_end_window\0"
    "c8_end_locktime\0"
    "c8_exit_time\0"
    "c8_underfunded\0"
    "c8_dust\0"
    "c8_import_minimum\0"
    "c8_leaf_kind\0"
    "c8_own_leaf\0"
    "c8_channel_terms\0"
    "c8_channel_own\0"
    "c6_tiers\0"
    "c8_fee_floor\0"
    "c8_payout_members\0"
    "c8_end_low\0"
    "c8_end_high\0"
    "c8_channel_reserve\0"
    "c8_spare_dust\0"
    "c8_script_path\0"
    "c8_close_answer\0"
    "c2_payouts_missing\0"
    "c2_payout_script\0"
    "c2_own_script\0"
    "c2_duplicate_script\0"
    "c2_payout_path\0"
    "c2_payout_differs\0"
    "c2_host_output\0"
    "c2_capacity\0"
    "c8_spare_rule\0"
    "c8_rule1_amount\0"
    "c2_spare_payout\0"
    "c5_unknown_path\0"
    "zb_balance\0"
    "crypto\0"
    "argument\0"
    "c8_tree_form\0"
    "c8_solo_amount\0"
    "c2_payout_cross_check\0"
    ;

const char *gz_chk_name(gz_chk_t c)
{
    const char *p = CHK_NAMES;
    int i;
    if ((int)c < (int)GZ_CHK_OK || (int)c > (int)GZ_CHK_C2_PAYOUT_CROSS_CHECK) return "unknown";
    for (i = 0; i < (int)c; i++) {
        while (*p) p++;
        p++;
    }
    return p;
}

/* The registry's profile values are the tree's own (spec/rules.md, gate profiles). */
_Static_assert(GZ_RULE_PROFILE_TREE_CHECKS_INTERIM == GZ_TREE_PROFILE_INTERIM, "registry profile interim");
_Static_assert(GZ_RULE_PROFILE_TREE_CHECKS_D2 == GZ_TREE_PROFILE_D2, "registry profile d2");

/* A check about to run, recorded by its rule, one bit per number of the
 * registry's tree range (the gate tree.checks counts them: diag-explain.md
 * 5.1). Diagnostics only: nothing here decides. */
static void ran_rule(gz_tree_verdict_t *v, gz_chk_t c)
{
    uint16_t r = gz_rule_of_chk(c);
    if (r < GZ_RULES_TREE_FIRST || r > GZ_RULES_TREE_LAST) return;
    r = (uint16_t)(r - GZ_RULES_TREE_FIRST);
    v->ran_rules[r / 8] = (uint8_t)(v->ran_rules[r / 8] | (1u << (r % 8)));
}
#define RAN(v, c) ran_rule((v), (c))

/* How many of the checks registered for `profile` ran (the gate's `ran`). */
static uint32_t ran_count(const gz_tree_verdict_t *v, uint8_t profile)
{
    uint32_t n = 0, r;
    for (r = 0; r <= GZ_RULES_TREE_LAST - GZ_RULES_TREE_FIRST; r++)
        if ((v->ran_rules[r / 8] >> (r % 8)) & 1u
            && gz_rule_gate_has(GZ_RULE_TREE_CHECKS, profile, (uint16_t)(GZ_RULES_TREE_FIRST + r)))
            n++;
    return n;
}

static int fail(gz_tree_verdict_t *v, gz_chk_t c, int32_t at)
{
    v->ran = ran_count(v, v->ran_profile);   /* the registered checks run up to this refusal */
    v->check = c;
    v->reason = gz_tree_reason(c);
    v->at = at;
    return 0;
}

static int same_outpoint(const gz_tree_outpoint_t *a, const uint8_t txid[32], uint32_t vout)
{
    return a->vout == vout && tr_eq(a->txid, txid, 32);
}

int gz_tree_c10_busy(const gz_tree_outpoint_t *f, const gz_tree_outpoint_t *u, size_t n)
{
    size_t i;
    if (!f || (n && !u)) return 1;
    for (i = 0; i < n; i++)
        if (same_outpoint(&u[i], f->txid, f->vout)) return 1;
    return 0;
}

/* C1, messages.md 7.2 record 20: count, valid keys, all 2n keys distinct, the
 * host's contribution key is its long-term key (signing-round.md 2). */
static int check_participants(const gz_tree_member_in_t *in, const gz_tree_proposal_t *p, gz_tree_verdict_t *v)
{
    RAN(v, GZ_CHK_C1_PARTICIPANTS);
    RAN(v, GZ_CHK_C1_BAD_KEY);
    RAN(v, GZ_CHK_C1_DUPLICATE_KEY);
    RAN(v, GZ_CHK_C1_HOST_KEY);
    size_t np = p->n_participants, i, j;
    const gz_tree_participant_t *ps = p->participants;
    if (!ps || np < 2 || np > GZ_TREE_MAX_MEMBERS + 1) return fail(v, GZ_CHK_C1_PARTICIPANTS, -1);
    for (i = 0; i < np; i++)
        if (!in->crypto->point_valid(in->crypto->ctx, ps[i].factory_key)
            || !in->crypto->point_valid(in->crypto->ctx, ps[i].contribution_key))
            return fail(v, GZ_CHK_C1_BAD_KEY, (int32_t)i);
    /* Distinct as x coordinates: P and -P are one BIP 340 key (review A, S1). */
    for (i = 0; i < np; i++) {
        if (tr_eq(ps[i].factory_key + 1, ps[i].contribution_key + 1, 32)) return fail(v, GZ_CHK_C1_DUPLICATE_KEY, (int32_t)i);
        for (j = i + 1; j < np; j++)
            if (tr_eq(ps[i].factory_key + 1, ps[j].factory_key + 1, 32)
                || tr_eq(ps[i].contribution_key + 1, ps[j].contribution_key + 1, 32)
                || tr_eq(ps[i].factory_key + 1, ps[j].contribution_key + 1, 32)
                || tr_eq(ps[i].contribution_key + 1, ps[j].factory_key + 1, 32))
                return fail(v, GZ_CHK_C1_DUPLICATE_KEY, (int32_t)j);
    }
    if (!tr_eq(ps[0].contribution_key, in->outer->host_key, 33)) return fail(v, GZ_CHK_C1_HOST_KEY, 0);
    return 1;
}

/* messages.md 6.3: binding = TH("gazpacho/bind", scope || factory key || contribution key), signed by the
 * contribution key (K1: the factory key signs no binding). */
static int check_bindings(const gz_tree_member_in_t *in, const gz_tree_proposal_t *p, gz_tree_verdict_t *v)
{
    RAN(v, GZ_CHK_BINDING);
    size_t i;
    for (i = 0; i < p->n_participants; i++) {
        const gz_tree_participant_t *q = &p->participants[i];
        uint8_t h[32];
        tr_sha256_t s;
        tr_tagged_init(&s, "gazpacho/bind");
        tr_sha256_write(&s, in->outer_digest, 32);
        tr_sha256_write(&s, q->factory_key, 33);
        tr_sha256_write(&s, q->contribution_key, 33);
        tr_sha256_done(&s, h);
        if (!in->crypto->verify(in->crypto->ctx, h, q->contribution_key, q->bind_by_contribution))
            return fail(v, GZ_CHK_BINDING, (int32_t)i);
    }
    return 1;
}

/* C1: the funding transaction fixes the outpoint, its amount and script; the
 * script is the BIP 86 key of the aggregate of every participant in order. */
static int check_funding(const gz_tree_member_in_t *in, const gz_tree_proposal_t *p, uint8_t (*keys)[33],
                         gz_tree_verdict_t *v)
{
    gz_tx_info_t info;
    RAN(v, GZ_CHK_C1_FUNDING_TX);
    RAN(v, GZ_CHK_C1_FUNDING_TXID);
    RAN(v, GZ_CHK_C1_FUNDING_VOUT);
    RAN(v, GZ_CHK_C1_FUNDING_AMOUNT);
    RAN(v, GZ_CHK_C1_FUNDING_SCRIPT_LEN);
    RAN(v, GZ_CHK_C1_FUNDING_SCRIPT);
    RAN(v, GZ_CHK_C1_NOT_AGGREGATE);
    uint8_t txid[32], internal[32], out_key[32];
    uint64_t amount;
    const uint8_t *script;
    size_t script_len, i;
    if (!p->funding_tx || !gz_tx_parse(p->funding_tx, p->funding_tx_len, &info)) return fail(v, GZ_CHK_C1_FUNDING_TX, -1);
    gz_tx_txid(p->funding_tx, p->funding_tx_len, txid);
    if (!tr_eq(txid, p->funding_txid, 32)) return fail(v, GZ_CHK_C1_FUNDING_TXID, -1);
    if (p->funding_vout >= info.n_out) return fail(v, GZ_CHK_C1_FUNDING_VOUT, -1);
    if (!gz_tx_output(p->funding_tx, p->funding_tx_len, &info, p->funding_vout, &amount, &script, &script_len))
        return fail(v, GZ_CHK_C1_FUNDING_TX, -1);
    if (amount != p->funding_amount) return fail(v, GZ_CHK_C1_FUNDING_AMOUNT, -1);
    if (p->funding_script_len != 34) return fail(v, GZ_CHK_C1_FUNDING_SCRIPT_LEN, -1);
    if (script_len != 34 || !tr_eq(script, p->funding_script, 34)) return fail(v, GZ_CHK_C1_FUNDING_SCRIPT, -1);
    for (i = 1; i < p->n_participants; i++) memcpy(keys[i - 1], p->participants[i].factory_key, 33);
    if (!in->crypto->agg_tweak(in->crypto->ctx, p->participants[0].factory_key, (const uint8_t(*)[33])keys,
                               p->n_participants - 1, NULL, internal, out_key))
        return fail(v, GZ_CHK_CRYPTO, -1);
    if (p->funding_script[0] != 0x51 || p->funding_script[1] != 0x20 || !tr_eq(p->funding_script + 2, out_key, 32))
        return fail(v, GZ_CHK_C1_NOT_AGGREGATE, -1);
    return 1;
}

/* Offsets in the unsigned, non-witness serialization of a one-input tree
 * transaction (model.c serialise): version 4, input count 1, then the
 * outpoint (txid 32, index 4), the scriptSig length 1 (empty), nSequence 4. */
#define TX_OUTPOINT_AT 5
#define TX_VOUT_AT     37
#define TX_SCRIPTSIG_AT 41
#define TX_SEQUENCE_AT 42

gz_chk_t gz_tree_import_compare(const gz_tree_build_in_t *bi, const gz_tree_t *t, gz_tree_import_t *im, int32_t *at)
{
    uint32_t i;
    int32_t dummy;
    int d2;
    if (!at) at = &dummy;
    *at = -1;
    if (!bi || !t || !im) return GZ_CHK_ARGUMENT;
    d2 = bi->profile == GZ_TREE_PROFILE_D2;
    if (im->n_nodes != t->n_nodes) return GZ_CHK_C1_IMPORT_DIFFERS;
    /* The rebuild, top-down (tree.h): node order puts a parent before its
     * children, which is required here, not assumed. */
    for (i = 0; i < im->n_nodes; i++) {
        uint8_t *tx = im->node[i].tx;
        size_t len = im->node[i].tx_len;
        int32_t par = im->node[i].parent;
        gz_tx_info_t info;
        *at = (int32_t)i;
        if (len > GZ_TREE_MAX_TX || !gz_tx_parse(tx, len, &info) || info.n_in != 1 || info.in_at != TX_OUTPOINT_AT
            || tx[TX_SCRIPTSIG_AT] != 0 || par < -1 || par >= (int32_t)i)
            return GZ_CHK_C1_IMPORT_DIFFERS;
        gz_tx_txid(tx, len, im->node[i].import_txid);
        if (d2) {
            if (par >= 0) {
                /* 1. The import's own link: its unpatched parent's txid and index. */
                if (!tr_eq(tx + TX_OUTPOINT_AT, im->node[par].import_txid, 32)
                    || tr_rd_le32(tx + TX_VOUT_AT) != im->node[i].parent_vout)
                    return GZ_CHK_C1_IMPORT_DIFFERS;
                /* 3. The rebuilt parent's txid. */
                memcpy(tx + TX_OUTPOINT_AT, im->node[par].txid, 32);
            }
            tr_le32(tx + TX_SEQUENCE_AT, GZ_TREE_D2_NSEQUENCE);     /* 2. */
        }
        gz_tx_txid(tx, len, im->node[i].txid);                     /* 4. */
        if (!gz_tx_sighash1(tx, len, im->node[i].spent_amount, im->node[i].spent_script, 34, im->node[i].sighash))
            return GZ_CHK_C1_IMPORT_DIFFERS;
    }
    /* Every byte (outpoints included), the links, kinds, signers, and the sighash. */
    for (i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *n = &t->node[i];
        *at = (int32_t)i;
        if (im->node[i].tx_len != n->tx_len || !tr_eq(im->node[i].tx, n->tx, n->tx_len)
            || im->node[i].parent != n->parent || im->node[i].parent_vout != n->parent_vout
            || im->node[i].kind != n->kind || im->node[i].n_signers != 1 + n->count
            || !tr_eq(im->node[i].sighash, n->sighash, 32))
            return GZ_CHK_C1_IMPORT_DIFFERS;
    }
    *at = -1;
    return GZ_CHK_OK;
}

/* C1's comparison with the import, and C8's leaf-kind row on the import's own
 * labels (is_ps_leaf and the signer count). */
static int check_import(const gz_tree_member_in_t *in, const gz_tree_build_in_t *bi, const gz_tree_t *t,
                        gz_tree_verdict_t *v)
{
    gz_tree_import_t *im = in->import_out;
    uint32_t i, leaves = 0;
    RAN(v, GZ_CHK_C1_IMPORT_FAILED);
    RAN(v, GZ_CHK_C1_IMPORT_DIFFERS);
    RAN(v, GZ_CHK_C8_LEAF_KIND);
    int32_t at;
    gz_chk_t c;
    if (!in->import_build(in->import_ctx, bi, in->import_out)) return fail(v, GZ_CHK_C1_IMPORT_FAILED, -1);
    if ((c = gz_tree_import_compare(bi, t, im, &at)) != GZ_CHK_OK) return fail(v, c, at);
    for (i = 0; i < t->n_nodes; i++) {
        int leaf = t->node[i].kind == GZ_NODE_LEAF_STATE;
        if (im->node[i].is_ps_leaf != leaf || (leaf && im->node[i].n_signers != 2))
            return fail(v, GZ_CHK_C8_LEAF_KIND, (int32_t)i);
        leaves += (uint32_t)leaf;
    }
    if (leaves != t->n_members) return fail(v, GZ_CHK_C8_LEAF_KIND, -1);
    return 1;
}

/* C8's leaf kind from the rules' own tree, in the signer's mode
 * (GZ_TREE_CHECK_NO_IMPORT): one leaf transaction per member, each signed
 * by the host and exactly one member, as check_import reads it from the
 * import's. */
static int check_leaf_kind(const gz_tree_t *t, gz_tree_verdict_t *v)
{
    uint32_t i, leaves = 0;
    for (i = 0; i < t->n_nodes; i++) {
        if (t->node[i].kind != GZ_NODE_LEAF_STATE) continue;
        if (t->node[i].count != 1) return fail(v, GZ_CHK_C8_LEAF_KIND, (int32_t)i);
        leaves++;
    }
    if (leaves != t->n_members) return fail(v, GZ_CHK_C8_LEAF_KIND, -1);
    return 1;
}

/* C5 on the member's path: every output of every transaction on it is one the
 * module recognises (tree.h GZ_OUT_*), each spent output carries exactly the
 * timeout exit.md 4.1 says, and the channel output copies the leaf
 * transaction's script, so the commitment's competing claim is H_leaf. */
static int check_path(const gz_tree_t *t, uint32_t member, uint32_t E, gz_tree_verdict_t *v)
{
    RAN(v, GZ_CHK_C5_UNKNOWN_PATH);
    uint16_t path[GZ_TREE_MAX_DEPTH + 2];
    size_t n = 0, i, o;
    int idx = t->leaf_state[member];
    uint32_t d = t->node[idx].depth;
    while (idx >= 0 && n < GZ_TREE_MAX_DEPTH + 2) {
        path[n++] = (uint16_t)idx;
        idx = t->node[idx].parent;
    }
    if (idx >= 0 || n != d + 2) return fail(v, GZ_CHK_C5_UNKNOWN_PATH, (int32_t)member);
    for (i = 0; i < n; i++) {
        const gz_tree_node_t *nd = &t->node[path[n - 1 - i]];
        int none;
        int64_t want = gz_exit_path_timeout(E, d, (uint32_t)i, &none);
        if (none ? nd->cltv != 0 : (want <= 0 ? nd->cltv != 0 : (int64_t)nd->cltv != want))
            return fail(v, GZ_CHK_C5_UNKNOWN_PATH, (int32_t)member);
        if (nd->has_merkle != (nd->cltv > 0)) return fail(v, GZ_CHK_C5_UNKNOWN_PATH, (int32_t)member);
        for (o = 0; o < nd->n_out; o++) {
            uint8_t k = nd->out_kind[o];
            if (k == GZ_OUT_ANCHOR) {
                if (nd->out_amount[o] != GZ_TREE_ANCHOR_SAT || nd->out_script_len[o] != 4)
                    return fail(v, GZ_CHK_C5_UNKNOWN_PATH, (int32_t)member);
            } else if (k == GZ_OUT_CHANNEL) {
                if (!tr_eq(nd->out_script[o], nd->spent_script, 34))
                    return fail(v, GZ_CHK_C5_UNKNOWN_PATH, (int32_t)member);
            } else if (k != GZ_OUT_CHILD && k != GZ_OUT_STATE && k != GZ_OUT_LSTOCK) {
                return fail(v, GZ_CHK_C5_UNKNOWN_PATH, (int32_t)member);
            }
        }
    }
    return 1;
}

/* ------------------------------------------------- design 2 (C1 to C3) */

static const uint8_t D2_P2A[4] = {0x51, 0x02, 0x4e, 0x73};

static int is_p2tr_of(const uint8_t *script, size_t len, const uint8_t key[32])
{
    return len == 34 && script[0] == 0x51 && script[1] == 0x20 && tr_eq(script + 2, key, 32);
}

/* The node that spends output `o` of node `i`, or -1. */
static int spender_of(const gz_tree_t *t, uint32_t i, uint32_t o)
{
    uint32_t j;
    for (j = i + 1; j < t->n_nodes; j++)
        if (t->node[j].parent == (int16_t)i && t->node[j].parent_vout == o) return (int)j;
    return -1;
}

gz_chk_t gz_tree_d2_tree_check(const gz_tree_t *t, const gz_tree_build_in_t *bi, const gz_tree_crypto_t *cr,
                               int32_t *at)
{
    uint32_t i, o, csv;
    int32_t dummy;
    uint8_t internal[32], key[32], leaf[32];
    if (!at) at = &dummy;
    *at = -1;
    if (!t || !bi || !cr || !cr->agg_tweak || !bi->host_key || !bi->member_keys || t->n_nodes == 0
        || t->n_nodes > GZ_TREE_MAX_NODES || t->n_members != bi->n_members)
        return GZ_CHK_ARGUMENT;
    csv = bi->lstock_csv ? bi->lstock_csv : GZ_TREE_LSTOCK_DEFAULT;
    /* First, every node: no timeout and no Merkle root, the spent output
     * exactly the BIP 86 key of its signers' aggregate, so only all of them
     * together can spend it (D2-13R for the leaf kickoff's output). A tree
     * with a script path is refused for it (reason 9) wherever it is. */
    for (i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *nd = &t->node[i];
        *at = (int32_t)i;
        if (nd->count == 0 || (uint32_t)nd->first + nd->count > bi->n_members) return GZ_CHK_C5_UNKNOWN_PATH;
        if (nd->cltv != 0 || nd->has_merkle) return GZ_CHK_C8_SCRIPT_PATH;
        if (!cr->agg_tweak(cr->ctx, bi->host_key, bi->member_keys + nd->first, nd->count, NULL, internal, key))
            return GZ_CHK_CRYPTO;
        if (!is_p2tr_of(nd->spent_script, 34, key)) return GZ_CHK_C8_SCRIPT_PATH;
    }
    /* Then every input and output. */
    for (i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *nd = &t->node[i];
        *at = (int32_t)i;
        /* nSequence 1, read from the bytes signed. */
        if (nd->tx_len < TX_SEQUENCE_AT + 4 || tr_rd_le32(nd->tx + TX_SEQUENCE_AT) != GZ_TREE_D2_NSEQUENCE)
            return GZ_CHK_C5_UNKNOWN_PATH;
        for (o = 0; o < nd->n_out; o++) {
            const uint8_t *sc = nd->out_script[o];
            uint8_t len = nd->out_script_len[o];
            int j;
            switch (nd->out_kind[o]) {
            case GZ_OUT_ANCHOR:
                if (nd->out_amount[o] != GZ_TREE_ANCHOR_SAT || len != 4 || !tr_eq(sc, D2_P2A, 4))
                    return GZ_CHK_C5_UNKNOWN_PATH;
                break;
            case GZ_OUT_CHILD:
            case GZ_OUT_STATE:
                j = spender_of(t, i, o);
                if (j < 0 || len != 34 || !tr_eq(sc, t->node[j].spent_script, 34)
                    || (nd->out_kind[o] == GZ_OUT_CHILD) != (nd->kind == GZ_NODE_FIXED)
                    || (nd->out_kind[o] == GZ_OUT_STATE) != (t->node[j].kind == GZ_NODE_LEAF_STATE))
                    return GZ_CHK_C5_UNKNOWN_PATH;
                break;
            case GZ_OUT_CHANNEL:
                /* The leaf transaction's own BIP 86 script. */
                if (nd->kind != GZ_NODE_LEAF_STATE || len != 34 || !tr_eq(sc, nd->spent_script, 34))
                    return GZ_CHK_C5_UNKNOWN_PATH;
                break;
            case GZ_OUT_LSTOCK:
                /* Exactly the aggregate with its one CSV leaf, at the proposal's delay. */
                if (nd->kind != GZ_NODE_LEAF_STATE || nd->count != 1 || nd->lstock_csv != csv)
                    return GZ_CHK_C5_UNKNOWN_PATH;
                gz_tree_csv_leaf(csv, bi->host_key, leaf);
                if (!cr->agg_tweak(cr->ctx, bi->host_key, bi->member_keys + nd->first, 1, leaf, internal, key))
                    return GZ_CHK_CRYPTO;
                if (!is_p2tr_of(sc, len, key)) return GZ_CHK_C5_UNKNOWN_PATH;
                break;
            default:
                return GZ_CHK_C5_UNKNOWN_PATH;
            }
        }
    }
    *at = -1;
    return GZ_CHK_OK;
}

gz_chk_t gz_tree_d2_amounts(const gz_tree_t *t, uint64_t channel_sat, uint64_t own_min, uint32_t own,
                            uint64_t feerate, int32_t *at)
{
    uint64_t reserve = gz_tree_payout_reserve(feerate), base;
    uint32_t m;
    int32_t dummy;
    if (!at) at = &dummy;
    *at = -1;
    if (!t || reserve == GZ_TREE_FEE_INVALID || own >= t->n_members || t->n_members > GZ_TREE_MAX_MEMBERS)
        return GZ_CHK_ARGUMENT;
    if (channel_sat > UINT64_MAX - reserve || own_min > UINT64_MAX - reserve) return GZ_CHK_ARGUMENT;
    for (m = 0; m < t->n_members; m++) {
        const gz_tree_node_t *s = &t->node[t->leaf_state[m]];
        *at = (int32_t)m;
        if (t->leaf_state[m] >= t->n_nodes || s->kind != GZ_NODE_LEAF_STATE || s->n_out != 3
            || s->out_kind[0] != GZ_OUT_CHANNEL || s->out_kind[1] != GZ_OUT_LSTOCK)
            return GZ_CHK_C5_UNKNOWN_PATH;
        if (s->out_amount[0] < channel_sat + reserve) return GZ_CHK_C8_CHANNEL_RESERVE;
        if (s->out_amount[1] < GZ_TREE_DUST_SAT) return GZ_CHK_C8_SPARE_DUST;
    }
    base = own_min > channel_sat ? own_min : channel_sat;
    *at = (int32_t)own;
    if (t->node[t->leaf_state[own]].out_amount[0] < base + reserve) return GZ_CHK_C8_CHANNEL_OWN;
    *at = -1;
    return GZ_CHK_OK;
}

int gz_tree_proposal_rule(const gz_tree_proposal_t *p, uint8_t profile, uint8_t *rule)
{
    if (!p || !rule) return 0;
    *rule = GZ_TREE_SPARE_RULE_0;
    /* solo-1: no solo-tree factory loads before its exit piece (solo-4) */
    if (p->has_leaf_form || p->has_slot_kinds) return 0;                /* RULE:SOLO_NOT_LOADED */
    if (profile != GZ_TREE_PROFILE_D2) return !p->has_spare_rule;       /* INTERIM: record 52 refused */
    if (!p->has_spare_rule) return 1;                                   /* a design-2 factory saved before rule 1 */
    if (p->spare_rule != GZ_TREE_SPARE_RULE_0 && p->spare_rule != GZ_TREE_SPARE_RULE_1) return 0;
    *rule = p->spare_rule;
    return 1;
}

int gz_tree_saved_form(const gz_tree_proposal_t *p, uint8_t profile, uint8_t *form, uint32_t *version)
{
    if (form) *form = GZ_TREE_FORM_NONE;
    if (version) *version = 0;
    if (!p || !form || !version) return 0;
    if (p->has_slot_kinds) return 0;                    /* [MILESTONE-ONLY] MT-79: no shared slot yet */
    if (profile != GZ_TREE_PROFILE_D2) {
        if (profile != GZ_TREE_PROFILE_INTERIM || p->has_spare_rule || p->has_leaf_form) return 0;
        *form = GZ_TREE_FORM_INTERIM;
        *version = 1;
        return 1;
    }
    if (p->has_leaf_form) {
        if (p->has_spare_rule || p->leaf_form != GZ_TREE_LEAF_FORM_SOLO) return 0;
        *form = GZ_TREE_FORM_SOLO;
        *version = 3;
        return 1;
    }
    if (p->has_spare_rule && p->spare_rule == GZ_TREE_SPARE_RULE_1) {
        *form = GZ_TREE_FORM_D2_RULE1;
        *version = 2;
        return 1;
    }
    if (p->has_spare_rule && p->spare_rule != GZ_TREE_SPARE_RULE_0) return 0;
    *form = GZ_TREE_FORM_D2_RULE0;
    *version = 1;
    return 1;
}

#ifdef GZ_SOLO_TEST_BUILD
uint32_t gz_tree_solo_copy(void) { return GZ_TREE_BUILDER_VERSION_MAX; }
#endif

gz_tree_version_t gz_tree_builder_version_check(uint32_t saved, uint32_t from_records)
{
    if (saved > GZ_TREE_BUILDER_VERSION_MAX || from_records > GZ_TREE_BUILDER_VERSION_MAX) return GZ_TREE_V_NEWER;
    return saved != 0 && saved == from_records ? GZ_TREE_V_OK : GZ_TREE_V_MISMATCH;
}

/* One output's amount, read from the node's own bytes. */
static int out_amount(const gz_tree_node_t *n, const gz_tx_info_t *info, size_t j, uint64_t *amount)
{
    const uint8_t *sc;
    size_t sl;
    return gz_tx_output(n->tx, n->tx_len, info, j, amount, &sc, &sl);
}

gz_chk_t gz_tree_r1_amounts(const gz_tree_t *t, uint64_t capacity, uint64_t feerate, uint64_t funding, int32_t *at)
{
    uint64_t need[GZ_TREE_MAX_NODES], sum[GZ_TREE_MAX_NODES];
    uint16_t seen[GZ_TREE_MAX_NODES];
    uint64_t stock = gz_tree_spare_min(feerate), anchor = gz_tree_anchor(feerate), fee, amt, x, a_amt;
    int32_t dummy;
    int i;
    if (!at) at = &dummy;
    *at = -1;
    if (!t || t->n_nodes == 0 || t->n_nodes > GZ_TREE_MAX_NODES || stock == GZ_TREE_FEE_INVALID
        || capacity > GZ_TREE_CAPACITY_MAX)
        return GZ_CHK_ARGUMENT;
    memset(sum, 0, sizeof sum);
    memset(seen, 0, sizeof seen);
    /* Children follow their parent in the node order (depth first), so a
     * walk from the last node up meets every child before its parent. */
    for (i = (int)t->n_nodes - 1; i >= 0; i--) {
        const gz_tree_node_t *n = &t->node[i];
        gz_tx_info_t info;
        uint32_t k;
        *at = i;
        if (!gz_tx_parse(n->tx, n->tx_len, &info) || info.n_out < 2 || info.n_out > GZ_TREE_MAX_OUTPUTS
            || info.n_out != n->n_out)
            return GZ_CHK_C5_UNKNOWN_PATH;
        k = (uint32_t)info.n_out - 1;                       /* P2TR outputs; the last is the anchor */
        if (!out_amount(n, &info, k, &a_amt) || a_amt != anchor) return GZ_CHK_C8_RULE1_AMOUNT;
        fee = gz_tree_fee(feerate, k);
        if (fee == GZ_TREE_FEE_INVALID) return GZ_CHK_ARGUMENT;
        if (n->kind == GZ_NODE_LEAF_STATE) {
            /* exactly c, S_min(R) and the anchor */
            if (k != 2) return GZ_CHK_C5_UNKNOWN_PATH;
            if (!out_amount(n, &info, 0, &amt) || amt != capacity) return GZ_CHK_C8_RULE1_AMOUNT;
            if (!out_amount(n, &info, 1, &x) || x != stock) return GZ_CHK_C8_RULE1_AMOUNT;
            /* the input from what the bytes pay (each exact above, so no wrap): a path re-sized in step
             * with a wrong leaf is caught by the rows above, and only by them */
            need[i] = amt + x + a_amt + fee;
        } else if (n->kind == GZ_NODE_LEAF_KICKOFF || n->kind == GZ_NODE_FIXED) {
            /* every P2TR output funds exactly one child, already walked */
            if ((n->kind == GZ_NODE_LEAF_KICKOFF && k != 1) || seen[i] != (uint16_t)((1u << k) - 1u))
                return GZ_CHK_C5_UNKNOWN_PATH;
            need[i] = sum[i] + a_amt + fee;                 /* at most 16 x 2.1e15 + small: no wrap */
        } else {
            return GZ_CHK_C5_UNKNOWN_PATH;
        }
        /* the input: exactly its outputs and its fee */
        if (n->spent_amount != need[i] || need[i] > GZ_TREE_CAPACITY_MAX) return GZ_CHK_C8_RULE1_AMOUNT;
        if (n->parent < 0) {
            if (i != 0 || need[i] != funding) return GZ_CHK_C8_RULE1_AMOUNT;
            continue;
        }
        /* the parent's output into it, on the parent's bytes, exactly R1 of this subtree */
        {
            const gz_tree_node_t *pn;
            gz_tx_info_t pinfo;
            if (n->parent >= i || n->parent_vout >= GZ_TREE_MAX_OUTPUTS - 1) return GZ_CHK_C5_UNKNOWN_PATH;
            pn = &t->node[n->parent];
            if (seen[n->parent] & (1u << n->parent_vout)) return GZ_CHK_C5_UNKNOWN_PATH;
            if (!gz_tx_parse(pn->tx, pn->tx_len, &pinfo) || !out_amount(pn, &pinfo, n->parent_vout, &amt))
                return GZ_CHK_C5_UNKNOWN_PATH;
            if (amt != need[i]) { *at = n->parent; return GZ_CHK_C8_RULE1_AMOUNT; }
            seen[n->parent] = (uint16_t)(seen[n->parent] | (1u << n->parent_vout));
            sum[n->parent] += need[i];
        }
    }
    *at = -1;
    return GZ_CHK_OK;
}

gz_chk_t gz_tree_r1_spare_payouts(const gz_tree_t *t, const gz_payouts_t *ps, uint64_t feerate, int32_t *at)
{
    uint64_t stock = gz_tree_spare_min(feerate), fee1 = gz_tree_fee(feerate, 1), anchor = gz_tree_anchor(feerate);
    uint32_t m;
    size_t k;
    int32_t dummy;
    if (!at) at = &dummy;
    *at = -1;
    if (!t || !ps || stock == GZ_TREE_FEE_INVALID || fee1 == GZ_TREE_FEE_INVALID || t->n_members > GZ_TREE_MAX_MEMBERS)
        return GZ_CHK_ARGUMENT;
    for (m = 0; m < t->n_members; m++) {
        const gz_payout_t *found = NULL;
        *at = (int32_t)m;
        for (k = 0; k < ps->n; k++) {
            const gz_payout_t *q = &ps->p[k];
            if (q->kind == GZ_PAYOUT_SPARE && q->node == (int16_t)t->leaf_state[m] && q->vout == 1) {
                if (found) return GZ_CHK_C2_PAYOUT_DIFFERS;
                found = q;
            }
        }
        if (!found) return GZ_CHK_C2_SPARE_PAYOUT;
        if (found->first != m || found->count != 1 || gz_payout_amount(ps, found, m) != stock - fee1 - anchor)
            return GZ_CHK_C8_RULE1_AMOUNT;
    }
    *at = -1;
    return GZ_CHK_OK;
}

gz_chk_t gz_tree_d2_end_height(uint32_t E, uint32_t tip, uint8_t D, uint32_t lstock_delay,
                               const gz_terms_outer_t *o, const gz_tree_conditions_t *cond)
{
    int64_t T = tip, X;
    if (!o || !cond) return GZ_CHK_ARGUMENT;
    if (tip == 0) return GZ_CHK_C8_END_LOW;          /* no counted tip: refused */
    X = ((int64_t)cond->exit.B - 1) + ((int64_t)D + 3) * cond->exit.A + cond->exit.M;
    if ((int64_t)E <= T + X + 6) return GZ_CHK_C8_END_LOW;
    if ((int64_t)E > T + cond->funding_deadline_blocks + o->lifetime_blocks + o->winddown_blocks + X + lstock_delay + 6)
        return GZ_CHK_C8_END_HIGH;
    return GZ_CHK_OK;
}

gz_chk_t gz_tree_solo_end_height(uint32_t E, uint32_t tip, uint8_t D, const gz_terms_outer_t *o,
                                 const gz_tree_conditions_t *cond)
{
    int64_t T = tip, X;
    if (!o || !cond) return GZ_CHK_ARGUMENT;
    if (tip == 0) return GZ_CHK_C8_END_LOW;          /* no counted tip: refused */
    /* the solo path: D tree transactions then the commitment, D + 1 allowances; no spare delay */
    X = ((int64_t)cond->exit.B - 1) + ((int64_t)D + 1) * cond->exit.A + cond->exit.M;
    if ((int64_t)E <= T + X + 6) return GZ_CHK_C8_END_LOW;
    if ((int64_t)E > T + cond->funding_deadline_blocks + o->lifetime_blocks + o->winddown_blocks + X + 6)
        return GZ_CHK_C8_END_HIGH;
    return GZ_CHK_OK;
}

gz_chk_t gz_tree_d2_scripts(const uint8_t (*scripts)[34], size_t n_scripts, uint32_t n_members, uint32_t own,
                            const uint8_t *own_script, int32_t *at)
{
    size_t i, j;
    int32_t dummy;
    if (!at) at = &dummy;
    *at = -1;
    if (!scripts || n_scripts == 0) return GZ_CHK_C2_PAYOUTS_MISSING;
    if (!own_script || own >= n_members) return GZ_CHK_ARGUMENT;
    if (n_scripts != n_members) return GZ_CHK_C2_PAYOUT_SCRIPT;
    for (i = 0; i < n_scripts; i++)
        if (scripts[i][0] != 0x51 || scripts[i][1] != 0x20) {
            *at = (int32_t)i;
            return GZ_CHK_C2_PAYOUT_SCRIPT;
        }
    *at = (int32_t)own;
    if (!tr_eq(scripts[own], own_script, 34)) return GZ_CHK_C2_OWN_SCRIPT;
    for (i = 0; i < n_scripts; i++)
        for (j = i + 1; j < n_scripts; j++)
            if (tr_eq(scripts[i], scripts[j], 34)) {
                *at = (int32_t)j;
                return GZ_CHK_C2_DUPLICATE_SCRIPT;
            }
    *at = -1;
    return GZ_CHK_OK;
}

/* The payouts of ps on output `vout` of `node` (-1: the funding) of `kind`. */
static int payouts_on(const gz_payouts_t *ps, uint8_t kind, int node, uint32_t vout, const gz_payout_t **found)
{
    uint32_t k;
    int c = 0;
    for (k = 0; k < ps->n; k++)
        if (ps->p[k].kind == kind && ps->p[k].node == node && (node < 0 || ps->p[k].vout == vout)) {
            *found = &ps->p[k];
            c++;
        }
    return c;
}

/* One payout on the member's path: its bytes against the tree, the scripts and the floor. */
static gz_chk_t payout_bytes(const gz_tree_t *t, const gz_payouts_t *ps, const gz_payout_t *p,
                             const uint8_t (*scripts)[34], uint32_t own, uint32_t first, uint32_t count,
                             uint8_t *buf, size_t cap)
{
    const gz_tree_node_t *s = &t->node[t->leaf_state[own]];
    const uint8_t *sp_txid, *sp_script, *op, *sc;
    uint32_t sp_vout, seq, k;
    uint64_t sp_amount, sum = 0, amount, base, reserve = gz_tree_payout_reserve(ps->tree_feerate);
    size_t len, sl, ssl;
    uint8_t txid[32], sh[32];
    gz_tx_info_t info;
    gz_payout_err_t e;
    if (p->node < 0) {
        sp_txid = t->node[0].spent_txid; sp_vout = t->node[0].spent_vout;
        sp_amount = t->node[0].spent_amount; sp_script = t->node[0].spent_script;
    } else {
        const gz_tree_node_t *n = &t->node[p->node];
        if (p->vout >= n->n_out || n->out_script_len[p->vout] != 34) return GZ_CHK_C2_PAYOUT_DIFFERS;
        sp_txid = n->txid; sp_vout = p->vout; sp_amount = n->out_amount[p->vout]; sp_script = n->out_script[p->vout];
    }
    /* The spent output and the members under it. */
    if (!tr_eq(p->spent_txid, sp_txid, 32) || p->spent_vout != sp_vout || p->spent_amount != sp_amount
        || !tr_eq(p->spent_script, sp_script, 34) || p->first != first || p->count != count)
        return GZ_CHK_C2_PAYOUT_DIFFERS;
    e = gz_payout_tx(ps, p, scripts, buf, cap, &len, txid, sh);
    if (e == GZ_PAYOUT_SCRIPT) return GZ_CHK_C2_PAYOUT_SCRIPT;
    if (e != GZ_PAYOUT_OK) return GZ_CHK_C2_PAYOUT_DIFFERS;
    /* Version 3, one input spending that output, nSequence, lock time E. */
    if (!gz_tx_parse(buf, len, &info) || info.version != GZ_TREE_TX_VERSION || info.n_in != 1
        || info.locktime != ps->end_height || !gz_tx_input(buf, len, &info, 0, &op, &sl, &seq) || sl != 0
        || !tr_eq(op, sp_txid, 32) || tr_rd_le32(op + 32) != sp_vout
        || seq != (p->kind == GZ_PAYOUT_DISTRIBUTION ? GZ_PAYOUT_DIST_NSEQUENCE : GZ_TREE_D2_NSEQUENCE))
        return GZ_CHK_C2_PAYOUT_DIFFERS;
    /* The members' scripts in order, then the P2A: nothing else, so nothing to the host. */
    if (info.n_out != (size_t)count + 1) return GZ_CHK_C2_HOST_OUTPUT;
    for (k = 0; k <= count; k++) {
        if (!gz_tx_output(buf, len, &info, k, &amount, &sc, &ssl)) return GZ_CHK_C2_PAYOUT_DIFFERS;
        if (k < count ? (ssl != 34 || !tr_eq(sc, scripts[first + k], 34))
                      : (ssl != 4 || !tr_eq(sc, D2_P2A, 4) || amount != gz_tree_anchor(ps->tree_feerate)))
            return GZ_CHK_C2_HOST_OUTPUT;
        if (sum > UINT64_MAX - amount) return GZ_CHK_C2_PAYOUT_DIFFERS;
        sum += amount;
        /* The floor: at least its own channel output (its payout capacity)
         * from the distribution and every tree payout; from its channel
         * payout at least the channel output less P(R), its capacity. */
        if (k < count && first + k == own) {
            if (p->kind == GZ_PAYOUT_CHANNEL) {
                if (reserve == GZ_TREE_FEE_INVALID || s->out_amount[0] < reserve
                    || amount < s->out_amount[0] - reserve)
                    return GZ_CHK_C2_CAPACITY;
            } else if (p->kind != GZ_PAYOUT_SPARE && amount < s->out_amount[0]) {
                return GZ_CHK_C2_CAPACITY;
            }
        }
    }
    /* Every satoshi: the fee is the rate's for this size (a tree payout also
     * keeps the division's remainder, less than one per member). */
    base = gz_tree_fee(ps->tree_feerate, count);
    if (base == GZ_TREE_FEE_INVALID || sum > sp_amount) return GZ_CHK_C2_PAYOUT_DIFFERS;
    if (p->kind == GZ_PAYOUT_TREE ? (sp_amount - sum < base || sp_amount - sum >= base + count)
                                  : sp_amount - sum != base)
        return GZ_CHK_C2_PAYOUT_DIFFERS;
    return GZ_CHK_OK;
}

gz_chk_t gz_tree_d2_payout_check(const gz_tree_t *t, const gz_payouts_t *ps, const uint8_t (*scripts)[34],
                                 uint32_t own, uint8_t *buf, size_t cap, int32_t *at)
{
    const gz_payout_t *p = NULL, *kp;
    const gz_tree_node_t *s;
    uint16_t path[GZ_TREE_MAX_DEPTH + 2];
    size_t n = 0, i;
    int idx, want_spare, want_kp;
    uint32_t ch = 0, sp = 0, o;
    uint64_t fee1, anchor, below;
    gz_chk_t c;
    int32_t dummy;
    if (!at) at = &dummy;
    *at = -1;
    if (!t || !ps || !scripts || !buf || own >= t->n_members || ps->n_members != t->n_members
        || ps->end_height == 0 || ps->end_height >= 500000000 || t->leaf_state[own] >= t->n_nodes)
        return GZ_CHK_ARGUMENT;
    s = &t->node[t->leaf_state[own]];
    for (o = 0; o < s->n_out; o++) {
        if (s->out_kind[o] == GZ_OUT_CHANNEL) ch = o;
        if (s->out_kind[o] == GZ_OUT_LSTOCK) sp = o;
    }
    if (s->kind != GZ_NODE_LEAF_STATE || s->first != own || s->out_kind[ch] != GZ_OUT_CHANNEL
        || s->out_kind[sp] != GZ_OUT_LSTOCK)
        return GZ_CHK_ARGUMENT;
    /* The path, leaf transaction first. */
    for (idx = t->leaf_state[own]; idx >= 0 && n < GZ_TREE_MAX_DEPTH + 2; idx = t->node[idx].parent)
        path[n++] = (uint16_t)idx;
    if (idx >= 0 || n < 2) return GZ_CHK_C5_UNKNOWN_PATH;
    /* The distribution, on the funding output: every member. */
    if (payouts_on(ps, GZ_PAYOUT_DISTRIBUTION, -1, 0, &p) != 1) return GZ_CHK_C2_PAYOUT_PATH;
    if ((c = payout_bytes(t, ps, p, scripts, own, 0, t->n_members, buf, cap)) != GZ_CHK_OK) return c;
    /* Every fixed kickoff's output on the path: the members under it. */
    for (i = 2; i < n; i++) {
        const gz_tree_node_t *child = &t->node[path[i - 1]];
        *at = (int32_t)path[i];
        if (payouts_on(ps, GZ_PAYOUT_TREE, path[i], child->parent_vout, &p) != 1) return GZ_CHK_C2_PAYOUT_PATH;
        if ((c = payout_bytes(t, ps, p, scripts, own, child->first, child->count, buf, cap)) != GZ_CHK_OK) return c;
    }
    /* The leaf kickoff's output into the leaf transaction (B0-1; exit.md 3.1,
     * safety-rule.md C8, owner OD-1 (a)): the kickoff payout exactly when its
     * child is fixed with one member (gz_tree_payout_on_child), else none.
     * Nothing else of kind TREE may spend any output of the leaf kickoff (the
     * P2A, RD2-15e "vout 1"). The amount is checked below, with the invariant. */
    *at = (int32_t)path[1];
    want_kp = gz_tree_payout_on_child(t->node[path[1]].out_kind[s->parent_vout], s);
    kp = NULL;
    for (o = 0; o < t->node[path[1]].n_out; o++) {
        const gz_payout_t *q = NULL;
        int c1 = payouts_on(ps, GZ_PAYOUT_TREE, path[1], o, &q);
        if (o == s->parent_vout && t->node[path[1]].out_kind[o] == GZ_OUT_STATE) {
            if (c1 != want_kp) return want_kp ? GZ_CHK_C2_PAYOUT_PATH : GZ_CHK_C2_PAYOUT_DIFFERS;
            kp = want_kp ? q : NULL;
        } else if (c1 != 0) {
            return GZ_CHK_C2_PAYOUT_DIFFERS;
        }
    }
    if (want_kp && !kp) return GZ_CHK_C2_PAYOUT_PATH;
    if (kp && (c = payout_bytes(t, ps, kp, scripts, own, own, 1, buf, cap)) != GZ_CHK_OK) return c;
    /* The channel, and the spare exactly when it pays 546 after fee and anchor. */
    *at = (int32_t)path[0];
    if (payouts_on(ps, GZ_PAYOUT_CHANNEL, path[0], ch, &p) != 1) return GZ_CHK_C2_PAYOUT_PATH;
    if ((c = payout_bytes(t, ps, p, scripts, own, own, 1, buf, cap)) != GZ_CHK_OK) return c;
    below = gz_payout_amount(ps, p, own);
    fee1 = gz_tree_fee(ps->tree_feerate, 1);
    anchor = gz_tree_anchor(ps->tree_feerate);
    if (fee1 == GZ_TREE_FEE_INVALID) return GZ_CHK_ARGUMENT;
    want_spare = s->out_amount[sp] >= fee1 + anchor && s->out_amount[sp] - fee1 - anchor >= GZ_TREE_DUST_SAT;
    if (payouts_on(ps, GZ_PAYOUT_SPARE, path[0], sp, &p) != want_spare) return GZ_CHK_C2_PAYOUT_PATH;
    if (want_spare && (c = payout_bytes(t, ps, p, scripts, own, own, 1, buf, cap)) != GZ_CHK_OK) return c;
    if (want_spare) below += gz_payout_amount(ps, p, own);
    /* The payout invariant on the kickoff payout (exit.md 3.1, C8; KP draft 3):
     * the only later state, the leaf transaction, pays the member at E its
     * channel and spare payouts; the kickoff payout pays at least that. */
    if (kp && !gz_payout_invariant_ok(gz_payout_amount(ps, kp, own), below)) {
        *at = (int32_t)path[1];
        return GZ_CHK_C2_CAPACITY;
    }
    *at = -1;
    return GZ_CHK_OK;
}

size_t gz_tree_record44(const uint8_t *tx, size_t len, uint8_t *out, size_t cap)
{
    gz_tx_info_t info;
    size_t i = 4, k, sl;
    uint64_t amount;
    const uint8_t *sc;
    if (!tx || !out || !gz_tx_parse(tx, len, &info) || cap < 4) return 0;
    tr_be32(out, info.locktime);
    for (k = 0; k < info.n_out; k++) {
        if (!gz_tx_output(tx, len, &info, k, &amount, &sc, &sl) || sl > 34 || cap - i < 9 + sl) return 0;
        tr_be64(out + i, amount);
        out[i + 8] = (uint8_t)sl;
        memcpy(out + i + 9, sc, sl);
        i += 9 + sl;
    }
    return i;
}

/* The stored terms again (review B, B1). The tree's amounts, fee, depth, end
 * height and timeouts are derived from the outer rules, so their bounds are
 * re-checked here rather than trusted to whoever filled the struct: terms.md
 * 7 steps 4 and 5 on `outer`, section 5 on `frozen`; then steps 1 to 6 on the
 * stored bytes and signatures, which must give exactly the digests the
 * bindings and C8a were checked against and exactly the structs the tree is
 * built from. */
static int check_terms(const gz_tree_member_in_t *in, gz_tree_verdict_t *v, gz_terms_outer_t *ro,
                       gz_terms_current_t *rc)
{
    RAN(v, GZ_CHK_C8A_TERMS_BOUNDS);
    RAN(v, GZ_CHK_C8A_FROZEN_VALUES);
    RAN(v, GZ_CHK_C8A_TERMS_RECORD);
    RAN(v, GZ_CHK_C8A_TERMS_DIFFER);
    uint8_t rod[32], rcd[32];
    gz_terms_err_t e;
    if ((e = gz_terms_check_outer(in->outer, in->policy)) != GZ_TERMS_OK)
        return fail(v, GZ_CHK_C8A_TERMS_BOUNDS, (int32_t)e);
    if ((e = gz_terms_check_current(in->outer, in->frozen)) != GZ_TERMS_OK)
        return fail(v, GZ_CHK_C8A_FROZEN_VALUES, (int32_t)e);
    e = gz_terms_receive(in->outer_rec, in->outer_rec_len, in->outer_sig, in->frozen_rec, in->frozen_rec_len,
                         in->frozen_sig, in->outer_digest, in->host_pinned_key, in->policy, in->crypto, ro, rod,
                         rc, rcd);
    if (e != GZ_TERMS_OK) return fail(v, GZ_CHK_C8A_TERMS_RECORD, (int32_t)e);
    /* rod is outer_digest (step 2 compared it with the scope). */
    if (!tr_eq(rcd, in->frozen_digest, 32)) return fail(v, GZ_CHK_C8A_TERMS_RECORD, -1);
    if (!gz_terms_outer_equal(ro, in->outer) || !gz_terms_current_equal(rc, in->frozen))
        return fail(v, GZ_CHK_C8A_TERMS_DIFFER, -1);
    return 1;
}

/* C2, design 2: the distribution transaction, the rules' (payout 0) against
 * the import's, byte for byte and sighash; then record 44, if sent, against
 * the rebuild (messages.md 7.2: else reason 1). */
static int check_distribution(const gz_tree_member_in_t *in, const gz_tree_proposal_t *p, const gz_tree_build_in_t *bi,
                              uint32_t E, gz_tree_verdict_t *v)
{
    /* Its rules (C2_PAYOUT_DIFFERS, C1_IMPORT_*) are marked before it runs. */
    gz_tree_import_t *im = in->import_out;
    const gz_payout_t *d = &in->payouts_out->p[0];
    size_t len;
    if (in->payouts_out->n < 1 || d->kind != GZ_PAYOUT_DISTRIBUTION
        || gz_payout_tx(in->payouts_out, d, p->payout_scripts, im->rules_tx, sizeof im->rules_tx, &im->rules_len,
                        im->rules_txid, im->rules_sighash) != GZ_PAYOUT_OK)
        return fail(v, GZ_CHK_C2_PAYOUT_DIFFERS, -1);
    len = im->rules_len;
    im->dist_len = 0;
    if (!(in->flags & GZ_TREE_CHECK_NO_IMPORT)) {   /* the signer's mode: record 44 only (D-signerspec-4) */
        if (!in->import_distribution(in->import_ctx, bi, p->payout_scripts, E, im->dist_tx, sizeof im->dist_tx,
                                     &im->dist_len, im->dist_sighash))
            return fail(v, GZ_CHK_C1_IMPORT_FAILED, -1);
        if (im->dist_len != len || !tr_eq(im->dist_tx, im->rules_tx, len) || !tr_eq(im->dist_sighash, im->rules_sighash, 32))
            return fail(v, GZ_CHK_C1_IMPORT_DIFFERS, -1);
    } else if (!p->has_distribution) {
        return fail(v, GZ_CHK_C2_PAYOUT_DIFFERS, -1);   /* nothing to compare the rebuild with: fail closed */
    }
    if (p->has_distribution) {
        im->rec44_len = gz_tree_record44(im->rules_tx, len, im->rec44, sizeof im->rec44);
        if (im->rec44_len == 0 || p->distribution_len != im->rec44_len
            || !tr_eq(p->distribution, im->rec44, im->rec44_len))
            return fail(v, GZ_CHK_C2_PAYOUT_DIFFERS, -1);
    }
    return 1;
}

/* C2, G43: payout i as the round will ask the member to sign it, for the
 * cross-check. The bytes go to `im`'s rules_tx (work space). */
typedef struct {
    const gz_payouts_t *ps;
    const uint8_t (*scripts)[34];
    gz_tree_import_t *im;
} xc_items_t;

static int xc_item(void *ctx, uint32_t i, gz_xc_item_t *it)
{
    const xc_items_t *c = ctx;
    const gz_payout_t *q = &c->ps->p[i];             /* i is below the count passed with it */
    if (gz_payout_tx(c->ps, q, c->scripts, c->im->rules_tx, sizeof c->im->rules_tx, &c->im->rules_len,
                     c->im->rules_txid, c->im->rules_sighash) != GZ_PAYOUT_OK)
        return 0;
    it->tx = c->im->rules_tx;
    it->tx_len = c->im->rules_len;
    it->spent_amount = q->spent_amount;
    it->spent_script = q->spent_script;
    it->leaf = q->has_merkle ? q->merkle : NULL;
    it->sighash = c->im->rules_sighash;
    it->first = q->first;
    it->count = q->count;
    return 1;
}

/* C2, G43: every payout against the member's own computation from the terms
 * it decoded from the signed record (`signed_terms`), not from the rebuild. */
static int check_cross(const gz_tree_member_in_t *in, const gz_tree_proposal_t *p, const gz_terms_outer_t *signed_terms,
                       uint8_t (*keys)[33], uint32_t own, gz_tree_verdict_t *v)
{
    gz_xc_in_t x;
    xc_items_t items;
    gz_chk_t c;
    int32_t at;
    RAN(v, GZ_CHK_C2_PAYOUT_CROSS_CHECK);
    memset(&x, 0, sizeof x);
    x.terms = signed_terms;
#ifdef GZ_SOLO_TEST_BUILD
    /* the switch (SOLO-SWITCHES.md row 5): the form of the proposal's own record 54, which member_solo has held to
     * 1 for a design-2 proposal before it comes here; the cross-check runs on the solo form, never passed over */
    x.leaf_form = p->has_leaf_form ? p->leaf_form : GZ_TREE_LEAF_FORM_PAIR;             /* RULE:SOLO_CROSS_FORM */
#else
    x.leaf_form = GZ_TREE_LEAF_FORM_PAIR;             /* solo-6: the form of record 54, refused above until then */
#endif
    x.n_members = (uint32_t)p->n_participants - 1;
    x.own = own;
    x.host_key = p->participants[0].factory_key;
    x.member_keys = (const uint8_t(*)[33])keys;
    x.scripts = p->payout_scripts;
    x.own_script = in->own_payout_script;
    x.funding_txid = p->funding_txid;
    x.funding_vout = p->funding_vout;
    x.end_height = p->end_height;
    x.spare_delay = p->lstock_delay;
    x.crypto = in->crypto;
    items.ps = in->payouts_out;
    items.scripts = p->payout_scripts;
    items.im = in->import_out;
    if ((c = gz_tree_payout_cross_check(&x, xc_item, &items, in->payouts_out->n, &at)) != GZ_CHK_OK) return fail(v, c, at);
    return 1;
}

/* The zero-balance gate's payout verifier at signing (C4): passes only for
 * the tree C2 checked, and only once C2 has passed for it (every payout
 * rebuilt and compared, the distribution against the import's), whatever
 * the order of the code around it (qr193 L1). */
typedef struct {
    const gz_payouts_t *ps;
    const gz_tree_t *t;           /* the tree C2 checked */
    int c2_passed;
} d2_checked_t;

static int d2_payouts_checked(void *ctx, const gz_tree_t *t)
{
    const d2_checked_t *c = ctx;
    return c && c->c2_passed && c->ps && t && t == c->t && c->ps->n > 0 && c->ps->n_members == t->n_members;
}

#ifdef GZ_SOLO_TEST_BUILD
/* The switch (SOLO-SWITCHES.md rows 4 and 5; safety-rule.md 3a; terms.md 4.2b), in the test builds' copy of this
 * library alone: what gz_tree_member_check asks of a new design-2 proposal that carries record 54, from the
 * tree-form row on. It is the solo tree's or it is refused: record 54 = 1, records 52 and 56 absent. Then C8's rows
 * with 3a's in the leaf rows' place, the member's own rebuild (C1) against the import's prefix build, step 4 on the bytes, the payouts and
 * record 44 (step 5), the member's own cross-check on the solo form, C6, C7 and the gate. `ro` is the terms as
 * check_terms decoded them from the signed record; `n` the members, `own` the member's seat (from 0). */
static void member_solo(const gz_tree_member_in_t *mc, const gz_tree_proposal_t *pp, gz_tree_t *tr, gz_tree_verdict_t *vd,
                        const gz_terms_outer_t *signed_o, uint32_t nm, uint32_t seat)
{
    const gz_terms_outer_t *to = mc->outer;
    const gz_tree_conditions_t *mine = mc->cond;
    const int signer_mode = (mc->flags & GZ_TREE_CHECK_NO_IMPORT) != 0;
    gz_tree_params_t sp;
    gz_tree_build_in_t sb;
    gz_tree_profile_in_t zg;
    gz_tree_profile_t prof;
    d2_checked_t paid = { NULL, NULL, 0 };
    uint8_t mk[GZ_TREE_MAX_MEMBERS][33], ch_txid[32];
    uint32_t k, deep = 0, ch_vout = 0;
    uint64_t ch_sat = 0;
    int64_t end;
    gz_chk_t chk;
    int32_t where;
    /* C8, the tree form and the spare records: 54 = 1, no 52, no 56; record 32 the default, record 34 empty. The
     * member's own bounds on the spare delay are not asked: a solo tree has no spare (terms.md 4.2b). */
    RAN(vd, GZ_CHK_C8_SPARE_RULE);
    RAN(vd, GZ_CHK_C8_LSTOCK_DELAY);
    if ((chk = gz_tree_solo_records(pp)) != GZ_CHK_OK) { fail(vd, chk, -1); return; }          /* RULE:SOLO_MEMBER_RECORDS */
    RAN(vd, GZ_CHK_C8_DEADLINES);
    if (pp->nonces_due_ms > to->step_timeout_ms || pp->sigs_due_ms > to->step_timeout_ms) {
        fail(vd, GZ_CHK_C8_DEADLINES, -1);
        return;
    }
    RAN(vd, GZ_CHK_C8_MEMBERS_TERMS);
    if (nm < to->minimum || nm > to->target) { fail(vd, GZ_CHK_C8_MEMBERS_TERMS, (int32_t)nm); return; }
    RAN(vd, GZ_CHK_C8_MEMBERS_OWN);
    if (nm < mine->min_members || nm > mine->max_members) { fail(vd, GZ_CHK_C8_MEMBERS_OWN, (int32_t)nm); return; }
    RAN(vd, GZ_CHK_C8_PAYOUT_MEMBERS);
    if (nm > GZ_PAYOUT_MAX_MEMBERS) { fail(vd, GZ_CHK_C8_PAYOUT_MEMBERS, (int32_t)nm); return; }
    RAN(vd, GZ_CHK_C2_PAYOUT_SCRIPT);
    RAN(vd, GZ_CHK_C2_OWN_SCRIPT);
    RAN(vd, GZ_CHK_C2_DUPLICATE_SCRIPT);
    if ((chk = gz_tree_d2_scripts(pp->payout_scripts, pp->n_payout_scripts, nm, seat, mc->own_payout_script, &where)) != GZ_CHK_OK) {
        fail(vd, chk, where);
        return;
    }
    /* C8: shape, fixed levels, fee rate and funding, all from the terms: c and R_S(root) */
    RAN(vd, GZ_CHK_C8_NO_SHAPE);
    RAN(vd, GZ_CHK_C8_SHAPE);
    RAN(vd, GZ_CHK_C8_FUNDING_RULE);
    switch (gz_tree_params_solo(to, nm, &sp)) {
    case GZ_TREE_P_OK: break;
    case GZ_TREE_P_COUNT: fail(vd, GZ_CHK_C8_MEMBERS_TERMS, (int32_t)nm); return;
    case GZ_TREE_P_NO_SHAPE: fail(vd, GZ_CHK_C8_NO_SHAPE, (int32_t)nm); return;
    case GZ_TREE_P_SPLIT: fail(vd, GZ_CHK_C8_SHAPE, (int32_t)nm); return;
    case GZ_TREE_P_OVERFLOW: fail(vd, GZ_CHK_C8_FUNDING_RULE, -1); return;
    case GZ_TREE_P_RULE: fail(vd, GZ_CHK_C8_SPARE_RULE, -1); return;
    }
    RAN(vd, GZ_CHK_C8_FIXED_LEVELS);
    if (pp->fixed_levels != sp.D) { fail(vd, GZ_CHK_C8_FIXED_LEVELS, -1); return; }       /* RULE:SOLO_MEMBER_LEVELS */
    RAN(vd, GZ_CHK_C8_FEE_RULE);
    if (pp->tree_feerate != sp.tree_feerate) { fail(vd, GZ_CHK_C8_FEE_RULE, -1); return; }   /* RULE:SOLO_MEMBER_RATE */
    RAN(vd, GZ_CHK_C8_FEE_CEILING);
    if (mine->max_tree_feerate && pp->tree_feerate > mine->max_tree_feerate) { fail(vd, GZ_CHK_C8_FEE_CEILING, -1); return; }
    RAN(vd, GZ_CHK_C8_FEE_FLOOR);
    if (pp->tree_feerate < 100 || pp->tree_feerate < mine->min_tree_feerate) { fail(vd, GZ_CHK_C8_FEE_FLOOR, -1); return; }
    if (pp->funding_amount != sp.funding_amount) { fail(vd, GZ_CHK_C8_FUNDING_RULE, -1); return; }   /* RULE:SOLO_MEMBER_FUNDING */
    /* C8, the terms row of 3a: 4.2b's receipt floor for this member count, exactly at the terms' rate. The prefix
     * build below runs the import, which refuses less. */
    RAN(vd, GZ_CHK_C8_IMPORT_MINIMUM);
    if (!gz_tree_solo_floor_ok(sp.levels, sp.n_levels, nm, to->channel_sat, to->tree_feerate)) {   /* RULE:SOLO_MEMBER_FLOOR */
        fail(vd, GZ_CHK_C8_IMPORT_MINIMUM, -1);
        return;
    }
    /* C8: the end height, record 24's solo bounds (exit.md 4.4a: X with D + 1 allowances, no spare delay) */
    end = pp->end_height;
    RAN(vd, GZ_CHK_C8_END_ZERO);
    if (end == 0) { fail(vd, GZ_CHK_C8_END_ZERO, -1); return; }
    RAN(vd, GZ_CHK_C8_END_LOCKTIME);
    if (end >= 500000000) { fail(vd, GZ_CHK_C8_END_LOCKTIME, -1); return; }
    RAN(vd, GZ_CHK_C8_END_LOW);
    RAN(vd, GZ_CHK_C8_END_HIGH);
    if ((chk = gz_tree_solo_end_height((uint32_t)end, mc->tip, sp.D, to, mine)) != GZ_CHK_OK) {   /* RULE:SOLO_MEMBER_END */
        fail(vd, chk, -1);
        return;
    }
    /* exit.md 4.3: CLOSE_ANSWER_BLOCKS against the deepest member's path, counted as the leaf pair's (d + 3
     * steps where a solo path has d + 1): stricter than needed, never looser (SOLO-SWITCHES.md row 42) */
    for (k = 0; k < nm; k++) if (sp.depth[k] > deep) deep = sp.depth[k];
    RAN(vd, GZ_CHK_C8_CLOSE_ANSWER);
    if (!gz_exit_close_answer_ok(deep, &mine->exit, GZ_EXIT_CLOSE_ANSWER_BLOCKS)) {
        fail(vd, GZ_CHK_C8_CLOSE_ANSWER, -1);
        return;
    }
    /* C1: the funding transaction and its script. */
    if (!check_funding(mc, pp, mk, vd)) return;
    /* C1: rebuilt here, from the rules: the solo builder under c and R_S(root) */
    memset(&sb, 0, sizeof sb);
    sb.profile = GZ_TREE_PROFILE_D2;
    sb.levels = sp.levels;
    sb.n_levels = sp.n_levels;
    sb.fixed_levels = pp->fixed_levels;
    sb.n_members = nm;
    sb.host_key = pp->participants[0].factory_key;
    sb.member_keys = (const uint8_t(*)[33])mk;
    sb.end_height = 0;                                                /* as under design 2: E enters only the payouts */
    sb.tree_feerate = pp->tree_feerate;
    sb.lstock_csv = pp->lstock_delay;
    memcpy(sb.funding_txid, pp->funding_txid, 32);
    sb.funding_vout = pp->funding_vout;
    sb.funding_amount = pp->funding_amount;
    memcpy(sb.funding_script, pp->funding_script, 34);
    sb.spare_rule = GZ_TREE_SPARE_RULE_0;
    sb.capacity = sp.capacity;                                       /* c, the member's own: channel_sat + P(R) */
    sb.leaf_form = GZ_TREE_LEAF_FORM_SOLO;                            /* RULE:SOLO_MEMBER_BUILD */
    RAN(vd, GZ_CHK_C8_UNDERFUNDED);
    RAN(vd, GZ_CHK_C8_DUST);
    RAN(vd, GZ_CHK_C8_SOLO_AMOUNT);
    switch (gz_tree_build(&sb, mc->crypto, tr)) {
    case GZ_TREE_B_OK: break;
    case GZ_TREE_B_SPLIT: fail(vd, GZ_CHK_C8_SHAPE, -1); return;
    case GZ_TREE_B_FIXED_LEVELS: fail(vd, GZ_CHK_C8_FIXED_LEVELS, -1); return;
    case GZ_TREE_B_UNDERFUNDED: fail(vd, GZ_CHK_C8_UNDERFUNDED, -1); return;
    case GZ_TREE_B_DUST: fail(vd, GZ_CHK_C8_DUST, -1); return;
    case GZ_TREE_B_IMPORT_MINIMUM: fail(vd, GZ_CHK_C8_IMPORT_MINIMUM, -1); return;
    case GZ_TREE_B_CRYPTO: fail(vd, GZ_CHK_CRYPTO, -1); return;
    case GZ_TREE_B_ARGUMENT: fail(vd, GZ_CHK_ARGUMENT, -1); return;
    case GZ_TREE_B_RULE1_FUNDING: fail(vd, GZ_CHK_C8_FUNDING_RULE, -1); return;
    case GZ_TREE_B_SOLO_FUNDING: fail(vd, GZ_CHK_C8_SOLO_AMOUNT, -1); return;
    }
    if (tr->leaf_form != GZ_TREE_LEAF_FORM_SOLO) { fail(vd, GZ_CHK_C8_LEAF_KIND, -1); return; }
    /* C1: the import's prefix build, cut at its leaf pairs, byte for byte (signing-round.md 13a; terms.md 4.2b
     * step 3). The signer's mode has no import: step 4 below is its leaf-kind row, on the bytes. */
    if (!signer_mode) {
        RAN(vd, GZ_CHK_C1_IMPORT_FAILED);
        RAN(vd, GZ_CHK_C1_IMPORT_DIFFERS);
        if (!mc->import_build(mc->import_ctx, &sb, mc->import_out)) { fail(vd, GZ_CHK_C1_IMPORT_FAILED, -1); return; }
        if ((chk = gz_tree_solo_prefix_check(&sb, tr, mc->import_out, &where)) != GZ_CHK_OK) {   /* RULE:SOLO_MEMBER_PREFIX */
            fail(vd, chk, where);
            return;
        }
    }
    /* Step 4, on the bytes signed, independently of both builders: every channel exactly c under CN-2's key of the
     * host and its member, in member order; every output into a node exactly its R_S; no leaf kickoff, leaf
     * transaction, spare or stock; no script path anywhere; nSequence 1 (C5, C8). */
    RAN(vd, GZ_CHK_C8_LEAF_KIND);
    RAN(vd, GZ_CHK_C8_SCRIPT_PATH);
    RAN(vd, GZ_CHK_C5_UNKNOWN_PATH);
    if ((chk = gz_tree_solo_tree_check(tr, &sb, mc->crypto, &where)) != GZ_CHK_OK) { fail(vd, chk, where); return; }   /* RULE:SOLO_MEMBER_BYTES */
    /* C2 and C8: the member's own channel, found from its own seat: exactly c on the last transaction it signs. A
     * member whose own minimum is above channel_sat does not fit (4.2b: compared exactly). */
    RAN(vd, GZ_CHK_C8_OWN_LEAF);
    if (!gz_tree_solo_channel(tr, seat, ch_txid, &ch_vout, &ch_sat) || ch_sat != sp.capacity) {   /* RULE:SOLO_MEMBER_OWN_CHANNEL */
        fail(vd, GZ_CHK_C8_OWN_LEAF, (int32_t)seat);
        return;
    }
    /* C8, the terms' channel and the payout reserve on it (terms.md 4.4): every member's channel holds the terms'
     * channel_sat and the reserve P(R) on top. Step 4 above has held each to exactly c = channel_sat + P(R); asked
     * again here from the terms alone, as the leaf pair's rows are. The leaf pair's three rows about the spare
     * (its dust, rule 1's amount, its payout) are not asked: a solo tree has no spare. */
    RAN(vd, GZ_CHK_C8_CHANNEL_TERMS);
    RAN(vd, GZ_CHK_C8_CHANNEL_RESERVE);
    for (k = 0; k < nm; k++) {
        const uint64_t need = gz_tree_payout_reserve(pp->tree_feerate);
        if (!gz_tree_solo_channel(tr, k, ch_txid, &ch_vout, &ch_sat) || ch_sat < to->channel_sat) {   /* RULE:SOLO_MEMBER_CHANNEL_TERMS */
            fail(vd, GZ_CHK_C8_CHANNEL_TERMS, (int32_t)k);
            return;
        }
        if (need == 0 || ch_sat - to->channel_sat < need) {                        /* RULE:SOLO_MEMBER_CHANNEL_RESERVE */
            fail(vd, GZ_CHK_C8_CHANNEL_RESERVE, (int32_t)k);
            return;
        }
    }
    RAN(vd, GZ_CHK_C8_CHANNEL_OWN);
    if (mine->min_own_channel_sat > to->channel_sat) { fail(vd, GZ_CHK_C8_CHANNEL_OWN, (int32_t)seat); return; }   /* RULE:SOLO_MEMBER_OWN_MINIMUM */
    /* C2, step 5: the payouts rebuilt from the rules; exactly the distribution, a tree payout on every output into
     * a node and a channel payout on every channel, each to the members' own scripts; record 44 against the
     * rebuild; then the distribution against the import's. */
    RAN(vd, GZ_CHK_C2_PAYOUT_PATH);
    RAN(vd, GZ_CHK_C2_PAYOUT_DIFFERS);
    RAN(vd, GZ_CHK_C2_HOST_OUTPUT);
    RAN(vd, GZ_CHK_C2_CAPACITY);
    switch (gz_tree_payouts(tr, (uint32_t)end, pp->tree_feerate, mc->payouts_out)) {
    case GZ_PAYOUT_OK: break;
    case GZ_PAYOUT_TOO_MANY: fail(vd, GZ_CHK_C8_PAYOUT_MEMBERS, -1); return;
    default: fail(vd, GZ_CHK_C2_PAYOUT_DIFFERS, -1); return;
    }
    if ((chk = gz_tree_solo_payout_check(tr, mc->payouts_out, pp->payout_scripts, pp->has_distribution ? pp->distribution : NULL,
                                       pp->has_distribution ? pp->distribution_len : 0, mc->import_out->rules_tx,
                                       sizeof mc->import_out->rules_tx, &where)) != GZ_CHK_OK) {   /* RULE:SOLO_MEMBER_PAYOUTS */
        fail(vd, chk, where);
        return;
    }
    if (!check_distribution(mc, pp, &sb, (uint32_t)end, vd)) return;
    /* G43: the whole set again, from the signed terms, on the solo form, sharing no code with the steps above. */
    if (!check_cross(mc, pp, signed_o, mk, seat, vd)) return;
    paid.ps = mc->payouts_out;
    paid.t = tr;
    paid.c2_passed = 1;
    /* C6: one tier, every tree transaction and every payout (10 items at T1-4). */
    RAN(vd, GZ_CHK_C6_TIERS);
    if (pp->n_tiers != 1 || pp->tier_sizes[0] != (uint32_t)tr->n_nodes + mc->payouts_out->n) {
        fail(vd, GZ_CHK_C6_TIERS, -1);
        return;
    }
    /* C7: one tree per funding output; the digest covers the payouts. */
    if (!gz_tree_d2_digest(tr, mc->payouts_out, pp->payout_scripts, to->chain, pp->funding_txid, pp->funding_vout,
                           pp->funding_amount, pp->participants, pp->n_participants, mc->import_out->rules_tx,
                           sizeof mc->import_out->rules_tx, vd->tree_digest)) {
        fail(vd, GZ_CHK_C2_PAYOUT_DIFFERS, -1);
        return;
    }
    RAN(vd, GZ_CHK_C7_OTHER_TREE);
    for (k = 0; k < mc->n_exposures; k++)
        if (same_outpoint(&mc->exposures[k].funding, pp->funding_txid, pp->funding_vout)
            && !tr_eq(mc->exposures[k].tree_digest, vd->tree_digest, 32)) {
            fail(vd, GZ_CHK_C7_OTHER_TREE, (int32_t)k);
            return;
        }
    /* The zero-balance gate on the opening split, the profile from the bytes just checked: they are the solo
     * tree's, as the records say, or nothing is signed (3a: the two must agree). No credit at signing: the gate
     * credits a solo tree only once the attempt is Live (gz_tree_zb_decide_solo; P6). */
    memset(&zg, 0, sizeof zg);
    zg.t = tr;
    zg.participants = pp->participants;
    zg.n_participants = pp->n_participants;
    zg.funding_txid = pp->funding_txid;
    zg.funding_vout = pp->funding_vout;
    zg.end_height = pp->end_height;
    zg.lstock_csv = pp->lstock_delay;
    zg.crypto = mc->crypto;
    zg.n_payouts = mc->payouts_out->n;
    zg.design2_payouts = d2_payouts_checked;
    zg.design2_ctx = &paid;
    RAN(vd, GZ_CHK_ZB_BALANCE);
    if (gz_tree_zb_check(&zg, 0, mc->opening_credit_sat, &prof) != GZ_ZB_OK) {
        vd->profile = (uint8_t)prof;
        fail(vd, GZ_CHK_ZB_BALANCE, (int32_t)seat);
        return;
    }
    vd->profile = (uint8_t)prof;
    if (prof != GZ_PROFILE_SOLO) { fail(vd, GZ_CHK_C8_TREE_FORM, -1); return; }        /* RULE:SOLO_MEMBER_PROFILE */
    vd->own_member = seat;
    vd->own_depth = sp.depth[seat];
    vd->leave_by = gz_exit_leave_by(end, sp.depth[seat], (uint32_t)sp.depth[seat] + 3, &mine->exit);
    vd->check = GZ_CHK_OK;
    vd->reason = GZ_REASON_NONE;
    vd->ran = ran_count(vd, vd->ran_profile);
}
#endif

void gz_tree_member_check(const gz_tree_member_in_t *in, const gz_tree_proposal_t *p, gz_tree_t *t,
                          gz_tree_verdict_t *v)
{
    const gz_terms_outer_t *o;
    const gz_tree_conditions_t *cond;
    gz_tree_params_t prm;
    gz_tree_build_in_t bi;
    gz_tree_b_err_t be;
    gz_tree_outpoint_t fo;
    uint8_t keys[GZ_TREE_MAX_MEMBERS][33];
    gz_terms_outer_t ro;          /* check_terms's work space, at function scope */
    gz_terms_current_t rc;
    gz_tree_profile_in_t zb;      /* the zero-balance gate's input */
    gz_tree_profile_t profile;
    d2_checked_t c2ok = { NULL, NULL, 0 };
    uint32_t n, own = 0, i, found = 0, leaves_of_mine = 0;
    int64_t expect, E;
    int d2, no_import;
    gz_chk_t c;
    int32_t at;
    if (!v) return;
    memset(v, 0, sizeof *v);
    v->at = -1;
    if (!in || !p || !t || !in->outer || !in->outer_digest || !in->frozen || !in->frozen_digest
        || !in->ready_outer_digest || !in->ready_current_digest || !in->cond || !in->crypto
        || !in->outer_rec || !in->outer_sig || !in->frozen_rec || !in->frozen_sig || !in->host_pinned_key || !in->policy
        || !in->crypto->point_valid || !in->crypto->verify || !in->crypto->agg_tweak
        || (in->flags & ~GZ_TREE_CHECK_NO_IMPORT) != 0
        || (!(in->flags & GZ_TREE_CHECK_NO_IMPORT) && !in->import_build) || !in->import_out
        || (in->n_exposures && !in->exposures) || (in->n_unresolved && !in->unresolved)
        || (in->profile != 0 && in->profile != GZ_TREE_PROFILE_INTERIM && in->profile != GZ_TREE_PROFILE_D2)
        || (in->profile == GZ_TREE_PROFILE_D2
            && (!in->own_payout_script || !in->payouts_out
                || (!(in->flags & GZ_TREE_CHECK_NO_IMPORT) && !in->import_distribution)))) {
        fail(v, GZ_CHK_ARGUMENT, -1);
        return;
    }
    o = in->outer;
    cond = in->cond;
    d2 = in->profile == GZ_TREE_PROFILE_D2;
    no_import = (in->flags & GZ_TREE_CHECK_NO_IMPORT) != 0;

    /* C8a: the frozen terms, as named in the member's own ready. */
    v->ran_profile = d2 ? GZ_TREE_PROFILE_D2 : GZ_TREE_PROFILE_INTERIM;
    RAN(v, GZ_CHK_C8A_PURPOSE);
    RAN(v, GZ_CHK_C8A_VERSION);
    if (p->purpose != 1) { fail(v, GZ_CHK_C8A_PURPOSE, -1); return; }
    if (p->terms_version != in->frozen->version || in->ready_version != in->frozen->version) {
        fail(v, GZ_CHK_C8A_VERSION, -1);
        return;
    }
    RAN(v, GZ_CHK_C8A_DIGEST);
    if (!tr_eq(p->terms_digest, in->frozen_digest, 32) || !tr_eq(in->ready_current_digest, in->frozen_digest, 32)) {
        fail(v, GZ_CHK_C8A_DIGEST, -1);
        return;
    }
    RAN(v, GZ_CHK_C8A_READY_OUTER);
    if (!tr_eq(in->ready_outer_digest, in->outer_digest, 32) || !tr_eq(in->frozen->outer_digest, in->outer_digest, 32)) {
        fail(v, GZ_CHK_C8A_READY_OUTER, -1);
        return;
    }
    if (!check_terms(in, v, &ro, &rc)) return;

    /* C1: participants; then the bindings. */
    if (!check_participants(in, p, v) || !check_bindings(in, p, v)) return;
    n = (uint32_t)p->n_participants - 1;

    /* C7, fresh funding output: the member's current factory and contribution
     * keys for this lobby, together, as a member (never as the host). */
    if (in->own_factory_key && in->own_contribution_key)
        for (i = 1; i < p->n_participants; i++)
            if (tr_eq(p->participants[i].factory_key, in->own_factory_key, 33)
                && tr_eq(p->participants[i].contribution_key, in->own_contribution_key, 33)) {
                found++;
                own = i - 1;
            }
    RAN(v, GZ_CHK_C7_NOT_MY_KEY);
    if (found != 1) { fail(v, GZ_CHK_C7_NOT_MY_KEY, -1); return; }

    /* C10. */
    memcpy(fo.txid, p->funding_txid, 32);
    fo.vout = p->funding_vout;
    RAN(v, GZ_CHK_C10_BUSY);
    if (gz_tree_c10_busy(&fo, in->unresolved, in->n_unresolved)) { fail(v, GZ_CHK_C10_BUSY, -1); return; }

    /* C8: fields signing-round.md 4.1 fixes for 1.0.0 and Slice 1. */
    RAN(v, GZ_CHK_C8_PLACEMENT);
    if (p->placement != 0) { fail(v, GZ_CHK_C8_PLACEMENT, -1); return; }
    RAN(v, GZ_CHK_C8_ANCHORS);
    if (p->tree_anchors != 1) { fail(v, GZ_CHK_C8_ANCHORS, -1); return; }
    RAN(v, GZ_CHK_C8_K);
    if (p->k != 1) { fail(v, GZ_CHK_C8_K, -1); return; }
    RAN(v, GZ_CHK_C8_LAYER_STEP);
    if (p->layer_step != GZ_TREE_SLICE1_STEP) { fail(v, GZ_CHK_C8_LAYER_STEP, -1); return; }
    RAN(v, GZ_CHK_C8_LAYER_STATES);
    if (p->layer_states != GZ_TREE_SLICE1_STATES) { fail(v, GZ_CHK_C8_LAYER_STATES, -1); return; }
    RAN(v, GZ_CHK_C8_HASHES);
    if (p->n_lstock_hashes != 0) { fail(v, GZ_CHK_C8_HASHES, -1); return; }
    /* The payouts: an INTERIM member refuses any (safety-rule.md 12 value 1);
     * a design-2 member refuses a proposal without its payout scripts, and
     * compares a distribution record, if a host still sends one, with its
     * rebuild below (messages.md 7.2 records 44 and 64). */
    if (!d2) RAN(v, GZ_CHK_C8_DISTRIBUTION);
    else RAN(v, GZ_CHK_C2_PAYOUTS_MISSING);
    if (!d2 && (p->has_distribution || p->payout_scripts || p->n_payout_scripts)) {
        fail(v, GZ_CHK_C8_DISTRIBUTION, -1);
        return;
    }
    if (d2 && (!p->payout_scripts || p->n_payout_scripts == 0)) { fail(v, GZ_CHK_C2_PAYOUTS_MISSING, -1); return; }
    if (d2 && p->has_distribution && !p->distribution) { fail(v, GZ_CHK_ARGUMENT, -1); return; }
    /* B0-3 (messages.md 7.2 record 52; terms.md 4.2a "Which rule a tree
     * uses", step 1): a new design-2 proposal names spare rule 1, absent or
     * any other value refused; an INTERIM proposal carries no record 52.
     * Rule 0 survives only for REBUILDING saved design-2 factories
     * (gz_tree_proposal_rule), never for signing a new one (D-b03spec-7). */
    /* solo-1 (messages.md 7.2 records 54 and 56; SOLO-TREE.md 6, the order
     * rule): until the switch (solo-6) no member accepts record 54, and record
     * 56 is refused in every proposal ([MILESTONE-ONLY] MT-79). */
    RAN(v, GZ_CHK_C8_TREE_FORM);
#ifdef GZ_SOLO_TEST_BUILD
    /* the switch, in the test builds' copy alone: a design-2 proposal with record 54 is the solo tree's or is
     * refused (member_solo: 54 = 1, no 52, no 56). One without it is judged below as before, in this copy too: the
     * copy adds a shape and takes none away. That a new factory IS a solo tree is the test node's rule, before it
     * comes here (core/node/signslot.c, RULE-NODE:SOLO_REQUIRED). Record 56, and 54 under INTERIM, stay refused. */
    if (d2 && p->has_leaf_form) { member_solo(in, p, t, v, &ro, n, own); return; }       /* RULE:SOLO_ACCEPTED */
#endif
    if (p->has_leaf_form || p->has_slot_kinds) { fail(v, GZ_CHK_C8_TREE_FORM, -1); return; }   /* RULE:SOLO_NOT_YET */
    RAN(v, GZ_CHK_C8_SPARE_RULE);
    if (d2 ? (!p->has_spare_rule || p->spare_rule != GZ_TREE_SPARE_RULE_1) : p->has_spare_rule) {
        fail(v, GZ_CHK_C8_SPARE_RULE, -1);
        return;
    }
    RAN(v, GZ_CHK_C8_DEADLINES);
    if (p->nonces_due_ms > o->step_timeout_ms || p->sigs_due_ms > o->step_timeout_ms) {
        fail(v, GZ_CHK_C8_DEADLINES, -1);
        return;
    }
    /* C8: the member count, the terms' then the member's own. */
    RAN(v, GZ_CHK_C8_MEMBERS_TERMS);
    if (n < o->minimum || n > o->target) { fail(v, GZ_CHK_C8_MEMBERS_TERMS, (int32_t)n); return; }
    RAN(v, GZ_CHK_C8_MEMBERS_OWN);
    if (n < cond->min_members || n > cond->max_members) { fail(v, GZ_CHK_C8_MEMBERS_OWN, (int32_t)n); return; }
    /* C8, design 2: one distribution transaction pays every member, at most 230 (TRUC's 10,000 vB). */
    if (d2) RAN(v, GZ_CHK_C8_PAYOUT_MEMBERS);
    if (d2 && n > GZ_PAYOUT_MAX_MEMBERS) { fail(v, GZ_CHK_C8_PAYOUT_MEMBERS, (int32_t)n); return; }
    /* C2, design 2: record 64, one P2TR script per member, its own at its
     * position, all distinct (reasons 128 and 130). */
    if (d2) {
        RAN(v, GZ_CHK_C2_PAYOUT_SCRIPT);
        RAN(v, GZ_CHK_C2_OWN_SCRIPT);
        RAN(v, GZ_CHK_C2_DUPLICATE_SCRIPT);
    }
    if (d2 && (c = gz_tree_d2_scripts(p->payout_scripts, p->n_payout_scripts, n, own, in->own_payout_script, &at))
                  != GZ_CHK_OK) {
        fail(v, c, at);
        return;
    }
    /* C8: the spare-liquidity delay. 0 would silently become the import's
     * default (factory_set_l_stock_csv), and a CSV above 65,535 blocks is not
     * a block count under BIP 68. */
    RAN(v, GZ_CHK_C8_LSTOCK_DELAY);
    if (p->lstock_delay == 0 || p->lstock_delay > 0xffff || p->lstock_delay < cond->min_lstock_delay
        || p->lstock_delay > cond->max_lstock_delay) {
        fail(v, GZ_CHK_C8_LSTOCK_DELAY, -1);
        return;
    }
    /* C8: shape, fixed levels, fee rate and funding, all derived from the terms. */
    RAN(v, GZ_CHK_C8_NO_SHAPE);
    RAN(v, GZ_CHK_C8_SHAPE);
    RAN(v, GZ_CHK_C8_FUNDING_RULE);
    switch (gz_tree_params_rule(o, n, d2 ? GZ_TREE_PROFILE_D2 : GZ_TREE_PROFILE_INTERIM,
                                d2 ? GZ_TREE_SPARE_RULE_1 : GZ_TREE_SPARE_RULE_0, &prm)) {
    case GZ_TREE_P_OK: break;
    case GZ_TREE_P_COUNT: fail(v, GZ_CHK_C8_MEMBERS_TERMS, (int32_t)n); return;
    case GZ_TREE_P_NO_SHAPE: fail(v, GZ_CHK_C8_NO_SHAPE, (int32_t)n); return;
    case GZ_TREE_P_SPLIT: fail(v, GZ_CHK_C8_SHAPE, (int32_t)n); return;
    case GZ_TREE_P_OVERFLOW: fail(v, GZ_CHK_C8_FUNDING_RULE, -1); return;
    case GZ_TREE_P_RULE: fail(v, GZ_CHK_C8_SPARE_RULE, -1); return;
    }
    RAN(v, GZ_CHK_C8_FIXED_LEVELS);
    if (p->fixed_levels != prm.D) { fail(v, GZ_CHK_C8_FIXED_LEVELS, -1); return; }
    RAN(v, GZ_CHK_C8_FEE_RULE);
    if (p->tree_feerate != prm.tree_feerate) { fail(v, GZ_CHK_C8_FEE_RULE, -1); return; }
    RAN(v, GZ_CHK_C8_FEE_CEILING);
    if (cond->max_tree_feerate && p->tree_feerate > cond->max_tree_feerate) { fail(v, GZ_CHK_C8_FEE_CEILING, -1); return; }
    /* C8: the member's own floor on R (row 193); under design 2 never below
     * the relay floor of 100 (terms.md 4.4). INTERIM keeps the terms' own
     * range, which today starts at 1 (terms.c). */
    RAN(v, GZ_CHK_C8_FEE_FLOOR);
    if ((d2 && p->tree_feerate < 100) || p->tree_feerate < cond->min_tree_feerate) {
        fail(v, GZ_CHK_C8_FEE_FLOOR, -1);
        return;
    }
    if (p->funding_amount != prm.funding_amount) { fail(v, GZ_CHK_C8_FUNDING_RULE, -1); return; }
    /* C8: the end height, then the exit-time check for the member's own leaf. */
    E = p->end_height;
    RAN(v, GZ_CHK_C8_END_ZERO);
    if (E == 0) { fail(v, GZ_CHK_C8_END_ZERO, -1); return; }
    if (d2) {
        /* Design 2: E is the payouts' lock time; record 24's two bounds. */
        RAN(v, GZ_CHK_C8_END_LOCKTIME);
        if (E >= 500000000) { fail(v, GZ_CHK_C8_END_LOCKTIME, -1); return; }
        RAN(v, GZ_CHK_C8_END_LOW);
        RAN(v, GZ_CHK_C8_END_HIGH);
        if ((c = gz_tree_d2_end_height((uint32_t)E, in->tip, prm.D, p->lstock_delay, o, cond)) != GZ_CHK_OK) {
            fail(v, c, -1);
            return;
        }
        /* exit.md 4.3 (Slice 3): CLOSE_ANSWER_BLOCKS fits the deepest leaf's whole path and commitment */
        uint32_t deepest = 0;
        for (uint32_t dk = 0; dk < n; dk++) if (prm.depth[dk] > deepest) deepest = prm.depth[dk];
        RAN(v, GZ_CHK_C8_CLOSE_ANSWER);
        if (!gz_exit_close_answer_ok(deepest, &cond->exit, GZ_EXIT_CLOSE_ANSWER_BLOCKS)) {   /* RULE:S3_CLOSE_ANSWER_C8 */
            fail(v, GZ_CHK_C8_CLOSE_ANSWER, -1);
            return;
        }
    } else {
        expect = (int64_t)in->tip + o->lifetime_blocks + o->winddown_blocks;
        RAN(v, GZ_CHK_C8_END_WINDOW);
        if (E > expect + cond->end_window || E < expect - cond->end_window) { fail(v, GZ_CHK_C8_END_WINDOW, -1); return; }
        /* Lock times from 500,000,000 are Unix times, already past (review A, S2). */
        RAN(v, GZ_CHK_C8_END_LOCKTIME);
        if (E >= 500000000) { fail(v, GZ_CHK_C8_END_LOCKTIME, -1); return; }
        RAN(v, GZ_CHK_C8_EXIT_TIME);
        if (!gz_exit_signing_check(E, prm.depth[own], (int64_t)in->tip + cond->funding_deadline_blocks, &cond->exit)) {
            fail(v, GZ_CHK_C8_EXIT_TIME, (int32_t)own);
            return;
        }
    }

    /* C1: the funding transaction and its script. */
    if (!check_funding(in, p, keys, v)) return;

    /* C1: rebuilt here, from the rules, then compared with the import. */
    bi.profile = d2 ? GZ_TREE_PROFILE_D2 : GZ_TREE_PROFILE_INTERIM;   /* the member's own, never the proposal's */
    bi.levels = prm.levels;
    bi.n_levels = prm.n_levels;
    bi.fixed_levels = p->fixed_levels;
    bi.n_members = n;
    bi.host_key = p->participants[0].factory_key;
    bi.member_keys = (const uint8_t(*)[33])keys;
    bi.end_height = p->end_height;
    bi.tree_feerate = p->tree_feerate;
    bi.lstock_csv = p->lstock_delay;
    memcpy(bi.funding_txid, p->funding_txid, 32);
    bi.funding_vout = p->funding_vout;
    bi.funding_amount = p->funding_amount;
    memcpy(bi.funding_script, p->funding_script, 34);
    bi.spare_rule = prm.spare_rule;                                   /* the member's own reading of record 52 */
    bi.capacity = prm.capacity;
    bi.leaf_form = GZ_TREE_LEAF_FORM_PAIR;                            /* record 54 is refused above until solo-6 */
    RAN(v, GZ_CHK_C8_UNDERFUNDED);
    RAN(v, GZ_CHK_C8_DUST);
    RAN(v, GZ_CHK_C8_IMPORT_MINIMUM);
    be = gz_tree_build(&bi, in->crypto, t);
    switch (be) {
    case GZ_TREE_B_OK: break;
    case GZ_TREE_B_SPLIT: fail(v, GZ_CHK_C8_SHAPE, -1); return;
    case GZ_TREE_B_FIXED_LEVELS: fail(v, GZ_CHK_C8_FIXED_LEVELS, -1); return;
    case GZ_TREE_B_UNDERFUNDED: fail(v, GZ_CHK_C8_UNDERFUNDED, -1); return;
    case GZ_TREE_B_DUST: fail(v, GZ_CHK_C8_DUST, -1); return;
    case GZ_TREE_B_IMPORT_MINIMUM: fail(v, GZ_CHK_C8_IMPORT_MINIMUM, -1); return;
    case GZ_TREE_B_CRYPTO: fail(v, GZ_CHK_CRYPTO, -1); return;
    case GZ_TREE_B_ARGUMENT: fail(v, GZ_CHK_ARGUMENT, -1); return;
    case GZ_TREE_B_RULE1_FUNDING: fail(v, GZ_CHK_C8_FUNDING_RULE, -1); return;
    /* unreachable before solo-6: record 54 is refused above and bi.leaf_form stays 0 */
    case GZ_TREE_B_SOLO_FUNDING: fail(v, GZ_CHK_C8_SOLO_AMOUNT, -1); return;
    }
    if (no_import ? !check_leaf_kind(t, v) : !check_import(in, &bi, t, v)) return;

    /* C2 and C8: the member's own leaf, found from its own key. */
    for (i = 0; i < n; i++) {
        const gz_tree_node_t *s = &t->node[t->leaf_state[i]];
        if (tr_eq(p->participants[1 + s->first].factory_key, in->own_factory_key, 33)) leaves_of_mine++;
    }
    RAN(v, GZ_CHK_C8_OWN_LEAF);
    if (leaves_of_mine != 1 || t->node[t->leaf_state[own]].first != own) { fail(v, GZ_CHK_C8_OWN_LEAF, (int32_t)own); return; }
    /* C8: every channel at least channel_sat, the member's own at least its own minimum. */
    RAN(v, GZ_CHK_C8_CHANNEL_TERMS);
    RAN(v, GZ_CHK_C8_CHANNEL_OWN);
    for (i = 0; i < n; i++)
        if (t->node[t->leaf_state[i]].out_amount[0] < o->channel_sat) { fail(v, GZ_CHK_C8_CHANNEL_TERMS, (int32_t)i); return; }
    if (t->node[t->leaf_state[own]].out_amount[0] < cond->min_own_channel_sat) {
        fail(v, GZ_CHK_C8_CHANNEL_OWN, (int32_t)own);
        return;
    }
    if (d2) {
        /* C8, design 2: the payout reserve on every channel, 546 on every spare (terms.md 4.4). */
        RAN(v, GZ_CHK_C8_CHANNEL_RESERVE);
        RAN(v, GZ_CHK_C8_SPARE_DUST);
        RAN(v, GZ_CHK_C5_UNKNOWN_PATH);
        if ((c = gz_tree_d2_amounts(t, o->channel_sat, cond->min_own_channel_sat, own, p->tree_feerate, &at))
            != GZ_CHK_OK) {
            fail(v, c, at);
            return;
        }
        /* C1 and C5, design 2: no script path the host could use on any
         * shared output, on the bytes (exit.md 3.3, D2-13R). */
        RAN(v, GZ_CHK_C8_SCRIPT_PATH);
        if ((c = gz_tree_d2_tree_check(t, &bi, in->crypto, &at)) != GZ_CHK_OK) { fail(v, c, at); return; }
        /* C2: the payouts, rebuilt from the rules; the member's path checked;
         * the distribution compared with the import's and with record 44. */
        RAN(v, GZ_CHK_C2_PAYOUT_PATH);
        RAN(v, GZ_CHK_C2_PAYOUT_DIFFERS);
        RAN(v, GZ_CHK_C2_HOST_OUTPUT);
        RAN(v, GZ_CHK_C2_CAPACITY);
        switch (gz_tree_payouts(t, (uint32_t)E, p->tree_feerate, in->payouts_out)) {
        case GZ_PAYOUT_OK: break;
        case GZ_PAYOUT_TOO_MANY: fail(v, GZ_CHK_C8_PAYOUT_MEMBERS, -1); return;
        default: fail(v, GZ_CHK_C2_PAYOUT_DIFFERS, -1); return;
        }
        if ((c = gz_tree_d2_payout_check(t, in->payouts_out, p->payout_scripts, own, in->import_out->rules_tx,
                                         sizeof in->import_out->rules_tx, &at)) != GZ_CHK_OK) {
            fail(v, c, at);
            return;
        }
        if (!check_distribution(in, p, &bi, (uint32_t)E, v)) return;
        /* terms.md 4.2a steps 4 and 5, spare rule 1: the exact amounts on the
         * bytes signed, independently of both builders, which may agree on a
         * wrong tree; then every leaf's spare payout, 546 at 0.1 sat/vB. */
        RAN(v, GZ_CHK_C8_RULE1_AMOUNT);
        RAN(v, GZ_CHK_C2_SPARE_PAYOUT);
        if ((c = gz_tree_r1_amounts(t, prm.capacity, p->tree_feerate, p->funding_amount, &at)) != GZ_CHK_OK
            || (c = gz_tree_r1_spare_payouts(t, in->payouts_out, p->tree_feerate, &at)) != GZ_CHK_OK) {
            fail(v, c, at);
            return;
        }
        /* G43: the whole set again, from the signed terms, sharing no code with either step above. */
        if (!check_cross(in, p, &ro, keys, own, v)) return;
        c2ok.ps = in->payouts_out;
        c2ok.t = t;
        c2ok.c2_passed = 1;                                                  /* C2 passed for t */
    } else {
        /* C5. */
        if (!check_path(t, own, p->end_height, v)) return;
    }
    /* C6: one tier, every tree transaction in it; under design 2 every
     * payout too (G1, signing-round.md 5: signed with the tree). */
    RAN(v, GZ_CHK_C6_TIERS);
    if (p->n_tiers != 1 || p->tier_sizes[0] != (uint32_t)t->n_nodes + (d2 ? in->payouts_out->n : 0u)) {
        fail(v, GZ_CHK_C6_TIERS, -1);
        return;
    }
    /* C7: one tree per funding output; under design 2 the digest covers the
     * payouts, as the engine's does over the items it signs. */
    if (!d2)
        gz_tree_digest(t, o->chain, p->funding_txid, p->funding_vout, p->funding_amount, p->participants,
                       p->n_participants, v->tree_digest);
    else if (!gz_tree_d2_digest(t, in->payouts_out, p->payout_scripts, o->chain, p->funding_txid, p->funding_vout,
                                p->funding_amount, p->participants, p->n_participants, in->import_out->rules_tx,
                                sizeof in->import_out->rules_tx, v->tree_digest)) {
        fail(v, GZ_CHK_C2_PAYOUT_DIFFERS, -1);
        return;
    }
    RAN(v, GZ_CHK_C7_OTHER_TREE);
    for (i = 0; i < in->n_exposures; i++)
        if (same_outpoint(&in->exposures[i].funding, p->funding_txid, p->funding_vout)
            && !tr_eq(in->exposures[i].tree_digest, v->tree_digest, 32)) {
            fail(v, GZ_CHK_C7_OTHER_TREE, (int32_t)i);
            return;
        }
    /* The zero-balance gate (safety-rule.md 12) on the opening split: the
     * profile from the bytes of the tree just checked, never from a flag. */
    memset(&zb, 0, sizeof zb);
    zb.t = t;
    zb.participants = p->participants;
    zb.n_participants = p->n_participants;
    zb.funding_txid = p->funding_txid;
    zb.funding_vout = p->funding_vout;
    zb.end_height = p->end_height;
    zb.lstock_csv = p->lstock_delay;
    zb.crypto = in->crypto;
    if (d2) {
        /* C4: under the member's own design-2 profile the payouts were rebuilt
         * and compared just above (C2), so the held set is that rebuild. */
        zb.n_payouts = in->payouts_out->n;
        zb.design2_payouts = d2_payouts_checked;
        zb.design2_ctx = &c2ok;
    }
    RAN(v, GZ_CHK_ZB_BALANCE);
    if (gz_tree_zb_check(&zb, 0, in->opening_credit_sat, &profile) != GZ_ZB_OK) {
        v->profile = (uint8_t)profile;
        fail(v, GZ_CHK_ZB_BALANCE, (int32_t)own);
        return;
    }
    v->profile = (uint8_t)profile;
    v->own_member = own;
    v->own_depth = prm.depth[own];
    v->leave_by = gz_exit_leave_by(E, prm.depth[own], (uint32_t)prm.depth[own] + 3, &cond->exit);
    v->check = GZ_CHK_OK;
    v->reason = GZ_REASON_NONE;
    v->ran = ran_count(v, v->ran_profile);
}

int gz_tree_c4d_dead(const uint8_t *funding_tx, size_t len, const uint8_t spent[36], const uint8_t spender_txid[32])
{
    gz_tx_info_t info;
    uint8_t txid[32];
    size_t i;
    if (!funding_tx || !spent || !spender_txid || !gz_tx_parse(funding_tx, len, &info)) return 0;
    gz_tx_txid(funding_tx, len, txid);
    if (tr_eq(txid, spender_txid, 32)) return 0;
    for (i = 0; i < info.n_in; i++) {
        const uint8_t *op;
        if (gz_tx_input(funding_tx, len, &info, i, &op, NULL, NULL) && tr_eq(op, spent, 36)) return 1;
    }
    return 0;
}

gz_c11_t gz_tree_c11(const gz_tree_c11_in_t *in)
{
    int64_t deadline, leave_by;
    if (!in || !in->cond || !in->funding_script) return GZ_C11_WAIT;
    deadline = (int64_t)in->ack_tip + in->cond->funding_deadline_blocks;
    if (in->seen && (in->seen_amount != in->funding_amount || in->seen_script_len != 34 || !in->seen_script
                     || !tr_eq(in->seen_script, in->funding_script, 34)))
        return GZ_C11_MISMATCH;
    if (!in->seen || in->confirmations < in->cond->exit.B)
        return (int64_t)in->tip > deadline ? GZ_C11_ABANDONED : GZ_C11_WAIT;
    leave_by = gz_exit_leave_by(in->end_height, in->own_depth, (uint32_t)in->own_depth + 3, &in->cond->exit);
    /* Both branches are judged at the burial, never at `tip`: LIVE is final
     * (tree.h), so the verdict must not change as the tip moves on.
     *
     * On time: the signing-time check, with the deadline that really applies
     * (the ack's tip + the funding deadline; review A, R1). A member that ran
     * gz_tree_may_ack with the same ack_tip never gets here with it failing;
     * for a caller that did not, a factory whose leave_by was already too
     * close at the deadline never becomes live. A live factory stays live
     * after its leave_by passes: from then on the exit engine, not C11, says
     * it must leave (review B, B3). */
    if ((int64_t)in->buried_at <= deadline)
        return gz_exit_signing_check(in->end_height, in->own_depth, deadline, &in->cond->exit) ? GZ_C11_LIVE
                                                                                                 : GZ_C11_ABANDONED;
    /* Buried late: live only with the whole signed tree held and the time
     * check passing again at that moment, the burial (safety-rule.md C11):
     * at least one block of being live before leave_by (review B, B2). */
    if (in->holds_whole_tree && leave_by >= (int64_t)in->buried_at + 1) return GZ_C11_LIVE;
    return GZ_C11_ABANDONED;
}

int gz_tree_may_ack(uint32_t end_height, uint8_t own_depth, uint32_t ack_tip, const gz_tree_conditions_t *cond)
{
    if (!cond) return 0;
    return gz_exit_signing_check(end_height, own_depth, (int64_t)ack_tip + cond->funding_deadline_blocks, &cond->exit);
}

/* BIP 141: a witness program is a version byte (OP_0, OP_1..OP_16) and one
 * push of 2 to 40 bytes; version 0 only 20 or 32. */
static int witness_program(const uint8_t *s, size_t n)
{
    if (!s || n < 4 || n > 42) return 0;
    if (s[0] != 0x00 && (s[0] < 0x51 || s[0] > 0x60)) return 0;
    if (s[1] != n - 2) return 0;
    if (s[0] == 0x00 && n - 2 != 20 && n - 2 != 32) return 0;
    return 1;
}

gz_h1_t gz_tree_h1(const gz_tree_h1_in_t *in, size_t *at)
{
    gz_tx_info_t info;
    size_t i, dummy;
    if (!at) at = &dummy;
    *at = 0;
    if (!in || (in->n_members && !in->acked) || (in->n_nodes && !in->signed_ok) || !in->proposed_tx || !in->to_sign_tx)
        return GZ_H1_ARGUMENT;
    if (in->n_members == 0 || in->n_nodes == 0) return GZ_H1_EMPTY;
    for (i = 0; i < in->n_members; i++)
        if (!in->acked[i]) { *at = i; return GZ_H1_ACK_MISSING; }
    for (i = 0; i < in->n_nodes; i++)
        if (!in->signed_ok[i]) { *at = i; return GZ_H1_UNSIGNED; }
    if (in->proposed_len != in->to_sign_len || !tr_eq(in->proposed_tx, in->to_sign_tx, in->to_sign_len))
        return GZ_H1_TX_DIFFERS;
    if (!gz_tx_parse(in->proposed_tx, in->proposed_len, &info)) return GZ_H1_TX_INVALID;
    if (!in->prev_scripts || !in->prev_script_lens) return GZ_H1_ARGUMENT;
    if (in->n_prev != info.n_in) return GZ_H1_PREV_COUNT;
    for (i = 0; i < info.n_in; i++) {
        size_t script_len;
        if (!gz_tx_input(in->proposed_tx, in->proposed_len, &info, i, NULL, &script_len, NULL)) return GZ_H1_TX_INVALID;
        if (script_len != 0 || !witness_program(in->prev_scripts[i], in->prev_script_lens[i])) {
            *at = i;
            return GZ_H1_NOT_SEGWIT;
        }
    }
    return GZ_H1_OK;
}

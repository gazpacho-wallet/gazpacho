/* The signer's round operations and its creation checks (docs/notes/
 * signer-process.md 5.10 P-1 and P-1a, 5.11 C1 to C11, 5.12; section 9 row
 * 170): S1-A piece A1a, part 1. Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers.
 *
 * The outcome test with the program's checks off: nothing here runs the
 * program's member check or its engine. Each round is a host-signed
 * design-2 proposal and the definition a program would hand over, built by
 * the test from core/tree as the node's builder does; a hacked program is a
 * test that changes either. The host and four member signers sign the
 * honest round with MuSig2 through gz_sg_nonce and gz_sg_partial alone, and
 * every final signature verifies on the reference tree's bytes. Then each
 * creation check refuses its bad factory, and nothing changes in the
 * signer; then replay, restart and row 170. White box: the signer's state
 * is read, and two test hooks are set (GZ_SG_TEST_HOOKS). */
#include "internal.h"
#include "gazpacho/channel.h"
#include "gazpacho/lobby.h"
#include "gazpacho/round_msg.h"
#include "gazpacho/tree_import.h"
#include "check.h"

#include <secp256k1_musig.h>
#include <time.h>

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NM 4u                    /* members */
#define TIP 290000u
/* T1-D2 at 4 members, R = 100 sat/kvB, as the host's builder funds it since B0-3: spare rule 1 (terms.md
 * 4.2a, T8: 407,019, each spare 799; rule 0's half split funded 804,835). The channels are 100,253 under
 * both rules. */
#define FUNDING_T1D2 407019u
#define CHAN_T1D2 100253u        /* each channel's capacity: 100,000 + P(R) 253 */
#define MSG_CAP 16384u

static secp256k1_context *ctx;
static gz_tree_crypto_t CR;
#define PIDX 7u                  /* each member's payout index: record 64 holds its wallet's script there */
static uint8_t PSCR[NM][34];

/* ---- parties ---- */

/* The network and clock of the next party_init (the ceiling's test changes them). */
static gzw_network NET = GZW_NET_REGTEST;
static gz_clock_port_t CLOCK;

typedef struct {
    uint8_t seed[64];
    uint64_t rnd;
} src_t;

typedef struct {
    gz_signer_t *sg;
    src_t src;
    gz_sg_slot_t slot;
    uint8_t contribution[33], factory[33];
} party_t;

static int seed_fn(void *c, uint8_t out[64])
{
    memcpy(out, ((src_t *)c)->seed, 64);
    return 1;
}

static void fill_fn(void *c, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    src_t *s = c;
    size_t i;
    (void)purpose;
    for (i = 0; i < len; i++) {   /* xorshift64*, seeded per party */
        s->rnd ^= s->rnd >> 12;
        s->rnd ^= s->rnd << 25;
        s->rnd ^= s->rnd >> 27;
        out[i] = (uint8_t)((s->rnd * 2685821657736338717ull) >> 56);
    }
}

static void label32(const char *label, uint8_t out[32])
{
    char buf[128];
    snprintf(buf, sizeof buf, "gazpacho/round-test/%s", label);
    gz_ch_sha256((const uint8_t *)buf, strlen(buf), out);
}

/* A signer from the seed of `label` (the same label: the same seed, so a
 * second signer of a label is that party restarted). */
static void party_init(party_t *p, gz_sg_role_t role, const char *label)
{
    gz_sg_config_t c;
    uint8_t h[32];
    memset(p, 0, sizeof *p);
    label32(label, h);
    memcpy(p->src.seed, h, 32);
    memcpy(p->src.seed + 32, h, 32);
    memcpy(&p->src.rnd, h, 8);
    p->src.rnd |= 1;
    memset(&c, 0, sizeof c);
    c.secp = ctx;
    c.role = role;
    c.network = NET;
    c.clock = CLOCK;
    c.max_feerate = 1000;
    c.seed.seed = seed_fn;
    c.seed.ctx = &p->src;
    c.random.fill = fill_fn;
    c.random.ctx = &p->src;
    p->sg = malloc(gz_signer_size());
    if (!p->sg || gz_signer_init(p->sg, gz_signer_size(), &c) != GZ_SG_OK) abort();
}

static void party_slot(party_t *p, const uint8_t scope[32], uint32_t key_index)
{
    memcpy(p->slot.scope, scope, 32);
    p->slot.epoch = 0;
    p->slot.key_index = key_index;
    if (gz_sg_slot_add(p->sg, &p->slot, p->contribution, p->factory) != GZ_SG_OK) abort();
}

static void party_free(party_t *p)
{
    if (p->sg) gz_signer_wipe(p->sg);
    free(p->sg);
    p->sg = NULL;
}

/* A key that is not any signer's: its keypair and public key. */
static void other_key(const char *label, secp256k1_keypair *kp, uint8_t pub[33])
{
    uint8_t sk[32];
    secp256k1_pubkey pk;
    size_t len = 33;
    label32(label, sk);
    if (!secp256k1_keypair_create(ctx, kp, sk) || !secp256k1_keypair_pub(ctx, &pk, kp) ||
        !secp256k1_ec_pubkey_serialize(ctx, pub, &len, &pk, SECP256K1_EC_COMPRESSED))
        abort();
}

static void sign_by(const secp256k1_keypair *kp, const uint8_t msg[32], uint8_t sig[64])
{
    static const uint8_t aux[32];
    if (!secp256k1_schnorrsig_sign32(ctx, sig, msg, kp, aux)) abort();
}

/* ---- terms ---- */

typedef struct {
    gz_terms_outer_t o;
    gz_terms_current_t c;
    uint8_t ob[GZ_TERMS_OUTER_MAX], cb[GZ_TERMS_CURRENT_MAX], osig[64], csig[64], od[32], cd[32];
    size_t on, cn;
} terms_t;

/* T1 of terms.md 11 with `design` as type 40 and its own salt, for host
 * key `host`, signed by `kp`; current record `version`. */
static void terms_make(terms_t *t, const uint8_t host[33], uint8_t design, const char *salt, const secp256k1_keypair *kp,
                       uint32_t version)
{
    uint8_t s[32];
    memset(t, 0, sizeof *t);
    memcpy(t->o.chain, gz_terms_signet(), 32);
    memcpy(t->o.host_key, host, 33);
    label32(salt, s);
    memcpy(t->o.lobby_salt, s, 16);
    t->o.profile = 2;
    t->o.target = 8;
    t->o.minimum = 3;
    t->o.deadline = 1794441600ull;
    t->o.ready_window_ms = 30000;
    t->o.signing_budget_ms = 600000;
    t->o.step_timeout_ms = 60000;
    t->o.n_shapes = 2;
    t->o.shapes[0].max_members = 4; t->o.shapes[0].n_interior = 0; t->o.shapes[0].leaf_kind = 3;
    t->o.shapes[1].max_members = 16; t->o.shapes[1].n_interior = 1; t->o.shapes[1].interior[0] = 4;
    t->o.shapes[1].leaf_kind = 3;
    t->o.lifetime_blocks = 144;
    t->o.winddown_blocks = 36;
    t->o.channel_sat = 100000;
    t->o.tree_feerate = 100;
    t->o.tree_design = design;
    t->o.n_adj = 3;
    t->o.adj[0].type = 64; t->o.adj[0].min = 0; t->o.adj[0].max = 2000;
    t->o.adj[1].type = 66; t->o.adj[1].min = 0; t->o.adj[1].max = 1000;
    t->o.adj[2].type = 68; t->o.adj[2].min = 100; t->o.adj[2].max = 2500;
    t->on = gz_terms_encode_outer(&t->o, t->ob, sizeof t->ob);
    if (!t->on) abort();
    gz_terms_outer_digest(t->ob, t->on, t->od);
    memcpy(t->c.outer_digest, t->od, 32);
    t->c.version = version;
    t->c.n_values = 3;
    t->c.val[0].type = 64; t->c.val[0].value = 500 + version;
    t->c.val[1].type = 66; t->c.val[1].value = 1000;
    t->c.val[2].type = 68; t->c.val[2].value = 1000;
    t->cn = gz_terms_encode_current(&t->c, t->cb, sizeof t->cb);
    if (!t->cn) abort();
    gz_terms_current_digest(t->cb, t->cn, t->cd);
    sign_by(kp, t->od, t->osig);
    sign_by(kp, t->cd, t->csig);
}

/* ---- the proposal ---- */

typedef struct {
    gz_tree_participant_t parts[NM + 1];
    uint8_t scripts[NM][34];
    uint8_t ftx[128];
    size_t ftx_len;
    gz_tree_proposal_t p;
    uint8_t rec44[GZ_PAYOUT_TX_MAX], buf[GZ_PAYOUT_TX_MAX];
    gz_tree_t *tree;             /* the test's own build: the reference */
    gz_payouts_t *pay;
    uint8_t payout_txid[GZ_SIGN_MAX_ITEMS][32];
    uint8_t msg[MSG_CAP];
    size_t msg_len, hdr, rec_len;
    uint8_t round_id[32], host_random[32];
} prop_t;

static void sha256d(const uint8_t *b, size_t n, uint8_t out[32])
{
    gz_ch_sha256(b, n, out);
    gz_ch_sha256(out, 32, out);
}

static void le64(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i));
}

/* P's round_id as signing-round.md 3 defines it, from the test's own build. */
static void prop_rid(prop_t *P, const terms_t *t)
{
    CHECK(gz_tree_d2_round_id(P->tree, P->pay, (const uint8_t(*)[34])P->scripts, t->o.chain, t->o.host_key, t->od, t->cd,
                              P->p.funding_txid, P->p.funding_vout, P->p.funding_amount, P->parts, NM + 1, P->host_random,
                              P->buf, sizeof P->buf, P->round_id));
}

/* The proposal of terms `t` for host factory key `host_f` (contribution key
 * `host_c`) and member keys `mf` (contribution keys `mc`), its funding input
 * named by `fund`; round `rid`. Not yet encoded. */
static void prop_build(prop_t *P, const terms_t *t, const uint8_t host_f[33], const uint8_t host_c[33],
                       const uint8_t (*mf)[33], const uint8_t (*mc)[33], const char *fund, const char *rid)
{
    gz_tree_params_t prm;
    gz_tree_d2_host_in_t h;
    uint8_t keys[NM][33], internal[32], q[32], prev[32];
    size_t i = 0, k;
    if (!P->tree && !(P->tree = calloc(1, sizeof *P->tree))) abort();
    if (!P->pay && !(P->pay = calloc(1, sizeof *P->pay))) abort();
    memset(&P->p, 0, sizeof P->p);
    memcpy(P->parts[0].factory_key, host_f, 33);
    memcpy(P->parts[0].contribution_key, host_c, 33);
    for (k = 0; k < NM; k++) {
        memcpy(P->parts[k + 1].factory_key, mf[k], 33);
        memcpy(P->parts[k + 1].contribution_key, mc[k], 33);
        memcpy(keys[k], mf[k], 33);
        memcpy(P->scripts[k], PSCR[k], 34);   /* each member's own payout script (record 64): its wallet's at PIDX */
    }
    CHECK(gz_tree_params_rule(&t->o, NM, GZ_TREE_PROFILE_D2, GZ_TREE_SPARE_RULE_1, &prm) == GZ_TREE_P_OK);
    CHECK(prm.funding_amount == FUNDING_T1D2);
    /* the funding output: BIP 86 of the MuSig2 key of every participant, host first */
    if (!CR.agg_tweak(CR.ctx, host_f, (const uint8_t(*)[33])keys, NM, NULL, internal, q)) abort();
    P->p.funding_script[0] = 0x51;
    P->p.funding_script[1] = 0x20;
    memcpy(P->p.funding_script + 2, q, 32);
    P->p.funding_script_len = 34;
    /* the host's funding transaction: one input, the funding output */
    label32(fund, prev);
    P->ftx[i++] = 2; P->ftx[i++] = 0; P->ftx[i++] = 0; P->ftx[i++] = 0;
    P->ftx[i++] = 1;
    memcpy(P->ftx + i, prev, 32); i += 32;
    memset(P->ftx + i, 0, 4); i += 4;
    P->ftx[i++] = 0;
    memset(P->ftx + i, 0xfd, 1); memset(P->ftx + i + 1, 0xff, 3); i += 4;
    P->ftx[i++] = 1;
    le64(P->ftx + i, prm.funding_amount); i += 8;
    P->ftx[i++] = 34;
    memcpy(P->ftx + i, P->p.funding_script, 34); i += 34;
    memset(P->ftx + i, 0, 4); i += 4;
    P->ftx_len = i;
    sha256d(P->ftx, i, P->p.funding_txid);
    P->p.funding_tx = P->ftx;
    P->p.funding_tx_len = i;
    P->p.funding_vout = 0;
    P->p.funding_amount = prm.funding_amount;
    P->p.purpose = 1;
    P->p.terms_version = t->c.version;
    memcpy(P->p.terms_digest, t->cd, 32);
    P->p.participants = P->parts;
    P->p.n_participants = NM + 1;
    P->p.tree_anchors = 1;
    P->p.k = 1;
    P->p.layer_step = 144;
    P->p.layer_states = 4;
    P->p.nonces_due_ms = 30000;
    P->p.sigs_due_ms = 30000;
    memset(&h, 0, sizeof h);
    h.outer = &t->o;
    h.tip = TIP;
    h.consts = gz_exit_signet();
    h.funding_deadline_blocks = 36;
    h.payout_scripts = (const uint8_t(*)[34])P->scripts;
    h.crypto = &CR;
    h.tree = P->tree;
    h.payouts = P->pay;
    h.rec44 = P->rec44;
    h.rec44_cap = sizeof P->rec44;
    h.buf = P->buf;
    h.buf_cap = sizeof P->buf;
    {
        int e2 = (int)gz_tree_d2_propose(&h, &P->p);
        if (e2 != GZ_D2H_OK) printf("  d2_propose: %d\n", e2);
        CHECK(e2 == GZ_D2H_OK);
    }
    /* the reference payout txids, with the proposal's scripts */
    for (k = 0; k < P->pay->n && k < GZ_SIGN_MAX_ITEMS; k++) {
        size_t len;
        uint8_t sh[32];
        CHECK(gz_payout_tx(P->pay, &P->pay->p[k], (const uint8_t(*)[34])P->scripts, P->buf, sizeof P->buf, &len,
                           P->payout_txid[k], sh) == GZ_PAYOUT_OK);
    }
    label32(rid, P->host_random);   /* the attempt's host random value */
    prop_rid(P, t);
}

/* Encode P's records under the scope of `t` (round_propose's header first). */
static void prop_encode(prop_t *P, const terms_t *t)
{
    gz_rmsg_propose_in_t in;
    uint8_t check_id[32];
    label32("check id", check_id);
    memset(&in, 0, sizeof in);
    in.round_id = P->round_id;
    in.check_id = check_id;
    in.host_random = P->host_random;
    in.p = &P->p;
    in.distribution = P->p.distribution;
    in.distribution_len = P->p.distribution_len;
    P->hdr = gz_rmsg_header(P->msg, sizeof P->msg, GZ_KIND_ROUND_PROPOSE, t->od);
    P->rec_len = gz_rmsg_propose_encode(&in, P->msg + P->hdr, sizeof P->msg - P->hdr - 66);
    if (!P->hdr || !P->rec_len) {
        printf("prop_encode: the records do not encode\n");
        abort();
    }
}

static void prop_seal(prop_t *P, const uint8_t sig[64])
{
    uint8_t *e = P->msg + P->hdr + P->rec_len;
    e[0] = 0xf0;   /* record 240 */
    e[1] = 64;
    memcpy(e + 2, sig, 64);
    P->msg_len = P->hdr + P->rec_len + 66;
}

/* Encoded and signed by the host signer (gz_sg_sign_envelope, kind 64). */
static void prop_sign_host(prop_t *P, const terms_t *t, party_t *host)
{
    uint8_t sig[64];
    prop_encode(P, t);
    CHECK(gz_sg_sign_envelope(host->sg, GZ_SG_KEY_HOST, t->od, GZ_KIND_ROUND_PROPOSE, P->msg + P->hdr, P->rec_len, sig) ==
          GZ_SG_OK);
    prop_seal(P, sig);
}

/* Encoded and signed by another key. */
static void prop_sign_key(prop_t *P, const terms_t *t, const secp256k1_keypair *kp)
{
    uint8_t h[32], sig[64];
    prop_encode(P, t);
    gz_rmsg_hash(GZ_KIND_ROUND_PROPOSE, t->od, P->msg + P->hdr, P->rec_len, h);
    sign_by(kp, h, sig);
    prop_seal(P, sig);
}

static void prop_free(prop_t *P)
{
    free(P->tree);
    free(P->pay);
    P->tree = NULL;
    P->pay = NULL;
}

/* Each participant's binding (5.11 C1): TH("gazpacho/bind", scope || factory || contribution), signed by
 * the contribution key, read in each signer's state (white box: the signer has no binding operation yet). */
static party_t H, M[NM];
static secp256k1_keypair HKP;   /* the host signer's long-term key, read in its state */
static uint8_t HPUB[33];

static void prop_bind(prop_t *P, const terms_t *t)
{
    for (size_t k = 0; k < NM + 1; k++) {
        const secp256k1_keypair *kp = &HKP;
        uint8_t b[32];
        for (uint32_t i = 0; i < NM; i++) {
            sg_slot_t *s = sg_find(M[i].sg, t->od);
            if (s && memcmp(P->parts[k].contribution_key, M[i].contribution, 33) == 0) kp = &s->contribution_kp;
        }
        gz_lobby_binding(t->od, P->parts[k].factory_key, P->parts[k].contribution_key, b);
        sign_by(kp, b, P->parts[k].bind_by_contribution);
    }
}

/* A hacked host's change to P's funding or rule: the tree and payouts rebuilt from P's own records by
 * core/tree, as an honest program would build them from that proposal; the round_id again. 1 if built. */
static int prop_rebuild(prop_t *P, const terms_t *t)
{
    gz_tree_params_t prm;
    gz_tree_build_in_t bi;
    uint8_t rule = 0, keys[NM][33];
    int ok;
    if (!gz_tree_proposal_rule(&P->p, GZ_TREE_PROFILE_D2, &rule) ||
        gz_tree_params_rule(&t->o, NM, GZ_TREE_PROFILE_D2, rule, &prm) != GZ_TREE_P_OK)
        return 0;
    for (uint32_t i = 0; i < NM; i++) memcpy(keys[i], P->parts[i + 1].factory_key, 33);
    memset(&bi, 0, sizeof bi);
    bi.profile = GZ_TREE_PROFILE_D2;
    bi.levels = prm.levels;
    bi.n_levels = prm.n_levels;
    bi.fixed_levels = P->p.fixed_levels;
    bi.n_members = NM;
    bi.host_key = P->parts[0].factory_key;
    bi.member_keys = (const uint8_t(*)[33])keys;
    bi.end_height = P->p.end_height;
    bi.tree_feerate = P->p.tree_feerate;
    bi.lstock_csv = P->p.lstock_delay;
    memcpy(bi.funding_txid, P->p.funding_txid, 32);
    bi.funding_vout = P->p.funding_vout;
    bi.funding_amount = P->p.funding_amount;
    memcpy(bi.funding_script, P->p.funding_script, 34);
    bi.spare_rule = prm.spare_rule;
    bi.capacity = prm.capacity;
    ok = gz_tree_build(&bi, &CR, P->tree) == GZ_TREE_B_OK &&
         gz_tree_payouts(P->tree, P->p.end_height, P->p.tree_feerate, P->pay) == GZ_PAYOUT_OK;
    for (size_t k = 0; ok && k < P->pay->n && k < GZ_SIGN_MAX_ITEMS; k++) {
        size_t len;
        uint8_t sh[32];
        ok = gz_payout_tx(P->pay, &P->pay->p[k], (const uint8_t(*)[34])P->scripts, P->buf, sizeof P->buf, &len,
                          P->payout_txid[k], sh) == GZ_PAYOUT_OK;
    }
    if (ok) prop_rid(P, t);
    return ok;
}

/* The funding transaction again after a change to P's amount or script (offsets of prop_build's form). */
static void prop_refund(prop_t *P)
{
    le64(P->ftx + 47, P->p.funding_amount);
    memcpy(P->ftx + 56, P->p.funding_script, 34);
    sha256d(P->ftx, P->ftx_len, P->p.funding_txid);
}

/* ---- the program's definition: the node's builder (core/node/signslot.c sg_def) and the engine's
 * def_from_proposal, over P's tree and payouts ---- */

static void def_make(gz_sign_def_t *d, const terms_t *t, const prop_t *P)
{
    const gz_tree_t *T = P->tree;
    memset(d, 0, sizeof *d);
    d->purpose = P->p.purpose;
    d->n_participants = (uint8_t)P->p.n_participants;
    for (size_t k = 0; k < P->p.n_participants; k++) d->participants[k] = P->p.participants[k];
    memcpy(d->terms_digest, P->p.terms_digest, 32);
    memcpy(d->funding_txid, P->p.funding_txid, 32);
    d->funding_vout = P->p.funding_vout;
    d->funding_amount = P->p.funding_amount;
    memcpy(d->funding_script, P->p.funding_script, 34);
    d->end_height = P->p.end_height;
    d->design2 = P->p.has_distribution ? 1 : 0;
    memcpy(d->chain, t->o.chain, 32);
    memcpy(d->host_key, t->o.host_key, 33);
    memcpy(d->outer_digest, t->od, 32);
    d->n_tiers = 1;
    d->n_items = (uint16_t)(T->n_nodes + P->pay->n);
    for (uint16_t i = 0; i < T->n_nodes; i++) {
        const gz_tree_node_t *nd = &T->node[i];
        gz_sign_item_t *it = &d->items[i];
        it->mode = GZ_SIGN_MODE_KEYPATH;
        it->has_merkle_root = nd->has_merkle ? 1 : 0;
        if (nd->has_merkle) memcpy(it->merkle_root, nd->merkle, 32);
        it->n_signers = (uint8_t)(1u + nd->count);
        for (uint16_t k = 0; k < nd->count; k++) it->signers[1 + k] = (uint8_t)(1u + nd->first + k);
        it->spent_amount = nd->spent_amount;
        memcpy(it->spent_script, nd->spent_script, 34);
        CHECK(gz_sign_item_set_tx(d, i, nd->tx, nd->tx_len));
    }
    for (size_t k = 0; k < P->pay->n; k++) {
        const gz_payout_t *q = &P->pay->p[k];
        gz_sign_item_t *it = &d->items[T->n_nodes + k];
        uint8_t buf[GZ_PAYOUT_TX_MAX], txid[32], sh[32];
        size_t len = 0;
        CHECK(gz_payout_tx(P->pay, q, (const uint8_t(*)[34])P->scripts, buf, sizeof buf, &len, txid, sh) == GZ_PAYOUT_OK);
        it->mode = GZ_SIGN_MODE_KEYPATH;
        it->has_merkle_root = q->has_merkle ? 1 : 0;
        if (q->has_merkle) memcpy(it->merkle_root, q->merkle, 32);
        it->n_signers = (uint8_t)(1u + q->count);
        for (uint16_t m = 0; m < q->count; m++) it->signers[1 + m] = (uint8_t)(1u + q->first + m);
        it->spent_amount = q->spent_amount;
        memcpy(it->spent_script, q->spent_script, 34);
        CHECK(gz_sign_item_set_tx(d, (uint16_t)(T->n_nodes + k), buf, len));
    }
}

/* ---- the member's ready (kind 22), signed by its signer: what C8a compares ---- */

static gz_sg_err_t ready_as(party_t *m, const terms_t *t, uint32_t version, const uint8_t cd[32], const uint8_t pscr[34],
                            const uint8_t fkey[33])
{
    gz_rmsg_wr_t w;
    uint8_t recs[512], v[4], b[32], bsig[64], sig[64];
    sg_slot_t *s = sg_find(m->sg, t->od);
    if (!s) return GZ_SG_E_SLOT;
    v[0] = (uint8_t)(version >> 24); v[1] = (uint8_t)(version >> 16); v[2] = (uint8_t)(version >> 8); v[3] = (uint8_t)version;
    gz_lobby_binding(t->od, fkey, m->contribution, b);
    sign_by(&s->contribution_kp, b, bsig);
    gz_rmsg_wr_init(&w, recs, sizeof recs);
    gz_rmsg_put(&w, 2, t->od, 32);
    gz_rmsg_put(&w, 4, v, 4);
    gz_rmsg_put(&w, 6, cd, 32);
    gz_rmsg_put(&w, 12, fkey, 33);
    gz_rmsg_put(&w, 14, bsig, 64);
    if (pscr) gz_rmsg_put(&w, 64, pscr, 34);
    if (!gz_rmsg_wr_ok(&w)) abort();
    return gz_sg_sign_envelope(m->sg, GZ_SG_KEY_CONTRIBUTION, t->od, 22, recs, w.n, sig);
}

static gz_sg_err_t ready_sign(party_t *m, const terms_t *t, uint32_t version, const uint8_t cd[32], const uint8_t pscr[34])
{
    return ready_as(m, t, version, cd, pscr, m->factory);
}

/* ---- round inputs and state ---- */

static gz_sg_round_in_t rin(const terms_t *t, const prop_t *P, const gz_sign_def_t *d, uint32_t tip)
{
    gz_sg_round_in_t in;
    memset(&in, 0, sizeof in);
    in.propose = P->msg;
    in.propose_len = P->msg_len;
    in.outer = t->ob;
    in.outer_len = t->on;
    in.outer_sig = t->osig;
    in.current = t->cb;
    in.current_len = t->cn;
    in.current_sig = t->csig;
    in.def = d;
    in.round_id = P->round_id;
    in.host_random = P->host_random;
    in.tip = tip;
    in.payout_index = PIDX;
    return in;
}

static gz_sg_err_t open_on(party_t *p, const gz_sg_round_in_t *in, gz_sg_round_t *h)
{
    return gz_sg_round_open(p->sg, &p->slot, in, h);
}

/* What a refused round_open must leave as it was. */
typedef struct {
    int rounds, recs, floor_set, pin;
    uint32_t floor, pin_index;
    uint64_t counter;
} st_t;

static st_t st_of(party_t *p)
{
    st_t s;
    sg_slot_t *sl = sg_find(p->sg, p->slot.scope);
    memset(&s, 0, sizeof s);
    for (size_t i = 0; i < GZ_SG_ROUNDS; i++) s.rounds += p->sg->rounds[i].used;
    for (size_t i = 0; i < GZ_SG_RECORDS; i++) s.recs += p->sg->recs[i].used;
    s.floor_set = p->sg->have_floor;
    s.floor = p->sg->tip_floor;
    s.pin = sl ? sl->have_pin : -1;
    s.pin_index = sl ? sl->pin_index : 0;
    s.counter = p->sg->round_counter;
    return s;
}

static int st_same(const st_t *a, const st_t *b) { return memcmp(a, b, sizeof *a) == 0; }

/* A refusal `want` on party p, and nothing changed. */
static void refused(party_t *p, const gz_sg_round_in_t *in, gz_sg_err_t want, int line)
{
    st_t before = st_of(p), after;
    gz_sg_round_t h = 0xffffffffu;
    gz_sg_err_t e = open_on(p, in, &h);
    after = st_of(p);
    if (e != want || h != 0 || !st_same(&before, &after))
        printf("  refused at line %d: got %d want %d, handle %u, state %s\n", line, (int)e, (int)want, (unsigned)h,
               st_same(&before, &after) ? "same" : "changed");
    CHECK(e == want && h == 0 && st_same(&before, &after));
    if (e == GZ_SG_OK) gz_sg_round_close(p->sg, h);
}
#define REFUSED(p, in, want) refused((p), (in), (want), __LINE__)

/* ---- MuSig2 across the parties, through the signer operations alone ---- */

static party_t *party_at(uint8_t k) { return k == 0 ? &H : &M[k - 1]; }

static int verify_key(const uint8_t key33[33], const uint8_t msg[32], const uint8_t sig[64])
{
    secp256k1_pubkey pk;
    secp256k1_xonly_pubkey x;
    return secp256k1_ec_pubkey_parse(ctx, &pk, key33, 33) && secp256k1_xonly_pubkey_from_pubkey(ctx, &x, NULL, &pk) &&
           secp256k1_schnorrsig_verify(ctx, sig, msg, 32, &x);
}

/* Item j of round `rid` signed by every one of its signers (handles hs[participant]); the final signature
 * aggregated here and verified on the item's bytes. 1 if it verifies. */
static int sign_item(const gz_sign_def_t *d, const uint8_t rid[32], const gz_sg_round_t *hs, uint16_t j)
{
    const gz_sign_item_t *it = &d->items[j];
    uint8_t nonces[GZ_SIGN_MAX_SIGNERS][66], att[64], h[32], ps[GZ_SIGN_MAX_SIGNERS][32], ser[32], tw[32], msg[32],
        sig[64], out[GZ_SIGN_MAX_TX + 128];
    secp256k1_pubkey pks[GZ_SIGN_MAX_SIGNERS], opk;
    const secp256k1_pubkey *pp[GZ_SIGN_MAX_SIGNERS];
    secp256k1_musig_pubnonce pn[GZ_SIGN_MAX_SIGNERS];
    const secp256k1_musig_pubnonce *pnp[GZ_SIGN_MAX_SIGNERS];
    secp256k1_musig_partial_sig psig[GZ_SIGN_MAX_SIGNERS];
    const secp256k1_musig_partial_sig *psp[GZ_SIGN_MAX_SIGNERS];
    secp256k1_xonly_pubkey agg;
    secp256k1_musig_keyagg_cache cache;
    secp256k1_musig_aggnonce an;
    secp256k1_musig_session session;
    gz_sign_tx_t tx;
    size_t n_out;
    int s, ok = 1;
    for (s = 0; s < it->n_signers; s++) {
        uint8_t k = it->signers[s];
        if (gz_sg_nonce(party_at(k)->sg, hs[k], j, nonces[s], att) != GZ_SG_OK) return 0;
        gz_rmsg_nonce_hash(rid, it->tier, j, nonces[s], h);   /* the attestation: messages.md 7.3 */
        if (!verify_key(k == 0 ? HPUB : M[k - 1].contribution, h, att)) return 0;
    }
    for (s = 0; s < it->n_signers; s++) {
        uint8_t k = it->signers[s];
        if (gz_sg_partial(party_at(k)->sg, hs[k], j, (const uint8_t(*)[66])nonces, it->n_signers, ps[s]) != GZ_SG_OK)
            return 0;
    }
    for (s = 0; s < it->n_signers && ok; s++) {
        ok = secp256k1_ec_pubkey_parse(ctx, &pks[s], d->participants[it->signers[s]].factory_key, 33) &&
             secp256k1_musig_pubnonce_parse(ctx, &pn[s], nonces[s]) && secp256k1_musig_partial_sig_parse(ctx, &psig[s], ps[s]);
        pp[s] = &pks[s];
        pnp[s] = &pn[s];
        psp[s] = &psig[s];
    }
    ok = ok && secp256k1_musig_pubkey_agg(ctx, NULL, &agg, &cache, pp, it->n_signers) &&
         secp256k1_xonly_pubkey_serialize(ctx, ser, &agg);
    if (!ok) return 0;
    gz_sign_taptweak(ser, it->has_merkle_root ? it->merkle_root : NULL, tw);
    ok = secp256k1_musig_pubkey_xonly_tweak_add(ctx, &opk, &cache, tw) &&
         gz_sign_tx_parse(gz_sign_item_tx(d, j), it->tx_len, &tx);
    if (!ok) return 0;
    gz_sign_tx_sighash(&tx, it->spent_amount, it->spent_script, msg);
    ok = secp256k1_musig_nonce_agg(ctx, &an, pnp, it->n_signers) &&
         secp256k1_musig_nonce_process(ctx, &session, &an, msg, &cache, NULL) &&
         secp256k1_musig_partial_sig_agg(ctx, sig, &session, psp, it->n_signers);
    if (!ok) return 0;
    n_out = gz_sign_tx_attach(gz_sign_item_tx(d, j), it->tx_len, sig, out, sizeof out);
    return n_out > 0 && gz_sign_tx_verify(ctx, out, n_out, it->spent_amount, it->spent_script);
}

/* ---- the world: terms A and the honest proposal PA (round "R1") ---- */

static terms_t TA;
static prop_t PA;
static gz_sign_def_t *DA, *DX;   /* PA's definition; a scratch one */
static gz_sg_round_t HS[NM + 1];

static void member_keys(uint8_t mf[NM][33], uint8_t mc[NM][33])
{
    for (uint32_t i = 0; i < NM; i++) {
        memcpy(mf[i], M[i].factory, 33);
        memcpy(mc[i], M[i].contribution, 33);
    }
}

/* Proposal P of terms t, host-signed; `fund` its funding input, `rid` its host random value. */
static void prop_honest(prop_t *P, const terms_t *t, const char *fund, const char *rid)
{
    uint8_t mf[NM][33], mc[NM][33];
    member_keys(mf, mc);
    prop_build(P, t, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, fund, rid);
    prop_bind(P, t);
    prop_rid(P, t);
}

static void member_init(uint32_t i)
{
    char l[32];
    snprintf(l, sizeof l, "member %u", i);
    party_init(&M[i], GZ_SG_ROLE_MEMBER, l);
    party_slot(&M[i], TA.od, 2 * i + 1);
}

static void world(void)
{
    party_init(&H, GZ_SG_ROLE_HOST, "host");
    CHECK(gz_sg_host_pub(H.sg, HPUB) == GZ_SG_OK);
    CHECK(sg_host_longterm(H.sg, &HKP, HPUB) == GZ_SG_OK);
    terms_make(&TA, HPUB, 2, "lobby A", &HKP, 1);
    party_slot(&H, TA.od, 0);
    for (uint32_t i = 0; i < NM; i++) member_init(i);
    for (uint32_t i = 0; i < NM; i++) CHECK(sg_receive_script(M[i].sg, PIDX, PSCR[i]) == GZ_SG_OK);
    prop_honest(&PA, &TA, "funding A", "R1");
    prop_sign_host(&PA, &TA, &H);
    DA = calloc(1, sizeof *DA);
    DX = calloc(1, sizeof *DX);
    if (!DA || !DX) abort();
    def_make(DA, &TA, &PA);
}

static double ms_since(const struct timespec *a)
{
    struct timespec b;
    clock_gettime(CLOCK_MONOTONIC, &b);
    return (double)(b.tv_sec - a->tv_sec) * 1e3 + (double)(b.tv_nsec - a->tv_nsec) / 1e6;
}

/* ---- the outcome: an honest factory signs, and every final signature verifies on the reference bytes ---- */

static void honest_outcome(void)
{
    gz_sg_round_in_t in = rin(&TA, &PA, DA, TIP);
    const gz_tree_t *T = PA.tree;
    struct timespec t0;
    double worst = 0;
    uint16_t j, good = 0;
    /* C8a: before its ready, a member opens nothing */
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    for (uint32_t i = 0; i < NM; i++) CHECK(ready_sign(&M[i], &TA, 1, TA.cd, PSCR[i]) == GZ_SG_OK);
    for (uint8_t k = 0; k <= NM; k++) {
        clock_gettime(CLOCK_MONOTONIC, &t0);
        CHECK(open_on(party_at(k), &in, &HS[k]) == GZ_SG_OK && HS[k] != 0);
        if (ms_since(&t0) > worst) worst = ms_since(&t0);
    }
    printf("  round_open: %.1f ms at most (%u items); signer state %zu bytes\n", worst, (unsigned)DA->n_items,
           sizeof(gz_signer_t));
    /* the program's items are the reference tree's and payouts' bytes */
    for (j = 0; j < T->n_nodes; j++) CHECK(DA->items[j].tx_len == T->node[j].tx_len &&
                                           memcmp(gz_sign_item_tx(DA, j), T->node[j].tx, T->node[j].tx_len) == 0);
    for (j = 0; j < PA.pay->n; j++) {
        uint8_t txid[32];
        gz_sign_txid(gz_sign_item_tx(DA, (uint16_t)(T->n_nodes + j)), DA->items[T->n_nodes + j].tx_len, txid);
        CHECK(memcmp(txid, PA.payout_txid[j], 32) == 0);
    }
    for (j = 0; j < DA->n_items; j++) good += (uint16_t)sign_item(DA, PA.round_id, HS, j);
    CHECK(good == DA->n_items);
    /* C7/C10 recorded on every party before its first partial; the floor and the pin set on the members */
    for (uint8_t k = 0; k <= NM; k++) {
        st_t s = st_of(party_at(k));
        CHECK(s.recs == 1);
    }
    CHECK(M[0].sg->have_floor && M[0].sg->tip_floor == TIP);
    CHECK(sg_find(M[0].sg, TA.od)->have_pin && sg_find(M[0].sg, TA.od)->pin_index == PIDX);
}

/* ---- replay: one open per round_id, one nonce and one partial per item ---- */

static void replay(void)
{
    gz_sg_round_in_t in = rin(&TA, &PA, DA, TIP);
    uint8_t pn[66], att[64], ps[32], nonces[GZ_SIGN_MAX_SIGNERS][66];
    gz_sg_round_t h = 0;
    memset(nonces, 0, sizeof nonces);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);   /* the same round_id open: close it first */
    CHECK(gz_sg_nonce(M[0].sg, HS[1], 0, pn, att) == GZ_SG_E_NONCE);
    CHECK(gz_sg_partial(M[0].sg, HS[1], 0, (const uint8_t(*)[66])nonces, DA->items[0].n_signers, ps) == GZ_SG_E_NONCE);
    CHECK(gz_sg_nonce(M[0].sg, HS[1], 9999, pn, att) == GZ_SG_E_ROUND);
    for (uint8_t k = 0; k <= NM; k++) gz_sg_round_close(party_at(k)->sg, HS[k]);
    CHECK(gz_sg_nonce(M[0].sg, HS[1], 0, pn, att) == GZ_SG_E_ROUND);
    CHECK(gz_sg_partial(M[0].sg, HS[1], 0, (const uint8_t(*)[66])nonces, DA->items[0].n_signers, ps) == GZ_SG_E_ROUND);
    for (size_t i = 0; i < GZ_SG_ROUNDS; i++) CHECK(!M[0].sg->rounds[i].used);
    /* the same round again after close: its own record, a new session (fresh nonces) */
    CHECK(open_on(&M[0], &in, &h) == GZ_SG_OK);
    CHECK(gz_sg_nonce(M[0].sg, h, 0, pn, att) == GZ_SG_OK);
    gz_sg_round_close(M[0].sg, h);
}

/* ---- each creation check against a hacked program, the program's own checks off ---- */

static prop_t PX;

/* Rebuild PX honestly from fresh funding `fund` (no record of it anywhere). */
static void px_honest(const char *fund)
{
    prop_honest(&PX, &TA, fund, "RX");
}

static void px_seal(void)
{
    prop_bind(&PX, &TA);
    prop_rid(&PX, &TA);
    prop_sign_host(&PX, &TA, &H);
    def_make(DX, &TA, &PX);
}

static void creation_checks(void)
{
    gz_sg_round_in_t in;
    uint8_t save[34];
    /* the honest control on fresh funding: accepted, and nothing recorded until a partial */
    px_honest("funding X0");
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    {
        gz_sg_round_t h = 0;
        st_t b = st_of(&M[0]);
        CHECK(open_on(&M[0], &in, &h) == GZ_SG_OK);
        gz_sg_round_close(M[0].sg, h);
        CHECK(st_of(&M[0]).recs == b.recs);
    }
    /* P-1a step 6: the program's definition pays the host from member 0's leaf (its channel output's key) */
    {
        const gz_tree_node_t *leaf = &PX.tree->node[PX.tree->leaf_state[0]];
        uint8_t *tx = gz_sign_item_txw(DX, PX.tree->leaf_state[0]);
        uint8_t hs[34];
        size_t at;
        CHECK(gz_ch_funding_script(ctx, H.factory, M[1].factory, hs) == GZ_CH_OK);   /* someone else's channel */
        for (at = 0; at + 34 <= leaf->tx_len && memcmp(tx + at, leaf->out_script[0], 34) != 0; at++) {}
        CHECK(at + 34 <= leaf->tx_len);
        if (at + 34 <= leaf->tx_len) memcpy(tx + at, hs, 34);
        REFUSED(&M[0], &in, GZ_SG_E_ROUND);
        def_make(DX, &TA, &PX);
    }
    /* the def's tree digest is the signer's own: a program's field changed alone (C6 scope) */
    DX->items[0].spent_amount--;
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    def_make(DX, &TA, &PX);
    DX->end_height++;
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    def_make(DX, &TA, &PX);

    /* C2/P-4: record 64 pays member 0's payout to the host; the program's definition agrees */
    memcpy(save, PSCR[0], 34);
    PSCR[0][0] = 0x51;                               /* the host's own key */
    PSCR[0][1] = 0x20;
    memcpy(PSCR[0] + 2, HPUB + 1, 32);
    px_honest("funding X1");
    memcpy(PSCR[0], save, 34);
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);

    /* C1 amounts: the funding one sat short, rebuilt consistently */
    px_honest("funding X2");
    PX.p.funding_amount--;
    prop_refund(&PX);
    (void)prop_rebuild(&PX, &TA);
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);

    /* 5.12: no record 52 (spare rule 0) in a new design-2 proposal */
    px_honest("funding X3");
    PX.p.has_spare_rule = 0;
    PX.p.spare_rule = 0;
    (void)prop_rebuild(&PX, &TA);
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    REFUSED(&H, &in, GZ_SG_E_ROUND);

    /* C1: the funding script is not the participants' aggregate */
    {
        secp256k1_keypair kp;
        uint8_t pub[33];
        px_honest("funding X4");
        other_key("not the aggregate", &kp, pub);
        memcpy(PX.p.funding_script + 2, pub + 1, 32);
        prop_refund(&PX);
        (void)prop_rebuild(&PX, &TA);
        px_seal();
        in = rin(&TA, &PX, DX, TIP);
        REFUSED(&M[0], &in, GZ_SG_E_ROUND);
        REFUSED(&H, &in, GZ_SG_E_ROUND);
    }

    /* C1: the funding transaction is not the one the funding txid names */
    px_honest("funding X5");
    PX.ftx[5] ^= 1;   /* its input; the txid kept */
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    REFUSED(&H, &in, GZ_SG_E_ROUND);

    /* TH-1: the proposal not signed by the terms' host key */
    {
        secp256k1_keypair kp;
        uint8_t pub[33];
        px_honest("funding X6");
        prop_bind(&PX, &TA);
        prop_rid(&PX, &TA);
        other_key("another host", &kp, pub);
        prop_sign_key(&PX, &TA, &kp);
        def_make(DX, &TA, &PX);
        in = rin(&TA, &PX, DX, TIP);
        REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    }

    /* the round_id: the caller's differs from the signer's (and the proposal's) */
    px_honest("funding X7");
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    {
        uint8_t rid[32];
        memcpy(rid, PX.round_id, 32);
        rid[0] ^= 1;
        in.round_id = rid;
        REFUSED(&M[0], &in, GZ_SG_E_ROUND);
        in.round_id = PX.round_id;
        memcpy(rid, PX.host_random, 32);
        rid[31] ^= 1;
        in.host_random = rid;
        REFUSED(&M[0], &in, GZ_SG_E_ROUND);
        in.host_random = PX.host_random;
    }
    /* C2: record 44, the distribution, one byte off; the signer builds the payouts itself, so only core/tree's
     * comparison of record 44 with the rebuild sees it */
    px_honest("funding X8");
    CHECK(PX.p.has_distribution && PX.p.distribution_len > 11);
    PX.rec44[11] ^= 1;
    CHECK(PX.p.distribution == PX.rec44);
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    px_honest("funding X7");
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    /* C1 bindings: member 1's binding not by its contribution key */
    PX.parts[2].bind_by_contribution[0] ^= 1;
    prop_sign_host(&PX, &TA, &H);
    def_make(DX, &TA, &PX);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
}

/* ---- P-1: the purpose table ---- */

static void purposes(void)
{
    gz_sg_round_in_t in;
    static const uint8_t none[] = {0, 2, 3, 5, 9, 255};
    px_honest("funding P");
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    DX->purpose = 4;   /* SP-10h: the cooperative close is piece A1b's, refused on both roles */
    REFUSED(&H, &in, GZ_SG_E_KIND);
    REFUSED(&M[0], &in, GZ_SG_E_KIND);
    for (size_t i = 0; i < sizeof none; i++) {   /* SP-19: a purpose with no check */
        DX->purpose = none[i];
        REFUSED(&H, &in, GZ_SG_E_ROUND);
        REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    }
    /* the same with the host-signed proposal naming that purpose too (0 and 255 do not encode) */
    for (size_t i = 1; i + 1 < sizeof none; i++) {
        PX.p.purpose = none[i];
        px_seal();
        in = rin(&TA, &PX, DX, TIP);
        REFUSED(&H, &in, GZ_SG_E_ROUND);
        REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    }
}

/* ---- C8a, P-4, C5 and C8 on the member ---- */

static uint64_t NOW_S;
static uint64_t now_fn(void *c) { (void)c; return NOW_S * 1000u; }

static void member_inputs(void)
{
    gz_sg_round_in_t in;
    gz_tree_conditions_t cond;
    gz_sg_round_t h = 0;
    uint8_t other[32];
    px_honest("funding M");
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    /* P-4: the payout index is pinned at the first round */
    in.payout_index = PIDX + 1;
    REFUSED(&M[0], &in, GZ_SG_E_SWEEP_DEST);
    in.payout_index = PIDX;
    /* C5: the floor (TIP after the outcome) less six blocks of reorganisation at most */
    in.tip = TIP - GZ_SG_TIP_REORG - 1;
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    in.tip = TIP - GZ_SG_TIP_REORG;
    CHECK(open_on(&M[0], &in, &h) == GZ_SG_OK);
    gz_sg_round_close(M[0].sg, h);
    CHECK(M[0].sg->tip_floor == TIP);   /* never lowered */
    in.tip = TIP;
    /* C5: the plausibility ceiling, from the signet genesis at one block a minute (white box: the network and
     * clock of a running signer changed) */
    M[0].sg->cfg.network = GZW_NET_SIGNET;
    M[0].sg->cfg.clock.now_ms = NULL;
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);             /* no clock: no ceiling, refused */
    M[0].sg->cfg.clock.now_ms = now_fn;
    NOW_S = 1598918400ull + 60ull * TIP - 1;         /* ceiling TIP - 1 */
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    NOW_S += 1;                                      /* ceiling TIP */
    CHECK(open_on(&M[0], &in, &h) == GZ_SG_OK);
    gz_sg_round_close(M[0].sg, h);
    M[0].sg->cfg.network = GZW_NET_REGTEST;
    M[0].sg->cfg.clock.now_ms = NULL;
    /* C8: a request narrows the signer's conditions, never widens them */
    memset(&cond, 0, sizeof cond);
    in.cond = &cond;
    cond.max_tree_feerate = 99;                      /* below the round's 100 sat/kvB */
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    cond.max_tree_feerate = 0;
    cond.min_own_channel_sat = CHAN_T1D2 + 1;
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    cond.min_own_channel_sat = 0;
    cond.max_tree_feerate = 1000000;                 /* wider than the signer's own 99: ignored */
    M[0].sg->cfg.max_feerate = 99;
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    M[0].sg->cfg.max_feerate = 1000;
    CHECK(open_on(&M[0], &in, &h) == GZ_SG_OK);
    gz_sg_round_close(M[0].sg, h);
    in.cond = NULL;
    /* C8a: a ready for other terms (version 2, or another digest) replaces the last; the round is refused */
    label32("other digest", other);
    CHECK(ready_sign(&M[0], &TA, 2, TA.cd, PSCR[0]) == GZ_SG_OK);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    CHECK(ready_sign(&M[0], &TA, 1, other, PSCR[0]) == GZ_SG_OK);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    CHECK(ready_sign(&M[0], &TA, 1, TA.cd, PSCR[1]) == GZ_SG_OK);   /* its ready with another payout script */
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    CHECK(ready_sign(&M[0], &TA, 1, TA.cd, PSCR[0]) == GZ_SG_OK);
    CHECK(open_on(&M[0], &in, &h) == GZ_SG_OK);
    gz_sg_round_close(M[0].sg, h);
}

/* ---- SP-10g: the host's own steps ---- */

static void host_steps(void)
{
    gz_sg_round_in_t in;
    party_t H2;
    uint8_t mf[NM][33], mc[NM][33], f2[33];
    secp256k1_keypair kp;
    /* a host signer for terms another host key signed */
    party_init(&H2, GZ_SG_ROLE_HOST, "host 2");
    party_slot(&H2, TA.od, 0);
    px_honest("funding G");
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&H2, &in, GZ_SG_E_KIND);
    party_free(&H2);
    /* participant 0 not the host's own factory key */
    member_keys(mf, mc);
    other_key("not the host's factory key", &kp, f2);
    prop_build(&PX, &TA, f2, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding G2", "RX");
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&H, &in, GZ_SG_E_ROUND);
}

/* ---- SP-10c: one tree per funding outpoint (C7, C10), in one signer life ---- */

static void one_tree_per_outpoint(void)
{
    prop_t PB;
    gz_sg_round_in_t in;
    gz_sg_hold_in_t hi;
    gz_sg_round_t h = 0;
    memset(&PB, 0, sizeof PB);
    /* attempt 2 of PA's funding output: another round_id on the same outpoint */
    prop_honest(&PB, &TA, "funding A", "R2");
    prop_sign_host(&PB, &TA, &H);
    def_make(DX, &TA, &PB);
    CHECK(memcmp(PB.round_id, PA.round_id, 32) != 0 && memcmp(PB.p.funding_txid, PA.p.funding_txid, 32) == 0);
    in = rin(&TA, &PB, DX, TIP);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    REFUSED(&H, &in, GZ_SG_E_ROUND);
    memset(&hi, 0, sizeof hi);
    hi.propose = PB.msg; hi.propose_len = PB.msg_len;
    hi.outer = TA.ob; hi.outer_len = TA.on; hi.outer_sig = TA.osig;
    hi.current = TA.cb; hi.current_len = TA.cn; hi.current_sig = TA.csig;
    hi.signed_round_id = PB.round_id;
    hi.payout_index = PIDX;
    CHECK(gz_sg_tree_hold(M[0].sg, &M[0].slot, &hi) == GZ_SG_E_ROUND);   /* the hold too */
    /* the limit of part 1: the records live in memory; a restarted signer has none (piece A4 seals them) */
    party_free(&M[0]);
    member_init(0);
    CHECK(open_on(&M[0], &in, &h) == GZ_SG_E_ROUND);   /* C8a: no ready since the restart */
    CHECK(ready_as(&M[0], &TA, 1, TA.cd, PSCR[0], M[1].factory) == GZ_SG_OK);   /* a ready naming another key */
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    CHECK(ready_sign(&M[0], &TA, 1, TA.cd, PSCR[0]) == GZ_SG_OK);
    in.payout_index = M[0].sg->cfg.sweep_index_cap;    /* P-4: no pin yet; the index within the cap */
    REFUSED(&M[0], &in, GZ_SG_E_SWEEP_DEST);
    in.payout_index = PIDX;
    CHECK(open_on(&M[0], &in, &h) == GZ_SG_OK);         /* A4 refuses this */
    gz_sg_round_close(M[0].sg, h);
    /* C10 at the partial: both attempts open before either is signed; the first partial records its round,
     * the other's partial is refused, and its secret nonce is gone */
    {
        gz_sg_round_in_t ia = rin(&TA, &PA, DA, TIP);
        gz_sg_round_t ha = 0, hb = 0;
        uint8_t na[2][66], nb[2][66], att[64], ps[32], sk[32];
        uint16_t j = 0xffff, j2 = 0xffff;
        secp256k1_keypair kp;
        secp256k1_pubkey pk;
        secp256k1_musig_secnonce sn;
        secp256k1_musig_pubnonce pn;
        for (uint16_t k = 0; k < DA->n_items; k++) {
            if (DA->items[k].n_signers != 2 || DA->items[k].signers[1] != 1) continue;
            if (j == 0xffff) j = k;
            else if (j2 == 0xffff) j2 = k;
        }
        CHECK(j != 0xffff && j2 != 0xffff);
        if (j == 0xffff || j2 == 0xffff) return;
        /* the host's nonce, made here: the member's partial reads only that it parses */
        label32("a host nonce", sk);
        CHECK(secp256k1_keypair_create(ctx, &kp, sk) && secp256k1_keypair_pub(ctx, &pk, &kp));
        CHECK(secp256k1_musig_nonce_gen(ctx, &sn, &pn, sk, sk, &pk, NULL, NULL, NULL));
        CHECK(secp256k1_musig_pubnonce_serialize(ctx, na[0], &pn));
        memcpy(nb[0], na[0], 66);
        CHECK(open_on(&M[0], &ia, &ha) == GZ_SG_OK && open_on(&M[0], &in, &hb) == GZ_SG_OK);
        CHECK(gz_sg_nonce(M[0].sg, ha, j, na[1], att) == GZ_SG_OK && gz_sg_nonce(M[0].sg, hb, j, nb[1], att) == GZ_SG_OK);
        CHECK(st_of(&M[0]).recs == 0);
        CHECK(gz_sg_partial(M[0].sg, ha, j, (const uint8_t(*)[66])na, 2, ps) == GZ_SG_OK);
        CHECK(st_of(&M[0]).recs == 1);
        CHECK(gz_sg_partial(M[0].sg, ha, j, (const uint8_t(*)[66])na, 2, ps) == GZ_SG_E_NONCE);   /* once */
        memset(ps, 0xff, sizeof ps);
        CHECK(gz_sg_partial(M[0].sg, hb, j, (const uint8_t(*)[66])nb, 2, ps) == GZ_SG_E_ROUND);
        for (size_t i = 0; i < 32; i++) CHECK(ps[i] == 0);
        CHECK(gz_sg_partial(M[0].sg, hb, j, (const uint8_t(*)[66])nb, 2, ps) == GZ_SG_E_NONCE);    /* gone */
        CHECK(st_of(&M[0]).recs == 1);
        /* the partial's own arguments: the signer count, and its own nonce as it gave it */
        CHECK(gz_sg_nonce(M[0].sg, ha, j2, na[1], att) == GZ_SG_OK);
        CHECK(gz_sg_partial(M[0].sg, ha, j2, (const uint8_t(*)[66])na, 1, ps) == GZ_SG_E_ARG);
        gz_sg_round_close(M[0].sg, ha);
        CHECK(open_on(&M[0], &ia, &ha) == GZ_SG_OK);
        CHECK(gz_sg_nonce(M[0].sg, ha, j2, na[1], att) == GZ_SG_OK);
        na[1][5] ^= 1;
        CHECK(gz_sg_partial(M[0].sg, ha, j2, (const uint8_t(*)[66])na, 2, ps) == GZ_SG_E_NONCE);
        gz_sg_round_close(M[0].sg, ha);
        gz_sg_round_close(M[0].sg, hb);
        memset(&sn, 0, sizeof sn);
        memset(&kp, 0, sizeof kp);
    }
    prop_free(&PB);
}

/* ---- C5: the floor rises with each round accepted, and never falls (member 1) ---- */

static void floor_rises(void)
{
    gz_sg_round_in_t in = rin(&TA, &PA, DA, TIP + 10);
    gz_sg_round_t h = 0;
    CHECK(open_on(&M[1], &in, &h) == GZ_SG_OK);
    gz_sg_round_close(M[1].sg, h);
    CHECK(M[1].sg->tip_floor == TIP + 10);
    in.tip = TIP + 3;
    REFUSED(&M[1], &in, GZ_SG_E_ROUND);
    in.tip = TIP + 4;
    CHECK(open_on(&M[1], &in, &h) == GZ_SG_OK);
    gz_sg_round_close(M[1].sg, h);
    CHECK(M[1].sg->tip_floor == TIP + 10);
}

/* ---- row 170 (option (c)): the signer's own context and its illegal-argument callback ---- */

static void row_170(void)
{
    gz_sg_round_in_t in = rin(&TA, &PA, DA, TIP);
    gz_sg_round_t h0 = 0, h1 = 0;
    uint8_t nonces[2][66], att[64], ps[32];
    uint32_t c0;
    uint16_t j = 0xffff;
    /* R170-1: the signer's context is its own, not the caller's; its callback counts */
    CHECK(M[0].sg->cfg.secp != ctx);
    c0 = gz_sg_illegal_callbacks(M[0].sg);
    CHECK(c0 == 0);
    {   /* an ARG_CHECK (a serialisation flag that is no flag): counted, no abort */
        secp256k1_pubkey pk;
        uint8_t out[65];
        size_t n = sizeof out;
        CHECK(secp256k1_ec_pubkey_parse(ctx, &pk, M[0].factory, 33));
        CHECK(!secp256k1_ec_pubkey_serialize(M[0].sg->cfg.secp, out, &n, &pk, 0));
    }
    CHECK(gz_sg_illegal_callbacks(M[0].sg) == c0 + 1);
    /* R170-2: an ARG_CHECK inside a partial signature that would else return: the partial is refused */
    for (uint16_t k = 0; k < DA->n_items && j == 0xffff; k++)
        if (DA->items[k].n_signers == 2 && DA->items[k].signers[1] == 1) j = k;
    CHECK(j != 0xffff);
    if (j == 0xffff) return;
    CHECK(open_on(&H, &in, &h0) == GZ_SG_OK && open_on(&M[0], &in, &h1) == GZ_SG_OK);
    CHECK(gz_sg_nonce(H.sg, h0, j, nonces[0], att) == GZ_SG_OK && gz_sg_nonce(M[0].sg, h1, j, nonces[1], att) == GZ_SG_OK);
    c0 = gz_sg_illegal_callbacks(M[0].sg);
    M[0].sg->test_poison_partial = 1;
    memset(ps, 0xff, sizeof ps);
    CHECK(gz_sg_partial(M[0].sg, h1, j, (const uint8_t(*)[66])nonces, 2, ps) == GZ_SG_E_INTERNAL);
    for (size_t i = 0; i < 32; i++) CHECK(ps[i] == 0);
    CHECK(gz_sg_illegal_callbacks(M[0].sg) > c0);
    CHECK(gz_sg_partial(M[0].sg, h1, j, (const uint8_t(*)[66])nonces, 2, ps) == GZ_SG_E_NONCE);   /* used up */
    gz_sg_round_close(H.sg, h0);
    gz_sg_round_close(M[0].sg, h1);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    gz_tree_secp_crypto(ctx, &CR);
    world();
    RUN_COUNTED(honest_outcome);
    RUN_COUNTED(replay);
    RUN_COUNTED(creation_checks);
    RUN_COUNTED(purposes);
    RUN_COUNTED(member_inputs);
    RUN_COUNTED(host_steps);
    RUN_COUNTED(row_170);
    RUN_COUNTED(one_tree_per_outpoint);
    RUN_COUNTED(floor_rises);
    for (uint32_t i = 0; i < NM; i++) party_free(&M[i]);
    party_free(&H);
    prop_free(&PA);
    prop_free(&PX);
    free(DA);
    free(DX);
    secp256k1_context_destroy(ctx);
    return check_done();
}

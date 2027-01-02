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
static uint32_t PTIP = TIP;      /* the tip the host's builder places a new proposal's E from */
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

static uint16_t TERM_D = 144;   /* term 44 of the next terms_make (0: absent, as before the term) */
static uint32_t TERM_LIFE;      /* and its lifetime_blocks (0: T1's 144) */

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
    t->o.claim_delay = design ? TERM_D : 0;   /* term 44 (terms.md 9): in design 2's terms only */
    if (TERM_LIFE) t->o.lifetime_blocks = TERM_LIFE;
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
#ifdef GZ_SOLO_TEST_BUILD
static int PROP_SOLO;   /* prop_build makes the solo tree's proposal (the test builds' own copy alone: solo_round) */
#endif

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
#ifdef GZ_SOLO_TEST_BUILD
    if (PROP_SOLO) {
        CHECK(gz_tree_params_solo(&t->o, NM, &prm) == GZ_TREE_P_OK);
    } else
#endif
    {
        CHECK(gz_tree_params_rule(&t->o, NM, GZ_TREE_PROFILE_D2, GZ_TREE_SPARE_RULE_1, &prm) == GZ_TREE_P_OK);
        CHECK(prm.funding_amount == FUNDING_T1D2);
    }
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
    h.tip = PTIP;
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
#ifdef GZ_SOLO_TEST_BUILD
        int e2 = (int)(PROP_SOLO ? gz_tree_solo_propose(&h, &P->p) : gz_tree_d2_propose(&h, &P->p));
#else
        int e2 = (int)gz_tree_d2_propose(&h, &P->p);
#endif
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

/* A ready of lobby `od` with factory key `fkey`, its binding made over (od, bfkey, the member's contribution
 * key) and signed by `bkp` (NULL: the member's own contribution key). */
static gz_sg_err_t ready_full(party_t *m, const terms_t *t, const uint8_t od[32], uint32_t version, const uint8_t cd[32],
                              const uint8_t pscr[34], const uint8_t fkey[33], const uint8_t bfkey[33],
                              const secp256k1_keypair *bkp)
{
    gz_rmsg_wr_t w;
    uint8_t recs[512], v[4], b[32], bsig[64], sig[64];
    sg_slot_t *s = sg_find(m->sg, t->od);
    if (!s) return GZ_SG_E_SLOT;
    v[0] = (uint8_t)(version >> 24); v[1] = (uint8_t)(version >> 16); v[2] = (uint8_t)(version >> 8); v[3] = (uint8_t)version;
    gz_lobby_binding(od, bfkey, m->contribution, b);
    sign_by(bkp ? bkp : &s->contribution_kp, b, bsig);
    gz_rmsg_wr_init(&w, recs, sizeof recs);
    gz_rmsg_put(&w, 2, od, 32);
    gz_rmsg_put(&w, 4, v, 4);
    gz_rmsg_put(&w, 6, cd, 32);
    gz_rmsg_put(&w, 12, fkey, 33);
    gz_rmsg_put(&w, 14, bsig, 64);
    if (pscr) gz_rmsg_put(&w, 64, pscr, 34);
    if (!gz_rmsg_wr_ok(&w)) abort();
    return gz_sg_sign_envelope(m->sg, GZ_SG_KEY_CONTRIBUTION, t->od, 22, recs, w.n, sig);
}

static gz_sg_err_t ready_as(party_t *m, const terms_t *t, uint32_t version, const uint8_t cd[32], const uint8_t pscr[34],
                            const uint8_t fkey[33])
{
    return ready_full(m, t, t->od, version, cd, pscr, fkey, fkey, NULL);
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

static uint8_t FINALS[GZ_SIGN_MAX_ITEMS][64];   /* the last final signature of each item (sign_item) */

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
    if (!(n_out > 0 && gz_sign_tx_verify(ctx, out, n_out, it->spent_amount, it->spent_script))) return 0;
    /* C6: every signer of the item is given the final and verifies it itself (P-2 kind 76 needs it) */
    memcpy(FINALS[j], sig, 64);
    for (s = 0; s < it->n_signers; s++)
        if (gz_sg_round_final(party_at(it->signers[s])->sg, hs[it->signers[s]], j, sig) != GZ_SG_OK) return 0;
    return 1;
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

static uint32_t interim_tip(void);

static void px_seal(void)
{
    prop_bind(&PX, &TA);
    prop_rid(&PX, &TA);
    prop_sign_host(&PX, &TA, &H);
    def_make(DX, &TA, &PX);
}

#ifdef GZ_SOLO_TEST_BUILD
/* ---- the solo tree's creation round, in the test builds' own copy of the signer alone (SOLO-SWITCHES.md 7,
 * step 7: row 10; D-switch1-3 (b)). The release signer refuses every case here, the honest one too: its own tests
 * above say so (creation_checks, "funding X3c"), and they run against this copy as well. ---- */
int sg_solo_shape(const gz_tree_proposal_t *p, uint8_t profile);    /* signer/round.c, this copy alone */

static void solo_round(void)
{
    static const uint8_t kinds[1] = {0};
    gz_sg_round_in_t in;
    gz_tree_params_t solo;
    gz_sg_round_t hs[NM + 1];
    uint16_t j, good = 0;
    CHECK(gz_sg_solo_copy() == 3);
    CHECK(gz_tree_params_solo(&TA.o, NM, &solo) == GZ_TREE_P_OK && solo.funding_amount < FUNDING_T1D2);
    /* Honest: the host and every member open the round of the solo tree and sign every item of it: 3 tree
     * transactions, the distribution, 2 tree payouts and 4 channel payouts. Kills sg-solo-shape-none,
     * sg-solo-shape-not-d2 and sg-solo-rebuild-skipped; and sg-solo-rebuild-any: the host's definition is made
     * from the tree its rebuild builds, so a rebuild that builds nothing opens no round. */
    PROP_SOLO = 1;
    px_honest("funding solo 1");
    px_seal();
    CHECK(PX.p.has_leaf_form && PX.p.leaf_form == GZ_TREE_LEAF_FORM_SOLO && !PX.p.has_spare_rule && !PX.p.has_slot_kinds);
    CHECK(PX.p.funding_amount == solo.funding_amount && PX.tree->leaf_form == GZ_TREE_LEAF_FORM_SOLO && DX->n_items == 10);
    in = rin(&TA, &PX, DX, TIP);
    for (uint8_t k = 0; k <= NM; k++) CHECK(open_on(party_at(k), &in, &hs[k]) == GZ_SG_OK && hs[k] != 0);
    for (j = 0; j < DX->n_items; j++) good += (uint16_t)sign_item(DX, PX.round_id, hs, j);
    CHECK(good == DX->n_items);
    for (uint8_t k = 0; k <= NM; k++) gz_sg_round_close(party_at(k)->sg, hs[k]);
    /* The shape itself, as the open reads it (sg_solo_shape: 0 none, 2 the solo tree's, 1 another). A round
     * cannot show this line alone: what it refuses, the rebuild and the member's check refuse again. */
    {
        gz_tree_proposal_t q = PX.p;
        CHECK(sg_solo_shape(&q, GZ_TREE_PROFILE_D2) == 2);
        /* the same records under an INTERIM lobby are no solo tree. Kills sg-solo-shape-interim. */
        CHECK(sg_solo_shape(&q, GZ_TREE_PROFILE_INTERIM) != 2);
        /* record 52 beside record 54, of either value; record 56 beside it; record 54 of another value; another
         * spare delay: no shape at all. Kills sg-solo-shape-any. */
        q = PX.p; q.has_spare_rule = 1; q.spare_rule = 1; CHECK(sg_solo_shape(&q, GZ_TREE_PROFILE_D2) == 0);
        q = PX.p; q.has_spare_rule = 1; q.spare_rule = 0; CHECK(sg_solo_shape(&q, GZ_TREE_PROFILE_D2) == 0);
        q = PX.p; q.has_slot_kinds = 1; q.slot_kinds = kinds; q.n_slot_kinds = 1; CHECK(sg_solo_shape(&q, GZ_TREE_PROFILE_D2) == 0);
        q = PX.p; q.leaf_form = 2; CHECK(sg_solo_shape(&q, GZ_TREE_PROFILE_D2) == 0);
        q = PX.p; q.leaf_form = 0; CHECK(sg_solo_shape(&q, GZ_TREE_PROFILE_D2) == 0);
        q = PX.p; q.lstock_delay = 143; CHECK(sg_solo_shape(&q, GZ_TREE_PROFILE_D2) == 0);
        /* without record 54 the lines of the release decide, as they always did: nothing (no record 52), the
         * leaf pair (record 52 = 1), and record 56 is not this line's to judge */
        q = PX.p; q.has_leaf_form = 0; q.leaf_form = 0; CHECK(sg_solo_shape(&q, GZ_TREE_PROFILE_D2) == 0);
        q.has_spare_rule = 1; q.spare_rule = 1; CHECK(sg_solo_shape(&q, GZ_TREE_PROFILE_D2) == 1);
        q.has_slot_kinds = 1; q.slot_kinds = kinds; q.n_slot_kinds = 1; CHECK(sg_solo_shape(&q, GZ_TREE_PROFILE_D2) == 1);
    }
    /* A hacked program, each change alone on a fresh funding: record 52 beside record 54, of either value; record
     * 56 beside it; record 54 of another value; another spare delay than the default. None is a tree (terms.md
     * 4.2b step 1), and no party opens a round on it. */
    px_honest("funding solo 2");
    PX.p.has_spare_rule = 1; PX.p.spare_rule = 1;
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&H, &in, GZ_SG_E_ROUND);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    px_honest("funding solo 3");
    PX.p.has_spare_rule = 1; PX.p.spare_rule = 0;
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&H, &in, GZ_SG_E_ROUND);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    px_honest("funding solo 4");
    PX.p.has_slot_kinds = 1; PX.p.slot_kinds = kinds; PX.p.n_slot_kinds = 1;
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&H, &in, GZ_SG_E_ROUND);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    PX.p.has_slot_kinds = 0; PX.p.slot_kinds = NULL; PX.p.n_slot_kinds = 0;
    px_honest("funding solo 5");
    PX.p.leaf_form = 2;
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&H, &in, GZ_SG_E_ROUND);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    px_honest("funding solo 6");
    PX.p.lstock_delay = 143;
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&H, &in, GZ_SG_E_ROUND);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    /* the funding amount is not R_S(root): the leaf pair's for the same terms, then one satoshi more */
    px_honest("funding solo 7");
    PX.p.funding_amount = FUNDING_T1D2;
    prop_refund(&PX);
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&H, &in, GZ_SG_E_ROUND);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    px_honest("funding solo 8");
    PX.p.funding_amount += 1;
    prop_refund(&PX);
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&H, &in, GZ_SG_E_ROUND);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    /* Step 6 for the solo tree: every record and amount is the solo tree's, and the definition the program hands
     * over is not the signer's own rebuild of it: one bit of what an item spends, then of its transaction, for
     * every item in turn. Nothing above refuses these; the comparison alone does. The honest definition then
     * opens on the same round. */
    px_honest("funding solo 8b");
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    for (j = 0; j < DX->n_items; j++) {
        DX->items[j].spent_amount ^= 1;
        REFUSED(&H, &in, GZ_SG_E_ROUND);
        REFUSED(&M[0], &in, GZ_SG_E_ROUND);
        def_make(DX, &TA, &PX);
        gz_sign_item_txw(DX, j)[DX->items[j].tx_len - 1] ^= 1;
        REFUSED(&H, &in, GZ_SG_E_ROUND);
        REFUSED(&M[0], &in, GZ_SG_E_ROUND);
        def_make(DX, &TA, &PX);
    }
    for (uint8_t k = 0; k <= NM; k++) {
        CHECK(open_on(party_at(k), &in, &hs[k]) == GZ_SG_OK && hs[k] != 0);
        gz_sg_round_close(party_at(k)->sg, hs[k]);
    }
    /* record 56 alone on the solo tree's proposal (no record 54, no record 52): no shape, as in the release */
    px_honest("funding solo 8c");
    PX.p.has_leaf_form = 0; PX.p.leaf_form = 0;
    PX.p.has_slot_kinds = 1; PX.p.slot_kinds = kinds; PX.p.n_slot_kinds = 1;
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&H, &in, GZ_SG_E_ROUND);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    PX.p.has_slot_kinds = 0; PX.p.slot_kinds = NULL; PX.p.n_slot_kinds = 0;
    /* the leaf pair's tree, payouts and definition under record 54 alone: its funding amount is the leaf pair's,
     * not R_S(root), and that refuses it (as case 7) */
    PROP_SOLO = 0;
    px_honest("funding solo 9");
    PX.p.has_spare_rule = 0; PX.p.has_leaf_form = 1; PX.p.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&H, &in, GZ_SG_E_ROUND);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    /* and the solo tree's, named the leaf pair's by record 52 = 1 with no record 54: its amount is not the leaf
     * pair's R1(root) */
    PROP_SOLO = 1;
    px_honest("funding solo 10");
    PX.p.has_leaf_form = 0; PX.p.leaf_form = 0; PX.p.has_spare_rule = 1; PX.p.spare_rule = 1;
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&H, &in, GZ_SG_E_ROUND);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    PROP_SOLO = 0;
    /* the leaf pair is still signed by this copy: it adds one shape and takes none away */
    px_honest("funding solo 11");
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    for (uint8_t k = 0; k <= NM; k++) {
        CHECK(open_on(party_at(k), &in, &hs[k]) == GZ_SG_OK && hs[k] != 0);
        gz_sg_round_close(party_at(k)->sg, hs[k]);
    }
}
#endif

/* ---- P-2 kind 76 and C6: a member signs round_ack only for finals it verified itself (SP-10f) ---- */

/* Member k's round_ack of round `rid`, held_digest over its own items' FINALS (or `held` when given). */
static gz_sg_err_t ack_sign(party_t *m, uint8_t k, const uint8_t rid[32], const uint8_t *held, uint8_t sig[64])
{
    gz_rmsg_wr_t w;
    uint8_t recs[128], hd[32];
    uint32_t idx[GZ_SIGN_MAX_ITEMS];
    static uint8_t fin[GZ_SIGN_MAX_ITEMS][64];
    size_t n = 0;
    for (uint16_t j = 0; j < DA->n_items; j++)
        for (int s2 = 0; s2 < DA->items[j].n_signers; s2++)
            if (DA->items[j].signers[s2] == k) {
                idx[n] = j;
                memcpy(fin[n++], FINALS[j], 64);
            }
    gz_rmsg_held_hash(idx, (const uint8_t(*)[64])fin, n, hd);
    gz_rmsg_wr_init(&w, recs, sizeof recs);
    gz_rmsg_put(&w, 2, rid, 32);
    gz_rmsg_put(&w, 4, held ? held : hd, 32);
    if (!gz_rmsg_wr_ok(&w)) abort();
    return gz_sg_sign_envelope(m->sg, GZ_SG_KEY_CONTRIBUTION, TA.od, GZ_KIND_ROUND_ACK, recs, w.n, sig);
}

static void round_ack(void)
{
    uint8_t sig[64], h[32], other[32], bad[64];
    sg_round_t *r = NULL;
    sg_ritem_t *x;
    for (size_t i = 0; i < GZ_SG_ROUNDS; i++)
        if (M[0].sg->rounds[i].used && M[0].sg->rounds[i].handle == HS[1]) r = &M[0].sg->rounds[i];
    CHECK(r != NULL && r->n > 1);
    if (!r) return;
    x = &M[0].sg->ritems[r->first + r->n - 1];
    /* the honest ack after every final: signed, and it verifies under the contribution key */
    CHECK(ack_sign(&M[0], 1, PA.round_id, NULL, sig) == GZ_SG_OK);
    {
        uint8_t recs[128];
        gz_rmsg_wr_t w;
        uint32_t idx[GZ_SIGN_MAX_ITEMS];
        static uint8_t fin[GZ_SIGN_MAX_ITEMS][64];
        size_t n = 0;
        for (uint16_t j = 0; j < DA->n_items; j++)
            for (int s2 = 0; s2 < DA->items[j].n_signers; s2++)
                if (DA->items[j].signers[s2] == 1) { idx[n] = j; memcpy(fin[n++], FINALS[j], 64); }
        gz_rmsg_held_hash(idx, (const uint8_t(*)[64])fin, n, h);
        gz_rmsg_wr_init(&w, recs, sizeof recs);
        gz_rmsg_put(&w, 2, PA.round_id, 32);
        gz_rmsg_put(&w, 4, h, 32);
        gz_rmsg_hash(GZ_KIND_ROUND_ACK, TA.od, recs, w.n, h);
        CHECK(verify_key(M[0].contribution, h, sig));
    }
    /* another held_digest, another round_id, a record stream that is no ack: refused, nothing signed */
    label32("other", other);
    memset(sig, 0xff, 64);
    CHECK(ack_sign(&M[0], 1, PA.round_id, other, sig) == GZ_SG_E_KIND && memcmp(sig, (const uint8_t[64]){0}, 64) == 0);
    CHECK(ack_sign(&M[0], 1, other, NULL, sig) == GZ_SG_E_KIND);
    CHECK(gz_sg_sign_envelope(M[0].sg, GZ_SG_KEY_CONTRIBUTION, TA.od, GZ_KIND_ROUND_ACK, NULL, 0, sig) == GZ_SG_E_KIND);
    /* C6: one own final not held: refused (the finals are the signer's, not the program's word) */
    x->have_final = 0;
    CHECK(ack_sign(&M[0], 1, PA.round_id, NULL, sig) == GZ_SG_E_KIND);
    /* a final that does not verify under that item's key and digest is not kept: still refused */
    memcpy(bad, FINALS[x->index], 64);
    bad[63] ^= 1;
    CHECK(gz_sg_round_final(M[0].sg, HS[1], x->index, bad) == GZ_SG_E_ROUND && !x->have_final);
    CHECK(gz_sg_round_final(M[0].sg, HS[1], x->index, FINALS[M[0].sg->ritems[r->first].index]) == GZ_SG_E_ROUND &&
          !x->have_final);                             /* another item's final */
    CHECK(gz_sg_round_final(M[0].sg, HS[1], 0xffff, FINALS[x->index]) == GZ_SG_E_ROUND);   /* no such item */
    CHECK(gz_sg_round_final(M[0].sg, 0, x->index, FINALS[x->index]) == GZ_SG_E_ROUND);      /* no such round */
    CHECK(gz_sg_round_final(M[0].sg, HS[1], x->index, NULL) == GZ_SG_E_ARG);
    CHECK(ack_sign(&M[0], 1, PA.round_id, NULL, sig) == GZ_SG_E_KIND);
    CHECK(gz_sg_round_final(M[0].sg, HS[1], x->index, FINALS[x->index]) == GZ_SG_OK && x->have_final);
    CHECK(ack_sign(&M[0], 1, PA.round_id, NULL, sig) == GZ_SG_OK);
    /* a round this signer opened but made no partial in: refused, finals or not */
    {
        gz_sg_round_in_t in;
        gz_sg_round_t hx = 0;
        sg_round_t *rx = NULL;
        px_honest("funding K");
        px_seal();
        in = rin(&TA, &PX, DX, TIP);
        CHECK(open_on(&M[1], &in, &hx) == GZ_SG_OK);
        for (size_t i = 0; i < GZ_SG_ROUNDS; i++)
            if (M[1].sg->rounds[i].used && M[1].sg->rounds[i].handle == hx) rx = &M[1].sg->rounds[i];
        CHECK(rx && !rx->recorded);
        if (rx)
            for (uint32_t k = 0; k < rx->n; k++) {   /* white box: finals whose held_digest is the ack's */
                sg_ritem_t *y = &M[1].sg->ritems[rx->first + k];
                y->have_final = 1;
                memcpy(y->final_sig, FINALS[y->index], 64);
            }
        CHECK(ack_sign(&M[1], 2, PX.round_id, NULL, sig) == GZ_SG_E_KIND);
        gz_sg_round_close(M[1].sg, hx);
    }
    /* after close the round is gone: no ack */
    CHECK(ack_sign(&M[2], 3, PA.round_id, NULL, sig) == GZ_SG_OK);
    gz_sg_round_close(M[2].sg, HS[3]);
    CHECK(ack_sign(&M[2], 3, PA.round_id, NULL, sig) == GZ_SG_E_KIND);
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

    /* B0-3, record 52 (terms.md 4.2a): a rule the signer does not know (2), the tree, payouts and definition
     * otherwise rule 1's, consistently: refused (5.12's shape) */
    px_honest("funding X3b");
    CHECK(PX.p.has_spare_rule == 1 && PX.p.spare_rule == 1);
    PX.p.spare_rule = 2;
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&H, &in, GZ_SG_E_ROUND);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    /* solo-1's records beside record 52 = 1 (a mix that is no tree, SOLO-TREE.md 2, D-solospec-8): record 54
     * (leaf form 1), then record 56 (one slot kind), the leaf-pair tree, payouts and definition otherwise
     * rule 1's, consistently. 5.12's shape reads record 52 only, so on the host's round_open only
     * gz_tree_proposal_rule in the signer's rebuild (sg_rebuild) refuses them (mutant r1-hold-rule-any) */
    px_honest("funding X3c");
    PX.p.has_leaf_form = 1;
    PX.p.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    REFUSED(&H, &in, GZ_SG_E_ROUND);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    {
        static const uint8_t kinds[1] = {0};
        px_honest("funding X3d");
        PX.p.has_slot_kinds = 1;
        PX.p.slot_kinds = kinds;
        PX.p.n_slot_kinds = 1;
        px_seal();
        in = rin(&TA, &PX, DX, TIP);
        REFUSED(&H, &in, GZ_SG_E_ROUND);
        REFUSED(&M[0], &in, GZ_SG_E_ROUND);
        PX.p.has_slot_kinds = 0;
        PX.p.slot_kinds = NULL;
        PX.p.n_slot_kinds = 0;
    }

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

/* spec/safety-rule.md 3b.2 (audit of #382, M-2): what stands before the round's automatic signatures. AX-8 (the
 * tree transactions) and AX-5 (the end-date payouts) have no run-time admit, and AX-9's (the distribution) is a
 * constant in a product build (ax_drop_signer_9 shows its refusal): what stands before each partial signature is
 * the round's content checks at gz_sg_round_open, and gz_sg_partial signs only an item of a round they opened. So,
 * for one item of each family: a definition whose item differs by one bit from the signer's own build of it opens
 * no round (the signer's state unchanged), and without a round neither a nonce nor a partial signature is made;
 * the honest definition opens, and its partial still asks for the item's own nonce first. creation_checks,
 * member_inputs and cond_narrows_only hold the other content checks of the open, one by one. */
static void ax_round_content(void)
{
    gz_sg_round_in_t in;
    uint8_t nn[2][66], att[64], ps[32], zero[32] = {0};
    uint16_t item[3] = {0, 0xffff, 0xffff};   /* a tree transaction (AX-8), a payout (AX-5), the distribution (AX-9) */
    gz_sg_round_t h = 0;
    px_honest("funding AXC");
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    CHECK(DX->design2 && DX->n_items == PX.tree->n_nodes + PX.pay->n);
    for (size_t k = 0; k < PX.pay->n; k++) {
        uint16_t j = (uint16_t)(PX.tree->n_nodes + k);
        if (PX.pay->p[k].kind == GZ_PAYOUT_DISTRIBUTION) item[2] = j;
        else if (item[1] == 0xffff) item[1] = j;
    }
    CHECK(item[1] != 0xffff && item[2] != 0xffff);
    memset(nn, 0x55, sizeof nn);
    for (int f = 0; f < 3 && item[f] != 0xffff; f++) {
        uint16_t j = item[f];
        gz_sign_item_txw(DX, j)[DX->items[j].tx_len - 1] ^= 1;   /* its lock time, one bit */
        REFUSED(&M[0], &in, GZ_SG_E_ROUND);
        memset(ps, 0, sizeof ps);
        CHECK(gz_sg_nonce(M[0].sg, 0, j, nn[1], att) == GZ_SG_E_ROUND);
        CHECK(gz_sg_partial(M[0].sg, 0, j, (const uint8_t(*)[66])nn, 2, ps) == GZ_SG_E_ROUND && memcmp(ps, zero, 32) == 0);
        def_make(DX, &TA, &PX);
        DX->items[j].spent_amount ^= 1;                         /* what it spends, one bit */
        REFUSED(&M[0], &in, GZ_SG_E_ROUND);
        def_make(DX, &TA, &PX);
    }
    /* the honest definition opens; a partial of it without the item's own nonce is refused, nothing signed */
    CHECK(open_on(&M[0], &in, &h) == GZ_SG_OK && h != 0);
    for (int f = 0; f < 3 && item[f] != 0xffff; f++) {
        memset(ps, 0, sizeof ps);
        CHECK(gz_sg_partial(M[0].sg, h, item[f], (const uint8_t(*)[66])nn, 2, ps) != GZ_SG_OK && memcmp(ps, zero, 32) == 0);
    }
    gz_sg_round_close(M[0].sg, h);
}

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
    /* P-2, kind 22 (part 2; D-s1a1b-2): a ready the signer cannot vouch for is not signed at all, and the
     * last ready it did sign stays the one C8a compares: one naming another factory key, one whose binding
     * is over another factory key or signed by another key, one of another lobby, one too long to decode */
    {
        static uint8_t big[600];
        sg_slot_t *sl = sg_find(M[0].sg, TA.od);
        secp256k1_keypair okp;
        uint8_t sig[64], opub[33];
        st_t b = st_of(&M[0]), a;
        other_key("not the contribution key", &okp, opub);
        CHECK(ready_as(&M[0], &TA, 1, TA.cd, PSCR[0], M[1].factory) == GZ_SG_E_KIND);
        CHECK(ready_full(&M[0], &TA, TA.od, 1, TA.cd, PSCR[0], M[1].factory, M[0].factory, NULL) == GZ_SG_E_KIND);
        CHECK(ready_full(&M[0], &TA, TA.od, 1, TA.cd, PSCR[0], M[0].factory, M[1].factory, NULL) == GZ_SG_E_KIND);
        CHECK(ready_full(&M[0], &TA, TA.od, 1, TA.cd, PSCR[0], M[0].factory, M[0].factory, &okp) == GZ_SG_E_KIND);
        CHECK(ready_full(&M[0], &TA, other, 1, TA.cd, PSCR[0], M[0].factory, M[0].factory, NULL) == GZ_SG_E_KIND);
        big[0] = 101;                                /* one odd record of 596 bytes: well formed, too long to keep */
        big[1] = 0xfd;
        big[2] = (uint8_t)(596 >> 8);                /* BigSize: big-endian */
        big[3] = (uint8_t)(596 & 0xff);
        memset(sig, 0xff, sizeof sig);
        CHECK(gz_sg_sign_envelope(M[0].sg, GZ_SG_KEY_CONTRIBUTION, TA.od, GZ_KIND_READY, big, sizeof big, sig) ==
              GZ_SG_E_KIND);
        CHECK(memcmp(sig, (const uint8_t[64]){0}, 64) == 0);
        CHECK(gz_sg_sign_envelope(M[0].sg, GZ_SG_KEY_CONTRIBUTION, TA.od, GZ_KIND_READY, NULL, 0, sig) == GZ_SG_E_KIND);
        a = st_of(&M[0]);
        CHECK(st_same(&b, &a) && sl && sl->have_ready);
        CHECK(open_on(&M[0], &in, &h) == GZ_SG_OK);   /* the ready it signed last still opens the round */
        gz_sg_round_close(M[0].sg, h);
        /* the same binding signed by its own key, as the lobby makes it: signed */
        CHECK(ready_full(&M[0], &TA, TA.od, 1, TA.cd, PSCR[0], M[0].factory, M[0].factory, NULL) == GZ_SG_OK);
        CHECK(open_on(&M[0], &in, &h) == GZ_SG_OK);
        gz_sg_round_close(M[0].sg, h);
    }
}

/* ---- C5: the plausibility ceiling, a checkpoint per network (D-s1a1-4; fix round 1; D-s1a1b-1) ----
 * White box: the network and clock of a running signer changed. The signer's checkpoints, restated:
 * (height, time, seconds a block, margin), refused 180 days after the checkpoint. */
#define CP_SIGNET_H 330000u
#define CP_SIGNET_T 1794172626ull
#define CP_SIGNET_S 540u
#define CP_SIGNET_M 1008u
#define CP_T4_H 160000u
#define CP_T4_T 1794198924ull
#define CP_T4_S 300u
#define CP_T4_M 2016u
#define CP_AGE (180ull * 86400ull)

/* A proposal of PX placed from tip `tip`, at that tip, on member 0 under network `net`. */
static gz_sg_err_t open_at(gzw_network net, uint32_t tip, const char *fund)
{
    gz_sg_round_in_t in;
    gz_sg_round_t h = 0;
    gz_sg_err_t e;
    st_t b = st_of(&M[0]), a;
    PTIP = tip;
    px_honest(fund);
    PTIP = TIP;
    px_seal();
    in = rin(&TA, &PX, DX, tip);
    M[0].sg->cfg.network = net;
    e = open_on(&M[0], &in, &h);
    if (e == GZ_SG_OK) gz_sg_round_close(M[0].sg, h);
    a = st_of(&M[0]);
    CHECK(st_same(&b, &a));   /* an open moves nothing, the floor included */
    return e;
}

static void tip_ceiling(void)
{
    gz_sg_round_in_t in;
    px_honest("funding C");
    px_seal();
    in = rin(&TA, &PX, DX, TIP);
    M[0].sg->cfg.network = GZW_NET_SIGNET;
    M[0].sg->cfg.clock.now_ms = NULL;
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);              /* no clock: no ceiling, refused */
    M[0].sg->cfg.clock.now_ms = now_fn;
    NOW_S = 1;                                       /* a clock before the checkpoint: its height and margin */
    CHECK(open_at(GZW_NET_SIGNET, CP_SIGNET_H + CP_SIGNET_M, "funding C0") == GZ_SG_OK);
    CHECK(open_at(GZW_NET_SIGNET, CP_SIGNET_H + CP_SIGNET_M + 1, "funding C1") == GZ_SG_E_ROUND);
    /* signet: 100 blocks over the checkpoint and margin once 100 x 540 s have passed, not a second before */
    NOW_S = CP_SIGNET_T + 100ull * CP_SIGNET_S - 1;
    CHECK(open_at(GZW_NET_SIGNET, CP_SIGNET_H + CP_SIGNET_M + 100, "funding C2") == GZ_SG_E_ROUND);
    NOW_S += 1;
    CHECK(open_at(GZW_NET_SIGNET, CP_SIGNET_H + CP_SIGNET_M + 100, "funding C2") == GZ_SG_OK);
    /* testnet4, testnet3 and the others (the ceiling itself: under another network the member's payout
     * script, from its wallet's path, is not the one its ready names) */
    {
        uint32_t c = 0;
        int none = 1;
        M[0].sg->cfg.network = GZW_NET_TESTNET4;
        NOW_S = CP_T4_T + 100ull * CP_T4_S - 1;
        CHECK(sg_tip_ceiling(M[0].sg, &c, &none) && !none && c == CP_T4_H + CP_T4_M + 99);
        NOW_S += 1;
        CHECK(sg_tip_ceiling(M[0].sg, &c, &none) && !none && c == CP_T4_H + CP_T4_M + 100);
        NOW_S = 1;
        CHECK(sg_tip_ceiling(M[0].sg, &c, &none) && !none && c == CP_T4_H + CP_T4_M);
        NOW_S = CP_T4_T + CP_AGE;                    /* the age limit: still a ceiling */
        CHECK(sg_tip_ceiling(M[0].sg, &c, &none) && !none &&
              c == CP_T4_H + CP_T4_M + (uint32_t)(CP_AGE / CP_T4_S));
        NOW_S += 1;                                  /* a second past it: none, every round refused */
        CHECK(!sg_tip_ceiling(M[0].sg, &c, &none));
        /* testnet3: no honest bound (its block storms), so no ceiling: refused at any time (D-s1a1b-1) */
        M[0].sg->cfg.network = GZW_NET_TESTNET;
        NOW_S = 1296688602ull + 60ull * TIP;
        CHECK(!sg_tip_ceiling(M[0].sg, &c, &none));
        NOW_S = 1797578368ull;
        CHECK(!sg_tip_ceiling(M[0].sg, &c, &none));
        M[0].sg->cfg.network = GZW_NET_SIGNET;
        CHECK(sg_tip_ceiling(M[0].sg, &c, &none) && !none && c == 337314u);
        M[0].sg->cfg.network = GZW_NET_REGTEST;
        CHECK(sg_tip_ceiling(M[0].sg, &c, &none) && none);
        M[0].sg->cfg.network = (gzw_network)99;
        CHECK(!sg_tip_ceiling(M[0].sg, &c, &none));
    }
    /* a realistic clock: signet on 2026-12-18, its real tip that day (335,698) signs; the ceiling is
     * 330,000 + 1,008 + 3,405,742 s / 540 = 337,314, so a false tip of 337,315 is refused and moves nothing:
     * a false tip moves the bound on E by at most 1,616 blocks that day (review B of #316, RC1-M1) */
    NOW_S = 1797578368ull;
    CHECK(open_at(GZW_NET_SIGNET, 335698u, "funding C4") == GZ_SG_OK);
    CHECK(open_at(GZW_NET_SIGNET, 337315u, "funding C5") == GZ_SG_E_ROUND);
    CHECK(open_at(GZW_NET_SIGNET, 337314u, "funding C6") == GZ_SG_OK);
    /* at the age limit the room over the honest chain (601 s a block) is under 4,000 blocks: a tip that far
     * above the real one is refused; a second later the honest tip itself is refused (a release refreshes) */
    {
        uint32_t honest = CP_SIGNET_H + (uint32_t)(CP_AGE / 601u);
        NOW_S = CP_SIGNET_T + CP_AGE;
        CHECK(open_at(GZW_NET_SIGNET, honest, "funding C7") == GZ_SG_OK);
        CHECK(open_at(GZW_NET_SIGNET, honest + 4000u, "funding C8") == GZ_SG_E_ROUND);
        CHECK(open_at(GZW_NET_SIGNET, CP_SIGNET_H + CP_SIGNET_M + (uint32_t)(CP_AGE / CP_SIGNET_S), "funding C9") ==
              GZ_SG_OK);
        NOW_S += 1;
        CHECK(open_at(GZW_NET_SIGNET, honest, "funding C7") == GZ_SG_E_ROUND);
    }
    CHECK(M[0].sg->tip_floor == TIP);
    M[0].sg->cfg.network = GZW_NET_REGTEST;
    M[0].sg->cfg.clock.now_ms = NULL;
}

/* ---- the claim delay of the signed terms (terms.md 9; RULE-SG:CLAIM_DELAY_ROUND) ---- */

/* A whole honest round, host included, whose signed terms carry D: opened by both roles when D is inside the
 * network's bounds, refused by both when it is not, whatever the program checked. The bounds are written out
 * here: 144 on signet, 1,008, and the factory's life (T1: 144 + 36). */
static void claim_delay_round(void)
{
    static const struct {
        uint16_t d;
        uint32_t life;
        gz_sg_err_t want;
    } C[] = {
        {0, 0, GZ_SG_E_CLAIM},      /* no term 44: a factory of before the term is never signed anew. Kills cdelay-sg-round */
        {1, 0, GZ_SG_E_CLAIM},      /* the marker of a state before CE-1: the host could spend at once */
        {36, 0, GZ_SG_E_CLAIM},     {143, 0, GZ_SG_E_CLAIM}, {144, 0, GZ_SG_OK},
        {180, 0, GZ_SG_OK},         {181, 0, GZ_SG_E_CLAIM},   /* T1's life: 144 + 36 */
        {1008, 1000, GZ_SG_OK},     {1009, 1000, GZ_SG_E_CLAIM}, {65535, 1000, GZ_SG_E_CLAIM},
    };
    static terms_t T;
    static prop_t P;
    for (uint32_t i = 0; i < sizeof C / sizeof C[0]; i++) {
        party_t *two[2] = {&M[0], &H};
        gz_sg_round_in_t in;
        char l[32];
        snprintf(l, sizeof l, "lobby D%u", i);
        TERM_D = C[i].d;
        TERM_LIFE = C[i].life;
        terms_make(&T, HPUB, 2, l, &HKP, 1);
        TERM_D = 144;
        TERM_LIFE = 0;
        CHECK(T.o.claim_delay == C[i].d);
        party_slot(&H, T.od, 200 + i);
        for (uint32_t m = 0; m < NM; m++) party_slot(&M[m], T.od, 200 + i);
        PTIP = interim_tip();
        prop_honest(&P, &T, l, l);
        prop_sign_host(&P, &T, &H);
        def_make(DX, &T, &P);
        in = rin(&T, &P, DX, PTIP);
        PTIP = TIP;
        CHECK(ready_sign(&M[0], &T, 1, T.cd, PSCR[0]) == GZ_SG_OK);
        for (uint32_t k = 0; k < 2; k++) {
            gz_sg_round_t h = 0;
            if (C[i].want != GZ_SG_OK) {
                REFUSED(two[k], &in, C[i].want);
                continue;
            }
            CHECK(open_on(two[k], &in, &h) == GZ_SG_OK && h != 0);
            gz_sg_round_close(two[k]->sg, h);
        }
        gz_sg_slot_drop(H.sg, T.od);
        for (uint32_t m = 0; m < NM; m++) gz_sg_slot_drop(M[m].sg, T.od);
    }
    prop_free(&P);
}

/* ---- C8: a request only narrows the signer's own conditions (D-s1a1-5, fix round 1 H-1) ---- */

/* The signer's own conditions, as the library's defaults are documented (signer/round.c, cond_of). */
static void cond_defaults(gz_tree_conditions_t *c)
{
    memset(c, 0, sizeof *c);
    c->exit = gz_exit_signet();
    c->funding_deadline_blocks = 36;
    c->end_window = 6;
    c->max_tree_feerate = 1000;   /* party_init's max_feerate */
    c->min_tree_feerate = 100;
    c->min_lstock_delay = c->max_lstock_delay = GZ_TREE_LSTOCK_DEFAULT;
    c->min_members = 1;
    c->max_members = GZ_TREE_MAX_MEMBERS;
}

/* Record 24's design-2 upper bound on E at `tip` under the signer's own conditions, computed here and
 * confirmed with core/tree's own bound (E accepted, E + 1 END_HIGH). */
static uint32_t end_high(const terms_t *t, uint32_t tip)
{
    gz_tree_params_t prm;
    gz_tree_conditions_t c;
    uint32_t e;
    cond_defaults(&c);
    CHECK(gz_tree_params_rule(&t->o, NM, GZ_TREE_PROFILE_D2, GZ_TREE_SPARE_RULE_1, &prm) == GZ_TREE_P_OK);
    e = tip + c.funding_deadline_blocks + t->o.lifetime_blocks + t->o.winddown_blocks + (c.exit.B - 1) +
        (prm.D + 3u) * c.exit.A + c.exit.M + GZ_TREE_LSTOCK_DEFAULT + 6u;
    CHECK(gz_tree_d2_end_height(e, tip, prm.D, GZ_TREE_LSTOCK_DEFAULT, &t->o, &c) == GZ_CHK_OK);
    CHECK(gz_tree_d2_end_height(e + 1, tip, prm.D, GZ_TREE_LSTOCK_DEFAULT, &t->o, &c) == GZ_CHK_C8_END_HIGH);
    return e;
}

/* PX on fresh funding `fund` with end height `e`: the host's own builder places E from a tip it claims
 * (`e` less the builder's own distance), so every record, record 44 included, is consistent; host-signed. */
static void px_end(const char *fund, uint32_t e)
{
    uint32_t off;
    PTIP = TIP;
    px_honest(fund);
    off = PX.p.end_height - TIP;
    PTIP = e - off;
    px_honest(fund);
    PTIP = TIP;
    CHECK(PX.p.end_height == e);
    px_seal();
}

enum {
    CF_MIN_OWN, CF_MAX_FEE, CF_MIN_LSTOCK, CF_MAX_LSTOCK, CF_MIN_MEMBERS, CF_MAX_MEMBERS, CF_A, CF_B, CF_M,
    CF_M_HOST, CF_DEADLINE, CF_WINDOW, CF_MIN_FEE, CF_ALL, CF_N
};
static const char *const CF_NAME[CF_N] = {"min_own_channel_sat", "max_tree_feerate", "min_lstock_delay",
                                          "max_lstock_delay", "min_members", "max_members", "exit.A", "exit.B",
                                          "exit.M", "exit.M_host", "funding_deadline_blocks", "end_window",
                                          "min_tree_feerate", "every field"};

/* A request that widens field f as far as it goes the loose way: for the end height's own constants, the
 * values that move record 24's upper bound past `over` blocks (core/tree's END_HIGH grows with A, B, M and
 * the funding deadline); for every other field its loosest value. */
static void cond_wide(gz_tree_conditions_t *c, int f, uint32_t over)
{
    gz_exit_consts_t x = gz_exit_signet();
    if (f != CF_ALL) memset(c, 0, sizeof *c);
    switch (f) {
    case CF_MIN_OWN: c->min_own_channel_sat = 0; break;
    case CF_MAX_FEE: c->max_tree_feerate = 1000000; break;
    case CF_MIN_LSTOCK: c->min_lstock_delay = 1; break;
    case CF_MAX_LSTOCK: c->max_lstock_delay = 0xffff; break;
    case CF_MIN_MEMBERS: c->min_members = 0; break;
    case CF_MAX_MEMBERS: c->max_members = 0xffffffffu; break;
    case CF_A: c->exit.A = x.A + over; break;
    case CF_B: c->exit.B = x.B + over; break;
    case CF_M: c->exit.M = x.M + over; break;
    case CF_M_HOST: c->exit.M_host = 0; break;
    case CF_DEADLINE: c->funding_deadline_blocks = 36 + over; break;
    case CF_WINDOW: c->end_window = 0xffffffffu; break;
    case CF_MIN_FEE: c->min_tree_feerate = 0; break;
    case CF_ALL:
        memset(c, 0, sizeof *c);
        for (int g = 0; g < CF_ALL; g++) {
            gz_tree_conditions_t one;
            cond_wide(&one, g, over);
            if (g == CF_MIN_OWN) c->min_own_channel_sat = one.min_own_channel_sat;
            if (g == CF_MAX_FEE) c->max_tree_feerate = one.max_tree_feerate;
            if (g == CF_MIN_LSTOCK) c->min_lstock_delay = one.min_lstock_delay;
            if (g == CF_MAX_LSTOCK) c->max_lstock_delay = one.max_lstock_delay;
            if (g == CF_MIN_MEMBERS) c->min_members = one.min_members;
            if (g == CF_MAX_MEMBERS) c->max_members = one.max_members;
            if (g == CF_A) c->exit.A = one.exit.A;
            if (g == CF_B) c->exit.B = one.exit.B;
            if (g == CF_M) c->exit.M = one.exit.M;
            if (g == CF_M_HOST) c->exit.M_host = one.exit.M_host;
            if (g == CF_DEADLINE) c->funding_deadline_blocks = one.funding_deadline_blocks;
            if (g == CF_WINDOW) c->end_window = one.end_window;
            if (g == CF_MIN_FEE) c->min_tree_feerate = one.min_tree_feerate;
        }
        break;
    default: break;
    }
}

/* A request narrower than the signer's own value in field f, which the honest round PX does not meet. */
static int cond_narrow(gz_tree_conditions_t *c, int f)
{
    gz_exit_consts_t x = gz_exit_signet();
    memset(c, 0, sizeof *c);
    switch (f) {
    case CF_MIN_OWN: c->min_own_channel_sat = CHAN_T1D2 + 1; return 1;
    case CF_MAX_FEE: c->max_tree_feerate = 99; return 1;
    case CF_MIN_LSTOCK: c->min_lstock_delay = GZ_TREE_LSTOCK_DEFAULT + 1; return 1;
    case CF_MAX_LSTOCK: c->max_lstock_delay = GZ_TREE_LSTOCK_DEFAULT - 1; return 1;
    case CF_MIN_MEMBERS: c->min_members = NM + 1; return 1;
    case CF_MAX_MEMBERS: c->max_members = NM - 1; return 1;
    case CF_A: c->exit.A = x.A + 200; return 1;    /* END_LOW */
    case CF_B: c->exit.B = x.B + 2000; return 1;   /* END_LOW */
    case CF_M: c->exit.M = x.M + 2000; return 1;   /* END_LOW */
    case CF_M_HOST: c->exit.M_host = GZ_EXIT_CLOSE_ANSWER_BLOCKS; return 1;   /* the close answer no longer fits */
    case CF_MIN_FEE: c->min_tree_feerate = 101; return 1;
    default: return 0;   /* the funding deadline and the end window narrow only INTERIM's checks (5.12) */
    }
}

static void cond_narrows_only(void)
{
    gz_sg_round_in_t in;
    gz_tree_conditions_t cond;
    gz_sg_round_t h = 0;
    uint32_t hi = end_high(&TA, TIP);
    /* the control: E exactly at the signer's own upper bound signs, with and without a request */
    px_end("funding W0", hi);
    in = rin(&TA, &PX, DX, TIP);
    CHECK(open_on(&M[0], &in, &h) == GZ_SG_OK);
    gz_sg_round_close(M[0].sg, h);
    memset(&cond, 0, sizeof cond);
    in.cond = &cond;
    CHECK(open_on(&M[0], &in, &h) == GZ_SG_OK);
    gz_sg_round_close(M[0].sg, h);
    /* a request narrower than the signer in each field refuses the honest round */
    for (int f = 0; f < CF_ALL; f++) {
        if (!cond_narrow(&cond, f)) continue;
        st_t b = st_of(&M[0]), a;
        gz_sg_err_t e = open_on(&M[0], &in, &h);
        a = st_of(&M[0]);
        if (e != GZ_SG_E_ROUND) printf("  narrowing %s: got %d\n", CF_NAME[f], (int)e);
        CHECK(e == GZ_SG_E_ROUND && h == 0 && st_same(&b, &a));
        if (e == GZ_SG_OK) gz_sg_round_close(M[0].sg, h);
    }
    /* one block past it, and 20,000 blocks past it: refused under the signer's own conditions, and under a
     * request that widens any one field, or every field at once (H-1: a request only narrows) */
    for (int k = 0; k < 2; k++) {
        uint32_t over = k == 0 ? 1u : 20000u;
        px_end(k == 0 ? "funding W1" : "funding W2", hi + over);
        in = rin(&TA, &PX, DX, TIP);
        REFUSED(&M[0], &in, GZ_SG_E_ROUND);
        in.cond = &cond;
        for (int f = 0; f < CF_N; f++) {
            st_t b = st_of(&M[0]), a;
            cond_wide(&cond, f, over);
            h = 0;
            gz_sg_err_t e = open_on(&M[0], &in, &h);
            a = st_of(&M[0]);
            if (e != GZ_SG_E_ROUND) printf("  widening %s by %u: got %d\n", CF_NAME[f], (unsigned)over, (int)e);
            CHECK(e == GZ_SG_E_ROUND && h == 0 && st_same(&b, &a));
            if (e == GZ_SG_OK) gz_sg_round_close(M[0].sg, h);
        }
    }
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
    CHECK(ready_as(&M[0], &TA, 1, TA.cd, PSCR[0], M[1].factory) == GZ_SG_E_KIND);   /* a ready naming another key: not signed (P-2) */
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    CHECK(ready_sign(&M[0], &TA, 1, TA.cd, PSCR[0]) == GZ_SG_OK);
    in.payout_index = M[0].sg->cfg.sweep_index_cap;    /* P-4: no pin yet; the index within the cap */
    REFUSED(&M[0], &in, GZ_SG_E_SWEEP_DEST);
    in.payout_index = PIDX;
    /* Part 1's limit (D-s1a1-9; MT-69 stays): attempt 2 opens after a restart. Safe only while nothing
     * calls these operations (part 2 wires them); piece A4 seals the records and flips this to
     * GZ_SG_E_ROUND, and no member balance goes above the cap before it (MT-69 stays). */
    CHECK(open_on(&M[0], &in, &h) == GZ_SG_OK);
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
    /* On its own, whatever the program tells it: the signer is never told how a round ended (dead, abandoned, or
     * funded and not live), so no such word frees its record. The slot dropped and added again, as a program does
     * once the lobby is over for it: attempt 2 on that output is still refused, attempt 1 is not another tree. */
    gz_sg_slot_drop(M[0].sg, TA.od);
    CHECK(sg_find(M[0].sg, TA.od) == NULL && st_of(&M[0]).recs == 1);
    party_slot(&M[0], TA.od, M[0].slot.key_index);
    CHECK(ready_sign(&M[0], &TA, 1, TA.cd, PSCR[0]) == GZ_SG_OK);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);               /* Kills sg-record-goes-with-slot */
    {
        gz_sg_round_in_t ia = rin(&TA, &PA, DA, TIP);
        CHECK(open_on(&M[0], &ia, &h) == GZ_SG_OK);   /* the refusal above is the outpoint's, nothing else's */
        gz_sg_round_close(M[0].sg, h);
    }
    prop_free(&PB);
}

/* ---- C5: the floor rises with each round accepted, and never falls (member 1) ---- */

/* One partial signature by member party p (participant k) on round handle h, item `nth` of those it shares
 * with the host alone; the host's nonce made here (the member's partial reads only that it parses). */
static gz_sg_err_t member_partial(party_t *p, uint8_t k, gz_sg_round_t h, int nth)
{
    uint8_t nn[2][66], att[64], ps[32], sk[32];
    secp256k1_keypair kp;
    secp256k1_pubkey pk;
    secp256k1_musig_secnonce sn;
    secp256k1_musig_pubnonce pn;
    uint16_t j = 0xffff;
    gz_sg_err_t e;
    for (uint16_t i = 0; i < DA->n_items && j == 0xffff; i++)
        if (DA->items[i].n_signers == 2 && DA->items[i].signers[1] == k && nth-- == 0) j = i;
    if (j == 0xffff) return GZ_SG_E_ARG;
    label32("a host nonce", sk);
    if (!secp256k1_keypair_create(ctx, &kp, sk) || !secp256k1_keypair_pub(ctx, &pk, &kp) ||
        !secp256k1_musig_nonce_gen(ctx, &sn, &pn, sk, sk, &pk, NULL, NULL, NULL) ||
        !secp256k1_musig_pubnonce_serialize(ctx, nn[0], &pn))
        return GZ_SG_E_ARG;
    e = gz_sg_nonce(p->sg, h, j, nn[1], att);
    if (e == GZ_SG_OK) e = gz_sg_partial(p->sg, h, j, (const uint8_t(*)[66])nn, 2, ps);
    memset(&sn, 0, sizeof sn);
    memset(&kp, 0, sizeof kp);
    return e;
}

static void floor_rises(void)
{
    gz_sg_round_in_t in = rin(&TA, &PA, DA, TIP + 10);
    gz_sg_round_t h = 0;
    CHECK(M[1].sg->have_floor && M[1].sg->tip_floor == TIP);
    /* opened at a higher tip and closed unsigned: the floor stays (D-s1a1-4) */
    CHECK(open_on(&M[1], &in, &h) == GZ_SG_OK);
    gz_sg_round_close(M[1].sg, h);
    CHECK(M[1].sg->tip_floor == TIP);
    /* its first partial raises the floor to the round's tip */
    CHECK(open_on(&M[1], &in, &h) == GZ_SG_OK);
    CHECK(M[1].sg->tip_floor == TIP);
    CHECK(member_partial(&M[1], 2, h, 0) == GZ_SG_OK);
    CHECK(M[1].sg->tip_floor == TIP + 10);
    gz_sg_round_close(M[1].sg, h);
    in.tip = TIP + 3;
    REFUSED(&M[1], &in, GZ_SG_E_ROUND);
    in.tip = TIP + 4;
    CHECK(open_on(&M[1], &in, &h) == GZ_SG_OK);
    CHECK(member_partial(&M[1], 2, h, 0) == GZ_SG_OK);   /* signed at a lower tip: never lowered */
    gz_sg_round_close(M[1].sg, h);
    CHECK(M[1].sg->tip_floor == TIP + 10);
}

/* ---- row 170 (option (c)): the signer's own context and its illegal-argument callback ---- */

/* The program's callback (option (b), program/main.c): report and return. */
static uint32_t PROGRAM_ILLEGAL;
static void program_illegal(const char *msg, void *data)
{
    (void)msg;
    (void)data;
    PROGRAM_ILLEGAL++;
}

/* The host's nonce for member 0's item j, made here (the member's partial reads only that it parses), in
 * nn[0]; the member's own in nn[1] from gz_sg_nonce. */
static gz_sg_err_t member_partial_nonce(party_t *p, gz_sg_round_t h, uint16_t j, uint8_t own[66])
{
    uint8_t att[64];
    return gz_sg_nonce(p->sg, h, j, own, att);
}

static gz_sg_err_t member_partial_sign(party_t *p, gz_sg_round_t h, uint16_t j, const uint8_t own[66])
{
    uint8_t nn[2][66], ps[32], sk[32];
    secp256k1_keypair kp;
    secp256k1_pubkey pk;
    secp256k1_musig_secnonce sn;
    secp256k1_musig_pubnonce pn;
    gz_sg_err_t e = GZ_SG_E_ARG;
    label32("a host nonce", sk);
    if (secp256k1_keypair_create(ctx, &kp, sk) && secp256k1_keypair_pub(ctx, &pk, &kp) &&
        secp256k1_musig_nonce_gen(ctx, &sn, &pn, sk, sk, &pk, NULL, NULL, NULL) &&
        secp256k1_musig_pubnonce_serialize(ctx, nn[0], &pn)) {
        memcpy(nn[1], own, 66);
        e = gz_sg_partial(p->sg, h, j, (const uint8_t(*)[66])nn, 2, ps);
    }
    memset(&sn, 0, sizeof sn);
    memset(&kp, 0, sizeof kp);
    return e;
}

static void row_170(void)
{
    gz_sg_round_in_t in = rin(&TA, &PA, DA, TIP);
    gz_sg_round_t h0 = 0, h1 = 0;
    uint8_t nonces[2][66], att[64], ps[32];
    uint32_t c0;
    uint16_t j = 0xffff, j2 = 0xffff;
    /* R170-1 (signer-process.md 9): an all-zero session, key-aggregation cache and secret nonce passed to
     * musig_partial_sign returns 0 with exactly one callback and no abort, and writes no signature: on a
     * context with the program's callback (option (b): report and return), and on the signer's own, which
     * is not the caller's */
    CHECK(M[0].sg->cfg.secp != ctx);
    c0 = gz_sg_illegal_callbacks(M[0].sg);
    CHECK(c0 == 0);
    for (int on_signer = 0; on_signer < 2; on_signer++) {
        secp256k1_context *pc = on_signer ? NULL : secp256k1_context_create(SECP256K1_CONTEXT_NONE);
        const secp256k1_context *use = on_signer ? M[0].sg->cfg.secp : pc;
        secp256k1_musig_session session;
        secp256k1_musig_keyagg_cache cache;
        secp256k1_musig_secnonce sec;
        secp256k1_musig_partial_sig out;
        secp256k1_keypair kp;
        static const secp256k1_musig_partial_sig zero;
        uint8_t sk[32];
        uint32_t before = on_signer ? gz_sg_illegal_callbacks(M[0].sg) : 0;
        if (pc) secp256k1_context_set_illegal_callback(pc, program_illegal, NULL);
        PROGRAM_ILLEGAL = 0;
        label32("R170-1", sk);
        CHECK(secp256k1_keypair_create(ctx, &kp, sk));
        memset(&session, 0, sizeof session);
        memset(&cache, 0, sizeof cache);
        memset(&sec, 0, sizeof sec);
        memset(&out, 0, sizeof out);
        CHECK(secp256k1_musig_partial_sign(use, &out, &sec, &kp, &cache, &session) == 0);
        CHECK(memcmp(&out, &zero, sizeof out) == 0);
        if (on_signer) CHECK(gz_sg_illegal_callbacks(M[0].sg) == before + 1 && PROGRAM_ILLEGAL == 0);
        else CHECK(PROGRAM_ILLEGAL == 1);
        if (pc) secp256k1_context_destroy(pc);
        memset(&kp, 0, sizeof kp);
    }
    /* R170-2: an ARG_CHECK inside a partial signature that would else return: the partial is refused */
    for (uint16_t k = 0; k < DA->n_items; k++)
        if (DA->items[k].n_signers == 2 && DA->items[k].signers[1] == 1) {
            if (j == 0xffff) j = k;
            else if (j2 == 0xffff) j2 = k;
        }
    CHECK(j != 0xffff && j2 != 0xffff);
    if (j == 0xffff || j2 == 0xffff) return;
    CHECK(open_on(&H, &in, &h0) == GZ_SG_OK && open_on(&M[0], &in, &h1) == GZ_SG_OK);
    CHECK(gz_sg_nonce(H.sg, h0, j, nonces[0], att) == GZ_SG_OK && gz_sg_nonce(M[0].sg, h1, j, nonces[1], att) == GZ_SG_OK);
    c0 = gz_sg_illegal_callbacks(M[0].sg);
    M[0].sg->test_poison_partial = 1;
    memset(ps, 0xff, sizeof ps);
    CHECK(gz_sg_partial(M[0].sg, h1, j, (const uint8_t(*)[66])nonces, 2, ps) == GZ_SG_E_INTERNAL);
    for (size_t i = 0; i < 32; i++) CHECK(ps[i] == 0);
    CHECK(gz_sg_illegal_callbacks(M[0].sg) == c0 + 1);
    CHECK(gz_sg_partial(M[0].sg, h1, j, (const uint8_t(*)[66])nonces, 2, ps) == GZ_SG_E_NONCE);   /* used up */
    CHECK(gz_sg_illegal_callbacks(M[0].sg) == c0 + 1);
    gz_sg_round_close(H.sg, h0);
    gz_sg_round_close(M[0].sg, h1);
    /* R170-2, the flag alone: one callback in a call whose 0 nothing reads, at the last step of round_open,
     * gz_sg_nonce and gz_sg_partial, while every call the operation looks at says yes. Each is refused with
     * GZ_SG_E_INTERNAL, its outputs zeroed and its secret nonce gone; the next request starts clean. */
    c0 = gz_sg_illegal_callbacks(M[0].sg);
    M[0].sg->test_illegal_at = SG_AT_OPEN;
    REFUSED(&M[0], &in, GZ_SG_E_INTERNAL);
    CHECK(gz_sg_illegal_callbacks(M[0].sg) == c0 + 1);
    CHECK(open_on(&H, &in, &h0) == GZ_SG_OK && open_on(&M[0], &in, &h1) == GZ_SG_OK);   /* the flag reset */
    CHECK(member_partial_nonce(&M[0], h1, j2, nonces[1]) == GZ_SG_OK);
    {
        sg_round_t *rd = NULL;
        sg_ritem_t *x = NULL;
        static const secp256k1_musig_secnonce zsec;
        uint8_t pn[66], at[64];
        for (size_t i = 0; i < GZ_SG_ROUNDS; i++)
            if (M[0].sg->rounds[i].used && M[0].sg->rounds[i].handle == h1) rd = &M[0].sg->rounds[i];
        for (uint32_t k = 0; rd && k < rd->n; k++)
            if (M[0].sg->ritems[rd->first + k].index == j) x = &M[0].sg->ritems[rd->first + k];
        CHECK(x != NULL);
        if (!x) return;
        c0 = gz_sg_illegal_callbacks(M[0].sg);
        M[0].sg->test_illegal_at = SG_AT_NONCE;
        memset(pn, 0xff, sizeof pn);
        memset(at, 0xff, sizeof at);
        CHECK(gz_sg_nonce(M[0].sg, h1, j, pn, at) == GZ_SG_E_INTERNAL);
        for (size_t i = 0; i < 66; i++) CHECK(pn[i] == 0);
        for (size_t i = 0; i < 64; i++) CHECK(at[i] == 0);
        CHECK(memcmp(&x->sec, &zsec, sizeof zsec) == 0 && x->state == SG_RI_NONE);
        CHECK(gz_sg_illegal_callbacks(M[0].sg) == c0 + 1);
        /* the next request starts clean, with the flag still set: a fresh nonce for j; then, with a stale flag
         * left set by hand (white box), item j2's partial */
        CHECK(gz_sg_nonce(M[0].sg, h1, j, pn, at) == GZ_SG_OK);
        M[0].sg->illegal_flag = 1;
        CHECK(member_partial_sign(&M[0], h1, j2, nonces[1]) == GZ_SG_OK);
        CHECK(gz_sg_nonce(H.sg, h0, j, nonces[0], att) == GZ_SG_OK);
        memcpy(nonces[1], pn, 66);
        c0 = gz_sg_illegal_callbacks(M[0].sg);
        M[0].sg->test_illegal_at = SG_AT_PARTIAL;
        memset(ps, 0xff, sizeof ps);
        CHECK(gz_sg_partial(M[0].sg, h1, j, (const uint8_t(*)[66])nonces, 2, ps) == GZ_SG_E_INTERNAL);
        for (size_t i = 0; i < 32; i++) CHECK(ps[i] == 0);
        CHECK(gz_sg_illegal_callbacks(M[0].sg) == c0 + 1);
        CHECK(memcmp(&x->sec, &zsec, sizeof zsec) == 0);
        CHECK(gz_sg_partial(M[0].sg, h1, j, (const uint8_t(*)[66])nonces, 2, ps) == GZ_SG_E_NONCE);   /* used up */
    }
    gz_sg_round_close(H.sg, h0);
    gz_sg_round_close(M[0].sg, h1);
    CHECK(open_on(&M[0], &in, &h1) == GZ_SG_OK);   /* round_open starts clean too */
    gz_sg_round_close(M[0].sg, h1);
    CHECK(gz_sg_illegal_callbacks(M[0].sg) == c0 + 1);
}

/* ---- RC1-L1 (review of #316): an honest INTERIM round, and the two conditions that narrow only INTERIM's
 * checks (the end window and the funding deadline, 5.12). INTERIM [MILESTONE-ONLY]: the first milestone's
 * advanceless tree, replaced by design 2 in the real 1.0 (docs/MILESTONE-TEMPORARY.md). ---- */

static terms_t TI;
static prop_t PI;
static gz_sign_def_t *DI;
static gz_sg_round_t HI[NM + 1];

/* An INTERIM proposal of terms `t` (term 40 absent), as the node's host builds one (core/node/signslot.c
 * sg_begin and sg_tree): spare rule 0, one tier of every tree node, no payouts; E = `tip` + lifetime +
 * wind-down + `e_off`; its funding input named by `fund`; host random `rid`. Bound and host-signed. */
static void prop_interim(prop_t *P, const terms_t *t, uint32_t tip, int32_t e_off, const char *fund, const char *rid)
{
    gz_tree_params_t prm;
    gz_tree_build_in_t bi;
    uint8_t keys[NM][33], internal[32], q[32], prev[32];
    size_t i = 0;
    if (!P->tree && !(P->tree = calloc(1, sizeof *P->tree))) abort();
    if (!P->pay && !(P->pay = calloc(1, sizeof *P->pay))) abort();
    memset(P->pay, 0, sizeof *P->pay);
    memset(&P->p, 0, sizeof P->p);
    memcpy(P->parts[0].factory_key, H.factory, 33);
    memcpy(P->parts[0].contribution_key, HPUB, 33);
    for (uint32_t k = 0; k < NM; k++) {
        memcpy(P->parts[k + 1].factory_key, M[k].factory, 33);
        memcpy(P->parts[k + 1].contribution_key, M[k].contribution, 33);
        memcpy(keys[k], M[k].factory, 33);
    }
    CHECK(gz_tree_params_rule(&t->o, NM, GZ_TREE_PROFILE_INTERIM, GZ_TREE_SPARE_RULE_0, &prm) == GZ_TREE_P_OK);
    if (!CR.agg_tweak(CR.ctx, H.factory, (const uint8_t(*)[33])keys, NM, NULL, internal, q)) abort();
    P->p.funding_script[0] = 0x51;
    P->p.funding_script[1] = 0x20;
    memcpy(P->p.funding_script + 2, q, 32);
    P->p.funding_script_len = 34;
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
    P->p.nonces_due_ms = 30000;
    P->p.sigs_due_ms = 30000;
    P->p.n_tiers = 1;
    P->p.end_height = (uint32_t)((int64_t)tip + t->o.lifetime_blocks + t->o.winddown_blocks + e_off);
    P->p.tree_anchors = 1;
    P->p.tree_feerate = prm.tree_feerate;
    P->p.lstock_delay = GZ_TREE_LSTOCK_DEFAULT;
    P->p.fixed_levels = prm.D;
    P->p.k = 1;
    P->p.layer_step = GZ_TREE_SLICE1_STEP;
    P->p.layer_states = GZ_TREE_SLICE1_STATES;
    memset(&bi, 0, sizeof bi);
    bi.profile = GZ_TREE_PROFILE_INTERIM;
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
    CHECK(gz_tree_build(&bi, &CR, P->tree) == GZ_TREE_B_OK);
    P->p.tier_sizes[0] = P->tree->n_nodes;   /* C6: one tier, every tree transaction */
    label32(rid, P->host_random);
    prop_bind(P, t);
    gz_tree_round_id(P->tree, t->o.chain, t->o.host_key, t->od, t->cd, P->p.funding_txid, P->p.funding_vout,
                     P->p.funding_amount, P->parts, NM + 1, P->host_random, P->round_id);
    prop_sign_host(P, t, &H);
}

/* Every party's slot of lobby I (its own pair), and each member's ready of it (no payout script: INTERIM). */
static void interim_world(void)
{
    terms_make(&TI, HPUB, 0, "lobby I", &HKP, 1);   /* term 40 absent: INTERIM */
    CHECK(gz_tree_member_profile(&TI.o) == GZ_TREE_PROFILE_INTERIM);
    party_slot(&H, TI.od, 40);
    for (uint32_t i = 0; i < NM; i++) party_slot(&M[i], TI.od, 2 * i + 41);
    for (uint32_t i = 0; i < NM; i++) CHECK(ready_sign(&M[i], &TI, 1, TI.cd, NULL) == GZ_SG_OK);
    DI = calloc(1, sizeof *DI);
    if (!DI) abort();
}

/* The tip every member may open at now: the highest floor an earlier round raised (C5). */
static uint32_t interim_tip(void)
{
    uint32_t tip = TIP;
    for (uint32_t i = 0; i < NM; i++)
        if (M[i].sg->have_floor && M[i].sg->tip_floor > tip) tip = M[i].sg->tip_floor;
    return tip;
}

static void interim_round(void)
{
    uint32_t tip;
    gz_sg_round_in_t in;
    gz_tree_conditions_t cond;
    gz_sg_round_t h = 0;
    uint16_t j, good = 0;
    interim_world();
    tip = interim_tip();
    /* the honest round: E three blocks after the expected end (inside the signer's window of 6), opened on
     * every party and every item signed through the signer operations alone */
    prop_interim(&PI, &TI, tip, 3, "funding I", "RI");
    def_make(DI, &TI, &PI);
    CHECK(DI->n_items == PI.tree->n_nodes && !DI->design2);
    in = rin(&TI, &PI, DI, tip);
    for (uint8_t k = 0; k <= NM; k++) {
        gz_sg_err_t e = open_on(party_at(k), &in, &HI[k]);
        if (e != GZ_SG_OK) printf("  interim open on party %u: %d\n", (unsigned)k, (int)e);
        CHECK(e == GZ_SG_OK && HI[k] != 0);
    }
    for (j = 0; j < DI->n_items; j++) good += (uint16_t)sign_item(DI, PI.round_id, HI, j);
    CHECK(good == DI->n_items && good > 0);
    for (uint8_t k = 0; k <= NM; k++) gz_sg_round_close(party_at(k)->sg, HI[k]);
    /* the same round again, with a request equal to the signer's own conditions: the control. (A request's
     * zero end window is the narrowest one, not "none": under INTERIM it refuses every E but the expected.) */
    cond_defaults(&cond);
    in.cond = &cond;
    CHECK(open_on(&M[0], &in, &h) == GZ_SG_OK);
    gz_sg_round_close(M[0].sg, h);
    /* sg-cond-window: a request's end window below E's distance from the expected end refuses the round */
    cond.end_window = 2;
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    cond.end_window = 3;                       /* exactly its distance: signs */
    CHECK(open_on(&M[0], &in, &h) == GZ_SG_OK);
    gz_sg_round_close(M[0].sg, h);
    /* sg-cond-deadline: a later funding deadline than the signer's own leaves no time to exit by E */
    cond_defaults(&cond);
    cond.funding_deadline_blocks = TI.o.lifetime_blocks + TI.o.winddown_blocks;
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    cond.funding_deadline_blocks = 1;          /* an earlier one does not loosen: still the signer's own */
    CHECK(open_on(&M[0], &in, &h) == GZ_SG_OK);
    gz_sg_round_close(M[0].sg, h);
    /* H-1 on INTERIM: E seven blocks off is refused under the signer's own window, and a request that widens
     * the window (or moves the deadline earlier) does not let it through */
    prop_interim(&PX, &TI, tip, 7, "funding I7", "RI7");
    def_make(DX, &TI, &PX);
    in = rin(&TI, &PX, DX, tip);
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    cond_defaults(&cond);
    cond.end_window = 0xffffffffu;
    cond.funding_deadline_blocks = 0;
    in.cond = &cond;
    REFUSED(&M[0], &in, GZ_SG_E_ROUND);
    free(DI);
    prop_free(&PI);
}

#ifdef GZ_AX_TEST_DROP
/* spec/safety-rule.md 3b and 3b.1 (review b H-1): the register compiled without AX-9, the distribution (ctest
 * ax_drop_signer_9, a test build only). The honest design-2 round every party opens in the full build
 * (honest_outcome) holds the distribution as an item, so every party refuses to open it, for the family, and holds
 * no round; an INTERIM round, which has no distribution, still opens and signs (interim_round). */
static void ax_drop9(void)
{
    gz_sg_round_in_t in = rin(&TA, &PA, DA, TIP);
    CHECK(DA->design2 && DA->n_items > PA.tree->n_nodes);
    for (uint32_t i = 0; i < NM; i++) CHECK(ready_sign(&M[i], &TA, 1, TA.cd, PSCR[i]) == GZ_SG_OK);
    for (uint8_t k = 0; k <= NM; k++) {
        /* the design-2 round refused for AX-9. Kills ax-gate-distribution and ax-gate-distribution-profile
         * (signer/tests/mutants.d/lblexc.txt). */
        REFUSED(party_at(k), &in, GZ_SG_E_AX_FAMILY);
        for (size_t r = 0; r < GZ_SG_ROUNDS; r++) CHECK(!party_at(k)->sg->rounds[r].used);
    }
}
#endif

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    gz_tree_secp_crypto(ctx, &CR);
    world();
#ifdef GZ_AX_TEST_DROP
    RUN_COUNTED(ax_drop9);
    RUN_COUNTED(interim_round);
    for (uint32_t i = 0; i < NM; i++) party_free(&M[i]);
    party_free(&H);
    prop_free(&PA);
    prop_free(&PX);
    free(DA);
    free(DX);
    secp256k1_context_destroy(ctx);
    return check_done();
#endif
    RUN_COUNTED(honest_outcome);
    RUN_COUNTED(round_ack);
    RUN_COUNTED(replay);
    RUN_COUNTED(creation_checks);
    RUN_COUNTED(ax_round_content);
    RUN_COUNTED(purposes);
    RUN_COUNTED(member_inputs);
    RUN_COUNTED(tip_ceiling);
    RUN_COUNTED(cond_narrows_only);
    RUN_COUNTED(host_steps);
    RUN_COUNTED(row_170);
    RUN_COUNTED(one_tree_per_outpoint);
#ifdef GZ_SOLO_TEST_BUILD
    RUN_COUNTED(solo_round);      /* before the tip floor rises, and while every party still holds lobby A's slot */
#endif
    RUN_COUNTED(floor_rises);
    RUN_COUNTED(claim_delay_round);
    RUN_COUNTED(interim_round);   /* last: it moves every party's slot to lobby I */
    for (uint32_t i = 0; i < NM; i++) party_free(&M[i]);
    party_free(&H);
    prop_free(&PA);
    prop_free(&PX);
    free(DA);
    free(DX);
    secp256k1_context_destroy(ctx);
    return check_done();
}

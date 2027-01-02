/* The signer's tree hold for both roles (SL2-B9 piece B9-3;
 * docs/notes/d2-open.md 7, TH-1 to TH-6; test T4 at the signer; C569 (b),
 * register row 591). Built on tentative owner decisions (2026-12-07); to be
 * compared with the owner's final answers.
 *
 * A design-2 creation round for four members: T1's terms with tree_design 2,
 * signed by the host signer's long-term key; the proposal built by core/tree's
 * host builder (gz_tree_d2_propose) and signed by the host signer (record
 * 240). The host and each member signer hold the tree from the bytes alone;
 * the test's own core/tree build is the reference for every txid and amount.
 * Then each TH refusal, a restart, and a host and a member signer in two
 * processes that exchange only bytes. White box: the hold is read in the
 * signer's state. */
#include "internal.h"
#include "gazpacho/channel.h"
#include "gazpacho/round_msg.h"
#include "gazpacho/tree_import.h"
#ifdef GZ_SWEEP_TEST_HOOK
#include "gazpacho/wallet_sweep.h"
#include "standin_hold.h"
#endif
#include "check.h"

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

/* The test builds' own copy of the signer (GZ_SOLO_TEST_BUILD; the twin test_signer_hold_solocopy) holds a solo
 * tree by its builder version, 3 (hold.c's GZ_SG_SOLO_HOLD): it runs RS-6 where the library people install runs
 * the order rule. */
#if defined(GZ_SOLO_TEST_BUILD) || GZ_SG_SOLO_HOLD
#define T_HOLDS_SOLO 1
#else
#define T_HOLDS_SOLO 0
#endif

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
    snprintf(buf, sizeof buf, "gazpacho/hold-test/%s", label);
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
    c.network = GZW_NET_REGTEST;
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
    CHECK(gz_tree_d2_propose(&h, &P->p) == GZ_D2H_OK);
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
    if (!P->hdr || !P->rec_len) abort();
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

static gz_sg_hold_in_t hold_in(const terms_t *t, const prop_t *P, const uint8_t *signed_rid)
{
    gz_sg_hold_in_t in;
    memset(&in, 0, sizeof in);
    in.propose = P->msg;
    in.propose_len = P->msg_len;
    in.outer = t->ob;
    in.outer_len = t->on;
    in.outer_sig = t->osig;
    in.current = t->cb;
    in.current_len = t->cn;
    in.current_sig = t->csig;
    in.signed_round_id = signed_rid ? signed_rid : P->round_id;
    in.payout_index = PIDX;
    return in;
}

static gz_sg_err_t hold(party_t *p, const terms_t *t, const prop_t *P, const uint8_t *signed_rid)
{
    gz_sg_hold_in_t in = hold_in(t, P, signed_rid);
    return gz_sg_tree_hold(p->sg, &p->slot, &in);
}

static const sg_hold_t *held(const party_t *p)
{
    for (size_t i = 0; i < SG_HOLD_MAX; i++)
        if (p->sg->holds[i].used && memcmp(p->sg->holds[i].slot.scope, p->slot.scope, 32) == 0) return &p->sg->holds[i];
    return NULL;
}

/* Bind member m's channel (from 0) of tree `t` on signer `p`, the other
 * side's factory key `other`, the bind's member field `member`, the kickoff
 * and leaf as the node would hand them (`leaf` NULL: the tree's own). */
static const uint8_t *BIND_SPK;   /* the payout_script of the next bind_on (NULL: none), 34 bytes */

static gz_sg_err_t bind_on(party_t *p, uint32_t c, const uint8_t other[33], const gz_tree_t *t, uint32_t m, uint32_t member,
                           const uint8_t *leaf, size_t leaf_len, gz_sg_ch_t *h, uint8_t txid[32], uint64_t *amount)
{
    gz_sg_ch_bind_t b;
    uint16_t s = t->leaf_state[m];
    int16_t k = t->node[s].parent;
    memset(&b, 0, sizeof b);
    b.c = c;
    memcpy(b.other_factory, other, 33);
    b.kickoff = t->node[k].tx;
    b.kickoff_len = t->node[k].tx_len;
    b.leaf = leaf ? leaf : t->node[s].tx;
    b.leaf_len = leaf ? leaf_len : t->node[s].tx_len;
    b.incarnation = 1;
    b.own_completed = b.other_signed = GZ_SG_CH_NONE;
    b.member = member;
    b.payout_script = BIND_SPK;
    b.payout_len = BIND_SPK ? 34 : 0;
    *h = 0;
    {
        /* B9-4 (d2-open.md 4.1): the node records c for the scope before any key of c */
        gz_sg_err_t e = gz_sg_ch_index(p->sg, &p->slot, c);
        if (e != GZ_SG_OK) return e;
    }
    return gz_sg_ch_bind(p->sg, &p->slot, &b, h, txid, amount);
}

/* ---- the world: terms A, its proposal PA (round "R1"), a host and four members ---- */

static party_t H, M[NM];
static terms_t TA;
static prop_t PA;
static secp256k1_keypair HKP;   /* the host signer's long-term key, read in its state (white box) */
static uint8_t HPUB[33];

static void member_keys(uint8_t mf[NM][33], uint8_t mc[NM][33])
{
    for (uint32_t i = 0; i < NM; i++) {
        memcpy(mf[i], M[i].factory, 33);
        memcpy(mc[i], M[i].contribution, 33);
    }
}

static void world(void)
{
    uint8_t mf[NM][33], mc[NM][33];
    party_init(&H, GZ_SG_ROLE_HOST, "host");
    CHECK(gz_sg_host_pub(H.sg, HPUB) == GZ_SG_OK);
    CHECK(sg_host_longterm(H.sg, &HKP, HPUB) == GZ_SG_OK);
    terms_make(&TA, HPUB, 2, "lobby A", &HKP, 1);
    party_slot(&H, TA.od, 0);
    for (uint32_t i = 0; i < NM; i++) {
        char l[32];
        snprintf(l, sizeof l, "member %u", i);
        party_init(&M[i], GZ_SG_ROLE_MEMBER, l);
        party_slot(&M[i], TA.od, 2 * i + 1);
    }
    for (uint32_t i = 0; i < NM; i++) CHECK(sg_receive_script(M[i].sg, PIDX, PSCR[i]) == GZ_SG_OK);
    member_keys(mf, mc);
    prop_build(&PA, &TA, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding A", "R1");
    prop_sign_host(&PA, &TA, &H);
}

/* ---- the outcome: every party holds the same tree, the reference's ---- */

static void hold_outcome(void)
{
    const gz_tree_t *T = PA.tree;
    party_t *all[NM + 1];
    all[0] = &H;
    for (uint32_t i = 0; i < NM; i++) all[i + 1] = &M[i];
    CHECK(PA.p.funding_amount == FUNDING_T1D2);
    for (uint32_t a = 0; a <= NM; a++) {
        const sg_hold_t *h;
        CHECK(hold(all[a], &TA, &PA, NULL) == GZ_SG_OK);
        h = held(all[a]);
        CHECK(h != NULL);
        if (!h) continue;
        CHECK(memcmp(h->round_id, PA.round_id, 32) == 0);
        CHECK(h->n_members == NM && h->n_nodes == T->n_nodes && h->n_payouts == PA.pay->n);
        CHECK(h->own == a);   /* the host 0; member i at participant position i + 1 */
        CHECK(memcmp(h->host_f, H.factory, 33) == 0);
        for (uint32_t i = 0; i < T->n_nodes; i++) CHECK(memcmp(h->tree_txid[i], T->node[i].txid, 32) == 0);
        for (uint32_t j = 0; j < PA.pay->n; j++) CHECK(memcmp(h->payout_txid[j], PA.payout_txid[j], 32) == 0);
        for (uint32_t m = 0; m < NM; m++) {
            uint16_t s = T->leaf_state[m];
            CHECK(memcmp(h->leaf[m], T->node[s].txid, 32) == 0);
            CHECK(memcmp(h->kickoff[m], T->node[T->node[s].parent].txid, 32) == 0);
            CHECK(memcmp(h->member_f[m], M[m].factory, 33) == 0);
        }
    }
    /* each channel is 100,253 sat on leaf output 0, spendable only by the 2-of-2 of the host and its member */
    for (uint32_t m = 0; m < NM; m++) {
        const gz_tree_node_t *s = &T->node[T->leaf_state[m]];
        uint8_t spk[34];
        CHECK(s->out_amount[0] == CHAN_T1D2);
        CHECK(gz_ch_funding_script(ctx, H.factory, M[m].factory, spk) == GZ_CH_OK);
        CHECK(s->out_script_len[0] == 34 && memcmp(s->out_script[0], spk, 34) == 0);
        for (uint32_t o = 0; o < NM; o++) {
            uint8_t spo[34];
            if (o == m) continue;
            CHECK(gz_ch_funding_script(ctx, H.factory, M[o].factory, spo) == GZ_CH_OK && memcmp(spo, spk, 34) != 0);
        }
    }
}

static void bind_outcome(void)
{
    const gz_tree_t *T = PA.tree;
    for (uint32_t m = 0; m < NM; m++) {
        gz_sg_ch_t hm, hh;
        uint8_t tm[32], th[32];
        uint64_t am = 0, ah = 0;
        const uint8_t *leaf_txid = T->node[T->leaf_state[m]].txid;
        /* the member binds its own leaf: the channel's outpoint is the leaf's output 0, 100,253 sat */
        CHECK(bind_on(&M[m], 1, H.factory, T, m, 0, NULL, 0, &hm, tm, &am) == GZ_SG_OK && hm != 0);
        CHECK(memcmp(tm, leaf_txid, 32) == 0 && am == CHAN_T1D2);
        /* the host binds the same channel, naming member m + 1 */
        CHECK(bind_on(&H, 10 + m, M[m].factory, T, m, m + 1, NULL, 0, &hh, th, &ah) == GZ_SG_OK && hh != 0);
        CHECK(memcmp(th, leaf_txid, 32) == 0 && ah == CHAN_T1D2);
        /* no other member can bind it: its leaf is not 2-of-2 of their key */
        {
            uint32_t o = (m + 1) % NM;
            gz_sg_ch_t x;
            uint8_t tx[32];
            uint64_t ax = 0;
            CHECK(bind_on(&M[o], 20, H.factory, T, m, 0, NULL, 0, &x, tx, &ax) != GZ_SG_OK && x == 0 && ax == 0);
        }
    }
}

/* ---- T4: the refusals ---- */

static int bound(const party_t *p)
{
    int n = 0;
    for (size_t i = 0; i < GZ_SG_CH_MAX; i++) n += p->sg->chans[i].used != 0;
    return n;
}

static void no_hold_no_bind(void)
{
    party_t m0, h0;
    gz_sg_ch_t x;
    uint8_t txid[32], zero[32] = {0};
    uint64_t a = 1;
    /* member 0 restarted with its saved proposal withheld (a test fault): no hold, no bind */
    party_init(&m0, GZ_SG_ROLE_MEMBER, "member 0");
    party_slot(&m0, TA.od, 1);
    CHECK(memcmp(m0.factory, M[0].factory, 33) == 0);
    CHECK(bind_on(&m0, 1, H.factory, PA.tree, 0, 0, NULL, 0, &x, txid, &a) == GZ_SG_E_HOLD);
    CHECK(x == 0 && a == 0 && memcmp(txid, zero, 32) == 0 && bound(&m0) == 0);
    {
        uint8_t pub[66];
        CHECK(gz_sg_ch_vnonce(m0.sg, x, 0, pub) == GZ_SG_E_ARG);   /* nothing to sign with */
    }
    /* with the proposal handed back at the start (TH-3), it binds only through the rebuilt hold: T1's txid */
    CHECK(hold(&m0, &TA, &PA, NULL) == GZ_SG_OK);
    CHECK(bind_on(&m0, 1, H.factory, PA.tree, 0, 0, NULL, 0, &x, txid, &a) == GZ_SG_OK && x != 0);
    CHECK(memcmp(txid, PA.tree->node[PA.tree->leaf_state[0]].txid, 32) == 0 && a == CHAN_T1D2);
    party_free(&m0);
    /* the host restarted the same way */
    party_init(&h0, GZ_SG_ROLE_HOST, "host");
    party_slot(&h0, TA.od, 0);
    CHECK(bind_on(&h0, 10, M[0].factory, PA.tree, 0, 1, NULL, 0, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);
    CHECK(hold(&h0, &TA, &PA, NULL) == GZ_SG_OK);
    CHECK(bind_on(&h0, 10, M[0].factory, PA.tree, 0, 1, NULL, 0, &x, txid, &a) == GZ_SG_OK && a == CHAN_T1D2);
    party_free(&h0);
}

/* A fresh member 0 holding PA, nothing bound. */
static void fresh_m0(party_t *m0)
{
    party_init(m0, GZ_SG_ROLE_MEMBER, "member 0");
    party_slot(m0, TA.od, 1);
    CHECK(hold(m0, &TA, &PA, NULL) == GZ_SG_OK);
}

/* B9-4 (d2-open.md 4.1): a bind needs its c recorded for the bind's own
 * scope; a c of another lobby binds nothing, even through a valid hold. */
static void index_binds(void)
{
    party_t m0;
    gz_sg_slot_t other;
    gz_sg_ch_bind_t b;
    gz_sg_ch_t x = 0;
    uint8_t txid[32], zero[32] = {0}, cp[33], fp[33];
    uint64_t a = 1;
    const gz_tree_t *T = PA.tree;
    uint16_t s = T->leaf_state[0];
    fresh_m0(&m0);
    memset(&other, 0, sizeof other);
    memset(other.scope, 0x5B, 32);   /* a second lobby of the same signer */
    other.key_index = 41;
    CHECK(gz_sg_slot_add(m0.sg, &other, cp, fp) == GZ_SG_OK);
    memset(&b, 0, sizeof b);
    b.c = 7;
    memcpy(b.other_factory, H.factory, 33);
    b.kickoff = T->node[T->node[s].parent].tx;
    b.kickoff_len = T->node[T->node[s].parent].tx_len;
    b.leaf = T->node[s].tx;
    b.leaf_len = T->node[s].tx_len;
    b.incarnation = 1;
    b.own_completed = b.other_signed = GZ_SG_CH_NONE;
    /* c never recorded: refused, nothing bound, nothing derived */
    CHECK(gz_sg_ch_bind(m0.sg, &m0.slot, &b, &x, txid, &a) == GZ_SG_E_INDEX);
    CHECK(x == 0 && a == 0 && memcmp(txid, zero, 32) == 0 && bound(&m0) == 0);
    /* c recorded for the other lobby: still refused, and this lobby cannot take it */
    CHECK(gz_sg_ch_index(m0.sg, &other, 7) == GZ_SG_OK);
    a = 1;
    CHECK(gz_sg_ch_bind(m0.sg, &m0.slot, &b, &x, txid, &a) == GZ_SG_E_INDEX && x == 0 && a == 0 && bound(&m0) == 0);
    CHECK(gz_sg_ch_index(m0.sg, &m0.slot, 7) == GZ_SG_E_INDEX);
    CHECK(gz_sg_ch_bind(m0.sg, &m0.slot, &b, &x, txid, &a) == GZ_SG_E_INDEX && bound(&m0) == 0);
    /* a fresh c recorded for its own lobby: the bind goes through, on T1's leaf at 100,253 sat */
    b.c = 8;
    CHECK(gz_sg_ch_index(m0.sg, &m0.slot, 8) == GZ_SG_OK);
    CHECK(gz_sg_ch_bind(m0.sg, &m0.slot, &b, &x, txid, &a) == GZ_SG_OK && x != 0 && bound(&m0) == 1);
    CHECK(memcmp(txid, T->node[s].txid, 32) == 0 && a == CHAN_T1D2);
    party_free(&m0);
}

static void binds_outside_the_hold(void)
{
    party_t m0, h0;
    prop_t PB;
    uint8_t mf[NM][33], mc[NM][33], txid[32], leaf[GZ_TREE_MAX_TX];
    gz_sg_ch_t x;
    uint64_t a = 0;
    const gz_tree_node_t *own = &PA.tree->node[PA.tree->leaf_state[0]];
    memset(&PB, 0, sizeof PB);
    member_keys(mf, mc);
    /* the same lobby and keys on another funding outpoint: another tree, every leaf of the same keys */
    prop_build(&PB, &TA, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding B", "R2");
    prop_sign_host(&PB, &TA, &H);
    CHECK(memcmp(PB.p.funding_txid, PA.p.funding_txid, 32) != 0);
    fresh_m0(&m0);
    party_init(&h0, GZ_SG_ROLE_HOST, "host");
    party_slot(&h0, TA.od, 0);
    CHECK(hold(&h0, &TA, &PA, NULL) == GZ_SG_OK);
    /* a leaf of another tree: refused on both sides, nothing bound */
    CHECK(bind_on(&m0, 1, H.factory, PB.tree, 0, 0, NULL, 0, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);
    CHECK(bind_on(&h0, 10, M[0].factory, PB.tree, 0, 1, NULL, 0, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);
    /* a leaf the node forged on the held kickoff (same key, 1,000 sat more): refused */
    memcpy(leaf, own->tx, own->tx_len);
    {
        uint64_t v = 0;
        for (int i = 0; i < 8; i++) v |= (uint64_t)leaf[47 + i] << (8 * i);   /* output 0's value */
        CHECK(v == CHAN_T1D2);
        le64(leaf + 47, v + 1000);
    }
    CHECK(bind_on(&m0, 1, H.factory, PA.tree, 0, 0, leaf, own->tx_len, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);
    CHECK(bind_on(&h0, 10, M[0].factory, PA.tree, 0, 1, leaf, own->tx_len, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);
    /* the host naming another member for member 2's channel, or none: refused */
    CHECK(bind_on(&h0, 11, M[1].factory, PA.tree, 1, 3, NULL, 0, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);
    CHECK(bind_on(&h0, 11, M[1].factory, PA.tree, 1, 0, NULL, 0, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);
    CHECK(bind_on(&h0, 11, M[1].factory, PA.tree, 1, NM + 1, NULL, 0, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);
    /* a member naming another member's leaf: not its own (its key is not on it) */
    CHECK(bind_on(&m0, 1, H.factory, PA.tree, 1, 2, NULL, 0, &x, txid, &a) != GZ_SG_OK && x == 0);
    CHECK(bound(&m0) == 0 && bound(&h0) == 0);
    /* each refusal was the hold's: the held channels bind */
    CHECK(bind_on(&m0, 1, H.factory, PA.tree, 0, 0, NULL, 0, &x, txid, &a) == GZ_SG_OK && a == CHAN_T1D2);
    CHECK(bind_on(&h0, 11, M[1].factory, PA.tree, 1, 2, NULL, 0, &x, txid, &a) == GZ_SG_OK && a == CHAN_T1D2);
    /* another attempt of the same scope (round R2): refused unless it is the round signed */
    {
        party_t m1;
        party_init(&m1, GZ_SG_ROLE_MEMBER, "member 0");
        party_slot(&m1, TA.od, 1);
        CHECK(hold(&m1, &TA, &PB, PA.round_id) == GZ_SG_E_ROUND && held(&m1) == NULL);
        CHECK(hold(&m1, &TA, &PB, NULL) == GZ_SG_OK);
        CHECK(bind_on(&m1, 1, H.factory, PB.tree, 0, 0, NULL, 0, &x, txid, &a) == GZ_SG_OK);
        CHECK(memcmp(txid, PB.tree->node[PB.tree->leaf_state[0]].txid, 32) == 0);
        party_free(&m1);
    }
    /* a bound channel keeps its tree: another attempt's hold is refused until it is unbound */
    CHECK(hold(&m0, &TA, &PB, NULL) == GZ_SG_E_SLOT && memcmp(held(&m0)->round_id, PA.round_id, 32) == 0);
    for (uint32_t i = 1; i <= GZ_SG_CH_MAX; i++) gz_sg_ch_unbind(m0.sg, i);
    CHECK(bound(&m0) == 0);
    CHECK(hold(&m0, &TA, &PB, NULL) == GZ_SG_OK && memcmp(held(&m0)->round_id, PB.round_id, 32) == 0);
    CHECK(bind_on(&m0, 1, H.factory, PA.tree, 0, 0, NULL, 0, &x, txid, &a) == GZ_SG_E_HOLD);
    CHECK(bind_on(&m0, 1, H.factory, PB.tree, 0, 0, NULL, 0, &x, txid, &a) == GZ_SG_OK);
    /* the slot dropped: its hold goes with it */
    for (uint32_t i = 1; i <= GZ_SG_CH_MAX; i++) gz_sg_ch_unbind(m0.sg, i);
    gz_sg_slot_drop(m0.sg, TA.od);
    party_slot(&m0, TA.od, 1);
    CHECK(held(&m0) == NULL);
    CHECK(bind_on(&m0, 1, H.factory, PB.tree, 0, 0, NULL, 0, &x, txid, &a) == GZ_SG_E_HOLD);
    party_free(&m0);
    party_free(&h0);
    prop_free(&PB);
}

/* Terms, proposals and keys a hold must refuse. */
static void hold_refusals(void)
{
    party_t m0;
    prop_t P;
    terms_t T;
    secp256k1_keypair okp;
    uint8_t opub[33], mf[NM][33], mc[NM][33];
    memset(&P, 0, sizeof P);
    member_keys(mf, mc);
    other_key("other host", &okp, opub);
    party_init(&m0, GZ_SG_ROLE_MEMBER, "member 0");
    party_slot(&m0, TA.od, 1);

    /* terms of another scope, validly signed, with a proposal of that scope naming this member's key: refused */
    terms_make(&T, HPUB, 2, "lobby B", &HKP, 1);
    CHECK(memcmp(T.od, TA.od, 32) != 0);
    {
        party_t hb;
        party_init(&hb, GZ_SG_ROLE_HOST, "host");
        party_slot(&hb, T.od, 2);
        prop_build(&P, &T, hb.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding A", "R1");
        prop_sign_host(&P, &T, &hb);
        party_free(&hb);
    }
    CHECK(hold(&m0, &T, &P, NULL) == GZ_SG_E_HOLD && held(&m0) == NULL);

    /* INTERIM terms (no type 40): refused */
    terms_make(&T, HPUB, 0, "lobby C", &HKP, 1);
    gz_sg_slot_drop(m0.sg, TA.od);
    party_slot(&m0, T.od, 1);
    memcpy(mf[0], m0.factory, 33);
    {
        party_t hc;
        party_init(&hc, GZ_SG_ROLE_HOST, "host");
        party_slot(&hc, T.od, 4);
        prop_build(&P, &T, hc.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding C", "R1");
        prop_sign_host(&P, &T, &hc);
        party_free(&hc);
    }
    CHECK(hold(&m0, &T, &P, NULL) == GZ_SG_E_HOLD && held(&m0) == NULL);
    gz_sg_slot_drop(m0.sg, T.od);
    party_slot(&m0, TA.od, 1);
    member_keys(mf, mc);

    /* PA with its record-240 signature damaged, or made by another key: refused */
    memcpy(P.msg, PA.msg, PA.msg_len);
    P.msg_len = PA.msg_len;
    P.msg[P.msg_len - 1] ^= 1;
    CHECK(hold(&m0, &TA, &P, PA.round_id) == GZ_SG_E_HOLD);
    prop_build(&P, &TA, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding A", "R1");
    prop_sign_key(&P, &TA, &okp);
    CHECK(hold(&m0, &TA, &P, NULL) == GZ_SG_E_HOLD);
    /* the terms' own signatures by another key: refused */
    {
        terms_t bad = TA;
        sign_by(&okp, bad.od, bad.osig);
        CHECK(hold(&m0, &bad, &PA, NULL) == GZ_SG_E_HOLD);
        bad = TA;
        sign_by(&okp, bad.cd, bad.csig);
        CHECK(hold(&m0, &bad, &PA, NULL) == GZ_SG_E_HOLD);
    }
    /* a newer frozen record than the one the proposal names: refused */
    {
        terms_t v2;
        terms_make(&v2, HPUB, 2, "lobby A", &HKP, 2);
        CHECK(memcmp(v2.od, TA.od, 32) == 0 && memcmp(v2.cd, TA.cd, 32) != 0);
        CHECK(hold(&m0, &v2, &PA, NULL) == GZ_SG_E_HOLD);
    }
    /* a proposal naming another frozen record than the one its round_id and tree are of: refused (TH-6) */
    prop_build(&P, &TA, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding A", "R1");
    P.p.terms_digest[0] ^= 1;
    prop_sign_host(&P, &TA, &H);
    CHECK(hold(&m0, &TA, &P, NULL) == GZ_SG_E_HOLD);
    /* a purpose other than creation (the decoder takes it): refused (TH-6) */
    prop_build(&P, &TA, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding A", "R1");
    P.p.purpose = 2;
    prop_sign_host(&P, &TA, &H);
    {
        gz_rmsg_propose_t d;
        memset(&d, 0, sizeof d);
        CHECK(gz_rmsg_propose_decode(P.msg + P.hdr, P.msg_len - P.hdr, &d) == GZ_RMSG_OK && d.p.purpose == 2);
    }
    CHECK(hold(&m0, &TA, &P, NULL) == GZ_SG_E_HOLD);
    /* this member's key on two seats: refused (its own leaf is one leaf) */
    memcpy(mf[1], M[0].factory, 33);
    prop_build(&P, &TA, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding A", "R1");
    {   /* its script at the second seat, so that only the count of its seats refuses it */
        uint8_t sw[34];
        memcpy(sw, P.scripts[0], 34);
        memcpy(P.scripts[0], P.scripts[1], 34);
        memcpy(P.scripts[1], sw, 34);
        prop_rid(&P, &TA);
    }
    prop_sign_host(&P, &TA, &H);
    CHECK(hold(&m0, &TA, &P, NULL) == GZ_SG_E_HOLD);
    member_keys(mf, mc);
    /* a proposal without this member's key: refused */
    {
        uint8_t k[33];
        secp256k1_keypair kp;
        other_key("stranger", &kp, k);
        memcpy(mf[0], k, 33);
        prop_build(&P, &TA, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding A", "R1");
        prop_sign_host(&P, &TA, &H);
        CHECK(hold(&m0, &TA, &P, NULL) == GZ_SG_E_HOLD);
        member_keys(mf, mc);
    }
    /* B0-3, record 52 (terms.md 4.2a): a rule the signer does not know (2) is refused; without record 52 the
     * signer reads rule 0, whose tree at 407,019 is not the one the round_id names, so it is refused too */
    prop_build(&P, &TA, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding A", "R1");
    CHECK(P.p.has_spare_rule == 1 && P.p.spare_rule == 1);
    P.p.spare_rule = 2;
    prop_sign_host(&P, &TA, &H);
    CHECK(hold(&m0, &TA, &P, NULL) == GZ_SG_E_HOLD && held(&m0) == NULL);
    prop_build(&P, &TA, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding A", "R1");
    P.p.has_spare_rule = 0;
    P.p.spare_rule = 0;
    prop_sign_host(&P, &TA, &H);
    CHECK(hold(&m0, &TA, &P, NULL) == GZ_SG_E_HOLD && held(&m0) == NULL);
    /* record 64 with one payout script more, or one fewer, than members: refused, so a short record 64
     * is never read past its last script */
    {
        uint8_t more[NM + 1][34];
        gz_rmsg_propose_t d;
        prop_build(&P, &TA, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding A", "R1");
        memcpy(more, P.scripts, sizeof P.scripts);
        memcpy(more[NM], P.scripts[0], 34);
        more[NM][33] ^= 1;
        P.p.payout_scripts = (const uint8_t(*)[34])more;
        P.p.n_payout_scripts = NM + 1;
        prop_sign_host(&P, &TA, &H);
        memset(&d, 0, sizeof d);
        CHECK(gz_rmsg_propose_decode(P.msg + P.hdr, P.msg_len - P.hdr, &d) == GZ_RMSG_OK && d.p.n_payout_scripts == NM + 1);
        CHECK(hold(&m0, &TA, &P, NULL) == GZ_SG_E_HOLD);
        prop_build(&P, &TA, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding A", "R1");
        P.p.n_payout_scripts = NM - 1;
        prop_sign_host(&P, &TA, &H);
        memset(&d, 0, sizeof d);
        CHECK(gz_rmsg_propose_decode(P.msg + P.hdr, P.msg_len - P.hdr, &d) == GZ_RMSG_OK && d.p.n_payout_scripts == NM - 1);
        CHECK(hold(&m0, &TA, &P, NULL) == GZ_SG_E_HOLD);
    }
    /* L-2 (rev259b): this member's own script is its wallet's at the node's payout index, derived here: another
     * index, or a proposal paying this member at another member's script (and that one at this one's), is refused */
    {
        gz_sg_hold_in_t in = hold_in(&TA, &PA, NULL);
        uint8_t sw[34];
        in.payout_index = PIDX + 1;
        CHECK(gz_sg_tree_hold(m0.sg, &m0.slot, &in) == GZ_SG_E_HOLD);
        prop_build(&P, &TA, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding A", "R1");
        memcpy(sw, P.scripts[0], 34);
        memcpy(P.scripts[0], P.scripts[1], 34);
        memcpy(P.scripts[1], sw, 34);
        prop_rid(&P, &TA);   /* the round_id of the tree it now names */
        prop_sign_host(&P, &TA, &H);
        CHECK(hold(&m0, &TA, &P, NULL) == GZ_SG_E_HOLD);
    }
    /* a payout script that is not a key-path output (C2): refused */
    prop_build(&P, &TA, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding A", "R1");
    P.scripts[1][0] = 0x00;   /* a version-0 witness program of 32 bytes */
    prop_sign_host(&P, &TA, &H);
    CHECK(hold(&m0, &TA, &P, NULL) == GZ_SG_E_HOLD);
    CHECK(held(&m0) == NULL);
    /* the same calls with PA hold: each refusal was its own check's */
    CHECK(hold(&m0, &TA, &PA, NULL) == GZ_SG_OK && held(&m0) != NULL);
    party_free(&m0);

    /* the host: a proposal whose participant 0 is not its factory key; terms of another host key */
    {
        party_t h0;
        uint8_t k[33];
        secp256k1_keypair kp;
        party_init(&h0, GZ_SG_ROLE_HOST, "host");
        party_slot(&h0, TA.od, 0);
        other_key("not the host factory", &kp, k);
        prop_build(&P, &TA, k, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding A", "R1");
        prop_sign_host(&P, &TA, &H);
        CHECK(hold(&h0, &TA, &P, NULL) == GZ_SG_E_HOLD && held(&h0) == NULL);
        /* another host's lobby, its terms and proposal signed by that host, naming this host's factory key */
        terms_make(&T, opub, 2, "lobby D", &okp, 1);
        party_slot(&h0, T.od, 6);
        prop_build(&P, &T, h0.factory, opub, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding D", "R1");
        prop_sign_key(&P, &T, &okp);
        CHECK(hold(&h0, &T, &P, NULL) == GZ_SG_E_HOLD);
        /* its own lobby's proposal holds */
        h0.slot.key_index = 0;
        memcpy(h0.slot.scope, TA.od, 32);
        CHECK(hold(&h0, &TA, &PA, NULL) == GZ_SG_OK);
        party_free(&h0);
    }
    /* arguments: a slot the signer does not hold, NULLs */
    {
        party_t m1;
        gz_sg_hold_in_t in = hold_in(&TA, &PA, NULL);
        gz_sg_slot_t s;
        party_init(&m1, GZ_SG_ROLE_MEMBER, "member 1");
        party_slot(&m1, TA.od, 3);
        s = m1.slot;
        s.key_index++;
        CHECK(gz_sg_tree_hold(m1.sg, &s, &in) == GZ_SG_E_SLOT);
        s = m1.slot;
        s.epoch++;
        CHECK(gz_sg_tree_hold(m1.sg, &s, &in) == GZ_SG_E_EPOCH);
        in.signed_round_id = NULL;
        CHECK(gz_sg_tree_hold(m1.sg, &m1.slot, &in) == GZ_SG_E_ARG);
        CHECK(gz_sg_tree_hold(m1.sg, &m1.slot, NULL) == GZ_SG_E_ARG);
        CHECK(held(&m1) == NULL);
        party_free(&m1);
    }
    prop_free(&P);
}

/* rev259b M-1: another attempt of the scope (another funding outpoint) whose
 * record 2 carries the bound attempt's round_id is refused on both roles: the
 * signer recomputes the round_id from its own build of the tree. No second
 * channel binds. */
static void round_id_is_the_trees(void)
{
    party_t h0, m0, m1;
    prop_t PB;
    uint8_t mf[NM][33], mc[NM][33], txid[32];
    gz_sg_ch_t x;
    uint64_t a = 0;
    memset(&PB, 0, sizeof PB);
    member_keys(mf, mc);
    prop_build(&PB, &TA, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding B", "R1");
    CHECK(memcmp(PB.round_id, PA.round_id, 32) != 0);   /* its own tree gives another identifier */
    memcpy(PB.round_id, PA.round_id, 32);               /* record 2 copied from the bound attempt */
    prop_sign_host(&PB, &TA, &H);
    party_init(&h0, GZ_SG_ROLE_HOST, "host");
    party_slot(&h0, TA.od, 0);
    CHECK(hold(&h0, &TA, &PA, NULL) == GZ_SG_OK);
    CHECK(bind_on(&h0, 10, M[0].factory, PA.tree, 0, 1, NULL, 0, &x, txid, &a) == GZ_SG_OK && a == CHAN_T1D2);
    CHECK(hold(&h0, &TA, &PB, PA.round_id) == GZ_SG_E_HOLD);
    CHECK(bind_on(&h0, 11, M[0].factory, PB.tree, 0, 1, NULL, 0, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);
    CHECK(bound(&h0) == 1);
    party_free(&h0);
    party_init(&m0, GZ_SG_ROLE_MEMBER, "member 0");
    party_slot(&m0, TA.od, 1);
    CHECK(hold(&m0, &TA, &PA, NULL) == GZ_SG_OK);
    CHECK(bind_on(&m0, 1, H.factory, PA.tree, 0, 0, NULL, 0, &x, txid, &a) == GZ_SG_OK && a == CHAN_T1D2);
    CHECK(hold(&m0, &TA, &PB, PA.round_id) == GZ_SG_E_HOLD);
    CHECK(bind_on(&m0, 2, H.factory, PB.tree, 0, 0, NULL, 0, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);
    CHECK(bound(&m0) == 1);
    party_free(&m0);
    /* with nothing bound and no earlier hold, the same: refused by the recompute, not the replacement rule */
    party_init(&m1, GZ_SG_ROLE_MEMBER, "member 0");
    party_slot(&m1, TA.od, 1);
    CHECK(hold(&m1, &TA, &PB, PA.round_id) == GZ_SG_E_HOLD && held(&m1) == NULL);
    CHECK(hold(&m1, &TA, &PA, NULL) == GZ_SG_OK);   /* the control */
    party_free(&m1);
    prop_free(&PB);
}

/* TH-3 while channels are bound: the round's own proposal holds again; a
 * re-hold that fails leaves nothing to bind through, and still no other
 * attempt takes the scope; with nothing bound a failed hold forgets it. */
static void rehold_while_bound(void)
{
    party_t h0;
    prop_t PB;
    gz_sg_hold_in_t in;
    uint8_t mf[NM][33], mc[NM][33], bad[MSG_CAP], txid[32];
    gz_sg_ch_t x;
    uint64_t a = 0;
    memset(&PB, 0, sizeof PB);
    member_keys(mf, mc);
    prop_build(&PB, &TA, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding B", "R2");
    prop_sign_host(&PB, &TA, &H);
    party_init(&h0, GZ_SG_ROLE_HOST, "host");
    party_slot(&h0, TA.od, 0);
    CHECK(hold(&h0, &TA, &PA, NULL) == GZ_SG_OK);
    CHECK(bind_on(&h0, 10, M[0].factory, PA.tree, 0, 1, NULL, 0, &x, txid, &a) == GZ_SG_OK && a == CHAN_T1D2);
    /* the same proposal handed again while a channel is bound: held again, and the next channel binds */
    CHECK(hold(&h0, &TA, &PA, NULL) == GZ_SG_OK && held(&h0) != NULL && held(&h0)->n_members == NM);
    CHECK(bind_on(&h0, 11, M[1].factory, PA.tree, 1, 2, NULL, 0, &x, txid, &a) == GZ_SG_OK && a == CHAN_T1D2);
    CHECK(bound(&h0) == 2);
    /* PA changed on the way: the re-hold fails, and nothing more binds through the scope */
    memcpy(bad, PA.msg, PA.msg_len);
    bad[PA.hdr + 40] ^= 1;
    in = hold_in(&TA, &PA, NULL);
    in.propose = bad;
    CHECK(gz_sg_tree_hold(h0.sg, &h0.slot, &in) == GZ_SG_E_HOLD);
    a = 1;
    CHECK(bind_on(&h0, 12, M[2].factory, PA.tree, 2, 3, NULL, 0, &x, txid, &a) == GZ_SG_E_HOLD && x == 0 && a == 0);
    CHECK(bound(&h0) == 2);
    /* another attempt still cannot take the scope while its channels are bound */
    CHECK(hold(&h0, &TA, &PB, NULL) == GZ_SG_E_SLOT);
    CHECK(bind_on(&h0, 12, M[2].factory, PB.tree, 2, 3, NULL, 0, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);
    /* the round's own proposal handed back: held again, member 3's channel binds */
    CHECK(hold(&h0, &TA, &PA, NULL) == GZ_SG_OK);
    CHECK(bind_on(&h0, 12, M[2].factory, PA.tree, 2, 3, NULL, 0, &x, txid, &a) == GZ_SG_OK && a == CHAN_T1D2);
    CHECK(memcmp(txid, PA.tree->node[PA.tree->leaf_state[2]].txid, 32) == 0);
    /* nothing bound: a failed hold forgets the scope's hold altogether, and another attempt may then hold */
    for (uint32_t i = 1; i <= GZ_SG_CH_MAX; i++) gz_sg_ch_unbind(h0.sg, i);
    CHECK(bound(&h0) == 0);
    CHECK(gz_sg_tree_hold(h0.sg, &h0.slot, &in) == GZ_SG_E_HOLD && held(&h0) == NULL);
    CHECK(bind_on(&h0, 10, M[0].factory, PA.tree, 0, 1, NULL, 0, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);
    CHECK(hold(&h0, &TA, &PB, NULL) == GZ_SG_OK && memcmp(held(&h0)->round_id, PB.round_id, 32) == 0);
    party_free(&h0);
    prop_free(&PB);
}

/* A host with two lobbies: a channel bound in lobby A does not hold lobby
 * B's hold; B's next attempt replaces B's hold, A's stays. */
static void two_lobbies(void)
{
    party_t h0;
    terms_t TB;
    prop_t P1, P2;
    gz_sg_slot_t sa, sb;
    uint8_t mf[NM][33], mc[NM][33], txid[32];
    gz_sg_ch_t x;
    uint64_t a = 0;
    memset(&P1, 0, sizeof P1);
    memset(&P2, 0, sizeof P2);
    member_keys(mf, mc);
    party_init(&h0, GZ_SG_ROLE_HOST, "host");
    party_slot(&h0, TA.od, 0);
    sa = h0.slot;
    CHECK(hold(&h0, &TA, &PA, NULL) == GZ_SG_OK);
    CHECK(bind_on(&h0, 10, M[0].factory, PA.tree, 0, 1, NULL, 0, &x, txid, &a) == GZ_SG_OK && a == CHAN_T1D2);
    terms_make(&TB, HPUB, 2, "lobby E", &HKP, 1);
    CHECK(memcmp(TB.od, TA.od, 32) != 0);
    party_slot(&h0, TB.od, 2);
    sb = h0.slot;
    prop_build(&P1, &TB, h0.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding E", "R1");
    prop_sign_host(&P1, &TB, &h0);
    prop_build(&P2, &TB, h0.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding F", "R2");
    prop_sign_host(&P2, &TB, &h0);
    CHECK(hold(&h0, &TB, &P1, NULL) == GZ_SG_OK);
    CHECK(hold(&h0, &TB, &P2, NULL) == GZ_SG_OK && memcmp(held(&h0)->round_id, P2.round_id, 32) == 0);
    CHECK(bind_on(&h0, 20, M[0].factory, P2.tree, 0, 1, NULL, 0, &x, txid, &a) == GZ_SG_OK && a == CHAN_T1D2);
    CHECK(memcmp(txid, P2.tree->node[P2.tree->leaf_state[0]].txid, 32) == 0);
    /* now B is bound too: its other attempt is refused; A's hold is A's attempt still */
    CHECK(hold(&h0, &TB, &P1, NULL) == GZ_SG_E_SLOT);
    h0.slot = sa;
    CHECK(held(&h0) != NULL && memcmp(held(&h0)->round_id, PA.round_id, 32) == 0);
    h0.slot = sb;
    party_free(&h0);
    prop_free(&P1);
    prop_free(&P2);
}

/* ---- the solo tree (solo-3; SOLO-TREE.md 6, RS-6; channel.md CN-1a, CN-1b) ----
 *
 * A solo-tree proposal is built here by hand from core/tree's solo builder:
 * no host proposes record 54 before the switch (solo-6), so there is no
 * host builder to call. The same fields as gz_tree_d2_propose, with record
 * 54 = 1 and no record 52 (gz_tree_solo_records). */

#define E_SOLO (TIP + 300u)
#define CHAN_SOLO 100253u        /* c = 100,000 + P(R), every channel output of T1-4's solo tree */
#define FUNDING_SOLO 401783u     /* R_S(root) of T1-4 (SOLO-X) */

/* The tree fee rate of the next prop_build_solo (0: the terms'). The whole proposal is then built at that
 * rate: the funding its own R_S(root) under the terms' c, the tree, the payouts and record 44, the round_id. */
static uint64_t SOLO_RATE;

static void prop_build_solo(prop_t *P, const terms_t *t, const uint8_t host_f[33], const uint8_t host_c[33],
                            const uint8_t (*mf)[33], const uint8_t (*mc)[33], const uint8_t (*scr)[34], const char *fund,
                            const char *rid)
{
    gz_tree_params_t prm;
    gz_tree_build_in_t bi;
    uint8_t keys[NM][33], internal[32], q[32], prev[32], txid[32], sh[32];
    uint64_t rate = SOLO_RATE ? SOLO_RATE : t->o.tree_feerate, funding;
    size_t i = 0, k, len;
    if (!P->tree && !(P->tree = calloc(1, sizeof *P->tree))) abort();
    if (!P->pay && !(P->pay = calloc(1, sizeof *P->pay))) abort();
    memset(&P->p, 0, sizeof P->p);
    memcpy(P->parts[0].factory_key, host_f, 33);
    memcpy(P->parts[0].contribution_key, host_c, 33);
    for (k = 0; k < NM; k++) {
        memcpy(P->parts[k + 1].factory_key, mf[k], 33);
        memcpy(P->parts[k + 1].contribution_key, mc[k], 33);
        memcpy(keys[k], mf[k], 33);
        memcpy(P->scripts[k], scr[k], 34);   /* each member's record-64 script: its wallet's at PIDX */
    }
    CHECK(gz_tree_params_solo(&t->o, NM, &prm) == GZ_TREE_P_OK);
    CHECK(prm.funding_amount == FUNDING_SOLO && prm.capacity == CHAN_SOLO);
    funding = prm.funding_amount;
    if (SOLO_RATE) CHECK(gz_tree_requirement_solo(prm.levels, prm.n_levels, NM, prm.capacity, rate, &funding));
    if (!CR.agg_tweak(CR.ctx, host_f, (const uint8_t(*)[33])keys, NM, NULL, internal, q)) abort();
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
    le64(P->ftx + i, funding); i += 8;
    P->ftx[i++] = 34;
    memcpy(P->ftx + i, P->p.funding_script, 34); i += 34;
    memset(P->ftx + i, 0, 4); i += 4;
    P->ftx_len = i;
    sha256d(P->ftx, i, P->p.funding_txid);
    P->p.funding_tx = P->ftx;
    P->p.funding_tx_len = i;
    P->p.funding_vout = 0;
    P->p.funding_amount = funding;
    P->p.purpose = 1;
    P->p.terms_version = t->c.version;
    memcpy(P->p.terms_digest, t->cd, 32);
    P->p.participants = P->parts;
    P->p.n_participants = NM + 1;
    P->p.nonces_due_ms = 30000;
    P->p.sigs_due_ms = 30000;
    P->p.lstock_delay = GZ_TREE_LSTOCK_DEFAULT;   /* D-solospec-5 */
    P->p.end_height = E_SOLO;
    P->p.tree_anchors = 1;
    P->p.tree_feerate = rate;
    P->p.fixed_levels = prm.D;
    P->p.k = 1;
    P->p.layer_step = GZ_TREE_SLICE1_STEP;
    P->p.layer_states = GZ_TREE_SLICE1_STATES;
    P->p.payout_scripts = (const uint8_t(*)[34])P->scripts;
    P->p.n_payout_scripts = NM;
    P->p.has_leaf_form = 1;                       /* record 54 = 1, no 52, no 56 */
    P->p.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    CHECK(gz_tree_solo_records(&P->p) == GZ_CHK_OK);
    memset(&bi, 0, sizeof bi);
    bi.profile = GZ_TREE_PROFILE_D2;
    bi.levels = prm.levels;
    bi.n_levels = prm.n_levels;
    bi.fixed_levels = P->p.fixed_levels;
    bi.n_members = NM;
    bi.host_key = host_f;
    bi.member_keys = (const uint8_t(*)[33])keys;
    bi.end_height = E_SOLO;
    bi.tree_feerate = P->p.tree_feerate;
    bi.lstock_csv = P->p.lstock_delay;
    memcpy(bi.funding_txid, P->p.funding_txid, 32);
    bi.funding_amount = P->p.funding_amount;
    memcpy(bi.funding_script, P->p.funding_script, 34);
    bi.spare_rule = GZ_TREE_SPARE_RULE_0;
    bi.capacity = prm.capacity;
    bi.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    CHECK(gz_tree_build(&bi, &CR, P->tree) == GZ_TREE_B_OK && P->tree->leaf_form == GZ_TREE_LEAF_FORM_SOLO);
    CHECK(gz_tree_payouts(P->tree, E_SOLO, P->p.tree_feerate, P->pay) == GZ_PAYOUT_OK);
    CHECK(gz_payout_tx(P->pay, &P->pay->p[0], (const uint8_t(*)[34])P->scripts, P->buf, sizeof P->buf, &len, txid, sh) ==
          GZ_PAYOUT_OK);
    P->p.distribution_len = gz_tree_record44(P->buf, len, P->rec44, sizeof P->rec44);
    CHECK(P->p.distribution_len > 0);
    P->p.distribution = P->rec44;
    P->p.has_distribution = 1;
    P->p.n_tiers = 1;
    P->p.tier_sizes[0] = (uint32_t)P->tree->n_nodes + P->pay->n;
    for (k = 0; k < P->pay->n && k < GZ_SIGN_MAX_ITEMS; k++)
        CHECK(gz_payout_tx(P->pay, &P->pay->p[k], (const uint8_t(*)[34])P->scripts, P->buf, sizeof P->buf, &len,
                           P->payout_txid[k], sh) == GZ_PAYOUT_OK);
    label32(rid, P->host_random);
    prop_rid(P, t);
}

/* Bind member m's (from 0) channel of the solo tree `t` on `p`: the node
 * hands its last tree transaction's bytes, no kickoff. */
static gz_sg_err_t bind_solo(party_t *p, uint32_t c, const uint8_t other[33], const gz_tree_t *t, uint32_t m,
                             uint32_t member, gz_sg_ch_t *h, uint8_t txid[32], uint64_t *amount)
{
    gz_sg_ch_bind_t b;
    const gz_tree_node_t *n = &t->node[t->leaf_state[m]];
    gz_sg_err_t e;
    memset(&b, 0, sizeof b);
    b.c = c;
    memcpy(b.other_factory, other, 33);
    b.leaf = n->tx;
    b.leaf_len = n->tx_len;
    b.incarnation = 1;
    b.own_completed = b.other_signed = GZ_SG_CH_NONE;
    b.member = member;
    *h = 0;
    e = gz_sg_ch_index(p->sg, &p->slot, c);
    if (e != GZ_SG_OK) return e;
    return gz_sg_ch_bind(p->sg, &p->slot, &b, h, txid, amount);
}

static const sg_ch_t *chan_of(const party_t *p, gz_sg_ch_t h)
{
    if (h == 0 || h > GZ_SG_CH_MAX) abort();   /* a bind the test expected to succeed did not */
    return &p->sg->chans[h - 1];
}

/* The member's receive key at `index`: BIP 86's internal key, whose script record 64 holds. */
static void payout_key(party_t *p, uint32_t index, uint8_t key[33])
{
    gzw_xprv m;
    gzw_xpub acct;
    gzw_bip86_output o;
    gzw_reason why = GZW_REASON_OK;
    uint8_t spk[34], want[34];
    CHECK(sg_master(p->sg, &m) == GZ_SG_OK && gzw_bip86_account_xpub(ctx, &m, GZW_NET_REGTEST, 0, &acct, &why) == 1 &&
          gzw_bip86_output_from_xpub(ctx, &acct, GZW_NET_REGTEST, 0, 0, index, &o, &why) == 1);
    key[0] = 2;
    memcpy(key + 1, o.internal_key, 32);
    CHECK(gz_ch_bip86_script(ctx, key, spk) == GZ_CH_OK && sg_receive_script(p->sg, index, want) == GZ_SG_OK &&
          memcmp(spk, want, 34) == 0);
}

/* Channel state 0 of the bound channel (host side `hp`/`hh`, member side
 * `mp`/`mh`): both basepoints from the signers, the member's point 0, the
 * host's first point, the factory's leaf form `form`. */
static void chan_state(gz_ch_state_t *st, party_t *hp, gz_sg_ch_t hh, uint32_t hc, party_t *mp, gz_sg_ch_t mh,
                       uint32_t mc, uint8_t form)
{
    const sg_ch_t *k = chan_of(mp, mh);
    uint8_t hsec[32];
    memset(st, 0, sizeof *st);
    memcpy(st->funding_txid, k->funding_txid, 32);
    st->funding_vout = k->funding_vout;
    st->funding_amount = k->amount;
    st->payout_reserve = 253;
    st->W = st->W_host = 144;
    CHECK(gz_sg_ch_basepoints(hp->sg, hp->slot.scope, hc, &st->host) == GZ_SG_OK);
    CHECK(gz_sg_ch_basepoints(mp->sg, mp->slot.scope, mc, &st->member) == GZ_SG_OK);
    payout_key(mp, PIDX, st->member_K);   /* CH-16: the key of the payout script the member's hold derived */
    CHECK(gz_sg_ch_point(mp->sg, mh, 0, st->pcp_member) == GZ_SG_OK);
    CHECK(gz_sg_ch_host_secret(hp->sg, hsec, st->pcp_host) == GZ_SG_OK);
    st->commit_feerate = 100;
    st->penalty_rate = 10000;
    st->leaf_form = form;
    (void)hh;
}

/* HH-38's model of who can take the payment on the host's confirmed commitment, written from CLAIM-SAFETY 1.4 and
 * the consensus rules, not from the code: the member alone from the next block; the host, with the member's one
 * signature, in the first block that is D after the commitment's and past the payment's expiry. */
typedef struct {
    uint32_t member_from, host_from;
} spend_model_t;

static spend_model_t spend_model(uint32_t d, uint32_t conf, uint32_t expiry)
{
    spend_model_t m;
    m.member_from = conf + 1;
    m.host_from = conf + d > expiry + 1 ? conf + d : expiry + 1;
    return m;
}

/* What the chain says of a version 3 transaction in block `at`: its lock time, and BIP 68 on input 0. */
static int block_takes(const gz_ch_tx_t *tx, uint32_t conf, uint32_t at)
{
    return tx->locktime < at && tx->in[0].sequence <= 0xffff && at >= conf + tx->in[0].sequence;
}

/* The signed transactions of a payment of `p` sat judged block by block against the model: the host's timeout `ht`,
 * the only one the member signed, and the member's rungs `r`. */
static void who_can_spend(uint32_t d, const gz_ch_htlc_tx_t *ht, const gz_sg_ch_claim_t *r, uint32_t n_rungs, uint64_t p)
{
    static const uint32_t PAST[] = {0, 100, 100000};   /* the commitment confirms before, soon after, long after expiry */
    CHECK(n_rungs > 0 && r[0].lock == 1 && ht->spent.value == p + 330 && ht->tx.out[0].value == p);
    CHECK(p + 330 - r[0].fee > p - 100);               /* the member's first claim keeps the payment, but for its fee */
    for (size_t k = 0; k < sizeof PAST / sizeof PAST[0]; k++) {
        const uint32_t conf = ht->tx.locktime - 50 + PAST[k];
        const spend_model_t m = spend_model(d, conf, ht->tx.locktime);
        uint32_t alone = 0, wrong = 0;
        for (uint32_t at = conf + 1; at <= m.host_from + 2; at++) {
            const int host = block_takes(&ht->tx, conf, at), member = at >= conf + r[0].lock;
            wrong += host != (at >= m.host_from) || member != (at >= m.member_from);
            alone += member && !host;
        }
        CHECK(wrong == 0);                             /* Kills ce1-seq again: every block as the model says */
        CHECK(alone == m.host_from - conf - 1 && alone >= d - 1);
        for (uint32_t i = 0; i < n_rungs; i++) CHECK(conf + r[i].lock < m.host_from);   /* every rung before the host */
    }
}

/* SG-1 end to end (terms.md 9, channel.md CN-14a): D travels from the host-signed terms through the hold and the
 * bind to the nSequence of the host's HTLC-timeout, the only one the member signs. One factory with a payment to the
 * member on the host's commitment, for each D the terms may hold. */
static void claim_delay_from_terms(void)
{
    static const struct {
        uint16_t term;        /* term 44, 0 absent */
        uint32_t signs;       /* the D the member signs, 0: no hold */
    } C[] = {
        {144, 144}, {288, 288}, {1008, 1008},   /* the lowest floor and the highest ceiling a release shipped on signet */
        {0, 144},                           /* saved before the term: 144 for ever. Kills cdelay-sg-hold-old */
        {1, 0}, {35, 0},                    /* 1 marks a state before CE-1; 35 no build signs. Kills cdelay-sg-hold-range */
        /* rev447a L-1: the hold keeps D by itself, whatever a program says of the round it signed */
        {36, 0}, {143, 0},                  /* under signet's lowest floor. Kills cdelay-sg-hold-floor */
        {1009, 0}, {65535, 0},              /* over the highest ceiling. Kills cdelay-sg-hold-cap */
    };
    static const uint32_t OTHER[] = {0, 1, 35, 36, 143, 144, 145, 287, 288, 1008, 65535};
    for (uint32_t i = 0; i < sizeof C / sizeof C[0]; i++) {
        party_t h0, m0;
        terms_t T;
        prop_t P;
        uint8_t mf[NM][33], mc[NM][33], txid[32], vn[66];
        static const gz_sg_ch_signed_t none;
        static gz_ch_commit_t cm;
        static gz_ch_htlc_tx_t ht[GZ_CH_MAX_HTLC];
        static gz_sg_ch_claim_t cl[GZ_CH_CLAIM_MAX_RUNGS];
        uint8_t pre[32];
        uint32_t nr = 0;
        gz_sg_ch_t hh, mh;
        gz_ch_state_t st, var;
        gz_sg_ch_signed_t s;
        uint64_t a = 0;
        uint32_t nh = 0;
        char l[32];
        memset(&P, 0, sizeof P);
        snprintf(l, sizeof l, "lobby D%u", (unsigned)C[i].term);
        member_keys(mf, mc);
        party_init(&h0, GZ_SG_ROLE_HOST, "host");
        party_init(&m0, GZ_SG_ROLE_MEMBER, "member 0");
        TERM_D = C[i].term;
        terms_make(&T, HPUB, 2, l, &HKP, 1);
        TERM_D = 144;
        party_slot(&h0, T.od, 60 + i);
        party_slot(&m0, T.od, 60 + i);
        memcpy(mf[0], m0.factory, 33);
        memcpy(mc[0], m0.contribution, 33);
        prop_build(&P, &T, h0.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, l, l);
        prop_sign_host(&P, &T, &h0);
        if (C[i].signs == 0) {
            CHECK(hold(&m0, &T, &P, NULL) == GZ_SG_E_HOLD && held(&m0) == NULL);
            CHECK(hold(&h0, &T, &P, NULL) == GZ_SG_E_HOLD && held(&h0) == NULL);
            CHECK(bind_on(&m0, 1, h0.factory, P.tree, 0, 0, NULL, 0, &mh, txid, &a) == GZ_SG_E_HOLD && mh == 0);
            goto next;
        }
        CHECK(hold(&m0, &T, &P, NULL) == GZ_SG_OK && hold(&h0, &T, &P, NULL) == GZ_SG_OK);
        CHECK(held(&m0) != NULL && held(&m0)->claim_delay == C[i].signs && held(&h0)->claim_delay == C[i].signs);
        BIND_SPK = PSCR[0];
        CHECK(bind_on(&m0, 1, h0.factory, P.tree, 0, 0, NULL, 0, &mh, txid, &a) == GZ_SG_OK);
        BIND_SPK = NULL;
        CHECK(bind_on(&h0, 1, m0.factory, P.tree, 0, 1, NULL, 0, &hh, txid, &a) == GZ_SG_OK);
        CHECK(chan_of(&m0, mh)->claim_delay == C[i].signs);   /* Kills cdelay-sg-bind */
        m0.sg->balance_cap = UINT64_MAX;
        m0.sg->test_opening = 1;   /* the payment in commitment 0 already: the balance's own rules are A5's tests */
        chan_state(&st, &h0, hh, 1, &m0, mh, 1, GZ_CH_LEAF_FORM_PAIR);
        st.n_htlcs = 1;
        st.htlcs[0].amount = 20000;   /* to the member: the host's HTLC-timeout */
        st.htlcs[0].cltv_expiry = 900;
        st.htlcs[0].offered_by_host = 1;
        memset(pre, 7, 32);
        gz_ch_sha256(pre, 32, st.htlcs[0].payment_hash);
        CHECK(gz_sg_ch_vnonce(h0.sg, hh, 0, vn) == GZ_SG_OK);
        /* every other D the program may hand over: refused, nothing signed, the number not used up */
        for (uint32_t j = 0; j < sizeof OTHER / sizeof OTHER[0]; j++) {
            if (OTHER[j] == C[i].signs || (OTHER[j] == 0 && C[i].signs == 144)) continue;   /* a state's 0 reads as 144 */
            var = st;
            var.claim_delay = (uint16_t)OTHER[j];
            CHECK(gz_sg_ch_sign_other(m0.sg, mh, &var, 0, NULL, 0, vn, &s) == GZ_SG_E_CLAIM &&
                  memcmp(&s, &none, sizeof s) == 0);
        }
        CHECK(chan_of(&m0, mh)->other_n == GZ_SG_CH_NONE);
        st.claim_delay = (uint16_t)C[i].signs;
        CHECK(gz_sg_ch_sign_other(m0.sg, mh, &st, 0, NULL, 0, vn, &s) == GZ_SG_OK && s.n_htlc == 1);
        CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &cm) == GZ_CH_OK);
        CHECK(gz_ch_build_htlc_txs(ctx, &st, &cm, ht, GZ_CH_MAX_HTLC, &nh) == GZ_CH_OK && nh == 1);
        CHECK(!ht[0].is_success && ht[0].tx.in[0].sequence == C[i].signs);
        CHECK(gz_ch_htlc_sig_check(ctx, &ht[0], cm.remote_htlc, s.htlc_sig[0], 64) == GZ_CH_OK);
        /* the member's own claims, at the terms' D and no other */
        for (uint32_t j = 0; j < sizeof OTHER / sizeof OTHER[0]; j++) {
            if (OTHER[j] == C[i].signs || (OTHER[j] == 0 && C[i].signs == 144)) continue;
            var = st;
            var.claim_delay = (uint16_t)OTHER[j];
            CHECK(gz_sg_ch_claims(m0.sg, mh, &var, 0, 0, pre, cl, &nr) == GZ_SG_E_CLAIM && nr == 0);
        }
        CHECK(gz_sg_ch_claims(m0.sg, mh, &st, 0, 0, pre, cl, &nr) == GZ_SG_OK);
        who_can_spend(C[i].signs, &ht[0], cl, nr, 20000);
        /* the signature is over that nSequence alone: it does not sign the same timeout one block earlier */
        ht[0].tx.in[0].sequence = C[i].signs - 1;
        CHECK(gz_ch_sighash(&ht[0].tx, &ht[0].spent, 0, 0x01, ht[0].leaf_hash, ht[0].sighash) == GZ_CH_OK);
        CHECK(gz_ch_htlc_sig_check(ctx, &ht[0], cm.remote_htlc, s.htlc_sig[0], 64) == GZ_CH_E_SIG);
    next:
        party_free(&h0);
        party_free(&m0);
        prop_free(&P);
    }
}

/* rev447a M-1: one member's signer, and one host's, holding two factories of two lobbies whose terms name different
 * D (144 and 288), a channel bound in each. Each channel signs the host's HTLC-timeout, and claims, at its own
 * factory's D and at no other, the other factory's among them; in both orders of holding, so that a signer which took
 * D from whichever hold comes first would show either way. */
static void two_factories_two_delays(void)
{
    static const uint16_t D[2] = {144, 288};
    for (uint32_t order = 0; order < 2; order++) {
        party_t h0, m0;
        static terms_t T[2];
        prop_t P[2];
        gz_sg_slot_t hs[2], ms[2];
        uint8_t hf[2][33], mfk[2][33], txid[32];
        gz_sg_ch_t hh[2], mh[2];
        static const gz_sg_ch_signed_t none;
        static gz_ch_commit_t cm;
        static gz_ch_htlc_tx_t ht[GZ_CH_MAX_HTLC];
        static gz_sg_ch_claim_t cl[GZ_CH_CLAIM_MAX_RUNGS];
        uint64_t a = 0;
        memset(P, 0, sizeof P);
        party_init(&h0, GZ_SG_ROLE_HOST, "host");
        party_init(&m0, GZ_SG_ROLE_MEMBER, "member 0");
        m0.sg->balance_cap = UINT64_MAX;
        m0.sg->test_opening = 1;   /* the payment in commitment 0 already, as in claim_delay_from_terms */
        /* the factories are held in the order `order` gives: f is the factory, D[f] its terms' D */
        for (uint32_t n = 0; n < 2; n++) {
            const uint32_t f = order ? 1 - n : n;
            uint8_t mf[NM][33], mc[NM][33];
            char l[32];
            snprintf(l, sizeof l, "two delays %u", (unsigned)D[f]);
            member_keys(mf, mc);
            TERM_D = D[f];
            terms_make(&T[f], HPUB, 2, l, &HKP, 1);
            TERM_D = 144;
            party_slot(&h0, T[f].od, 80 + 2 * f);   /* two indexes each: no pair meets another */
            party_slot(&m0, T[f].od, 90 + 2 * f);
            hs[f] = h0.slot;
            ms[f] = m0.slot;
            memcpy(hf[f], h0.factory, 33);
            memcpy(mfk[f], m0.factory, 33);
            memcpy(mf[0], m0.factory, 33);
            memcpy(mc[0], m0.contribution, 33);
            prop_build(&P[f], &T[f], h0.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, l, l);
            prop_sign_host(&P[f], &T[f], &h0);
            CHECK(hold(&m0, &T[f], &P[f], NULL) == GZ_SG_OK && hold(&h0, &T[f], &P[f], NULL) == GZ_SG_OK);
        }
        CHECK(memcmp(T[0].od, T[1].od, 32) != 0);                       /* two lobbies: two scopes */
        /* both held before either is bound: each hold keeps its own terms' D */
        for (uint32_t f = 0; f < 2; f++) {
            h0.slot = hs[f];
            m0.slot = ms[f];
            CHECK(held(&m0) != NULL && held(&m0)->claim_delay == D[f]);
            CHECK(held(&h0) != NULL && held(&h0)->claim_delay == D[f]);
            CHECK(sg_hold_claim_delay(m0.sg, T[f].od) == D[f] && sg_hold_claim_delay(h0.sg, T[f].od) == D[f]);
        }
        for (uint32_t f = 0; f < 2; f++) {
            h0.slot = hs[f];
            m0.slot = ms[f];
            BIND_SPK = PSCR[0];   /* a channel index belongs to one scope: each factory its own */
            CHECK(bind_on(&m0, 1 + f, hf[f], P[f].tree, 0, 0, NULL, 0, &mh[f], txid, &a) == GZ_SG_OK);
            BIND_SPK = NULL;
            CHECK(bind_on(&h0, 1 + f, mfk[f], P[f].tree, 0, 1, NULL, 0, &hh[f], txid, &a) == GZ_SG_OK);
        }
        CHECK(mh[0] != mh[1] && hh[0] != hh[1]);
        for (uint32_t f = 0; f < 2; f++) {
            const uint16_t own = D[f], other = D[1 - f];
            uint8_t vn[66], pre[32];
            gz_ch_state_t st, var;
            gz_sg_ch_signed_t s;
            uint32_t nh = 0, nr = 0;
            h0.slot = hs[f];
            m0.slot = ms[f];
            /* Kills cdelay-sg-hold-scope: the channel's D is its own factory's, on the member's signer and the host's */
            CHECK(chan_of(&m0, mh[f])->claim_delay == own && chan_of(&h0, hh[f])->claim_delay == own);
            chan_state(&st, &h0, hh[f], 1 + f, &m0, mh[f], 1 + f, GZ_CH_LEAF_FORM_PAIR);
            st.n_htlcs = 1;
            st.htlcs[0].amount = 20000;   /* to the member: the host's HTLC-timeout */
            st.htlcs[0].cltv_expiry = 900;
            st.htlcs[0].offered_by_host = 1;
            memset(pre, (int)(7 + f), 32);
            gz_ch_sha256(pre, 32, st.htlcs[0].payment_hash);
            CHECK(gz_sg_ch_vnonce(h0.sg, hh[f], 0, vn) == GZ_SG_OK);
            /* the other factory's D: refused, nothing signed, the number not used up */
            var = st;
            var.claim_delay = other;
            CHECK(gz_sg_ch_sign_other(m0.sg, mh[f], &var, 0, NULL, 0, vn, &s) == GZ_SG_E_CLAIM &&
                  memcmp(&s, &none, sizeof s) == 0);
            CHECK(chan_of(&m0, mh[f])->other_n == GZ_SG_CH_NONE);
            st.claim_delay = own;
            CHECK(gz_sg_ch_sign_other(m0.sg, mh[f], &st, 0, NULL, 0, vn, &s) == GZ_SG_OK && s.n_htlc == 1);
            CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &cm) == GZ_CH_OK);
            CHECK(gz_ch_build_htlc_txs(ctx, &st, &cm, ht, GZ_CH_MAX_HTLC, &nh) == GZ_CH_OK && nh == 1);
            CHECK(!ht[0].is_success && ht[0].tx.in[0].sequence == own);
            CHECK(gz_ch_htlc_sig_check(ctx, &ht[0], cm.remote_htlc, s.htlc_sig[0], 64) == GZ_CH_OK);
            /* the member's own claims: at its factory's D, never at the other's */
            CHECK(gz_sg_ch_claims(m0.sg, mh[f], &var, 0, 0, pre, cl, &nr) == GZ_SG_E_CLAIM && nr == 0);
            CHECK(gz_sg_ch_claims(m0.sg, mh[f], &st, 0, 0, pre, cl, &nr) == GZ_SG_OK);
            who_can_spend(own, &ht[0], cl, nr, 20000);
            /* the signature is not one for the other factory's timeout */
            ht[0].tx.in[0].sequence = other;
            CHECK(gz_ch_sighash(&ht[0].tx, &ht[0].spent, 0, 0x01, ht[0].leaf_hash, ht[0].sighash) == GZ_CH_OK);
            CHECK(gz_ch_htlc_sig_check(ctx, &ht[0], cm.remote_htlc, s.htlc_sig[0], 64) == GZ_CH_E_SIG);
        }
        party_free(&h0);
        party_free(&m0);
        prop_free(&P[0]);
        prop_free(&P[1]);
    }
}

#if T_HOLDS_SOLO
/* The member's commitment 0 of `st`: refused by both signers with the other
 * leaf form (nothing signed, no nonce used, no number taken), then signed
 * and completed with its own; the signature spends the bound outpoint and
 * the commitment's input carries `seq`. */
static void member_commit_by_form(party_t *hp, gz_sg_ch_t hh, party_t *mp, gz_sg_ch_t mh, gz_ch_state_t *st, uint8_t wrong,
                                  uint32_t seq)
{
    static gz_ch_commit_t cm;
    gz_sg_ch_signed_t s;
    gz_ch_out_t spent;
    secp256k1_xonly_pubkey q;
    uint8_t vn[66], sig[64], txid[32], msg[32], zero[64];
    uint8_t right = st->leaf_form;
    const sg_ch_t *hk = chan_of(hp, hh), *mk = chan_of(mp, mh);
    memset(zero, 0, sizeof zero);
    /* CH-14's capacity (signer-process.md A5): the amount less P(R) at the proposal's tree fee rate. Kills sg-a5-hold-reserve */
    CHECK(mk->capacity == mk->amount - 253 && hk->capacity == hk->amount - 253);
    CHECK(gz_sg_ch_vnonce(mp->sg, mh, 0, vn) == GZ_SG_OK);
    /* CH-16 through the real hold: the member signs no commitment that pays another key than its payout script's.
     * Kills sg-a5-hold-payout */
    {
        uint8_t k[33], spk[34];
        memcpy(k, st->member_K, 33);
        CHECK(gz_ch_bip86_script(ctx, k, spk) == GZ_CH_OK && memcmp(mk->k_spk, spk, 34) == 0);
        memcpy(st->member_K, st->host.delayed, 33);
        CHECK(gz_sg_ch_sign_other(mp->sg, mh, st, 0, NULL, 0, vn, &s) == GZ_SG_E_KIND && memcmp(s.psig, zero, 64) == 0);
        payout_key(mp, PIDX + 1, st->member_K);   /* its own wallet's, at another index */
        CHECK(gz_sg_ch_sign_other(mp->sg, mh, st, 0, NULL, 0, vn, &s) == GZ_SG_E_KIND);
        memcpy(st->member_K, k, 33);
        CHECK(mk->other_n == GZ_SG_CH_NONE);
    }
    st->leaf_form = wrong;
    CHECK(gz_sg_ch_sign_other(hp->sg, hh, st, 0, NULL, 0, vn, &s) == GZ_SG_E_OUTPOINT && memcmp(s.psig, zero, 64) == 0);
    CHECK(hk->other_n == GZ_SG_CH_NONE);
    st->leaf_form = right;
    CHECK(gz_sg_ch_sign_other(hp->sg, hh, st, 0, NULL, 0, vn, &s) == GZ_SG_OK);
    st->leaf_form = wrong;
    CHECK(gz_sg_ch_complete(mp->sg, mh, st, 0, NULL, 0, s.psig, sig, txid) == GZ_SG_E_OUTPOINT && memcmp(sig, zero, 64) == 0);
    CHECK(mk->own_done == GZ_SG_CH_NONE && mk->vn[0].used);   /* the nonce kept */
    st->leaf_form = right;
    CHECK(gz_sg_ch_complete(mp->sg, mh, st, 0, NULL, 0, s.psig, sig, txid) == GZ_SG_OK && mk->own_done == 0);
    /* the bytes: the member's commitment spends the bound outpoint with `seq`, signed by the channel key */
    CHECK(gz_ch_build_commitment(ctx, st, GZ_CH_SIDE_MEMBER, &cm) == GZ_CH_OK);
    CHECK(memcmp(cm.txid, txid, 32) == 0 && memcmp(cm.txid, s.txid, 32) == 0);
    CHECK(cm.tx.in[0].sequence == seq && cm.tx.in[0].vout == mk->funding_vout &&
          memcmp(cm.tx.in[0].txid, mk->funding_txid, 32) == 0);
    memset(&spent, 0, sizeof spent);
    spent.value = mk->amount;
    spent.len = 34;
    memcpy(spent.script, mk->spk, 34);
    CHECK(gz_ch_sighash(&cm.tx, &spent, 0, 0x00, NULL, msg) == GZ_CH_OK);
    CHECK(secp256k1_xonly_pubkey_parse(ctx, &q, mk->spk + 2) && secp256k1_schnorrsig_verify(ctx, sig, msg, 32, &q));
    /* the same commitment with the other leaf form's nSequence is another transaction: the signature does not spend it */
    st->leaf_form = wrong;
    CHECK(gz_ch_build_commitment(ctx, st, GZ_CH_SIDE_MEMBER, &cm) == GZ_CH_OK && memcmp(cm.txid, txid, 32) != 0);
    CHECK(gz_ch_sighash(&cm.tx, &spent, 0, 0x00, NULL, msg) == GZ_CH_OK && !secp256k1_schnorrsig_verify(ctx, sig, msg, 32, &q));
    st->leaf_form = right;
}

/* RS-6 (SOLO-TREE.md 6, solo-3): one wallet (a host signer and a member
 * signer) holds a rule-1 factory (lobby A, the world's PA) and a solo factory
 * (lobby S). The member's commitment is signed with nSequence 0xFFFFFFFE in
 * the first and 1 in the second, and each is refused with the other value,
 * nothing signed. The solo channel's funding outpoint is (the member's last
 * tree transaction, its output) and its amount exactly c, from the held tree
 * (CN-1a); the host binds every member's channel, two to a transaction. */
static void rs6(void)
{
    party_t h0, m0;
    terms_t TS;
    prop_t PS;
    gz_sg_slot_t ha, hs, ma, ms;
    uint8_t mf[NM][33], mc[NM][33], scr[NM][34], txid[32], ntxid[32], hfa[33], mfa[33], pt[33], want[33];
    gz_sg_ch_t hca, hcs, mca, mcs, hx[NM];
    gz_ch_state_t st;
    uint32_t vout;
    uint64_t a = 0, amount;
    const sg_hold_t *k;
    memset(&PS, 0, sizeof PS);
    member_keys(mf, mc);
    party_init(&h0, GZ_SG_ROLE_HOST, "host");
    party_init(&m0, GZ_SG_ROLE_MEMBER, "member 0");
    /* lobby A, the rule-1 factory */
    party_slot(&h0, TA.od, 0);
    party_slot(&m0, TA.od, 1);
    ha = h0.slot;
    ma = m0.slot;
    memcpy(hfa, h0.factory, 33);
    memcpy(mfa, m0.factory, 33);
    CHECK(hold(&h0, &TA, &PA, NULL) == GZ_SG_OK && hold(&m0, &TA, &PA, NULL) == GZ_SG_OK);
    CHECK(held(&m0)->leaf_form == GZ_TREE_LEAF_FORM_PAIR);
    /* lobby S, the solo factory: the same signers, each at another key index of its own */
    terms_make(&TS, HPUB, 2, "lobby S", &HKP, 1);
    party_slot(&h0, TS.od, 2);
    party_slot(&m0, TS.od, 3);
    hs = h0.slot;
    ms = m0.slot;
    /* m0 sits second in lobby S, so its channel is output 1 of N.0: every index below is a real one */
    memcpy(mf[0], M[1].factory, 33);
    memcpy(mc[0], M[1].contribution, 33);
    memcpy(mf[1], m0.factory, 33);
    memcpy(mc[1], m0.contribution, 33);
    memcpy(scr[0], PSCR[1], 34);
    memcpy(scr[1], PSCR[0], 34);   /* m0's wallet script, at its position */
    memcpy(scr[2], PSCR[2], 34);
    memcpy(scr[3], PSCR[3], 34);
    prop_build_solo(&PS, &TS, h0.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc,
                    (const uint8_t(*)[34])scr, "funding S", "S1");
    prop_sign_host(&PS, &TS, &h0);
    /* refused first, nothing held: record 32 not the default delay; record 44 not the rebuild's distribution */
    {
        prop_t B;
        memset(&B, 0, sizeof B);
        prop_build_solo(&B, &TS, h0.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc,
                        (const uint8_t(*)[34])scr, "funding S", "S1");
        B.p.lstock_delay = 100;
        prop_sign_host(&B, &TS, &h0);
        CHECK(hold(&m0, &TS, &B, NULL) == GZ_SG_E_HOLD && held(&m0) == NULL);
        CHECK(hold(&h0, &TS, &B, NULL) == GZ_SG_E_HOLD && held(&h0) == NULL);
        B.p.lstock_delay = GZ_TREE_LSTOCK_DEFAULT;
        B.rec44[4] ^= 1;   /* the first output's amount, after the lock time */
        prop_sign_host(&B, &TS, &h0);
        CHECK(hold(&m0, &TS, &B, NULL) == GZ_SG_E_HOLD && held(&m0) == NULL);
        B.rec44[4] ^= 1;
        /* record 2 not the round_id of the solo tree it names (TH-1): the recompute refuses it on both roles */
        {
            uint8_t rid[32];
            memcpy(rid, B.round_id, 32);
            memcpy(B.round_id, PA.round_id, 32);
            prop_sign_host(&B, &TS, &h0);
            CHECK(hold(&m0, &TS, &B, PA.round_id) == GZ_SG_E_HOLD && held(&m0) == NULL);
            CHECK(hold(&h0, &TS, &B, PA.round_id) == GZ_SG_E_HOLD && held(&h0) == NULL);
            memcpy(B.round_id, rid, 32);
        }
        prop_sign_host(&B, &TS, &h0);
        CHECK(hold(&m0, &TS, &B, NULL) == GZ_SG_OK && held(&m0) != NULL);   /* the same proposal, unchanged: held */
        prop_free(&B);
    }
    CHECK(hold(&h0, &TS, &PS, NULL) == GZ_SG_OK && hold(&m0, &TS, &PS, NULL) == GZ_SG_OK);
    /* the hold: leaf form 1 from record 54; per member its channel's outpoint and amount (CN-1a) */
    k = held(&m0);
    CHECK(k != NULL && k->leaf_form == GZ_TREE_LEAF_FORM_SOLO && k->own == 2 && k->n_members == NM &&
          k->n_nodes == 3 && k->n_payouts == 7);
    for (uint32_t m = 0; m < NM; m++) {
        static const uint8_t zero[32];
        CHECK(gz_tree_solo_channel(PS.tree, m, ntxid, &vout, &amount) == 1 && amount == CHAN_SOLO);
        CHECK(memcmp(k->leaf[m], ntxid, 32) == 0 && k->chan_vout[m] == vout && vout == m % 2 &&
              memcmp(k->leaf[m], PS.tree->node[1 + m / 2].txid, 32) == 0 && memcmp(k->kickoff[m], zero, 32) == 0);
    }
    CHECK(memcmp(held(&h0)->leaf[3], PS.tree->node[2].txid, 32) == 0 && held(&h0)->chan_vout[3] == 1);

    /* the binds: m0's two channels in its two factories; the host's of m0 in both */
    m0.slot = ma;
    CHECK(bind_on(&m0, 1, hfa, PA.tree, 0, 0, NULL, 0, &mca, txid, &a) == GZ_SG_OK && a == CHAN_T1D2);
    h0.slot = ha;
    CHECK(bind_on(&h0, 1, mfa, PA.tree, 0, 1, NULL, 0, &hca, txid, &a) == GZ_SG_OK);
    CHECK(chan_of(&m0, mca)->funding_vout == 0 && chan_of(&m0, mca)->member_seq == GZ_CH_SEQ_MEMBER_PAIR);
    m0.slot = ms;
    /* a member's bind names no position (the field is the host's): m0 naming position 1, whose channel shares
     * N.0 with its own, still binds its own channel, output 1 */
    CHECK(bind_solo(&m0, 2, h0.factory, PS.tree, 1, 1, &mcs, txid, &a) == GZ_SG_OK);
    CHECK(memcmp(txid, PS.tree->node[1].txid, 32) == 0 && a == CHAN_SOLO);
    CHECK(chan_of(&m0, mcs)->funding_vout == 1 && chan_of(&m0, mcs)->member_seq == GZ_CH_SEQ_MEMBER_SOLO);
    /* keys.md 12.3: the per-commitment secrets are seeded by the funding outpoint, its real index included */
    CHECK(gz_sg_ch_point(m0.sg, mcs, 0, pt) == GZ_SG_OK);
    CHECK(gz_sg_ch_member_point(m0.sg, ms.scope, 2, PS.tree->node[1].txid, 1, 0, want) == GZ_SG_OK &&
          memcmp(pt, want, 33) == 0);
    CHECK(gz_sg_ch_member_point(m0.sg, ms.scope, 2, PS.tree->node[1].txid, 0, 0, want) == GZ_SG_OK &&
          memcmp(pt, want, 33) != 0);
    h0.slot = hs;
    /* the host's bind of m0's channel refused: m0 named with another member's key, or at no member's position */
    CHECK(bind_solo(&h0, 40, mf[0], PS.tree, 1, 2, &hcs, txid, &a) == GZ_SG_E_HOLD && hcs == 0);
    CHECK(bind_solo(&h0, 41, m0.factory, PS.tree, 1, 0, &hcs, txid, &a) == GZ_SG_E_HOLD && hcs == 0);
    CHECK(bind_solo(&h0, 42, m0.factory, PS.tree, 1, NM + 1, &hcs, txid, &a) == GZ_SG_E_HOLD && hcs == 0);
    /* and at no position with the key and transaction of the nearest member's channel (the first's, the last's) */
    CHECK(bind_solo(&h0, 43, mf[0], PS.tree, 0, 0, &hcs, txid, &a) == GZ_SG_E_HOLD && hcs == 0);
    CHECK(bind_solo(&h0, 44, mf[NM - 1], PS.tree, NM - 1, NM + 1, &hcs, txid, &a) == GZ_SG_E_HOLD && hcs == 0);
    CHECK(bind_solo(&h0, 2, m0.factory, PS.tree, 1, 2, &hcs, txid, &a) == GZ_SG_OK && a == CHAN_SOLO);
    CHECK(chan_of(&h0, hcs)->member_seq == GZ_CH_SEQ_MEMBER_SOLO && chan_of(&h0, hcs)->funding_vout == 1);
    /* the host binds the other three members' channels: m1's shares N.0 with m0's, at output 0 */
    for (uint32_t m = 0; m < NM; m++) {
        if (m == 1) continue;
        CHECK(bind_solo(&h0, 3 + m, mf[m], PS.tree, m, m + 1, &hx[m], txid, &a) == GZ_SG_OK && a == CHAN_SOLO);
        CHECK(memcmp(txid, PS.tree->node[1 + m / 2].txid, 32) == 0 && chan_of(&h0, hx[m])->funding_vout == m % 2);
    }
    /* a solo bind refused: the wrong transaction (the root), another member's, a kickoff handed with it, the output's
     * value changed, no hold */
    {
        gz_sg_ch_bind_t b;
        gz_sg_ch_t x;
        uint8_t bad[GZ_TREE_MAX_TX];
        const gz_tree_node_t *n1 = &PS.tree->node[1];
        CHECK(bind_solo(&m0, 30, h0.factory, PS.tree, 2, 0, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);   /* N.1 */
        memset(&b, 0, sizeof b);
        b.c = 31;
        memcpy(b.other_factory, h0.factory, 33);
        b.leaf = PS.tree->node[0].tx;
        b.leaf_len = PS.tree->node[0].tx_len;
        b.own_completed = b.other_signed = GZ_SG_CH_NONE;
        CHECK(gz_sg_ch_index(m0.sg, &m0.slot, 31) == GZ_SG_OK);
        CHECK(gz_sg_ch_bind(m0.sg, &m0.slot, &b, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);   /* the root, not N.0 */
        b.leaf = n1->tx;
        b.leaf_len = n1->tx_len;
        b.kickoff = PS.tree->node[0].tx;
        b.kickoff_len = PS.tree->node[0].tx_len;
        CHECK(gz_sg_ch_bind(m0.sg, &m0.slot, &b, &x, txid, &a) == GZ_SG_E_ARG && x == 0);    /* a solo channel has none */
        b.kickoff = NULL;
        b.kickoff_len = 0;
        memcpy(bad, n1->tx, n1->tx_len);
        bad[5 + 32 + 4 + 1 + 4 + 1] ^= 1;   /* output 0's value: its txid moves, so it is not the held transaction */
        b.leaf = bad;
        CHECK(gz_sg_ch_bind(m0.sg, &m0.slot, &b, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);
        b.leaf = n1->tx;
        b.c = 2;   /* already bound to m0's solo channel */
        CHECK(gz_sg_ch_bind(m0.sg, &m0.slot, &b, &x, txid, &a) == GZ_SG_E_SLOT && x == 0);
    }

    /* RS-6: the rule-1 factory's member commitment at 0xFFFFFFFE, the solo factory's at 1, each refused with the other */
    h0.slot = ha;
    m0.slot = ma;
    chan_state(&st, &h0, hca, 1, &m0, mca, 1, GZ_CH_LEAF_FORM_PAIR);
    member_commit_by_form(&h0, hca, &m0, mca, &st, GZ_CH_LEAF_FORM_SOLO, 0xFFFFFFFEu);
    h0.slot = hs;
    m0.slot = ms;
    chan_state(&st, &h0, hcs, 2, &m0, mcs, 2, GZ_CH_LEAF_FORM_SOLO);
    CHECK(st.funding_vout == 1 && st.funding_amount == CHAN_SOLO && memcmp(st.funding_txid, PS.tree->node[1].txid, 32) == 0);
    member_commit_by_form(&h0, hcs, &m0, mcs, &st, GZ_CH_LEAF_FORM_PAIR, 1u);
    /* the member's own children of that commitment, from its own point at the real outpoint */
    {
        gz_sg_ch_own_t own;
        CHECK(gz_sg_ch_sign_own(m0.sg, mcs, &st, 0, NULL, 0, &own) == GZ_SG_OK);
    }
    /* a value no factory has, and the solo outpoint's index changed: refused too, nothing signed */
    {
        gz_sg_ch_signed_t s;
        uint8_t vn[66];
        CHECK(gz_sg_ch_vnonce(m0.sg, mcs, 1, vn) == GZ_SG_OK);
        st.leaf_form = 2;
        CHECK(gz_sg_ch_sign_other(h0.sg, hcs, &st, 1, NULL, 0, vn, &s) == GZ_SG_E_OUTPOINT);
        st.leaf_form = GZ_CH_LEAF_FORM_SOLO;
        st.funding_vout = 0;   /* m1's channel output on the same transaction */
        CHECK(gz_sg_ch_sign_other(h0.sg, hcs, &st, 1, NULL, 0, vn, &s) == GZ_SG_E_OUTPOINT);
        st.funding_vout = 1;
        CHECK(chan_of(&h0, hcs)->other_n == 0);
        /* commitment 1 at the right form and outpoint; then the member's secret for 0 revokes commitment 0 and is
         * the secret of point 0 from the outpoint-seeded chain */
        {
            secp256k1_pubkey pk;
            uint8_t sec[32], ser[33], sig[64];
            size_t sl = 33;
            CHECK(gz_sg_ch_point(m0.sg, mcs, 1, st.pcp_member) == GZ_SG_OK);
            CHECK(gz_sg_ch_sign_other(h0.sg, hcs, &st, 1, NULL, 0, vn, &s) == GZ_SG_OK);
            CHECK(gz_sg_ch_complete(m0.sg, mcs, &st, 1, NULL, 0, s.psig, sig, txid) == GZ_SG_OK);
            CHECK(gz_sg_ch_member_secret(m0.sg, mcs, 0, sec) == GZ_SG_OK);
            CHECK(secp256k1_ec_pubkey_create(ctx, &pk, sec) &&
                  secp256k1_ec_pubkey_serialize(ctx, ser, &sl, &pk, SECP256K1_EC_COMPRESSED) && memcmp(ser, pt, 33) == 0);
            CHECK(gz_sg_ch_point(m0.sg, mcs, 0, st.pcp_member) == GZ_SG_OK);   /* back to state 0 for the host's */
        }
    }
    /* the host's commitment of the solo channel: nSequence 1, as on every factory */
    {
        static gz_ch_commit_t hc;
        gz_sg_ch_signed_t s;
        uint8_t vn[66], sig[64];
        CHECK(gz_sg_ch_vnonce(h0.sg, hcs, 0, vn) == GZ_SG_OK);
        st.leaf_form = GZ_CH_LEAF_FORM_PAIR;
        CHECK(gz_sg_ch_sign_other(m0.sg, mcs, &st, 0, NULL, 0, vn, &s) == GZ_SG_E_OUTPOINT);
        st.leaf_form = GZ_CH_LEAF_FORM_SOLO;
        CHECK(gz_sg_ch_sign_other(m0.sg, mcs, &st, 0, NULL, 0, vn, &s) == GZ_SG_OK);
        CHECK(gz_sg_ch_complete(h0.sg, hcs, &st, 0, NULL, 0, s.psig, sig, txid) == GZ_SG_OK);
        CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &hc) == GZ_CH_OK && hc.tx.in[0].sequence == 1u &&
              memcmp(hc.txid, txid, 32) == 0);
    }
    party_free(&h0);
    party_free(&m0);
    prop_free(&PS);
}

/* The solo hold takes nothing of the tree from the saved proposal that the frozen terms give (C8, as
 * core/tree/checks.c makes it for a new round): the tree fee rate, the fixed levels and the funding amount are
 * gz_tree_params_solo's. A saved proposal that names others is no hold and no bind, on both roles, and takes
 * the scope's earlier hold away (TH-3). Each proposal here is signed by the host's own key and carries the
 * round_id made again from its own records, so that no stale round_id refuses it: what does is the value it names. */
static void solo_hold_terms(void)
{
    party_t h0, m0;
    terms_t TS;
    prop_t G, B, K;
    gz_tree_params_t prm;
    uint8_t mf[NM][33], mc[NM][33], scr[NM][34], txid[32];
    gz_sg_ch_t x, hx, mx;
    sg_ch_t hc, mc0;
    uint64_t a = 0, r1 = 0, r2 = 0;
    memset(&G, 0, sizeof G);
    memset(&B, 0, sizeof B);
    memset(&K, 0, sizeof K);
    member_keys(mf, mc);
    party_init(&h0, GZ_SG_ROLE_HOST, "host");
    party_init(&m0, GZ_SG_ROLE_MEMBER, "member 0");
    terms_make(&TS, HPUB, 2, "lobby T", &HKP, 1);
    party_slot(&h0, TS.od, 2);
    party_slot(&m0, TS.od, 3);
    memcpy(mf[0], M[1].factory, 33);   /* m0 sits second, as in rs6 */
    memcpy(mc[0], M[1].contribution, 33);
    memcpy(mf[1], m0.factory, 33);
    memcpy(mc[1], m0.contribution, 33);
    memcpy(scr[0], PSCR[1], 34);
    memcpy(scr[1], PSCR[0], 34);
    memcpy(scr[2], PSCR[2], 34);
    memcpy(scr[3], PSCR[3], 34);
    CHECK(gz_tree_params_solo(&TS.o, NM, &prm) == GZ_TREE_P_OK && prm.tree_feerate == 100 && prm.D >= 1);
    prop_build_solo(&G, &TS, h0.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc,
                    (const uint8_t(*)[34])scr, "funding T", "T1");
    prop_sign_host(&G, &TS, &h0);
    /* a leaf pair of the same keys, whose bytes pass every check of a bind before the hold is asked */
    prop_build(&K, &TS, h0.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc, "funding T", "T1");
/* B refused by both roles: the hold of the good proposal G, made first, is gone with it, and neither B's own
 * channel nor G's binds (with no hold of the scope a bind that names no kickoff is refused as an argument:
 * gz_sg_ch_bind knows a solo channel only from a solo hold). A bind that names a kickoff, the leaf pair K's,
 * gets as far as the hold, and there is none */
#define SOLO_REFUSED()                                                                                                 \
    do {                                                                                                               \
        CHECK(hold(&h0, &TS, &G, NULL) == GZ_SG_OK && hold(&m0, &TS, &G, NULL) == GZ_SG_OK && held(&m0) != NULL);      \
        CHECK(hold(&m0, &TS, &B, NULL) == GZ_SG_E_HOLD && held(&m0) == NULL);                                          \
        CHECK(hold(&h0, &TS, &B, NULL) == GZ_SG_E_HOLD && held(&h0) == NULL);                                          \
        CHECK(bind_solo(&m0, 60, h0.factory, B.tree, 1, 1, &x, txid, &a) == GZ_SG_E_ARG && x == 0);                   \
        CHECK(bind_solo(&h0, 60, m0.factory, B.tree, 1, 2, &x, txid, &a) == GZ_SG_E_ARG && x == 0);                   \
        CHECK(bind_solo(&m0, 61, h0.factory, G.tree, 1, 1, &x, txid, &a) == GZ_SG_E_ARG && x == 0);                   \
        CHECK(bind_solo(&h0, 61, m0.factory, G.tree, 1, 2, &x, txid, &a) == GZ_SG_E_ARG && x == 0);                   \
        CHECK(bind_on(&m0, 62, h0.factory, K.tree, 1, 1, NULL, 0, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);           \
        CHECK(bind_on(&h0, 62, m0.factory, K.tree, 1, 2, NULL, 0, &x, txid, &a) == GZ_SG_E_HOLD && x == 0);           \
    } while (0)

    /* (1) built and signed whole at another rate, with its own R_S(root): a real solo tree, of other terms.
     * Kills solo-terms-skipped */
    SOLO_RATE = 200;
    prop_build_solo(&B, &TS, h0.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc,
                    (const uint8_t(*)[34])scr, "funding T", "T1");
    SOLO_RATE = 0;
    prop_sign_host(&B, &TS, &h0);
    CHECK(B.p.tree_feerate == 200 && B.p.funding_amount != FUNDING_SOLO && B.p.fixed_levels == prm.D);
    CHECK(memcmp(B.round_id, G.round_id, 32) != 0);
    SOLO_REFUSED();
    /* (2) another rate whose every tree fee rounds to the terms' (99 and 101 against 100): R_S(root), and with it
     * the funding amount, is the terms', and only the rate differs. The rate itself is compared, and for equality:
     * 99 kills solo-terms-rate, 101 (above the terms', refused by nothing else) kills solo-terms-rate-above */
    for (uint64_t rate = 99; rate <= 101; rate += 2) {
        CHECK(gz_tree_requirement_solo(prm.levels, prm.n_levels, NM, prm.capacity, 100, &r1) &&
              gz_tree_requirement_solo(prm.levels, prm.n_levels, NM, prm.capacity, rate, &r2) && r1 == r2 &&
              r1 == FUNDING_SOLO);
        SOLO_RATE = rate;
        prop_build_solo(&B, &TS, h0.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc,
                        (const uint8_t(*)[34])scr, "funding T", "T1");
        SOLO_RATE = 0;
        prop_sign_host(&B, &TS, &h0);
        CHECK(B.p.tree_feerate == rate && B.p.funding_amount == FUNDING_SOLO && B.p.fixed_levels == prm.D);
        SOLO_REFUSED();
    }
    /* (3) other fixed levels, one more and one fewer than the terms' D, all else the terms'. core/tree's builder
     * refuses these too (GZ_TREE_B_FIXED_LEVELS), so solo-terms-fixed alone is not seen here: a second lock */
    prop_build_solo(&B, &TS, h0.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc,
                    (const uint8_t(*)[34])scr, "funding T", "T1");
    B.p.fixed_levels = prm.D + 1u;
    prop_sign_host(&B, &TS, &h0);
    SOLO_REFUSED();
    B.p.fixed_levels = prm.D - 1u;
    prop_sign_host(&B, &TS, &h0);
    SOLO_REFUSED();
    /* (4) another funding amount at the terms' rate, a satoshi more and a satoshi less, the round_id made again over
     * that amount (it covers it), so the amount alone is wrong. Several locks refuse it: the equality here, then the
     * builder (GZ_TREE_B_SOLO_FUNDING), then gz_tree_solo_tree_check; so solo-terms-funding alone is not seen here */
    B.p.fixed_levels = prm.D;
    B.p.funding_amount = FUNDING_SOLO + 1u;
    prop_rid(&B, &TS);
    CHECK(memcmp(B.round_id, G.round_id, 32) != 0);
    prop_sign_host(&B, &TS, &h0);
    SOLO_REFUSED();
    B.p.funding_amount = FUNDING_SOLO - 1u;
    prop_rid(&B, &TS);
    CHECK(memcmp(B.round_id, G.round_id, 32) != 0);
    prop_sign_host(&B, &TS, &h0);
    SOLO_REFUSED();
#undef SOLO_REFUSED
    /* the same proposal with the terms' own three values again: held, and its channel binds on both roles */
    B.p.funding_amount = FUNDING_SOLO;
    prop_rid(&B, &TS);
    CHECK(memcmp(B.round_id, G.round_id, 32) == 0);
    prop_sign_host(&B, &TS, &h0);
    CHECK(hold(&m0, &TS, &B, NULL) == GZ_SG_OK && hold(&h0, &TS, &B, NULL) == GZ_SG_OK);
    CHECK(bind_solo(&m0, 60, h0.factory, B.tree, 1, 1, &mx, txid, &a) == GZ_SG_OK && a == CHAN_SOLO);
    CHECK(bind_solo(&h0, 60, m0.factory, B.tree, 1, 2, &hx, txid, &a) == GZ_SG_OK && a == CHAN_SOLO);
    /* (5) a channel of the scope bound when other terms arrive (rate 101): refused, the bound channel as it was, the
     * attempt kept so the scope stays taken (another attempt at the terms' own values is refused too), no second
     * bind; the bound attempt itself is held again */
    memcpy(&mc0, chan_of(&m0, mx), sizeof mc0);
    memcpy(&hc, chan_of(&h0, hx), sizeof hc);
    SOLO_RATE = 101;
    prop_build_solo(&B, &TS, h0.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc,
                    (const uint8_t(*)[34])scr, "funding T", "T1");
    SOLO_RATE = 0;
    prop_sign_host(&B, &TS, &h0);
    CHECK(hold(&m0, &TS, &B, NULL) == GZ_SG_E_HOLD && hold(&h0, &TS, &B, NULL) == GZ_SG_E_HOLD);
    CHECK(held(&m0) != NULL && held(&m0)->n_members == 0 && memcmp(held(&m0)->round_id, G.round_id, 32) == 0);
    CHECK(held(&h0) != NULL && held(&h0)->n_members == 0 && memcmp(held(&h0)->round_id, G.round_id, 32) == 0);
    CHECK(bind_solo(&m0, 63, h0.factory, B.tree, 1, 1, &x, txid, &a) == GZ_SG_E_ARG && x == 0);
    CHECK(bind_solo(&h0, 63, mf[0], B.tree, 0, 1, &x, txid, &a) == GZ_SG_E_ARG && x == 0);
    prop_build_solo(&B, &TS, h0.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc,
                    (const uint8_t(*)[34])scr, "funding U", "T2");
    prop_sign_host(&B, &TS, &h0);
    CHECK(hold(&m0, &TS, &B, NULL) == GZ_SG_E_SLOT && hold(&h0, &TS, &B, NULL) == GZ_SG_E_SLOT);
    CHECK(memcmp(chan_of(&m0, mx), &mc0, sizeof mc0) == 0 && memcmp(chan_of(&h0, hx), &hc, sizeof hc) == 0);
    CHECK(hold(&m0, &TS, &G, NULL) == GZ_SG_OK && hold(&h0, &TS, &G, NULL) == GZ_SG_OK);
    CHECK(held(&m0) != NULL && held(&m0)->n_members == NM && held(&h0) != NULL && held(&h0)->n_members == NM);
    memset(&mc0, 0, sizeof mc0);
    memset(&hc, 0, sizeof hc);
    party_free(&h0);
    party_free(&m0);
    prop_free(&G);
    prop_free(&B);
    prop_free(&K);
}

#ifdef GZ_SWEEP_TEST_HOOK
#define SOLO_BAL 60000u          /* the member's balance in the solo channel it leaves */

/* The sweep `tx` of commitment n asked of member signer p for receive index `index`: 1 when it answers `want` for
 * the reason `why`, and, refused, gives no signature and leaves its sweep records as they were. */
static int sweep_answers(party_t *p, gz_sg_ch_t h, uint64_t n, const gzt_tx *tx, uint32_t index, gz_sg_err_t want, int why)
{
    static uint8_t raw[GZT_MAX_TX_BYTES];
    static sg_msweep_t before[SG_MSWEEP_MAX];
    static const gz_sg_ch_sweep_t zero;
    gz_sg_ch_sweep_t out;
    size_t len = 0;
    int got = -1;
    gz_sg_err_t e;
    memcpy(before, p->sg->msweep, sizeof before);
    memset(&out, 0xee, sizeof out);
    CHECK(gzt_tx_serialize(tx, GZT_SER_NO_WITNESS, raw, sizeof raw, &len) == GZT_OK);
    e = gzst_sg_ch_sweep(p->sg, h, n, raw, len, index, &out, &got);
    if (e != want || got != why) {
        printf("  sweep: %d why %d, not %d why %d\n", (int)e, got, (int)want, why);
        return 0;
    }
    if (e == GZ_SG_OK) return out.n == 1;
    return memcmp(&out, &zero, sizeof out) == 0 && memcmp(before, p->sg->msweep, sizeof before) == 0;
}

/* The unsigned sweep of the member's own delayed output of commitment `st`, paying p's receive index `index`. */
static void solo_sweep_tx(party_t *p, const gz_ch_state_t *st, uint32_t index, uint64_t fee, gzt_tx *tx)
{
    static gz_ch_commit_t own;
    static gzs_item_t it[GZ_XSW_MAX_ITEMS];
    static gzt_spent_output spent[GZ_XSW_MAX_ITEMS];
    static uint8_t sh[GZ_XSW_MAX_ITEMS][32];
    uint8_t dest[34];
    uint32_t n = 0;
    CHECK(gz_ch_build_commitment(ctx, st, GZ_CH_SIDE_MEMBER, &own) == GZ_CH_OK);
    CHECK(gzs_items(ctx, st, &own, NULL, 0, it, GZ_XSW_MAX_ITEMS, &n) == GZS_OK && n == 1 && it[0].core.value == SOLO_BAL);
    CHECK(sg_receive_script(p->sg, index, dest) == GZ_SG_OK);
    CHECK(gzs_build(it, n, 1, dest, fee, tx, spent, sh) == GZS_OK);
}

/* Two rules in one signer, each refusing by itself: the solo hold's terms (rebuild_solo) and the member's sweep
 * (chan_sweep.c, purpose 0x0612, off outside tests). The channel is the member's at output 1 of a transaction whose
 * output 0 is a neighbour's.
 *   - with the terms met and the channel bound, the sweep's own rules still refuse, and the honest sweep is signed;
 *   - with that sweep on record, a proposal of other terms is still no hold, and the sweep's answers do not move;
 *   - a signer offered only other terms has no channel, so the very sweep that was signed is refused. */
static void solo_hold_and_sweep(void)
{
    static const uint64_t RATE[3] = {99, 101, 200};
    static const sg_msweep_t none[SG_MSWEEP_MAX];
    static gzt_tx good, far, dear, early, next, wrong;
    party_t h0, m0, m1;
    terms_t TS;
    prop_t G, B[3];
    uint8_t mf[NM][33], mc[NM][33], scr[NM][34], txid[32], vn[66], sig[64];
    gz_sg_ch_t x, hx, mx;
    gz_sg_ch_signed_t s;
    gz_ch_state_t st, other;
    uint64_t a = 0;
    uint32_t i;
    memset(&G, 0, sizeof G);
    memset(B, 0, sizeof B);
    member_keys(mf, mc);
    party_init(&h0, GZ_SG_ROLE_HOST, "host");
    party_init(&m0, GZ_SG_ROLE_MEMBER, "member 0");
    terms_make(&TS, HPUB, 2, "lobby W", &HKP, 1);
    party_slot(&h0, TS.od, 2);
    party_slot(&m0, TS.od, 3);
    memcpy(mf[0], M[1].factory, 33);   /* m0 sits second, as in rs6 */
    memcpy(mc[0], M[1].contribution, 33);
    memcpy(mf[1], m0.factory, 33);
    memcpy(mc[1], m0.contribution, 33);
    memcpy(scr[0], PSCR[1], 34);
    memcpy(scr[1], PSCR[0], 34);
    memcpy(scr[2], PSCR[2], 34);
    memcpy(scr[3], PSCR[3], 34);
    prop_build_solo(&G, &TS, h0.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc,
                    (const uint8_t(*)[34])scr, "funding W", "W1");
    prop_sign_host(&G, &TS, &h0);
    for (i = 0; i < 3; i++) {
        SOLO_RATE = RATE[i];
        prop_build_solo(&B[i], &TS, h0.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc,
                        (const uint8_t(*)[34])scr, "funding W", "W1");
        SOLO_RATE = 0;
        prop_sign_host(&B[i], &TS, &h0);
    }
    /* the terms' own tree: held, the member's channel bound, its commitment 0 completed with a balance */
    CHECK(hold(&h0, &TS, &G, NULL) == GZ_SG_OK && hold(&m0, &TS, &G, NULL) == GZ_SG_OK);
    CHECK(bind_solo(&m0, 70, h0.factory, G.tree, 1, 1, &mx, txid, &a) == GZ_SG_OK);
    CHECK(bind_solo(&h0, 70, m0.factory, G.tree, 1, 2, &hx, txid, &a) == GZ_SG_OK);
    gz_sg_test_balance(h0.sg, UINT64_MAX, 1);
    gz_sg_test_balance(m0.sg, UINT64_MAX, 1);
    chan_state(&st, &h0, hx, 70, &m0, mx, 70, GZ_CH_LEAF_FORM_SOLO);
    CHECK(st.funding_vout == 1);
    st.member_balance = SOLO_BAL;
    solo_sweep_tx(&m0, &st, 0, 14, &good);
    CHECK(sweep_answers(&m0, mx, 0, &good, 0, GZ_SG_E_NUMBER, GZS_WHY_CHANNEL));   /* no commitment of its own yet */
    CHECK(gz_sg_ch_vnonce(m0.sg, mx, 0, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(h0.sg, hx, &st, 0, NULL, 0, vn, &s) == GZ_SG_OK);
    CHECK(gz_sg_ch_complete(m0.sg, mx, &st, 0, NULL, 0, s.psig, sig, txid) == GZ_SG_OK);
    /* requests that break one rule of the sweep each */
    solo_sweep_tx(&m0, &st, 20, 14, &far);          /* 20 past the signer's own mark */
    solo_sweep_tx(&m0, &st, 0, 6901, &dear);        /* 138 vbytes at 50 sat/vB: 6,900 */
    early = good;
    early.in[0].sequence--;
    other = st;
    other.funding_vout = 0;                         /* the neighbour's channel output, same transaction */
    solo_sweep_tx(&m0, &other, 0, 14, &wrong);
    next = good;
#define SWEEP_RULES(by, ch)                                                                                            \
    do {                                                                                                               \
        CHECK(sweep_answers(&(by), ch, 0, &far, 20, GZ_SG_E_SWEEP_DEST, GZS_WHY_INDEX));                               \
        CHECK(sweep_answers(&(by), ch, 0, &dear, 0, GZ_SG_E_FEE, GZS_WHY_FEE));                                        \
        CHECK(sweep_answers(&(by), ch, 0, &early, 0, GZ_SG_E_SWEEP_SEQ, GZS_WHY_SEQUENCE));                            \
        CHECK(sweep_answers(&(by), ch, 0, &wrong, 0, GZ_SG_E_OUTPOINT, GZS_WHY_INPUT));                                \
        CHECK(sweep_answers(&(by), ch, 1, &next, 0, GZ_SG_E_NUMBER, GZS_WHY_CHANNEL));                                 \
    } while (0)
    CHECK(held(&m0) != NULL && held(&m0)->n_members == NM);
    SWEEP_RULES(m0, mx);                            /* the terms met: the sweep's rules alone refuse */
    CHECK(sweep_answers(&m0, mx, 0, &good, 0, GZ_SG_OK, GZS_WHY_NONE));
    /* other terms while the channel is bound and its sweep on record: no hold; the sweep's answers as before, but
     * that index 20 is now inside the window of the mark the sweep itself moved, and the channel's pin refuses it */
    for (i = 0; i < 3; i++) {
        CHECK(B[i].p.tree_feerate == RATE[i]);
        CHECK(hold(&m0, &TS, &B[i], NULL) == GZ_SG_E_HOLD && hold(&h0, &TS, &B[i], NULL) == GZ_SG_E_HOLD);
        CHECK(held(&m0) != NULL && held(&m0)->n_members == 0);
        SWEEP_RULES(m0, mx);
        CHECK(sweep_answers(&m0, mx, 0, &good, 0, GZ_SG_OK, GZS_WHY_NONE));
    }
    /* the same member's signer started again and offered other terms only: no hold, no channel, and so no sweep,
     * though the request is the one signed above. Kills solo-terms-skipped with the sweep compiled in */
    for (i = 0; i < 3; i++) {
        party_init(&m1, GZ_SG_ROLE_MEMBER, "member 0");
        party_slot(&m1, TS.od, 3);
        CHECK(memcmp(m1.factory, m0.factory, 33) == 0);
        CHECK(hold(&m1, &TS, &B[i], NULL) == GZ_SG_E_HOLD && held(&m1) == NULL);
        CHECK(bind_solo(&m1, 70, h0.factory, B[i].tree, 1, 1, &x, txid, &a) == GZ_SG_E_ARG && x == 0);
        CHECK(sweep_answers(&m1, mx, 0, &good, 0, GZ_SG_E_SLOT, GZS_WHY_CHANNEL));
        CHECK(memcmp(m1.sg->msweep, none, sizeof none) == 0);
        party_free(&m1);
    }
#undef SWEEP_RULES
    party_free(&h0);
    party_free(&m0);
    prop_free(&G);
    for (i = 0; i < 3; i++) prop_free(&B[i]);
}
#endif

#else
/* The order rule (SOLO-TREE.md 6): built as the product is, no build before
 * the exit piece (solo-4, GZ_TREE_BUILDER_VERSION_MAX 3) holds a solo
 * factory: the hold is refused and leaves nothing, so nothing binds; the
 * rule-1 factory in the same wallet holds and binds as before. */
static void order_rule(void)
{
    party_t m0;
    terms_t TS;
    prop_t PS;
    uint8_t mf[NM][33], mc[NM][33], txid[32];
    gz_sg_ch_t x;
    uint64_t a = 0;
    memset(&PS, 0, sizeof PS);
    CHECK(GZ_TREE_BUILDER_VERSION_MAX < 3u);
    member_keys(mf, mc);
    party_init(&m0, GZ_SG_ROLE_MEMBER, "member 0");
    party_slot(&m0, TA.od, 1);   /* M[0]'s seat in lobby A: the same seed and index */
    CHECK(hold(&m0, &TA, &PA, NULL) == GZ_SG_OK && held(&m0)->leaf_form == GZ_TREE_LEAF_FORM_PAIR);
    terms_make(&TS, HPUB, 2, "lobby S", &HKP, 1);
    party_slot(&m0, TS.od, 3);
    memcpy(mf[0], m0.factory, 33);
    memcpy(mc[0], m0.contribution, 33);
    prop_build_solo(&PS, &TS, H.factory, HPUB, (const uint8_t(*)[33])mf, (const uint8_t(*)[33])mc,
                    (const uint8_t(*)[34])PSCR, "funding S", "S1");
    prop_sign_key(&PS, &TS, &HKP);   /* the host's long-term key: H holds no slot of lobby S */
    CHECK(hold(&m0, &TS, &PS, NULL) == GZ_SG_E_HOLD && held(&m0) == NULL);
    /* no solo hold: a bind without a kickoff is malformed for this scope, and nothing binds */
    CHECK(bind_solo(&m0, 2, H.factory, PS.tree, 0, 0, &x, txid, &a) == GZ_SG_E_ARG && x == 0);
    party_free(&m0);
    prop_free(&PS);
}
#endif

/* ---- a host and a member in two processes, exchanging only bytes ---- */

static int put(int fd, const void *b, uint32_t n)
{
    const uint8_t *p = b;
    uint8_t l[4] = {(uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24)};
    if (write(fd, l, 4) != 4) return 0;
    while (n) {
        ssize_t w = write(fd, p, n);
        if (w <= 0) return 0;
        p += w;
        n -= (uint32_t)w;
    }
    return 1;
}

static uint32_t get(int fd, uint8_t *b, uint32_t cap)
{
    uint8_t l[4];
    uint32_t n, got = 0;
    if (read(fd, l, 4) != 4) return 0;
    n = (uint32_t)l[0] | (uint32_t)l[1] << 8 | (uint32_t)l[2] << 16 | (uint32_t)l[3] << 24;
    if (n > cap) return 0;
    while (got < n) {
        ssize_t r = read(fd, b + got, n - got);
        if (r <= 0) return 0;
        got += (uint32_t)r;
    }
    return n;
}

/* The member process: its own signer from its own seed; the bytes it reads
 * are all it knows of the round. It answers, for each set: the hold's
 * answer, the bind's, the funding txid and amount. */
static int member_process(int in, int out)
{
    static uint8_t ob[GZ_TERMS_OUTER_MAX], cb[GZ_TERMS_CURRENT_MAX], msg[MSG_CAP], kick[GZ_TREE_MAX_TX],
        leaf[GZ_TREE_MAX_TX];
    uint8_t osig[64], csig[64], rid[32], hostf[33];
    party_t m;
    party_init(&m, GZ_SG_ROLE_MEMBER, "member 0");
    for (;;) {
        gz_sg_hold_in_t hi;
        gz_sg_ch_bind_t b;
        gz_sg_ch_t h = 0;
        uint8_t ans[2 + 32 + 8], txid[32];
        uint64_t amount = 0;
        uint32_t on, cn, mn, kn, ln;
        if (!(on = get(in, ob, sizeof ob))) break;
        cn = get(in, cb, sizeof cb);
        mn = get(in, msg, sizeof msg);
        if (!cn || !mn || get(in, osig, 64) != 64 || get(in, csig, 64) != 64 || get(in, rid, 32) != 32 ||
            get(in, hostf, 33) != 33 || !(kn = get(in, kick, sizeof kick)) || !(ln = get(in, leaf, sizeof leaf)))
            return 2;
        if (!m.slot.key_index) {   /* the slot of the lobby whose terms it accepted */
            gz_terms_outer_digest(ob, on, m.slot.scope);
            m.slot.key_index = 1;
            if (gz_sg_slot_add(m.sg, &m.slot, m.contribution, m.factory) != GZ_SG_OK) return 3;
        }
        memset(&hi, 0, sizeof hi);
        hi.propose = msg; hi.propose_len = mn;
        hi.outer = ob; hi.outer_len = on; hi.outer_sig = osig;
        hi.current = cb; hi.current_len = cn; hi.current_sig = csig;
        hi.signed_round_id = rid;
        hi.payout_index = PIDX;
        ans[0] = (uint8_t)gz_sg_tree_hold(m.sg, &m.slot, &hi);
        memset(&b, 0, sizeof b);
        b.c = 1;
        if (gz_sg_ch_index(m.sg, &m.slot, b.c) != GZ_SG_OK) return 5;   /* B9-4: the node's record of c */
        memcpy(b.other_factory, hostf, 33);
        b.kickoff = kick; b.kickoff_len = kn;
        b.leaf = leaf; b.leaf_len = ln;
        b.incarnation = 1;
        b.own_completed = b.other_signed = GZ_SG_CH_NONE;
        ans[1] = (uint8_t)gz_sg_ch_bind(m.sg, &m.slot, &b, &h, txid, &amount);
        memcpy(ans + 2, txid, 32);
        le64(ans + 34, amount);
        if (h) gz_sg_ch_unbind(m.sg, h);
        if (!put(out, ans, sizeof ans)) return 4;
    }
    party_free(&m);
    return 0;
}

static int send_set(int fd, const terms_t *t, const prop_t *P, const uint8_t *msg, size_t mn)
{
    const gz_tree_t *T = P->tree;
    const gz_tree_node_t *s = &T->node[T->leaf_state[0]], *k = &T->node[s->parent];
    return put(fd, t->ob, (uint32_t)t->on) && put(fd, t->cb, (uint32_t)t->cn) && put(fd, msg, (uint32_t)mn) &&
           put(fd, t->osig, 64) && put(fd, t->csig, 64) && put(fd, P->round_id, 32) && put(fd, H.factory, 33) &&
           put(fd, k->tx, k->tx_len) && put(fd, s->tx, s->tx_len);
}

static void two_processes(void)
{
    int down[2], up[2], status = 0;
    pid_t pid;
    uint8_t ans[42], bad[MSG_CAP], txid[32];
    gz_sg_ch_t hh;
    uint64_t ah = 0, am = 0;
    const uint8_t *leaf_txid = PA.tree->node[PA.tree->leaf_state[0]].txid;
    CHECK(pipe(down) == 0 && pipe(up) == 0);
    fflush(NULL);
    pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        int rc;
        close(down[1]);
        close(up[0]);
        rc = member_process(down[0], up[1]);
        _exit(rc);
    }
    close(down[0]);
    close(up[1]);
    /* the host process: its own hold and bind of member 1's channel (the earlier binds released) */
    for (uint32_t i = 1; i <= GZ_SG_CH_MAX; i++) gz_sg_ch_unbind(H.sg, i);
    CHECK(bind_on(&H, 30, M[0].factory, PA.tree, 0, 1, NULL, 0, &hh, txid, &ah) == GZ_SG_OK && ah == CHAN_T1D2);
    /* the bytes of the round, as the member's node would hand them on */
    CHECK(send_set(down[1], &TA, &PA, PA.msg, PA.msg_len));
    CHECK(get(up[0], ans, sizeof ans) == sizeof ans);
    for (int i = 0; i < 8; i++) am |= (uint64_t)ans[34 + i] << (8 * i);
    CHECK(ans[0] == GZ_SG_OK && ans[1] == GZ_SG_OK);
    CHECK(memcmp(ans + 2, txid, 32) == 0 && memcmp(ans + 2, leaf_txid, 32) == 0 && am == CHAN_T1D2);
    /* a proposal changed on the way (one byte of its records): no hold, no bind, in the other process too; the
     * earlier hold of the scope is gone with the failed rebuild (TH-3), so the bind is refused */
    memcpy(bad, PA.msg, PA.msg_len);
    bad[PA.hdr + 40] ^= 1;
    CHECK(send_set(down[1], &TA, &PA, bad, PA.msg_len));
    CHECK(get(up[0], ans, sizeof ans) == sizeof ans);
    CHECK(ans[0] == GZ_SG_E_HOLD && ans[1] == GZ_SG_E_HOLD);
    close(down[1]);
    CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    close(up[0]);
    gz_sg_ch_unbind(H.sg, hh);
}

/* A member process with no hold at all refuses to bind: the round's bytes
 * without the proposal's signature record cannot make one. */
static void two_processes_no_hold(void)
{
    int down[2], up[2], status = 0;
    pid_t pid;
    uint8_t ans[42];
    CHECK(pipe(down) == 0 && pipe(up) == 0);
    fflush(NULL);
    pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        close(down[1]);
        close(up[0]);
        _exit(member_process(down[0], up[1]));
    }
    close(down[0]);
    close(up[1]);
    CHECK(send_set(down[1], &TA, &PA, PA.msg, PA.msg_len - 66));   /* record 240 cut off */
    CHECK(get(up[0], ans, sizeof ans) == sizeof ans);
    CHECK(ans[0] == GZ_SG_E_HOLD && ans[1] == GZ_SG_E_HOLD);
    close(down[1]);
    CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    close(up[0]);
}

int main(int argc, char **argv)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    gz_tree_secp_crypto(ctx, &CR);
    world();
    if (argc > 1 && !strcmp(argv[1], "claim-delay")) {   /* the hostile suite's HH-38, alone */
        claim_delay_from_terms();
        two_factories_two_delays();
        for (uint32_t i = 0; i < NM; i++) party_free(&M[i]);
        party_free(&H);
        prop_free(&PA);
        secp256k1_context_destroy(ctx);
        return check_done();
    }
    hold_outcome();
    bind_outcome();
    no_hold_no_bind();
    binds_outside_the_hold();
    index_binds();
    hold_refusals();
    rehold_while_bound();
    round_id_is_the_trees();
    two_lobbies();
    claim_delay_from_terms();
    two_factories_two_delays();
    two_processes_no_hold();
    two_processes();
#if T_HOLDS_SOLO
    rs6();
    solo_hold_terms();
#ifdef GZ_SWEEP_TEST_HOOK
    solo_hold_and_sweep();
#endif
#else
    order_rule();
#endif
    for (uint32_t i = 0; i < NM; i++) party_free(&M[i]);
    party_free(&H);
    prop_free(&PA);
    secp256k1_context_destroy(ctx);
    return check_done();
}

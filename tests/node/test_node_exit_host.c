/* The host's role of the exit table in the composite (spec/exit.md 6.8;
 * Slice 1.5 P5 build steps 4 to 6; core/node/exitslot.c). INTERIM. The
 * member's role of the same table is tests/node/test_node_exit.c's.
 *
 * A host node with the signing engine, a funding engine over a stand-in
 * wallet port, and exit memory. A host lobby and its Complete signing round
 * are put in place by hand (the round's proposal encoded as the engine saves
 * it, the tree built from the lobby's terms); the funding engine's factory is
 * put in place broadcast. Every signature is a real BIP 340 signature: the
 * tree crypto provider here aggregates keys to a key whose secret the test
 * knows, so the composite's own verifier (exitslot.c, xs_verify) checks
 * signatures the test made (tree_test.h's test keys), and refuses one it did not.
 *
 * Outcomes asserted: what the funding's live batch holds (the live record
 * and exit_plan in ONE batch), the plan's outpoint and owed bits, the tip of
 * the automatic start, the root kickoff's broadcast bytes (its txid and its
 * signature), the recover command's records and answers, what a restart
 * loads and sends again, and the slot count of D33. */
#include "../tree/tree_test.h"
#include "../lobby/lobby_test.h"
#include "node_test.h"
#include "gazpacho/feecap.h"
#include "internal.h"
#include "gazpacho/round_msg.h"
#include "gazpacho/exit_engine.h"
#include "gazpacho/close_member.h"
#include "gazpacho/view.h"
#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>

#define NMEMBERS 3u
#define TIP0 300000u

static uint8_t SCOPE[32];

/* ---- the tree crypto provider: an aggregate whose secret the test knows ---- */

typedef struct {
    uint8_t q[32];
    char label[80];   /* the test key's label (tree_test.h): its secret signs for q */
} fk_t;
static fk_t FK[512];
static size_t NFK;

/* A test key labelled by the hash of `data`: its label, and its x-only key. */
static void fk_key(const uint8_t *data, size_t len, char label[80], uint8_t x[32])
{
    uint8_t h[32], pub[33];
    memcpy(label, "exit fk ", 8);
    tr_sha256(data, len, h);
    tohex(h, 32, label + 8);
    test_pub(label, pub);
    memcpy(x, pub + 1, 32);
}

static int fk_point(void *ctx, const uint8_t pub[33])
{
    secp256k1_pubkey pk;
    (void)ctx;
    return secp256k1_ec_pubkey_parse(test_ctx(), &pk, pub, 33);
}

static int fk_verify(void *ctx, const uint8_t msg[32], const uint8_t pub[33], const uint8_t sig[64])
{
    secp256k1_xonly_pubkey xp;
    (void)ctx;
    return secp256k1_xonly_pubkey_parse(test_ctx(), &xp, pub + 1) && secp256k1_schnorrsig_verify(test_ctx(), sig, msg, 32, &xp);
}

static int fk_agg(void *ctx, const uint8_t first[33], const uint8_t (*rest)[33], size_t n_rest, const uint8_t *merkle,
                  uint8_t internal[32], uint8_t output[32])
{
    uint8_t buf[33 * 40 + 40], tk[80 + 32];
    char label[80];
    size_t at = 0, ll;
    (void)ctx;
    if (n_rest > 38) return 0;
    memcpy(buf, first, 33); at = 33;
    for (size_t k = 0; k < n_rest; k++) { memcpy(buf + at, rest[k], 33); at += 33; }
    fk_key(buf, at, label, internal);
    /* the "tweaked" key: another test key, from the internal key's label and the merkle root */
    ll = strlen(label);
    memcpy(tk, label, ll);
    if (merkle) memcpy(tk + ll, merkle, 32); else memset(tk + ll, 0xee, 32);
    fk_key(tk, ll + 32, label, output);
    for (size_t k = 0; k < NFK; k++)
        if (memcmp(FK[k].q, output, 32) == 0) return 1;
    if (NFK == sizeof FK / sizeof FK[0]) abort();
    memcpy(FK[NFK].q, output, 32);
    memcpy(FK[NFK].label, label, sizeof label);
    NFK++;
    return 1;
}

static gz_tree_crypto_t CRYPTO = {NULL, fk_point, fk_verify, fk_agg};

/* BIP 340 by the secret of a spent P2TR script's key (the test key behind it). */
static void fk_sign(const uint8_t script[34], const uint8_t msg[32], uint8_t sig[64])
{
    for (size_t k = 0; k < NFK; k++)
        if (memcmp(FK[k].q, script + 2, 32) == 0) {
            test_sign(FK[k].label, msg, sig);
            return;
        }
    abort();
}

/* ---- the ports ------------------------------------------------------------------ */

/* The program's exit port (node_exit.h), recorded. The sweep it builds is a stand-in with the shape the engine
 * checks (version 3, the inputs in order, their sequences, the lock time, one witness item each), paying
 * everything less 200 sat to one output. */
static unsigned SWEEP_CALLS, HOLD_CALLS, TAKE_CALLS;
static int HOLD_OK = 1, TAKE_OK = 1, SWEEP_FAILS = 0;   /* SWEEP_FAILS: the next sweeps refused */
static uint32_t NEXT_DEST = 7;
static gz_node_exit_key_t HOLD_KEY, SWEEP_KEY;
static gz_tree_build_in_t HOLD_IN;
static uint8_t HOLD_HOST[33], HOLD_ROOT[32];
static uint16_t HOLD_NODES;
static uint32_t HOLD_PIN, SWEEP_DEST, SWEEP_LOCK, SWEEP_RATE;
static size_t SWEEP_N;
static gz_xe_sweep_in_t SWEEP_IN[64];

static struct { int used; uint8_t scope[32]; } HELD[8];
static unsigned RELEASE_CALLS;
static int port_hold(void *ctx, const gz_node_exit_key_t *k, const gz_tree_build_in_t *in, const gz_tree_t *tree,
                     uint32_t pin)
{
    (void)ctx;
    HOLD_CALLS++;
    HOLD_KEY = *k;
    HOLD_IN = *in;
    memcpy(HOLD_HOST, in->host_key, 33);
    memcpy(HOLD_ROOT, tree->node[0].txid, 32);
    HOLD_NODES = tree->n_nodes;
    HOLD_PIN = pin;
    if (!HOLD_OK) return 0;
    {
        int free_at = -1;
        for (int j = 0; j < 8; j++) {
            if (HELD[j].used && memcmp(HELD[j].scope, k->scope, 32) == 0) return 1;   /* held again (a restart's) */
            if (!HELD[j].used && free_at < 0) free_at = j;
        }
        if (free_at < 0) return 0;                                /* the signer's room (GZ_SG_SWEEP_MAX_TREES) */
        HELD[free_at].used = 1;
        memcpy(HELD[free_at].scope, k->scope, 32);
    }
    return 1;
}

/* The trees the fake signer holds, at most 8 as the real one (signer.h GZ_SG_SWEEP_MAX_TREES). */
static void port_release(void *ctx, const uint8_t scope[32])
{
    (void)ctx;
    RELEASE_CALLS++;
    for (int k = 0; k < 8; k++)
        if (HELD[k].used && memcmp(HELD[k].scope, scope, 32) == 0) HELD[k].used = 0;
}

static uint32_t FLOOR_NEXT;
static unsigned FLOOR_CALLS;
static void port_floor(void *ctx, uint32_t next)
{
    (void)ctx;
    FLOOR_CALLS++;
    FLOOR_NEXT = next;
}

static int held_n(void)
{
    int n = 0;
    for (int k = 0; k < 8; k++) n += HELD[k].used;
    return n;
}

static int port_take(void *ctx, const uint8_t scope[32], uint32_t *index)
{
    (void)ctx; (void)scope;
    TAKE_CALLS++;
    if (!TAKE_OK) return 0;
    *index = NEXT_DEST;
    return 1;
}

static void put32le(uint8_t *p, uint32_t v) { for (int b = 0; b < 4; b++) p[b] = (uint8_t)(v >> (8 * b)); }

static int port_sweep(void *ctx, const gz_node_exit_key_t *k, uint32_t dest, const gz_xe_sweep_in_t *in, size_t n,
                      uint32_t locktime, uint32_t rate, uint8_t *tx, size_t cap, size_t *tx_len)
{
    size_t at = 0;
    uint64_t sum = 0;
    (void)ctx;
    SWEEP_CALLS++;
    SWEEP_KEY = *k;
    SWEEP_DEST = dest;
    SWEEP_LOCK = locktime;
    SWEEP_RATE = rate;
    SWEEP_N = n;
    for (size_t i = 0; i < n && i < 64; i++) SWEEP_IN[i] = in[i];
    if (SWEEP_FAILS > 0) {
        SWEEP_FAILS--;
        *tx_len = 0;
        return 0;
    }
    if (n > 64 || cap < 16 + n * (41 + 66) + 50) return 0;
    put32le(tx, 3); at = 4;
    tx[at++] = 0; tx[at++] = 1;                              /* segwit marker and flag */
    tx[at++] = (uint8_t)n;
    for (size_t i = 0; i < n; i++) {
        memcpy(tx + at, in[i].outpoint.txid, 32); at += 32;
        put32le(tx + at, in[i].outpoint.vout); at += 4;
        tx[at++] = 0;
        put32le(tx + at, in[i].csv ? in[i].csv : 0xfffffffdu); at += 4;
        sum += in[i].amount;
    }
    tx[at++] = 1;
    for (int b = 0; b < 8; b++) tx[at + b] = (uint8_t)((sum - 200) >> (8 * b));
    at += 8;
    tx[at++] = 34; tx[at++] = 0x51; tx[at++] = 0x20;
    memset(tx + at, (int)(dest & 0xff), 32); at += 32;
    for (size_t i = 0; i < n; i++) {
        tx[at++] = 1; tx[at++] = 64;
        memset(tx + at, 0x5a, 64); at += 64;
    }
    put32le(tx + at, locktime); at += 4;
    *tx_len = at;
    return 1;
}
static gz_node_exit_port_t PORT = {port_hold, port_take, port_sweep, NULL, NULL, port_release, port_floor, NULL};

static struct { uint8_t txid[32]; uint32_t height; int spends; gz_outpoint_t spent; } MINED[16];
static size_t N_MINED;
static int OWED_MEMBER = -1;
static int owed_hook(void *ctx, uint32_t member)
{
    (void)ctx;
    return (int)member == OWED_MEMBER ? GZ_XE_OWED_YES : GZ_XE_OWED_NO;
}

/* The wallet port: present so the host has a funding engine; never asked to plan here. */
static int w_plan(void *c, uint64_t a, const uint8_t sc[34], uint64_t fr, const gz_outpoint_t *ms, uint8_t *tx, size_t cap,
                  size_t *tl, gz_fund_prevout_t *pv, size_t mp, size_t *np)
{ (void)c; (void)a; (void)sc; (void)fr; (void)ms; (void)tx; (void)cap; (void)tl; (void)pv; (void)mp; (void)np; return 0; }
static uint8_t SIGNED_FUND[256];
static size_t SIGNED_FUND_LEN;
static int w_sign_plan(void *c, const uint8_t t[32], uint8_t *o, size_t cap, size_t *ol)
{ (void)c; (void)t; if (!SIGNED_FUND_LEN || cap < SIGNED_FUND_LEN) return 0; memcpy(o, SIGNED_FUND, SIGNED_FUND_LEN); *ol = SIGNED_FUND_LEN; return 1; }
static int w_adopt(void *c, const uint8_t *t, size_t l, const uint8_t s[34], uint64_t a) { (void)c; (void)t; (void)l; (void)s; (void)a; return 1; }
static int RELEASES;
static void w_release(void *c, const uint8_t *t, size_t l) { (void)c; (void)t; (void)l; RELEASES++; }
static int w_sb(void *c, const uint8_t t[32], uint32_t i, uint64_t f, uint8_t *o, size_t cap, size_t *ol)
{ (void)c; (void)t; (void)i; (void)f; (void)o; (void)cap; (void)ol; return 0; }
static int w_can_plan(void *c, uint64_t a, uint64_t f, uint64_t *h, size_t *n) { (void)c; (void)a; (void)f; *h = 1u << 30; *n = 1; return 1; }
static gz_wallet_port_t WALLET;

/* ---- the world --------------------------------------------------------------------- */

static h_t H;
static void *SIGN_MEM, *EXIT_MEM;
static gz_terms_outer_t TERMS;
static gz_tree_participant_t PARTS[NMEMBERS + 1];
static uint8_t FUND_TX[128];
static size_t FUND_TX_LEN;
static gz_outpoint_t FUNDING;
static gz_tree_t TREE;
static gz_tree_params_t PRM;
static uint8_t PROPOSAL[GZ_SIGN_MAX_PROPOSAL];
static size_t PROPOSAL_LEN;
static uint32_t END_HEIGHT;

static gz_node_t *node(void) { return H.n; }

/* A refusal word, printed when it is not the one expected. */
static int is(const char *got, const char *want)
{
    if (got && strcmp(got, want) == 0) return 1;
    printf("  got %s, wanted %s\n", got ? got : "(none)", want);
    return 0;
}

/* The check before funding (D33), as the signing outcome makes it: its actions executed into the harness's
 * journal. A pass appends exactly one save, exit_hold, with the tree's build inputs (rev2nd181 M1); a refusal
 * appends nothing. */
static const char *check_saving(const gz_sign_round_t *r)
{
    const char *why;
    gz_status_t st = GZ_ERR_CORRUPT;
    size_t holds = h_records_of(&H, GZ_XS_REC_HOLD);
    gz_action_list_reset(&H.list);
    node()->base = 0;
    why = gz_xs_check(node(), SCOPE, r, &H.list, &st);
    CHECK(st == GZ_OK);
    CHECK(why ? H.list.count == 0
              : H.list.count == 1 && H.list.slots[0].kind == GZ_ACTION_SAVE && H.list.slots[0].u.save.n_records == 1 &&
                    H.list.slots[0].u.save.records[0].type == GZ_XS_REC_HOLD);
    h_execute(&H, &H.list);
    CHECK(h_records_of(&H, GZ_XS_REC_HOLD) == holds + (why ? 0u : 1u));
    return why;
}


static void *CL_MEM_H;
static int WITH_CLOSE;                 /* new_host gives the node close memory */

static uint64_t FEE_CAP_SAT;           /* B0-10: new_host's cfg.auto_fee_cap_sat (0: the default) */

static void new_host(uint32_t exit_slots)
{
    N_MINED = 0;
    SWEEP_CALLS = HOLD_CALLS = TAKE_CALLS = RELEASE_CALLS = 0;
    memset(HELD, 0, sizeof HELD);
    FLOOR_NEXT = FLOOR_CALLS = 0;
    HOLD_OK = TAKE_OK = 1;
    SWEEP_FAILS = 0;
    if (!SIGN_MEM) SIGN_MEM = malloc(gz_node_sign_size());
    if (!EXIT_MEM) EXIT_MEM = malloc(gz_node_exit_size());
    h_free(&H);
    h_init(&H, 1, 0);
    memset(&WALLET, 0, sizeof WALLET);
    WALLET.plan = w_plan; WALLET.sign_plan = w_sign_plan; WALLET.adopt = w_adopt; WALLET.release = w_release;
    WALLET.spend_back = w_sb; WALLET.can_plan = w_can_plan;
    H.cfg.secp = test_ctx();
    H.cfg.sign_mem = SIGN_MEM;
    H.cfg.sign_mem_size = gz_node_sign_size();
    H.cfg.tree_crypto = &CRYPTO;
    H.cfg.wallet = &WALLET;
    H.cfg.tip = TIP0;
    H.cfg.auto_fee_cap_sat = FEE_CAP_SAT;
    if (exit_slots) {
        H.cfg.exit_mem = EXIT_MEM;
        H.cfg.exit_mem_size = gz_node_exit_size();
        H.cfg.exit_slots = exit_slots;
        H.cfg.exit_port = &PORT;
        H.cfg.exit_owed = owed_hook;
    }
    if (WITH_CLOSE) {
        if (!CL_MEM_H) CL_MEM_H = calloc(1, gz_node_close_size());
        memset(CL_MEM_H, 0, gz_node_close_size());
        H.cfg.close_mem = CL_MEM_H;
        H.cfg.close_mem_size = gz_node_close_size();
    }
    h_new_node(&H);
    CHECK(h_start(&H) == GZ_OK);
    CHECK(node()->fund_on == 1 && gz_xs_host_on(node()) == (exit_slots != 0));
    CHECK(!exit_slots || (node()->n_exit == exit_slots && node()->xs_cap == exit_slots));
}

/* The proposal of the host's round, the tree it names, and the lobby's terms. */
static void make_factory(uint8_t tag)
{
    gz_tree_proposal_t p;
    gz_rmsg_propose_in_t in;
    gz_rmsg_wr_t w;
    uint8_t keys[NMEMBERS][33], internal[32], okey[32], rid[32], cid[32], hr[32], sig[64] = {0};
    char label[64];
    size_t at = 0;
    t1_terms(&TERMS);
    TERMS.deadline += tag;
    memset(SCOPE, 0, 32);
    SCOPE[0] = 0x5c; SCOPE[1] = tag;
    CHECK(gz_tree_params(&TERMS, NMEMBERS, &PRM) == GZ_TREE_P_OK);
    for (uint32_t k = 0; k <= NMEMBERS; k++) {
        snprintf(label, sizeof label, "exit test %u factory %u", tag, k);
        test_pub(label, PARTS[k].factory_key);
        snprintf(label, sizeof label, "exit test %u contribution %u", tag, k);
        test_pub(label, PARTS[k].contribution_key);
        memset(PARTS[k].bind_by_contribution, 0, 64);
        if (k) memcpy(keys[k - 1], PARTS[k].factory_key, 33);
    }
    CHECK(fk_agg(NULL, PARTS[0].factory_key, (const uint8_t(*)[33])keys, NMEMBERS, NULL, internal, okey));
    memset(&p, 0, sizeof p);
    p.purpose = 1;
    p.terms_version = 1;
    p.funding_script[0] = 0x51; p.funding_script[1] = 0x20;
    memcpy(p.funding_script + 2, okey, 32);
    p.funding_script_len = 34;
    p.funding_amount = PRM.funding_amount;
    /* The funding transaction: one input, the factory's output 0. */
    {
        uint8_t prev[32];
        memset(prev, tag, 32);
        FUND_TX[at++] = 2; FUND_TX[at++] = 0; FUND_TX[at++] = 0; FUND_TX[at++] = 0;
        FUND_TX[at++] = 1;
        memcpy(FUND_TX + at, prev, 32); at += 32;
        FUND_TX[at++] = 0; FUND_TX[at++] = 0; FUND_TX[at++] = 0; FUND_TX[at++] = 0;
        FUND_TX[at++] = 0;
        FUND_TX[at++] = 0xfd; FUND_TX[at++] = 0xff; FUND_TX[at++] = 0xff; FUND_TX[at++] = 0xff;
        FUND_TX[at++] = 1;
        gz_put_u64(FUND_TX + at, 0); for (int b = 0; b < 8; b++) FUND_TX[at + b] = (uint8_t)(p.funding_amount >> (8 * b));
        at += 8;
        FUND_TX[at++] = 34;
        memcpy(FUND_TX + at, p.funding_script, 34); at += 34;
        FUND_TX[at++] = 0; FUND_TX[at++] = 0; FUND_TX[at++] = 0; FUND_TX[at++] = 0;
        FUND_TX_LEN = at;
    }
    gz_tx_txid(FUND_TX, FUND_TX_LEN, p.funding_txid);
    p.funding_vout = 0;
    memcpy(FUNDING.txid, p.funding_txid, 32);
    FUNDING.vout = 0;
    p.funding_tx = FUND_TX;
    p.funding_tx_len = FUND_TX_LEN;
    p.participants = PARTS;
    p.n_participants = NMEMBERS + 1;
    p.n_tiers = 1;
    END_HEIGHT = TIP0 + TERMS.lifetime_blocks + TERMS.winddown_blocks;
    p.end_height = END_HEIGHT;
    p.tree_anchors = 1;
    p.tree_feerate = PRM.tree_feerate;
    p.lstock_delay = GZ_TREE_LSTOCK_DEFAULT;
    p.fixed_levels = PRM.D;
    p.k = 1;
    p.layer_step = GZ_TREE_SLICE1_STEP;
    p.layer_states = GZ_TREE_SLICE1_STATES;
    p.nonces_due_ms = TERMS.step_timeout_ms;
    p.sigs_due_ms = TERMS.step_timeout_ms;
    /* The tree, as the host's builder makes it (the composite rebuilds it the same way). */
    CHECK(gz_sg_tree(node(), &TERMS, &p, &TREE));
    p.tier_sizes[0] = TREE.n_nodes;
    memset(rid, 0xa1, 32); memset(cid, 0xa2, 32); memset(hr, 0xa3, 32);
    memset(&in, 0, sizeof in);
    in.round_id = rid; in.check_id = cid; in.host_random = hr;
    in.has_attempt = 1; in.attempt = 1;
    in.p = &p;
    PROPOSAL_LEN = gz_rmsg_propose_encode(&in, PROPOSAL, sizeof PROPOSAL - 80);
    CHECK(PROPOSAL_LEN > 0);
    gz_rmsg_wr_init(&w, PROPOSAL + PROPOSAL_LEN, 80);
    gz_rmsg_put(&w, 240, sig, 64);
    CHECK(gz_rmsg_wr_ok(&w));
    PROPOSAL_LEN += w.n;
}

/* The host's open lobby in slot 0, with TERMS and SCOPE. */
static void put_lobby(int i)
{
    slot_t *s = &node()->slots[i];
    s->state = SLOT_OPEN;
    s->kind = SLOT_KIND_LOBBY;
    s->host = 1;
    s->node = node();
    memcpy(s->scope, SCOPE, 32);
    s->lobby.h.terms = TERMS;
    s->key_epoch = 3;
    s->key_index = 2 * (uint32_t)i + 5;
}

/* The host's Complete round of the tree, every transaction finally signed. */
static gz_sign_round_t *put_round(int i)
{
    gz_sign_round_t *r = &node()->sign->rounds[i];
    memset(r, 0, sizeof *r);
    r->state = GZ_SIGN_ROUND_COMPLETE;
    memcpy(r->def.outer_digest, SCOPE, 32);
    memcpy(r->def.funding_txid, FUNDING.txid, 32);
    r->def.funding_vout = FUNDING.vout;
    r->def.funding_amount = PRM.funding_amount;
    r->def.n_participants = NMEMBERS + 1;
    r->def.n_items = TREE.n_nodes;
    r->def.end_height = END_HEIGHT;
    for (uint16_t k = 0; k < TREE.n_nodes; k++) {
        uint8_t msg[32];
        CHECK(gz_sign_item_set_tx(&r->def, k, TREE.node[k].tx, TREE.node[k].tx_len));
        CHECK(gz_tx_sighash1(TREE.node[k].tx, TREE.node[k].tx_len, TREE.node[k].spent_amount, TREE.node[k].spent_script, 34, msg));
        fk_sign(TREE.node[k].spent_script, msg, r->final_sig[k]);
        r->have_final[k] = 1;
    }
    memcpy(r->proposal, PROPOSAL, PROPOSAL_LEN);
    r->proposal_len = (uint32_t)PROPOSAL_LEN;
    return r;
}

/* The funding engine's factory: signed and broadcast, its funding confirmed and buried. */
static void put_funding(int k, int state)
{
    gz_fund_factory_t *f = &node()->fund->fac[k];
    memset(f, 0, sizeof *f);
    f->used = 1;
    f->state = state;
    memcpy(f->scope, SCOPE, 32);
    f->funding = FUNDING;
    f->amount = PRM.funding_amount;
    memcpy(f->tx, FUND_TX, FUND_TX_LEN);
    f->tx_len = FUND_TX_LEN;
    f->n_in = 1;
    f->deadline = TIP0 + 1000;
    f->plan_tip = TIP0;
    f->plan_tip_known = 1;
}

/* ---- events ----------------------------------------------------------------------------- */

static void chain_ev(gz_chain_kind_t kind, uint32_t height)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = kind;
    ev.u.chain.height = height;
    CHECK(h_event(&H, &ev) == GZ_OK);
}

/* Fire the timers the node sets (the funding engine steps one change per tick) until none is set. */
static void pump(void)
{
    size_t m = 0;
    for (int k = 0; k < 64; k++) {
        uint64_t t = h_last_timer(&H, m);
        if (!t) return;
        m = h_mark(&H);
        CHECK(h_timer(&H, t) == GZ_OK);
    }
}

/* Transactions the test's chain holds: confirmed in a block at `height`. */
static void mine(const uint8_t txid[32], uint32_t height)
{
    memset(&MINED[N_MINED], 0, sizeof MINED[0]);
    memcpy(MINED[N_MINED].txid, txid, 32);
    MINED[N_MINED].height = height;
    for (uint16_t k = 0; k < TREE.n_nodes; k++)          /* a tree transaction: the outpoint it spends */
        if (memcmp(TREE.node[k].txid, txid, 32) == 0) {
            MINED[N_MINED].spends = 1;
            memcpy(MINED[N_MINED].spent.txid, TREE.node[k].spent_txid, 32);
            MINED[N_MINED].spent.vout = TREE.node[k].spent_vout;
        }
    N_MINED++;
}

/* A tip, synced, with every watch's answer: a mined watched transaction confirmed, every outpoint unspent. */
static void tip(uint32_t height)
{
    chain_ev(GZ_CHAIN_NEW_TIP, height);
    for (int i = 0; i < MAX_WATCHES; i++) {
        const watch_t *w = &node()->watches[i];
        gz_event_t ev;
        if (!w->used || !(w->mask & (1u << ENG_EXIT))) continue;
        for (size_t k = 0; w->is_tx && k < N_MINED; k++) {
            if (memcmp(MINED[k].txid, w->key, 32) != 0 || MINED[k].height > height) continue;
            memset(&ev, 0, sizeof ev);
            ev.kind = GZ_EVENT_CHAIN;
            ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
            memcpy(ev.u.chain.txid, w->key, 32);
            ev.u.chain.height = MINED[k].height;
            ev.u.chain.confirmations = height - MINED[k].height + 1;
            CHECK(h_event(&H, &ev) == GZ_OK);
        }
        for (size_t k = 0; !w->is_tx && k < N_MINED; k++) {
            if (!MINED[k].spends || MINED[k].height > height || memcmp(MINED[k].spent.txid, w->key, 32) != 0 ||
                MINED[k].spent.vout != gz_get_u32(w->key + 32))
                continue;
            memset(&ev, 0, sizeof ev);
            ev.kind = GZ_EVENT_CHAIN;
            ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
            ev.u.chain.outpoint = MINED[k].spent;
            memcpy(ev.u.chain.txid, MINED[k].txid, 32);
            ev.u.chain.height = MINED[k].height;
            ev.u.chain.confirmations = height - MINED[k].height + 1;
            CHECK(h_event(&H, &ev) == GZ_OK);
        }
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_CHAIN;
        ev.u.chain.kind = GZ_CHAIN_WATCH_SYNCED;
        ev.u.chain.is_tx = w->is_tx;
        memcpy(w->is_tx ? ev.u.chain.txid : ev.u.chain.outpoint.txid, w->key, 32);
        if (!w->is_tx) ev.u.chain.outpoint.vout = gz_get_u32(w->key + 32);
        CHECK(h_event(&H, &ev) == GZ_OK);
    }
    chain_ev(GZ_CHAIN_TIP_SYNCED, height);
    pump();
}

/* Records of `type` in batch b. */
static size_t in_batch(size_t b, uint32_t type)
{
    size_t n = 0;
    for (size_t k = 0; k < H.batches[b].n; k++) n += H.batches[b].recs[k].type == type;
    return n;
}

static int batch_of(uint32_t type)
{
    for (size_t b = H.n_batches; b-- > 0;)
        if (in_batch(b, type)) return (int)b;
    return -1;
}

/* The last command result's status and error. */
static unsigned last_result(char *err, size_t cap)
{
    for (size_t i = H.n_log; i-- > 0;) {
        unsigned st = 0;
        if (H.log[i].a.kind != GZ_ACTION_NOTIFY || strncmp(H.log[i].text, "result ", 7) != 0) continue;
        if (sscanf(H.log[i].text, "result %u", &st) != 1) return 0;
        snprintf(err, cap, "%s", strchr(H.log[i].text + 7, ' ') ? strchr(H.log[i].text + 7, ' ') + 1 : "");
        return st;
    }
    return 0;
}

static unsigned recover(const uint8_t scope[32], uint32_t rate, int with_rate, char *err)
{
    uint8_t r4[4];
    h_arg_t a[2] = {{12, scope, 32}, {14, r4, 4}};
    gz_put_u32(r4, rate);
    CHECK(h_cmd(&H, GZ_CMD_EXIT_RECOVER, a, with_rate ? 2 : 1) == GZ_OK);
    return last_result(err, 64);
}

/* The exit_started record's reason and rate (journal), from the last one saved. */
static int started_rec(uint8_t *why, uint32_t *rate)
{
    for (size_t b = H.n_batches; b-- > 0;)
        for (size_t k = 0; k < H.batches[b].n; k++) {
            gz_bytes_t v;
            if (H.batches[b].recs[k].type != GZ_XE_REC_STARTED) continue;
            if (gz_rec_find(H.batches[b].recs[k].bytes, 2, &v) != 1 || v.len != 1) return 0;
            *why = v.data[0];
            if (gz_rec_find(H.batches[b].recs[k].bytes, 8, &v) != 1 || v.len != 4) return 0;
            *rate = gz_get_u32(v.data);
            return 1;
        }
    return 0;
}

/* The root kickoff in the last call's list, as broadcast: 1 with its witness signature checked. */
static int kickoff_sent(const gz_sign_round_t *r)
{
    for (size_t i = 0; i < H.list.count; i++) {
        const gz_action_t *a = &H.list.slots[i];
        gz_bytes_t tx;
        uint8_t txid[32], bare[GZ_XE_MAX_SIGNED];
        size_t bl = 0;
        int had = 0;
        if (a->kind == GZ_ACTION_BROADCAST_PACKAGE) {
            tx = a->u.broadcast_package.txs;
            tx.len = a->u.broadcast_package.parent_len;
        } else if (a->kind == GZ_ACTION_BROADCAST) tx = a->u.broadcast.tx;
        else continue;
        if (!gz_xe_strip_witness(tx.data, tx.len, bare, sizeof bare, &bl, &had) || !had) continue;
        gz_tx_txid(bare, bl, txid);
        if (memcmp(txid, TREE.node[0].txid, 32) != 0) continue;
        /* the unsigned bytes the members signed, and the round's own final signature */
        return bl == TREE.node[0].tx_len && memcmp(bare, TREE.node[0].tx, bl) == 0 &&
               memcmp(tx.data + tx.len - 4 - 64, r->final_sig[0], 64) == 0;
    }
    return 0;
}

/* The command with rate 250, its list read before the save is confirmed (the broadcast's bytes are the list's):
 * 1 if the root kickoff the round signed is in it. */
static int recover_held(const gz_sign_round_t *r)
{
    uint8_t buf[128], c2[2], r4[4];
    size_t at = 0;
    gz_event_t ev;
    int sent;
    gz_put_u16(c2, GZ_CMD_EXIT_RECOVER);
    gz_put_u32(r4, 250);
    gz_rec_put(buf, sizeof buf, &at, 0, (const uint8_t *)"req-2", 5);
    gz_rec_put(buf, sizeof buf, &at, 8, c2, 2);
    gz_rec_put(buf, sizeof buf, &at, 12, SCOPE, 32);
    gz_rec_put(buf, sizeof buf, &at, 14, r4, 4);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_USER_COMMAND;
    ev.u.user.bytes.data = buf;
    ev.u.user.bytes.len = at;
    CHECK(h_handle_raw(&H, &ev) == GZ_OK);
    sent = kickoff_sent(r);
    h_confirm_all(&H);
    return sent;
}

/* ---- tests ------------------------------------------------------------------------------------ */

/* The plan before funding (D33): made from the round's own signed tree, refused otherwise. */
static void test_check_before_funding(void)
{
    gz_sign_round_t *r;
    new_host(2);
    make_factory(1);
    put_lobby(0);
    r = put_round(0);
    /* a signature the test did not make: refused, no slot taken */
    r->final_sig[0][5] ^= 1;
    CHECK(is(check_saving(r), "exit-plan-refused-signature"));   /* an INTERIM tree is not asked of the recovery: kills planfirst-asked-for-all */
    CHECK(gz_xs_find(node(), SCOPE) == NULL);
    r->final_sig[0][5] ^= 1;
    /* a transaction that is not the tree the lobby's terms give */
    gz_sign_item_txw(&r->def, 2)[10] ^= 1;
    CHECK(is(check_saving(r), "exit-plan-refused-tree"));
    gz_sign_item_txw(&r->def, 2)[10] ^= 1;
    /* a transaction with no final signature */
    r->have_final[0] = 0;
    CHECK(is(check_saving(r), "exit-plan-refused-unsigned"));   /* a cause of its own: not "another tree" (kills exit-unsigned-as-tree) */
    r->have_final[0] = 1;
    /* one transaction fewer */
    r->def.n_items--;
    CHECK(is(check_saving(r), "exit-plan-refused-tree"));
    r->def.n_items++;
    /* one transaction more than the tree (every one the tree has still the same) */
    memcpy(&r->def.items[r->def.n_items], &r->def.items[0], sizeof r->def.items[0]);
    r->have_final[r->def.n_items] = 1;
    r->def.n_items++;
    CHECK(is(check_saving(r), "exit-plan-refused-tree"));
    r->def.n_items--;
    memset(&r->def.items[r->def.n_items], 0, sizeof r->def.items[0]);
    r->have_final[r->def.n_items] = 0;
    CHECK(is(check_saving(NULL), "exit-plan-refused-no-round"));
    /* the lobby gone: no terms to rebuild from */
    node()->slots[0].state = SLOT_FREE;
    CHECK(is(check_saving(r), "exit-plan-refused-no-lobby"));
    node()->slots[0].state = SLOT_OPEN;
    /* a lobby we only joined: its terms are not ours to build the host's tree from */
    node()->slots[0].host = 0;
    CHECK(is(check_saving(r), "exit-plan-refused-no-lobby"));
    node()->slots[0].host = 1;
    /* the real tree: planned, its slot held, the engine holding no plan yet (nothing saved) */
    CHECK(check_saving(r) == NULL);
    CHECK(gz_xs_find(node(), SCOPE) != NULL && !gz_xs_find(node(), SCOPE)->have_plan);
    CHECK(h_records_of(&H, GZ_XE_REC_PLAN) == 0);
    /* the plan it made: this funding, this tree, the host's profile; then an owed bit from the hook */
    CHECK(memcmp(node()->xs_plan.funding.txid, FUNDING.txid, 32) == 0 && node()->xs_plan.funding.vout == 0);
    CHECK(node()->xs_plan.n_nodes == TREE.n_nodes && memcmp(node()->xs_plan.node[0].txid, TREE.node[0].txid, 32) == 0);
    CHECK(node()->xs_plan.profile == GZ_XE_PROFILE_INTERIM);
    CHECK(node()->xs_plan.owed[0] == 0);
    OWED_MEMBER = 1;
    CHECK(check_saving(r) == NULL);
    CHECK(node()->xs_plan.owed[0] == 0x02);                    /* member 1's bit, nobody else's */
    OWED_MEMBER = -1;
    CHECK_NO_NODE_ERROR(&H);
}

/* Every slot held by other lobbies: the check refuses, and takes none (D33 at the funding). */
static void test_check_no_room(void)
{
    gz_sign_round_t *r;
    uint8_t mine[32];
    new_host(2);
    make_factory(7);
    memcpy(mine, SCOPE, 32);
    SCOPE[2] = 1; put_lobby(1);
    SCOPE[2] = 2; put_lobby(2);
    memcpy(SCOPE, mine, 32);
    put_lobby(0);                                                  /* three hosted lobbies over two slots */
    r = put_round(0);
    CHECK(is(check_saving(r), "exit-plan-refused-slots"));
    CHECK(gz_xs_find(node(), SCOPE) == NULL);
    node()->slots[2].state = SLOT_FREE;                            /* one ends: room */
    CHECK(check_saving(r) == NULL && gz_xs_find(node(), SCOPE) != NULL);
    CHECK_NO_NODE_ERROR(&H);
}

/* No exit engine: no plan, no recovery command, no room. */
static void test_no_engine(void)
{
    char err[64];
    new_host(0);
    make_factory(2);
    put_lobby(0);
    CHECK(is(check_saving(put_round(0)), "exit-plan-refused-no-engine"));
    CHECK(gz_xs_room(node(), NULL) == 0 && gz_xs_room(node(), SCOPE) == 0);
    CHECK(recover(SCOPE, 0, 0, err) == 503 && strcmp(err, "exit_unavailable") == 0);
    CHECK_NO_NODE_ERROR(&H);
}

/* D33's count: open hosted lobbies, fundings that can still go live, unended recoveries, once by scope. */
static void test_room(void)
{
    uint8_t s2[32];
    new_host(2);
    make_factory(3);
    CHECK(gz_xs_room(node(), NULL) == 1);
    /* a member's lobby is not the host's to recover: not counted */
    SCOPE[3] = 0x31; put_lobby(2); node()->slots[2].host = 0;
    SCOPE[3] = 0x32; put_lobby(3); node()->slots[3].host = 0;
    SCOPE[3] = 0;
    CHECK(gz_xs_room(node(), NULL) == 1);
    put_lobby(0);
    CHECK(gz_xs_room(node(), NULL) == 1 && gz_xs_room(node(), SCOPE) == 1);
    /* its funding as well: the same scope, counted once */
    put_funding(0, GZ_FUND_ST_BROADCAST);
    CHECK(gz_xs_room(node(), NULL) == 1);
    /* a second lobby: full */
    memcpy(s2, SCOPE, 32);
    SCOPE[1] = 0x77;
    put_lobby(1);
    CHECK(gz_xs_room(node(), NULL) == 0 && gz_xs_room(node(), SCOPE) == 1 && gz_xs_room(node(), s2) == 1);
    /* the first lobby cancelled with its funding broadcast: still held */
    node()->slots[0].state = SLOT_FREE;
    CHECK(gz_xs_room(node(), NULL) == 0);
    /* every funding state that can go live holds it; Dead, Failed and Live free it */
    {
        static const int holds[] = {0, GZ_FUND_ST_AWAITING, GZ_FUND_ST_BROADCAST, GZ_FUND_ST_ABANDONED};
        static const int frees[] = {GZ_FUND_ST_DEAD, GZ_FUND_ST_FAILED, GZ_FUND_ST_LIVE, GZ_FUND_ST_LIVE_LATE};
        for (size_t k = 0; k < 4; k++) {
            node()->fund->fac[0].state = holds[k];
            CHECK(gz_xs_room(node(), NULL) == 0);
            node()->fund->fac[0].state = frees[k];
            CHECK(gz_xs_room(node(), NULL) == 1);
        }
    }
    /* a recovery not yet ended holds its slot; an ended one does not */
    {
        gz_xe_t *x = (gz_xe_t *)node()->xs_mem;              /* the table's entry 0 */
        memset(x, 0, sizeof *x);
        memset(&node()->xh->h[0], 0, sizeof node()->xh->h[0]);
        node()->xs_used[0] = 1;
        memcpy(x->scope, s2, 32);
        x->have_plan = 1;
        CHECK(gz_xs_room(node(), NULL) == 0);
        x->ended = 1;
        CHECK(gz_xs_room(node(), NULL) == 1);
        x->ended = 0;
        x->have_plan = 0;                                     /* a plan waiting for its funding: by its lobby */
        CHECK(gz_xs_room(node(), NULL) == 1);
        memset(x, 0, sizeof *x);
        node()->xs_used[0] = 0;
    }
    CHECK_NO_NODE_ERROR(&H);
}

/* Live: the plan saved in the funding's live batch; the automatic start at E - 11, not before; the root
 * kickoff the round signed, broadcast; a restart loads it and sends it again. */
/* The member's factory objects (view.h kind 4) a host's node emitted: none, its recovery is not a member exit. */
static size_t FAC_VIEWS;
static void fac_tap(void *h, uint32_t kind, gz_bytes_t b, size_t at)
{
    (void)h; (void)b; (void)at;
    if (kind == GZ_VIEW_FACTORY) FAC_VIEWS++;
}

static void test_live_auto_start_restart(void)
{
    gz_sign_round_t *r;
    size_t mark;
    int b;
    uint8_t why = 0;
    uint32_t rate = 0, auto_at;
    char err[64];
    new_host(2);
    H.on_view = fac_tap;
    FAC_VIEWS = 0;
    make_factory(4);
    put_lobby(0);
    r = put_round(0);
    CHECK(check_saving(r) == NULL);
    put_funding(0, GZ_FUND_ST_BROADCAST);
    node()->fund->fac[0].conf = node()->fund->cfg.burial;
    node()->fund->fac[0].conf_height = TIP0 + 1;
    mark = h_mark(&H);
    tip(TIP0 + node()->fund->cfg.burial);
    /* the funding engine's live record and exit_plan: one batch */
    CHECK(node()->fund->fac[0].state == GZ_FUND_ST_LIVE || !node()->fund->fac[0].used);
    b = batch_of(GZ_XE_REC_PLAN);
    CHECK(b >= 0 && in_batch((size_t)b, GZ_XE_REC_PLAN) == 1);
    CHECK(b >= 0 && in_batch((size_t)b, GZ_FUND_REC_STATUS) == 1);
    CHECK(h_records_of(&H, GZ_XE_REC_PLAN) == 1);
    CHECK(h_said(&H, mark, "exit-planned"));
    CHECK(gz_xs_find(node(), SCOPE) && gz_xs_find(node(), SCOPE)->have_plan && !gz_xs_find(node(), SCOPE)->started);
    auto_at = gz_xe_auto_begin(&gz_xs_find(node(), SCOPE)->plan);
    CHECK(auto_at == END_HEIGHT - 11u);
    /* the planned engine watches the funding outpoint */
    {
        uint8_t key[36];
        int found = 0;
        memcpy(key, FUNDING.txid, 32);
        gz_put_u32(key + 32, FUNDING.vout);
        for (int i = 0; i < MAX_WATCHES; i++)
            found |= node()->watches[i].used && !node()->watches[i].is_tx && memcmp(node()->watches[i].key, key, 36) == 0 &&
                     (node()->watches[i].mask & (1u << ENG_EXIT));
        CHECK(found);
    }
    /* the recover command on an unknown scope, and with a bad rate field */
    {
        uint8_t other[32];
        memset(other, 0x99, 32);
        CHECK(recover(other, 0, 0, err) == 404 && strcmp(err, "no_recovery_plan") == 0);
        CHECK(h_cmd(&H, GZ_CMD_EXIT_RECOVER, (h_arg_t[]){{12, SCOPE, 32}, {14, SCOPE, 3}}, 2) == GZ_OK);
        CHECK(last_result(err, sizeof err) == 400);
    }
    /* E - 12: nothing */
    tip(auto_at - 1);
    CHECK(h_records_of(&H, GZ_XE_REC_STARTED) == 0 && !gz_xs_find(node(), SCOPE)->started);
    /* E - 11: started by itself (reason 4, the default rate), the root kickoff broadcast */
    chain_ev(GZ_CHAIN_NEW_TIP, auto_at);
    tip(auto_at);
    CHECK(h_records_of(&H, GZ_XE_REC_STARTED) == 1 && started_rec(&why, &rate));
    CHECK(why == GZ_XE_WHY_HOST_AUTO && rate == GZ_XE_RATE_DEFAULT);
    CHECK(gz_xs_find(node(), SCOPE)->started);
    CHECK(FAC_VIEWS == 0);                                          /* planned and started: no member exit's object */
    /* the call after the start adds nothing */
    CHECK(recover(SCOPE, 0, 0, err) == 409 && strcmp(err, "not_yet") == 0);
    CHECK(h_records_of(&H, GZ_XE_REC_STARTED) == 1);
    CHECK(SWEEP_CALLS == 0);                                        /* nothing due before E - 5 */
    CHECK_NO_NODE_ERROR(&H);
    /* a restart: the slot comes back by scope, started, and the kickoff is sent again */
    {
        size_t m0;
        gz_status_t st;
        /* The funding engine's records name a plan this test put in memory, not in the journal: they go,
         * so that the start loads what the exit engine saved, as it would beside a real funding's. */
        for (size_t b2 = 0; b2 < H.n_batches; b2++)
            for (size_t k = 0; k < H.batches[b2].n; k++)
                if ((H.batches[b2].recs[k].type >> 16) == 0x0003u) H.batches[b2].recs[k].type = (uint32_t)GZ_AREA_TEST_SLOT << 16;   /* read and ignored */
        m0 = h_mark(&H);
        st = h_restart(&H);
        if (st != GZ_OK) printf("  restart: status %d area %u\n", (int)st, (unsigned)gz_node_error_area(H.n));
        CHECK(st == GZ_OK);
        CHECK(gz_xs_find(node(), SCOPE) && gz_xs_find(node(), SCOPE)->started && gz_xs_find(node(), SCOPE)->have_plan);
        CHECK(h_records_of(&H, GZ_XE_REC_STARTED) == 1);                /* nothing saved again */
        tip(auto_at + 1);
        CHECK(h_count(&H, m0, GZ_ACTION_BROADCAST_PACKAGE) > 0);
    }
    CHECK_NO_NODE_ERROR(&H);
}

/* The kickoff's bytes at the start: the round's tree, the round's signature. */
static void test_recover_command(void)
{
    gz_sign_round_t *r;
    char err[64];
    uint8_t why = 0;
    uint32_t rate = 0;
    int sent;
    new_host(2);
    make_factory(5);
    put_lobby(0);
    r = put_round(0);
    CHECK(check_saving(r) == NULL);
    /* not live yet: no plan in the engine */
    CHECK(recover(SCOPE, 0, 0, err) == 404 && strcmp(err, "no_recovery_plan") == 0);
    put_funding(0, GZ_FUND_ST_BROADCAST);
    node()->fund->fac[0].conf = node()->fund->cfg.burial;
    node()->fund->fac[0].conf_height = TIP0 + 1;
    tip(TIP0 + node()->fund->cfg.burial);
    CHECK(gz_xs_find(node(), SCOPE) && gz_xs_find(node(), SCOPE)->have_plan);
    /* planned at this tip, its funding watch not answered yet: the chain is in doubt, nothing saved */
    CHECK(recover(SCOPE, 0, 0, err) == 409 && strcmp(err, "chain_in_doubt") == 0);
    CHECK(h_records_of(&H, GZ_XE_REC_STARTED) == 0);
    tip(TIP0 + node()->fund->cfg.burial + 1);
    /* a typed rate: saved in exit_started with reason 3; the kickoff sent in the same call */
    sent = recover_held(r);
    {
        unsigned st = last_result(err, sizeof err);
        if (st != 202) printf("  recover: %u %s\n", st, err);
        CHECK(st == 202);
    }
    CHECK(started_rec(&why, &rate) && why == GZ_XE_WHY_HOST_RECOVER && rate == 250);
    CHECK(sent);
    CHECK(recover(SCOPE, 0, 0, err) == 409 && strcmp(err, "not_yet") == 0);
    CHECK(h_records_of(&H, GZ_XE_REC_STARTED) == 1);
    /* a broadcast result reaches it (each engine ignores another's) */
    {
        gz_event_t ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_CHAIN;
        ev.u.chain.kind = GZ_CHAIN_BROADCAST_RESULT;
        ev.u.chain.outcome = GZ_BROADCAST_REFUSED;
        memcpy(ev.u.chain.txid, TREE.node[0].txid, 32);
        CHECK(h_event(&H, &ev) == GZ_OK);
    }
    /* the kickoff again at the next tip */
    {
        size_t m0 = h_mark(&H);
        tip(TIP0 + node()->fund->cfg.burial + 2);
        CHECK(h_count(&H, m0, GZ_ACTION_BROADCAST_PACKAGE) > 0);
    }
    CHECK_NO_NODE_ERROR(&H);
}

/* The cooperative close beside the host's exit slot (closeslot.c; qr214 H2, L1):
 * - CLOSE_BASIS_AT_CHECK and CLOSE_BASIS_JOINS: the check before funding saves the close's basis in exit_hold's
 *   own batch, so that no restart sees the slot without it;
 * - CLOSE_NOT_IN_RECOVERY: once the host's recovery has started (exit_started), its close command is refused
 *   409 recovering and sends nothing: its root kickoff is on its way, a close would race it. */
static void test_close_beside_recovery(void)
{
    gz_sign_round_t *r;
    char err[64];
    h_arg_t a[1] = {{12, SCOPE, 32}};
    WITH_CLOSE = 1;
    new_host(2);
    WITH_CLOSE = 0;
    make_factory(7);
    put_lobby(0);
    r = put_round(0);
    r->def.purpose = 1;                                  /* a creation round, as the engine holds it: */
    {                                                    /* its proposal in its envelope */
        size_t hn = gz_rmsg_header(r->proposal, sizeof r->proposal, GZ_KIND_ROUND_PROPOSE, SCOPE);
        CHECK(hn > 0 && hn + PROPOSAL_LEN <= sizeof r->proposal);
        memcpy(r->proposal + hn, PROPOSAL, PROPOSAL_LEN);
        r->proposal_len = (uint32_t)(hn + PROPOSAL_LEN);
    }
    {
        gz_status_t st = GZ_ERR_CORRUPT;
        gz_action_list_reset(&H.list);
        node()->base = 0;
        CHECK(gz_xs_check(node(), SCOPE, r, &H.list, &st) == NULL && st == GZ_OK);
        CHECK(H.list.count == 1 && H.list.slots[0].kind == GZ_ACTION_SAVE && H.list.slots[0].u.save.n_records == 2);
        CHECK(H.list.slots[0].u.save.records[0].type == GZ_XS_REC_HOLD);
        CHECK(H.list.slots[0].u.save.records[1].type == GZ_CL_REC_BASIS);
        h_execute(&H, &H.list);
    }
    put_funding(0, GZ_FUND_ST_BROADCAST);
    node()->fund->fac[0].conf = node()->fund->cfg.burial;
    node()->fund->fac[0].conf_height = TIP0 + 1;
    tip(TIP0 + node()->fund->cfg.burial);
    tip(TIP0 + node()->fund->cfg.burial + 1);
    CHECK(gz_xs_find(node(), SCOPE) && gz_xs_find(node(), SCOPE)->have_plan);
    /* before the recovery: the close is not refused for it (this host has no destination port: 503) */
    CHECK(h_cmd(&H, GZ_CMD_CLOSE, a, 1) == GZ_OK);
    CHECK(last_result(err, sizeof err) == 503 && strcmp(err, "close_unavailable") == 0);
    (void)recover_held(r);
    CHECK(h_records_of(&H, GZ_XE_REC_STARTED) == 1);
    size_t m = h_mark(&H);
    CHECK(h_cmd(&H, GZ_CMD_CLOSE, a, 1) == GZ_OK);
    CHECK(last_result(err, sizeof err) == 409 && strcmp(err, "recovering") == 0);
    CHECK(h_count(&H, m, GZ_ACTION_SEND) == 0 && h_count(&H, m, GZ_ACTION_SAVE) == 0);
    CHECK_NO_NODE_ERROR(&H);
}

/* CLOSE_SPEND_NOT_EXIT and CLOSE_SPEND_OURS on the host, whose recovery engines watch the funding: its held
 * close (close_status sent, from the journal) mined and buried is the close's spend, not a foreign one: no
 * unexplained spend, no recovery started, nothing broadcast but the close; the exit ends once, by the close. */
static gz_status_t restart_exit_only(void);

static void test_close_spend_host(void)
{
    gz_sign_round_t *r;
    static uint8_t st[2048];
    uint8_t ctx_id[32], round[32], fund[36], v[8], one = GZ_CS_SENT, tx[200];
    size_t at = 0;
    WITH_CLOSE = 1;
    new_host(2);
    WITH_CLOSE = 0;
    make_factory(7);
    put_lobby(0);
    r = put_round(0);
    r->def.purpose = 1;
    {
        size_t hn = gz_rmsg_header(r->proposal, sizeof r->proposal, GZ_KIND_ROUND_PROPOSE, SCOPE);
        CHECK(hn > 0 && hn + PROPOSAL_LEN <= sizeof r->proposal);
        memcpy(r->proposal + hn, PROPOSAL, PROPOSAL_LEN);
        r->proposal_len = (uint32_t)(hn + PROPOSAL_LEN);
    }
    {
        gz_status_t xst = GZ_ERR_CORRUPT;
        gz_action_list_reset(&H.list);
        node()->base = 0;
        CHECK(gz_xs_check(node(), SCOPE, r, &H.list, &xst) == NULL && xst == GZ_OK);
        h_execute(&H, &H.list);
    }
    put_funding(0, GZ_FUND_ST_BROADCAST);
    node()->fund->fac[0].conf = node()->fund->cfg.burial;
    node()->fund->fac[0].conf_height = TIP0 + 1;
    tip(TIP0 + node()->fund->cfg.burial);
    CHECK(gz_xs_find(node(), SCOPE) && gz_xs_find(node(), SCOPE)->have_plan);
    /* the host's close, held and sent (as on_held writes it), then a restart */
    memset(ctx_id, 0xc1, 32);
    memset(round, 0xd2, 32);
    memset(tx, 0x03, sizeof tx);
    gz_close_outpoint(FUNDING.txid, FUNDING.vout, fund);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_SCOPE, SCOPE, 32) == GZ_OK);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_FUNDING, fund, 36) == GZ_OK);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_TXID, ctx_id, 32) == GZ_OK);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_ROUND, round, 32) == GZ_OK);
    gz_put_u64(v, 1000);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_AMOUNT, v, 8) == GZ_OK);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_STATE, &one, 1) == GZ_OK);
    gz_put_u32(v, 0);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_HEIGHT, v, 4) == GZ_OK);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_TX, tx, sizeof tx) == GZ_OK);
    h_add_batch(&H, H.incarnation, ++H.seq, GZ_CLOSE_REC_STATUS, st, at);
    CHECK(restart_exit_only() == GZ_OK);
    CHECK(gz_xs_find(node(), SCOPE) && gz_xs_find(node(), SCOPE)->have_plan);
    size_t m = h_mark(&H);
    uint32_t h0 = TIP0 + node()->fund->cfg.burial + 2;
    memset(&MINED[N_MINED], 0, sizeof MINED[0]);         /* the close, mined: it spends the funding */
    memcpy(MINED[N_MINED].txid, ctx_id, 32);
    MINED[N_MINED].height = h0;
    MINED[N_MINED].spends = 1;
    MINED[N_MINED].spent = FUNDING;
    N_MINED++;
    tip(h0);
    {   /* the funding's spend reported at depth B before the close's own confirmation (events come in any order) */
        const gz_exit_consts_t k = gz_exit_signet();
        gz_event_t ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_CHAIN;
        ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
        ev.u.chain.height = h0 + k.B + 2;
        CHECK(h_event(&H, &ev) == GZ_OK);
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_CHAIN;
        ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
        ev.u.chain.outpoint = FUNDING;
        memcpy(ev.u.chain.txid, ctx_id, 32);
        ev.u.chain.height = h0;
        ev.u.chain.confirmations = k.B + 2;
        CHECK(h_event(&H, &ev) == GZ_OK);
        chain_ev(GZ_CHAIN_TIP_SYNCED, h0 + k.B + 2);
        pump();
        CHECK(!h_said(&H, m, "unexplained_spend") && h_records_of(&H, GZ_XE_REC_STARTED) == 0);
        CHECK(h_records_of(&H, GZ_XE_REC_ENDED) == 0);   /* not yet: the close's confirmation ends it */
    }
    for (uint32_t t = h0 + 1; t < h0 + 12; t++) tip(t);
    CHECK_NO_NODE_ERROR(&H);
    CHECK(h_said(&H, m, "close-buried"));
    CHECK(!h_said(&H, 0, "unexplained_spend") && !h_said(&H, m, "at_risk"));
    CHECK(h_records_of(&H, GZ_XE_REC_STARTED) == 0);     /* no recovery */
    CHECK(h_records_of(&H, GZ_XE_REC_ENDED) == 1);
    {
        size_t bc = 0;
        for (size_t i = m; i < H.n_log; i++)
            if (H.log[i].a.kind == GZ_ACTION_BROADCAST && H.log[i].a.u.broadcast.tx.len != sizeof tx) bc++;   /* the close's 200 */
        CHECK(bc == 0 && h_count(&H, m, GZ_ACTION_BROADCAST_PACKAGE) == 0);   /* no tree transaction sent */
    }
}

/* A plan refused at live (it should never be): counted, logged, the live record stands. */
static void test_unplanned(void)
{
    gz_sign_round_t *r;
    size_t mark;
    new_host(2);
    make_factory(6);
    put_lobby(0);
    r = put_round(0);
    CHECK(check_saving(r) == NULL);
    r->final_sig[0][0] ^= 1;                                       /* damage after the check */
    put_funding(0, GZ_FUND_ST_BROADCAST);
    node()->fund->fac[0].conf = node()->fund->cfg.burial;
    node()->fund->fac[0].conf_height = TIP0 + 1;
    mark = h_mark(&H);
    tip(TIP0 + node()->fund->cfg.burial);
    CHECK(h_said(&H, mark, "host_recovery_unplanned") && node()->xs_unplanned == 1);
    CHECK(h_records_of(&H, GZ_XE_REC_PLAN) == 0 && h_records_of(&H, GZ_FUND_REC_STATUS) >= 1);
    CHECK(gz_xs_find(node(), SCOPE) == NULL || !gz_xs_find(node(), SCOPE)->have_plan);
    CHECK_NO_NODE_ERROR(&H);
}

/* Funded late (the host had abandoned it, then it was buried): planned all the same, once. The command's own
 * rate when none is typed; an ended recovery has nothing left. */
static void test_late_default_rate_ended(void)
{
    gz_sign_round_t *r;
    char err[64];
    uint8_t why = 0;
    uint32_t rate = 0;
    size_t mark;
    int b;
    new_host(2);
    make_factory(8);
    put_lobby(0);
    r = put_round(0);
    CHECK(check_saving(r) == NULL);
    put_funding(0, GZ_FUND_ST_ABANDONED);
    node()->fund->fac[0].conf = node()->fund->cfg.burial;
    node()->fund->fac[0].conf_height = TIP0 + 1;
    mark = h_mark(&H);
    tip(TIP0 + node()->fund->cfg.burial);
    CHECK(h_said(&H, mark, "exit-planned"));
    b = batch_of(GZ_XE_REC_PLAN);
    CHECK(b >= 0 && in_batch((size_t)b, GZ_FUND_REC_STATUS) == 1 && h_records_of(&H, GZ_XE_REC_PLAN) == 1);
    /* planned: a second check refuses, nothing more saved */
    CHECK(is(check_saving(r), "exit-plan-refused-planned"));
    CHECK(h_records_of(&H, GZ_XE_REC_PLAN) == 1);
    tip(TIP0 + node()->fund->cfg.burial + 1);
    CHECK(recover(SCOPE, 0, 0, err) == 202);
    CHECK(started_rec(&why, &rate) && why == GZ_XE_WHY_HOST_RECOVER && rate == GZ_XE_RATE_DEFAULT);
    gz_xs_find(node(), SCOPE)->ended = 1;
    CHECK(recover(SCOPE, 0, 0, err) == 409 && strcmp(err, "nothing_to_recover") == 0);
    CHECK(h_records_of(&H, GZ_XE_REC_STARTED) == 1);
    CHECK_NO_NODE_ERROR(&H);
}

/* A saved exit record of a factory whose plan is not in the journal: damage, the start stops. */
static void test_load_orphan(void)
{
    uint8_t rec[64];
    size_t at = 0;
    gz_status_t st;
    new_host(2);
    make_factory(9);
    CHECK(gz_rec_put(rec, sizeof rec, &at, 0, SCOPE, 32) == GZ_OK);
    h_add_batch(&H, H.incarnation, ++H.seq, GZ_XE_REC_STARTED, rec, at);
    st = h_restart(&H);
    CHECK(st == GZ_ERR_CORRUPT);
    /* An exit_destination with no plan before it: damage too, not a factory with a wallet index and nothing to
     * sweep (the started record above is refused further down even without the first-record rule). */
    new_host(2);
    make_factory(9);
    at = 0;
    CHECK(gz_rec_put(rec, sizeof rec, &at, 0, SCOPE, 32) == GZ_OK);
    {
        uint8_t ix[4] = {0, 0, 0, 7};
        CHECK(gz_rec_put(rec, sizeof rec, &at, 2, ix, 4) == GZ_OK);
    }
    h_add_batch(&H, H.incarnation, ++H.seq, GZ_XS_REC_DEST, rec, at);
    st = h_restart(&H);
    CHECK(st == GZ_ERR_CORRUPT);
}

/* ---- P5 step 5: the signer's tree, the destination, the sweep ------------------------------------------ */

/* A factory planned before funding and live at TIP0 + B; returns its round. *auto_at: E - 11. */
static gz_sign_round_t *go_live(uint8_t tag, uint32_t *auto_at)
{
    gz_sign_round_t *r;
    new_host(2);
    make_factory(tag);
    put_lobby(0);
    r = put_round(0);
    CHECK(check_saving(r) == NULL);
    put_funding(0, GZ_FUND_ST_BROADCAST);
    node()->fund->fac[0].conf = node()->fund->cfg.burial;
    node()->fund->fac[0].conf_height = TIP0 + 1;
    tip(TIP0 + node()->fund->cfg.burial);
    CHECK(gz_xs_find(node(), SCOPE) && gz_xs_find(node(), SCOPE)->have_plan);
    *auto_at = gz_xs_find(node(), SCOPE) ? gz_xe_auto_begin(&gz_xs_find(node(), SCOPE)->plan) : 0;
    return r;
}

/* The funding engine's records go before a restart: they name a plan only this test's memory had. */
static gz_status_t restart_exit_only(void)
{
    for (size_t b = 0; b < H.n_batches; b++)
        for (size_t k = 0; k < H.batches[b].n; k++)
            if ((H.batches[b].recs[k].type >> 16) == 0x0003u) H.batches[b].recs[k].type = (uint32_t)GZ_AREA_TEST_SLOT << 16;
    return h_restart(&H);
}

/* The root kickoff's outputs that lead to a member (the sweep's inputs at E - 5): count, value, largest timeout;
 * `skip_member` >= 0 leaves out the one above that member. */
static size_t root_kids(int skip_member, uint64_t *value, uint32_t *cltv_max)
{
    size_t n = 0;
    *value = 0;
    *cltv_max = 0;
    for (uint16_t k = 1; k < TREE.n_nodes; k++) {
        const gz_tree_node_t *nd = &TREE.node[k];
        if (nd->parent != 0) continue;
        if (skip_member >= 0 && (uint32_t)skip_member >= nd->first && (uint32_t)skip_member < nd->first + nd->count) continue;
        n++;
        *value += nd->spent_amount;
        if (nd->cltv > *cltv_max) *cltv_max = nd->cltv;
    }
    return n;
}

/* The record of `type` (the last one saved), and its field `f`. */
static int rec_field(uint32_t type, uint64_t f, gz_bytes_t *v)
{
    for (size_t b = H.n_batches; b-- > 0;)
        for (size_t k = 0; k < H.batches[b].n; k++)
            if (H.batches[b].recs[k].type == type) return gz_rec_find(H.batches[b].recs[k].bytes, f, v) == 1;
    return 0;
}

/* exit_hold journaled by the check before funding, with the factory's own build inputs, and not again at Live
 * (the plan's batch holds the plan and the funding's live record); the signer given the tree once. */
static void test_hold_at_live(void)
{
    uint32_t auto_at;
    gz_bytes_t v;
    int b, bp;
    go_live(10, &auto_at);
    b = batch_of(GZ_XS_REC_HOLD);
    bp = batch_of(GZ_XE_REC_PLAN);
    CHECK(b >= 0 && bp > b && in_batch((size_t)b, GZ_XS_REC_HOLD) == 1);       /* saved before the plan */
    CHECK(bp >= 0 && in_batch((size_t)bp, GZ_FUND_REC_STATUS) == 1 && in_batch((size_t)bp, GZ_XS_REC_HOLD) == 0);
    CHECK(h_records_of(&H, GZ_XS_REC_HOLD) == 1);
    CHECK(rec_field(GZ_XS_REC_HOLD, 0, &v) && v.len == 32 && memcmp(v.data, SCOPE, 32) == 0);
    CHECK(rec_field(GZ_XS_REC_HOLD, 2, &v) && v.len == 4 && gz_get_u32(v.data) == 3);
    CHECK(rec_field(GZ_XS_REC_HOLD, 4, &v) && v.len == 4 && gz_get_u32(v.data) == 5);
    CHECK(rec_field(GZ_XS_REC_HOLD, 10, &v) && v.len == 33 && memcmp(v.data, PARTS[0].factory_key, 33) == 0);
    CHECK(rec_field(GZ_XS_REC_HOLD, 12, &v) && v.len == 33 * NMEMBERS && memcmp(v.data, PARTS[1].factory_key, 33) == 0 &&
          memcmp(v.data + 66, PARTS[3].factory_key, 33) == 0);
    CHECK(rec_field(GZ_XS_REC_HOLD, 14, &v) && v.len == 4 && gz_get_u32(v.data) == END_HEIGHT);
    CHECK(rec_field(GZ_XS_REC_HOLD, 20, &v) && v.len == 36 && memcmp(v.data, FUNDING.txid, 32) == 0 &&
          gz_get_u32(v.data + 32) == FUNDING.vout);
    CHECK(rec_field(GZ_XS_REC_HOLD, 22, &v) && v.len == 8 && gz_get_u64(v.data) == PRM.funding_amount);
    /* the signer was given exactly this tree, under the lobby's own slot, with no destination yet */
    CHECK(HOLD_CALLS == 1 && memcmp(HOLD_KEY.scope, SCOPE, 32) == 0 && HOLD_KEY.epoch == 3 && HOLD_KEY.key_index == 5);
    CHECK(HOLD_NODES == TREE.n_nodes && memcmp(HOLD_ROOT, TREE.node[0].txid, 32) == 0 && HOLD_PIN == GZ_NODE_EXIT_NO_PIN);
    CHECK(memcmp(HOLD_HOST, PARTS[0].factory_key, 33) == 0 && HOLD_IN.end_height == END_HEIGHT &&
          HOLD_IN.funding_amount == PRM.funding_amount && HOLD_IN.n_members == NMEMBERS);
    CHECK(h_said(&H, 0, "exit-held") && !h_said(&H, 0, "host_recovery_unheld"));
    CHECK(TAKE_CALLS == 0);                                         /* nothing taken before a sweep */
    CHECK_NO_NODE_ERROR(&H);
}

/* The recovery through two restarts: after the kickoff is mined, and after the sweep. The destination is taken
 * once, at the first sweep, saved before it, and every later hold and sweep pays it. */
static void test_sweep_dest_restarts(void)
{
    uint32_t auto_at, lock, k_at;
    uint64_t value, in_sum = 0;
    size_t kids, m0;
    int bd, bs;
    gz_bytes_t v;
    go_live(11, &auto_at);
    kids = root_kids(-1, &value, &lock);
    CHECK(kids == 2 && lock > auto_at);  /* the root's two outputs */
    tip(auto_at);
    CHECK(gz_xs_find(node(), SCOPE)->started && TAKE_CALLS == 0);   /* an automatic start takes nothing */
    k_at = auto_at + 1;
    mine(TREE.node[0].txid, k_at);
    for (uint32_t t = k_at; t < k_at + 3; t++) tip(t);
    CHECK(SWEEP_CALLS == 0 && TAKE_CALLS == 0);
    /* restart 1: kickoff mined, nothing swept: the tree held again, no pin */
    CHECK(restart_exit_only() == GZ_OK);
    CHECK(HOLD_CALLS == 2 && HOLD_PIN == GZ_NODE_EXIT_NO_PIN && memcmp(HOLD_ROOT, TREE.node[0].txid, 32) == 0);
    CHECK(gz_xs_find(node(), SCOPE) && gz_xs_find(node(), SCOPE)->started);
    CHECK(FLOOR_CALLS == 0);                                        /* no destination saved: no floor to give */
    for (uint32_t t = k_at + 3; t < lock; t++) tip(t);
    CHECK(SWEEP_CALLS == 0 && TAKE_CALLS == 0);                     /* before the lock time: nothing */
    m0 = h_mark(&H);
    tip(lock);
    CHECK(TAKE_CALLS == 1 && SWEEP_CALLS == 1);
    CHECK(SWEEP_DEST == NEXT_DEST && SWEEP_KEY.epoch == 3 && SWEEP_KEY.key_index == 5 && SWEEP_RATE == GZ_XE_RATE_DEFAULT);
    CHECK(SWEEP_N == kids && SWEEP_LOCK == lock);
    for (size_t i = 0; i < SWEEP_N; i++) {
        in_sum += SWEEP_IN[i].amount;
        CHECK(memcmp(SWEEP_IN[i].outpoint.txid, TREE.node[0].txid, 32) == 0);
    }
    CHECK(in_sum == value);                                         /* every root output to a member, whole */
    CHECK(h_records_of(&H, GZ_XS_REC_DEST) == 1 && rec_field(GZ_XS_REC_DEST, 2, &v) && v.len == 4 &&
          gz_get_u32(v.data) == NEXT_DEST);
    bd = batch_of(GZ_XS_REC_DEST);
    bs = batch_of(GZ_XE_REC_SWEEP);
    CHECK(bd >= 0 && bs >= 0 && bd <= bs);                          /* saved no later than the sweep */
    CHECK(h_said(&H, m0, "exit-destination") && h_count(&H, m0, GZ_ACTION_BROADCAST) >= 1);
    /* restart 2: the sweep made: held with the pin, the sweep sent again, nothing taken again */
    m0 = h_mark(&H);
    CHECK(restart_exit_only() == GZ_OK);
    CHECK(HOLD_CALLS == 3 && HOLD_PIN == NEXT_DEST && TAKE_CALLS == 1);
    CHECK(h_count(&H, m0, GZ_ACTION_BROADCAST) >= 1);
    /* the wallet's receive floor past the saved destination, before any sweep (rev2nd181 L1) */
    CHECK(FLOOR_CALLS == 1 && FLOOR_NEXT == NEXT_DEST + 1);
    tip(lock + 1);
    CHECK(TAKE_CALLS == 1 && (SWEEP_CALLS == 1 || SWEEP_DEST == NEXT_DEST));
    CHECK(h_records_of(&H, GZ_XS_REC_DEST) == 1);
    CHECK_NO_NODE_ERROR(&H);
}

/* B0-10 (rows 234, 239; T-B0-7): the host's sweep of the root's outputs past their lock. Within the cap
 * (the default): one activity entry host_recovery_swept, by the app under the exit's procedure, with its txid, what
 * it pays, its fee (the port's: 200 sat), the cap and the verdict, in the batch of exit_sweep, before the
 * broadcast. With the cap one sat under the fee: no sweep saved or broadcast; one entry spend_asked under
 * the fee-cap rule, naming a sweep, with the same fee; the outputs stay the host's to sweep later. */
static void test_sweep_activity(void)
{
    for (int capped = 0; capped < 2; capped++) {
        uint32_t auto_at, lock, k_at;
        uint64_t value, in_sum = 0;
        size_t kids, m0, b = 0, nsp;
        const gz_record_t *a;
        gz_bytes_t v;
        FEE_CAP_SAT = capped ? 199u : 0u;
        go_live(12, &auto_at);
        kids = root_kids(-1, &value, &lock);
        CHECK(kids == 2 && lock > auto_at);
        tip(auto_at);
        k_at = auto_at + 1;
        mine(TREE.node[0].txid, k_at);
        for (uint32_t t = k_at; t < lock; t++) tip(t);
        CHECK(SWEEP_CALLS == 0);
        m0 = h_mark(&H);
        tip(lock);
        CHECK(SWEEP_CALLS == 1 && SWEEP_N == kids);
        for (size_t i = 0; i < SWEEP_N; i++) in_sum += SWEEP_IN[i].amount;
        CHECK(in_sum == value && value > 200u);
        if (!capped) {
            a = h_activity(&H, GZ_ACT_HOST_RECOVERY_SWEPT, 0, &b);
            CHECK(a && !h_activity(&H, GZ_ACT_HOST_RECOVERY_SWEPT, 1, NULL) && !h_activity(&H, GZ_ACT_SPEND_ASKED, 0, NULL));
            CHECK(h_act_u(a, GZ_ACTF_WHO, 0) == GZ_WHO_THE_APP && h_act_u(a, GZ_ACTF_RULE, 0) == GZ_RULE_EXIT_PROCEDURE);
            CHECK(h_act_u(a, 0, GZ_ACTX_AMOUNT) == value - 200u && h_act_u(a, 0, GZ_ACTX_FEE) == 200u);
            CHECK(h_act_u(a, 0, GZ_ACTX_FEE_CAP) == 10000u && h_act_u(a, 0, GZ_ACTX_VERDICT) == 0u);
            CHECK(rec_field(GZ_XE_REC_SWEEP, 2, &v) && v.len == 32 && h_act_is32(a, GZ_ACTX_TXID, v.data));
            CHECK(h_batch_has(&H, b, GZ_XE_REC_SWEEP) && h_batch_has(&H, b, GZ_XE_REC_SPEND));
            CHECK(h_count(&H, m0, GZ_ACTION_BROADCAST) >= 1);
        } else {
            a = h_activity(&H, GZ_ACT_SPEND_ASKED, 0, &b);
            CHECK(a && !h_activity(&H, GZ_ACT_SPEND_ASKED, 1, NULL) && !h_activity(&H, GZ_ACT_HOST_RECOVERY_SWEPT, 0, NULL));
            CHECK(h_act_u(a, GZ_ACTF_WHO, 0) == GZ_WHO_THE_APP && h_act_u(a, GZ_ACTF_RULE, 0) == GZ_RULE_FEE_CAP);
            CHECK(h_act_u(a, 0, GZ_ACTX_SPEND_KIND) == GZ_ACT_HOST_RECOVERY_SWEPT);
            CHECK(h_act_u(a, 0, GZ_ACTX_AMOUNT) == value - 200u && h_act_u(a, 0, GZ_ACTX_FEE) == 200u);
            CHECK(h_act_u(a, 0, GZ_ACTX_FEE_CAP) == 199u && h_act_u(a, 0, GZ_ACTX_VERDICT) == 2u);
            CHECK(h_records_of(&H, GZ_XE_REC_SWEEP) == 0 && h_batch_has(&H, b, GZ_XE_REC_SPEND));
            CHECK(h_count(&H, m0, GZ_ACTION_BROADCAST) == 0);
            CHECK(h_said(&H, m0, "exit_spend_asked"));
            tip(lock + 1);                         /* not offered to the port again as it stands (revfca L-1) */
            CHECK(SWEEP_CALLS == 1 && h_records_of(&H, GZ_XE_REC_SWEEP) == 0);
            CHECK(!h_activity(&H, GZ_ACT_SPEND_ASKED, 1, NULL) && h_count(&H, m0, GZ_ACTION_BROADCAST) == 0);
            /* a restart (revfcb L-1): the port asked again, the same sweep refused, its refusal read back from
             * the journal: no second exit_spend, no second entry, nothing broadcast */
            nsp = h_records_of(&H, GZ_XE_REC_SPEND);                 /* the kickoff's and the refusal */
            CHECK(restart_exit_only() == GZ_OK);
            m0 = h_mark(&H);
            for (uint32_t t = lock + 2; t < lock + 6 && SWEEP_CALLS < 2; t++) tip(t);   /* once its watches answer */
            CHECK(SWEEP_CALLS == 2 && h_records_of(&H, GZ_XE_REC_SWEEP) == 0);
            CHECK(h_records_of(&H, GZ_XE_REC_SPEND) == nsp && !h_activity(&H, GZ_ACT_SPEND_ASKED, 1, NULL));
            CHECK(h_count(&H, m0, GZ_ACTION_BROADCAST) == 0 && !h_said(&H, m0, "exit_spend_asked"));
        }
        CHECK_NO_NODE_ERROR(&H);
    }
    FEE_CAP_SAT = 0;
}

/* A tree the signer refuses: logged, the kickoff still sent, never a sweep or a destination. */
static void test_unheld_never_sweeps(void)
{
    uint32_t auto_at, lock;
    uint64_t value;
    size_t m0;
    HOLD_OK = 0;
    new_host(2);
    HOLD_OK = 0;
    {
        gz_sign_round_t *r;
        make_factory(12);
        put_lobby(0);
        r = put_round(0);
        CHECK(check_saving(r) == NULL);
        put_funding(0, GZ_FUND_ST_BROADCAST);
        node()->fund->fac[0].conf = node()->fund->cfg.burial;
        node()->fund->fac[0].conf_height = TIP0 + 1;
        m0 = h_mark(&H);
        tip(TIP0 + node()->fund->cfg.burial);
        auto_at = gz_xe_auto_begin(&gz_xs_find(node(), SCOPE)->plan);
    }
    CHECK(HOLD_CALLS == 1 && h_said(&H, m0, "host_recovery_unheld") && !h_said(&H, m0, "exit-held"));
    root_kids(-1, &value, &lock);
    m0 = h_mark(&H);
    tip(auto_at);
    CHECK(h_count(&H, m0, GZ_ACTION_BROADCAST_PACKAGE) >= 1);      /* the kickoff: signed already, sent */
    mine(TREE.node[0].txid, auto_at + 1);
    for (uint32_t t = auto_at + 1; t <= lock + 2; t++) tip(t);
    CHECK(SWEEP_CALLS == 0 && TAKE_CALLS == 0 && h_records_of(&H, GZ_XS_REC_DEST) == 0 &&
          h_records_of(&H, GZ_XE_REC_SWEEP) == 0);
    CHECK_NO_NODE_ERROR(&H);
}

/* A changed exit_hold: the rebuilt tree is not the plan's, the signer is not asked, nothing is swept. */
static void test_hold_tampered(void)
{
    uint32_t auto_at, lock;
    uint64_t value;
    size_t m0;
    gz_bytes_t v;
    go_live(13, &auto_at);
    CHECK(HOLD_CALLS == 1);
    CHECK(rec_field(GZ_XS_REC_HOLD, 14, &v) && v.len == 4);
    if (v.len == 4) ((uint8_t *)(uintptr_t)v.data)[3] ^= 1;         /* the end height, one block off */
    m0 = h_mark(&H);
    CHECK(restart_exit_only() == GZ_OK);
    CHECK(HOLD_CALLS == 1 && h_said(&H, m0, "host_recovery_unheld"));
    root_kids(-1, &value, &lock);
    tip(auto_at);
    mine(TREE.node[0].txid, auto_at + 1);
    for (uint32_t t = auto_at + 1; t <= lock + 2; t++) tip(t);
    CHECK(SWEEP_CALLS == 0 && TAKE_CALLS == 0);
    CHECK_NO_NODE_ERROR(&H);
}

/* H15: the root output above an owed member is never swept; the others are. */
static void test_owed_not_swept(void)
{
    uint32_t auto_at, lock, lock_all;
    uint64_t value, value_all;
    size_t kids;
    OWED_MEMBER = 1;
    go_live(14, &auto_at);
    OWED_MEMBER = -1;
    kids = root_kids(1, &value, &lock);
    root_kids(-1, &value_all, &lock_all);
    CHECK(kids == 1 && value < value_all);     /* the root output above members 1 and 2 is held back */
    tip(auto_at);
    mine(TREE.node[0].txid, auto_at + 1);
    for (uint32_t t = auto_at + 1; t <= lock_all + 2; t++) tip(t);
    CHECK(SWEEP_CALLS >= 1 && SWEEP_N == kids);
    {
        uint64_t sum = 0;
        for (size_t i = 0; i < SWEEP_N; i++) {
            const gz_tree_node_t *held = NULL;
            for (uint16_t k = 1; k < TREE.n_nodes; k++)
                if (TREE.node[k].parent == 0 && TREE.node[k].first <= 1 && 1 < TREE.node[k].first + TREE.node[k].count)
                    held = &TREE.node[k];
            CHECK(held && SWEEP_IN[i].outpoint.vout != held->parent_vout);
            sum += SWEEP_IN[i].amount;
        }
        CHECK(sum == value);
    }
    CHECK_NO_NODE_ERROR(&H);
}

/* The last record of `type`, copied into buf. */
static size_t rec_copy(uint32_t type, uint8_t *buf, size_t cap)
{
    for (size_t b = H.n_batches; b-- > 0;)
        for (size_t k = 0; k < H.batches[b].n; k++)
            if (H.batches[b].recs[k].type == type && H.batches[b].recs[k].bytes.len <= cap) {
                memcpy(buf, H.batches[b].recs[k].bytes.data, H.batches[b].recs[k].bytes.len);
                return H.batches[b].recs[k].bytes.len;
            }
    return 0;
}

/* Damage at load: exit_hold twice, exit_hold with no plan, exit_destination twice. */
static void test_load_hold_damage(void)
{
    static uint8_t hold[2048];
    uint8_t dest[64];
    size_t nh, nd = 0;
    uint32_t auto_at;
    go_live(15, &auto_at);
    nh = rec_copy(GZ_XS_REC_HOLD, hold, sizeof hold);
    CHECK(nh > 0);
    h_add_batch(&H, H.incarnation, ++H.seq, GZ_XS_REC_HOLD, hold, nh);
    CHECK(restart_exit_only() == GZ_ERR_CORRUPT);                   /* twice */
    new_host(2);
    make_factory(15);
    h_add_batch(&H, H.incarnation, ++H.seq, GZ_XS_REC_HOLD, hold, nh);
    CHECK(h_restart(&H) == GZ_OK);                                   /* no plan before it: a factory waiting for Live */
    CHECK(gz_xs_find(node(), SCOPE) != NULL && !gz_xs_find(node(), SCOPE)->have_plan && HOLD_CALLS == 0);
    go_live(15, &auto_at);
    CHECK(gz_rec_put(dest, sizeof dest, &nd, 0, SCOPE, 32) == GZ_OK);
    {
        uint8_t u[4];
        gz_put_u32(u, 9);
        CHECK(gz_rec_put(dest, sizeof dest, &nd, 2, u, 4) == GZ_OK);
    }
    h_add_batch(&H, H.incarnation, ++H.seq, GZ_XS_REC_DEST, dest, nd);
    CHECK(restart_exit_only() == GZ_OK && HOLD_PIN == 9);            /* once: the pin it names */
    h_add_batch(&H, H.incarnation, ++H.seq, GZ_XS_REC_DEST, dest, nd);
    CHECK(restart_exit_only() == GZ_ERR_CORRUPT);                   /* twice */
}

/* The signer refuses the first sweep: the destination taken then is kept, the next tip's sweep pays it, and
 * nothing more is taken or saved. */
static void test_sweep_retry_same_dest(void)
{
    uint32_t auto_at, lock;
    uint64_t value;
    go_live(16, &auto_at);
    root_kids(-1, &value, &lock);
    tip(auto_at);
    mine(TREE.node[0].txid, auto_at + 1);
    for (uint32_t t = auto_at + 1; t < lock; t++) tip(t);
    SWEEP_FAILS = 1;
    tip(lock);
    CHECK(SWEEP_CALLS == 1 && TAKE_CALLS == 1 && h_records_of(&H, GZ_XE_REC_SWEEP) == 0);
    CHECK(h_records_of(&H, GZ_XS_REC_DEST) == 1);
    NEXT_DEST = 8;                                                    /* a second take would give another index */
    tip(lock + 1);
    CHECK(SWEEP_CALLS == 2 && TAKE_CALLS == 1 && SWEEP_DEST == 7 && h_records_of(&H, GZ_XS_REC_DEST) == 1);
    CHECK(h_records_of(&H, GZ_XE_REC_SWEEP) >= 1);
    NEXT_DEST = 7;
    CHECK(restart_exit_only() == GZ_OK && HOLD_PIN == 7);
    CHECK_NO_NODE_ERROR(&H);
}

/* SIGNING-64.md 7.1: H1 reads each member's ack from the round's participant set, member j as participant
 * j + 1 (the host, participant 0, never acks). Every member acked passes; any one member's ack missing fails
 * with ACK_MISSING, whichever it is; a set holding the host and every member but the last is not every ack. */
static void test_h1_acked_by_participant(void)
{
    gz_sign_round_t *r;
    gz_fund_factory_t *f;
    gz_sign_outcome_t o;
    uint8_t check[32];
    size_t at = 0;
    new_host(2);
    make_factory(11);
    put_lobby(0);
    r = put_round(0);
    memset(r->id, 0xa3, 32);
    put_funding(0, 0);
    f = &node()->fund->fac[0];
    f->mode = GZ_HOST_FUNDING_AUTO;
    f->prev[0].script_len = 34; f->prev[0].script[0] = 0x51; f->prev[0].script[1] = 0x20;   /* a P2TR coin */
    /* the wallet's signed funding: FUND_TX with one 64-byte witness item (as test_refusal_stops_funding) */
    memcpy(SIGNED_FUND, FUND_TX, 4); at = 4; SIGNED_FUND[at++] = 0; SIGNED_FUND[at++] = 1;
    memcpy(SIGNED_FUND + at, FUND_TX + 4, FUND_TX_LEN - 8); at += FUND_TX_LEN - 8;
    SIGNED_FUND[at++] = 1; SIGNED_FUND[at++] = 64; memset(SIGNED_FUND + at, 0x77, 64); at += 64;
    memcpy(SIGNED_FUND + at, FUND_TX + FUND_TX_LEN - 4, 4); at += 4;
    SIGNED_FUND_LEN = at;
    memset(check, 0xa4, 32);
    memset(&o, 0, sizeof o);
    o.kind = GZ_SIGN_OUTCOME_FUNDING;
    o.scope = SCOPE;
    o.check_id = check;
    o.attempt = 1;
    o.round_id = r->id;
    r->acked = gz_pset_first(NMEMBERS + 1);
    gz_pset_del(&r->acked, 0);                                   /* participants 1 .. NMEMBERS */
    CHECK(gz_fd_h1(node(), &o) == GZ_H1_OK);
    for (unsigned j = 1; j <= NMEMBERS; j++) {
        gz_pset_del(&r->acked, j);
        CHECK(gz_fd_h1(node(), &o) == GZ_H1_ACK_MISSING);
        gz_pset_add(&r->acked, j);
    }
    r->acked = gz_pset_first(NMEMBERS);                          /* the host and members 1 .. NMEMBERS - 1 */
    CHECK(gz_fd_h1(node(), &o) == GZ_H1_ACK_MISSING);
    gz_pset_clear(&r->acked);
    CHECK(gz_fd_h1(node(), &o) == GZ_H1_ACK_MISSING);
    CHECK_NO_NODE_ERROR(&H);
}

/* rev162 H1: a Funding outcome that passes H1 but whose exit plan is refused must not sign, save or broadcast
 * the funding (D33: no factory funded without a recovery plan). Driven through the signing engine's real
 * outcome hook (sg_outcome), so the refusal's effect on the funding engine is what is tested. */
static void test_refusal_stops_funding(void)
{
    gz_sign_round_t *r;
    gz_fund_factory_t *f;
    gz_sign_outcome_t o;
    uint8_t check[32];
    size_t at = 0;
    int broadcasts = 0;
    new_host(2);
    make_factory(11);
    put_lobby(0);
    r = put_round(0);
    memset(r->id, 0xa1, 32);
    r->acked = gz_pset_first(32);
    put_funding(0, 0);
    f = &node()->fund->fac[0];
    f->mode = GZ_HOST_FUNDING_AUTO;
    f->prev[0].script_len = 34; f->prev[0].script[0] = 0x51; f->prev[0].script[1] = 0x20;
    /* the wallet's signed funding: FUND_TX with one 64-byte witness item */
    memcpy(SIGNED_FUND, FUND_TX, 4); at = 4; SIGNED_FUND[at++] = 0; SIGNED_FUND[at++] = 1;
    memcpy(SIGNED_FUND + at, FUND_TX + 4, FUND_TX_LEN - 8); at += FUND_TX_LEN - 8;
    SIGNED_FUND[at++] = 1; SIGNED_FUND[at++] = 64; memset(SIGNED_FUND + at, 0x77, 64); at += 64;
    memcpy(SIGNED_FUND + at, FUND_TX + FUND_TX_LEN - 4, 4); at += 4;
    SIGNED_FUND_LEN = at;
    /* the exit engine refuses the tree (a final signature that does not verify); H1 sees every item signed */
    r->final_sig[0][5] ^= 1;
    memset(check, 0xa2, 32);
    memset(&o, 0, sizeof o);
    o.kind = GZ_SIGN_OUTCOME_FUNDING;
    o.scope = SCOPE;
    o.check_id = check;
    o.attempt = 1;
    o.round_id = r->id;
    gz_action_list_reset(&H.list);
    node()->base = 0;
    RELEASES = 0;
    CHECK(node()->sign->cfg.outcome(node()->sign->cfg.hook_ctx, &o, &H.list) == GZ_OK);
    for (size_t i = 0; i < H.list.count; i++)
        broadcasts += H.list.slots[i].kind == GZ_ACTION_BROADCAST || H.list.slots[i].kind == GZ_ACTION_BROADCAST_PACKAGE;
    printf("  rev162: funding state after refused plan = %d, broadcasts = %d\n", f->used ? (int)f->state : -1, broadcasts);
    CHECK(broadcasts == 0);                                       /* nothing sent */
    CHECK(!f->used || f->state == GZ_FUND_ST_FAILED);             /* the plan released, not signed and broadcast */
    CHECK(gz_xs_find(node(), SCOPE) == NULL);
    CHECK(RELEASES == 1);                                         /* the wallet has its coins back */
    {
        size_t m0 = h_mark(&H);
        h_execute(&H, &H.list);                                   /* the hook's actions into the harness's journal */
        CHECK(h_said(&H, m0, "exit-plan-refused-signature"));
        CHECK(h_records_of(&H, GZ_FUND_REC_SIGNED) == 0);         /* no funding_signed saved */
        CHECK(h_records_of(&H, GZ_FUND_REC_STATUS) >= 1);         /* its Failed status saved */
    }
    SIGNED_FUND_LEN = 0;
}

/* The funding engine's state whatever it is (here an H1 verdict and a signed funding left over), a refused
 * plan drops the funding: released, Failed, nothing signed saved or sent. The refusal here is D33's own: the
 * slots are full (another hosted lobby holds the only one). */
static void test_refusal_drops_whatever_signed(void)
{
    gz_sign_round_t *r;
    gz_fund_factory_t *f;
    gz_sign_outcome_t o;
    uint8_t check[32];
    size_t mark;
    int broadcasts = 0;
    new_host(1);
    make_factory(13);
    put_lobby(0);
    put_lobby(1);
    node()->slots[1].scope[0] ^= 0xff;                            /* another lobby of the host's */
    r = put_round(0);
    memset(r->id, 0xb1, 32);
    r->acked = gz_pset_first(32);
    put_funding(0, 0);
    f = &node()->fund->fac[0];
    f->mode = GZ_HOST_FUNDING_AUTO;
    memcpy(f->signed_tx, FUND_TX, FUND_TX_LEN);                    /* left over: as if H1 had signed it */
    f->signed_len = FUND_TX_LEN;
    f->h1_ok = 1;
    memset(check, 0xb2, 32);
    memset(&o, 0, sizeof o);
    o.kind = GZ_SIGN_OUTCOME_FUNDING;
    o.scope = SCOPE;
    o.check_id = check;
    o.attempt = 1;
    o.round_id = r->id;
    gz_action_list_reset(&H.list);
    node()->base = 0;
    RELEASES = 0;
    mark = h_mark(&H);
    CHECK(node()->sign->cfg.outcome(node()->sign->cfg.hook_ctx, &o, &H.list) == GZ_OK);
    for (size_t i = 0; i < H.list.count; i++)
        broadcasts += H.list.slots[i].kind == GZ_ACTION_BROADCAST || H.list.slots[i].kind == GZ_ACTION_BROADCAST_PACKAGE;
    h_execute(&H, &H.list);
    CHECK(h_said(&H, mark, "exit-plan-refused-slots"));
    CHECK(broadcasts == 0);
    CHECK(!f->used || f->state == GZ_FUND_ST_FAILED);
    CHECK(RELEASES == 1);
    CHECK(h_records_of(&H, GZ_FUND_REC_SIGNED) == 0);
    CHECK(gz_xs_find(node(), SCOPE) == NULL);
}

/* The same refusal as the running engine reports it: from inside its own call, to a lobby in Signing. The lobby ends,
 * Failed, and its cancel of the round waits for the signing engine to return (U1): it is no node error, and the round
 * has failed when the call's after-step is done. */
static void test_refusal_ends_lobby(void)
{
    gz_sign_round_t *r;
    gz_sign_outcome_t o;
    gz_lobby_host_t *h;
    static lt_signer_t locked;                                    /* a lobby whose keys give no signature */
    uint8_t check[32];
    size_t mark;
    new_host(1);
    make_factory(13);
    put_lobby(0);
    put_lobby(1);
    node()->slots[1].scope[0] ^= 0xff;                            /* another lobby holds the only exit slot */
    h = &node()->slots[0].lobby.h;
    h->state = GZ_LOBBY_SIGNING;
    locked.fail_sign = 1;
    h->crypto = lt_crypto(&locked);
    h->ports = node()->ports;
    memcpy(h->scope, SCOPE, 32);
    gz_sg_signing(&node()->slots[0], &h->signing);
    r = put_round(0);
    memset(r->id, 0xb1, 32);
    r->acked = gz_pset_first(32);
    put_funding(0, 0);
    memset(check, 0xb2, 32);
    memset(&o, 0, sizeof o);
    o.kind = GZ_SIGN_OUTCOME_FUNDING;
    o.scope = SCOPE;
    o.check_id = check;
    o.attempt = 1;
    o.round_id = r->id;
    gz_action_list_reset(&H.list);
    node()->base = 0;
    mark = h_mark(&H);
    node()->busy[ENG_SIGN] = 1;                                   /* as the bracket's call holds it (handoff.c) */
    CHECK(node()->sign->cfg.outcome(node()->sign->cfg.hook_ctx, &o, &H.list) == GZ_OK);   /* kills b9b3-cancel-nested */
    node()->busy[ENG_SIGN] = 0;
    CHECK(h->state == GZ_LOBBY_FAILED && r->state == GZ_SIGN_ROUND_COMPLETE);
    CHECK(gz_sg_after(node(), &H.list) == GZ_OK);
    CHECK(r->state == GZ_SIGN_ROUND_FAILED);                      /* kills b9b3-cancel-lost */
    h_execute(&H, &H.list);
    CHECK(h_said(&H, mark, "exit-plan-refused-slots"));
    CHECK(h_records_of(&H, GZ_FUND_REC_SIGNED) == 0);
    CHECK_NO_NODE_ERROR(&H);
}

/* rev162 M1: D33 keeps a slot for a lobby cancelled or out of budget after its funding was broadcast, because
 * that funding can still go live. When it does, the plan must be saved (exit.md 6.8). */
static void test_live_after_lobby_closed(void)
{
    gz_sign_round_t *r;
    size_t mark;
    new_host(2);
    make_factory(12);
    put_lobby(0);
    r = put_round(0);
    CHECK(check_saving(r) == NULL);
    put_funding(0, GZ_FUND_ST_ABANDONED);
    node()->slots[0].state = SLOT_FREE;                            /* the lobby ended; its funding still counted */
    CHECK(gz_xs_room(node(), NULL) == 1);                          /* its slot is held: one of two left */
    node()->fund->fac[0].conf = node()->fund->cfg.burial;
    node()->fund->fac[0].conf_height = TIP0 + 1;
    mark = h_mark(&H);
    tip(TIP0 + node()->fund->cfg.burial);
    if (!h_said(&H, mark, "exit-planned")) printf("  rev162 M1: live with the lobby closed: unplanned=%llu\n", (unsigned long long)node()->xs_unplanned);
    CHECK(h_said(&H, mark, "exit-planned") && h_records_of(&H, GZ_XE_REC_PLAN) == 1);
    CHECK(gz_xs_find(node(), SCOPE) && gz_xs_find(node(), SCOPE)->have_plan);
    CHECK(node()->xs_unplanned == 0);
}

/* M1, the other way to live: a lobby cancelled with its funding broadcast, then buried in time (Live). The plan
 * is the one the check made, from the terms it saw. */
static void test_live_broadcast_lobby_closed(void)
{
    gz_sign_round_t *r;
    size_t mark;
    int b;
    new_host(2);
    make_factory(14);
    put_lobby(0);
    r = put_round(0);
    CHECK(check_saving(r) == NULL);
    put_funding(0, GZ_FUND_ST_BROADCAST);
    node()->slots[0].state = SLOT_FREE;
    memset(&node()->slots[0].lobby.h.terms, 0, sizeof node()->slots[0].lobby.h.terms);   /* nothing left of it */
    node()->fund->fac[0].conf = node()->fund->cfg.burial;
    node()->fund->fac[0].conf_height = TIP0 + 1;
    mark = h_mark(&H);
    tip(TIP0 + node()->fund->cfg.burial);
    CHECK(h_said(&H, mark, "exit-planned") && !h_said(&H, mark, "host_recovery_unplanned"));
    b = batch_of(GZ_XE_REC_PLAN);
    CHECK(b >= 0 && in_batch((size_t)b, GZ_FUND_REC_STATUS) == 1 && h_records_of(&H, GZ_XE_REC_PLAN) == 1);
    CHECK(gz_xs_find(node(), SCOPE) && gz_xs_find(node(), SCOPE)->have_plan);
    CHECK(memcmp(gz_xs_find(node(), SCOPE)->plan.funding.txid, FUNDING.txid, 32) == 0);
    CHECK(gz_xe_auto_begin(&gz_xs_find(node(), SCOPE)->plan) > 0);
    /* One mechanism: the inputs the check kept are what exit_hold saves, in the plan's batch, so the signer gets
     * the tree back after a restart with the lobby long gone. */
    {
        gz_bytes_t v;
        unsigned holds;
        CHECK(in_batch((size_t)b, GZ_XS_REC_HOLD) == 0 && h_records_of(&H, GZ_XS_REC_HOLD) == 1);   /* the check's */
        CHECK(rec_field(GZ_XS_REC_HOLD, 14, &v) && v.len == 4 && gz_get_u32(v.data) == END_HEIGHT);
        CHECK(rec_field(GZ_XS_REC_HOLD, 20, &v) && v.len == 36 && memcmp(v.data, FUNDING.txid, 32) == 0);
        CHECK(HOLD_CALLS == 1 && memcmp(HOLD_ROOT, TREE.node[0].txid, 32) == 0);
        holds = HOLD_CALLS;
        CHECK(restart_exit_only() == GZ_OK);
        CHECK(gz_xs_find(node(), SCOPE) && gz_xs_find(node(), SCOPE)->have_plan);
        CHECK(HOLD_CALLS == holds + 1 && memcmp(HOLD_ROOT, TREE.node[0].txid, 32) == 0 && HOLD_NODES == TREE.n_nodes);
    }
    CHECK_NO_NODE_ERROR(&H);
}

static void reload_exit(void);

/* A factory checked by an older build (no exit_hold before live), its lobby still open after a restart: the plan
 * at live is built from the lobby, and exit_hold is saved then, in the plan's batch. */
static void test_older_build_hold_at_live(void)
{
    gz_sign_round_t *r;
    int b;
    new_host(2);
    make_factory(18);
    put_lobby(0);
    r = put_round(0);
    CHECK(check_saving(r) == NULL);
    put_funding(0, GZ_FUND_ST_BROADCAST);
    for (size_t k = 0; k < H.n_batches; k++)                       /* the older build saved nothing at the check */
        for (size_t j = 0; j < H.batches[k].n; j++)
            if (H.batches[k].recs[j].type == GZ_XS_REC_HOLD) H.batches[k].recs[j].type = (uint32_t)GZ_AREA_TEST_SLOT << 16;
    reload_exit();
    CHECK(gz_xs_find(node(), SCOPE) == NULL);                      /* nothing waits */
    node()->fund->fac[0].conf = node()->fund->cfg.burial;
    node()->fund->fac[0].conf_height = TIP0 + 1;
    tip(TIP0 + node()->fund->cfg.burial);
    CHECK(gz_xs_find(node(), SCOPE) && gz_xs_find(node(), SCOPE)->have_plan);
    b = batch_of(GZ_XE_REC_PLAN);
    CHECK(b >= 0 && in_batch((size_t)b, GZ_XS_REC_HOLD) == 1 && h_records_of(&H, GZ_XS_REC_HOLD) == 1);
    CHECK(HOLD_CALLS == 1 && memcmp(HOLD_ROOT, TREE.node[0].txid, 32) == 0);
    CHECK_NO_NODE_ERROR(&H);
}

/* rev2nd181 L3: a start resumes the engines one slot a step; a slot not yet tried is not "unheld". Two live
 * factories, the exit composite restarted: both held again, and no host_recovery_unheld line at all. */
static void test_two_live_restart(void)
{
    size_t mark;
    uint32_t at = TIP0;
    new_host(2);
    for (int f = 0; f < 2; f++) {
        gz_sign_round_t *r;
        make_factory((uint8_t)(0x50 + f));
        put_lobby(f);
        r = put_round(f);
        CHECK(check_saving(r) == NULL);
        put_funding(f, GZ_FUND_ST_BROADCAST);
        node()->fund->fac[f].conf = node()->fund->cfg.burial;
        node()->fund->fac[f].conf_height = at + 1;
        at += node()->fund->cfg.burial;
        tip(at);
    }
    CHECK(h_records_of(&H, GZ_XE_REC_PLAN) == 2 && HOLD_CALLS == 2);
    mark = h_mark(&H);
    CHECK(restart_exit_only() == GZ_OK);
    CHECK(HOLD_CALLS == 4 && held_n() == 2);
    CHECK(!h_said(&H, mark, "host_recovery_unheld"));
    CHECK_NO_NODE_ERROR(&H);
}

/* rev2nd181 M2: the signer holds at most 8 trees, and the exit port is one signer per run. Nine factories that
 * go live and end, one after the other, in ONE run: every one held, so every one can be swept, because an ended
 * engine gives its tree back. */
static void test_nine_in_one_run(void)
{
    uint32_t at = TIP0;
    new_host(2);
    for (uint8_t f = 0; f < 9; f++) {
        gz_sign_round_t *r;
        size_t mark;
        make_factory((uint8_t)(0x30 + f));
        put_lobby(0);
        r = put_round(0);
        CHECK(check_saving(r) == NULL);
        put_funding(0, GZ_FUND_ST_BROADCAST);
        node()->fund->fac[0].conf = node()->fund->cfg.burial;
        node()->fund->fac[0].conf_height = at + 1;
        mark = h_mark(&H);
        at += node()->fund->cfg.burial;
        tip(at);
        if (!h_said(&H, mark, "exit-held")) printf("  rev2nd181 M2: factory %u not held (held=%d)\n", (unsigned)f, held_n());
        CHECK(h_said(&H, mark, "exit-planned") && h_said(&H, mark, "exit-held") && !h_said(&H, mark, "host_recovery_unheld"));
        CHECK(held_n() == 1);                                      /* only the running factory's tree */
        /* the funding spent by something else (a cooperative close): the plan ends, never started */
        memset(&MINED[N_MINED], 0, sizeof MINED[0]);
        memset(MINED[N_MINED].txid, 0xe0 + f, 32);
        MINED[N_MINED].height = ++at;
        MINED[N_MINED].spends = 1;
        MINED[N_MINED].spent = FUNDING;
        N_MINED++;
        mark = h_mark(&H);
        for (uint32_t t = 0; t < 30 && !h_said(&H, mark, "host_recovery_done"); t++) tip(at + t);   /* B deep */
        at += 30;
        CHECK(h_said(&H, mark, "host_recovery_done"));
        CHECK(gz_xs_find(node(), SCOPE) && gz_xs_find(node(), SCOPE)->ended);
        CHECK(held_n() == 0 && RELEASE_CALLS == (unsigned)f + 1u);  /* its tree given back */
        node()->slots[0].state = SLOT_FREE;
        memset(&node()->fund->fac[0], 0, sizeof node()->fund->fac[0]);
    }
    CHECK(HOLD_CALLS == 9);
    CHECK_NO_NODE_ERROR(&H);
}

/* The exit composite restarted: its memory wiped, then every exit-area record of the journal loaded again, in
 * order, as a start does (the other engines keep their memory: the round and the funding the test made). */
static void reload_exit(void)
{
    for (size_t k = 0; k < node()->xs_cap; k++) {
        memset((uint8_t *)node()->xs_mem + k * node()->xs_stride, 0, sizeof(gz_xe_t));
        memset(&node()->xh->h[k], 0, sizeof node()->xh->h[k]);
        node()->xs_used[k] = 0;
    }
    for (size_t b = 0; b < H.n_batches; b++)
        for (size_t k = 0; k < H.batches[b].n; k++)
            if ((H.batches[b].recs[k].type >> 16) == GZ_AREA_EXIT)
                CHECK(gz_xs_load(node(), &H.batches[b].recs[k], H.batches[b].id) == GZ_OK);
}

/* rev2nd181 M1: the check before funding journals the tree's build inputs, so a restart between the funding's
 * broadcast and Live, with the lobby closed meanwhile, still plans the factory at Live, from those inputs: the
 * plan's tree is the round's, and the signer is handed that tree. */
static void test_restart_before_live_lobby_closed(void)
{
    gz_sign_round_t *r;
    size_t mark;
    int b;
    new_host(2);
    make_factory(16);
    put_lobby(0);
    r = put_round(0);
    CHECK(check_saving(r) == NULL);
    put_funding(0, GZ_FUND_ST_BROADCAST);
    node()->slots[0].state = SLOT_FREE;                            /* the lobby cancelled after the broadcast */
    memset(&node()->slots[0].lobby.h.terms, 0, sizeof node()->slots[0].lobby.h.terms);
    reload_exit();
    CHECK(gz_xs_find(node(), SCOPE) != NULL && !gz_xs_find(node(), SCOPE)->have_plan);   /* waiting again */
    CHECK(gz_xs_room(node(), NULL) == 1);                          /* its slot still counted: one of two left */
    node()->fund->fac[0].conf = node()->fund->cfg.burial;
    node()->fund->fac[0].conf_height = TIP0 + 1;
    mark = h_mark(&H);
    tip(TIP0 + node()->fund->cfg.burial);
    CHECK(!h_said(&H, mark, "host_recovery_unplanned"));
    CHECK(h_said(&H, mark, "exit-planned") && h_records_of(&H, GZ_XE_REC_PLAN) == 1);
    b = batch_of(GZ_XE_REC_PLAN);
    CHECK(b >= 0 && in_batch((size_t)b, GZ_FUND_REC_STATUS) == 1);
    CHECK(h_records_of(&H, GZ_XS_REC_HOLD) == 1);                  /* the one from the check, not saved twice */
    CHECK(gz_xs_find(node(), SCOPE) && gz_xs_find(node(), SCOPE)->have_plan);
    if (gz_xs_find(node(), SCOPE)) {
        const gz_xe_plan_t *pl = &gz_xs_find(node(), SCOPE)->plan;
        CHECK(pl->n_nodes == TREE.n_nodes && memcmp(pl->node[0].txid, TREE.node[0].txid, 32) == 0);
        CHECK(memcmp(pl->funding.txid, FUNDING.txid, 32) == 0);
    }
    CHECK(HOLD_CALLS >= 1 && memcmp(HOLD_ROOT, TREE.node[0].txid, 32) == 0 && HOLD_NODES == TREE.n_nodes);
    /* and a full restart after Live holds the tree again from the same record */
    {
        unsigned holds = HOLD_CALLS;
        CHECK(restart_exit_only() == GZ_OK);
        CHECK(gz_xs_find(node(), SCOPE) && gz_xs_find(node(), SCOPE)->have_plan);
        CHECK(HOLD_CALLS == holds + 1 && memcmp(HOLD_ROOT, TREE.node[0].txid, 32) == 0);
    }
    CHECK_NO_NODE_ERROR(&H);
}

/* The host's watch budget (the one exit table, C420): GZ_NODE_EXIT_HOST_WATCHES a slot, for the slots configured,
 * and one more refused; a member's budget (GZ_NODE_EXIT_WATCHES, test_node_exit.c) is not the host's. */
static void test_host_watch_budget(void)
{
    for (uint32_t slots = 1; slots <= GZ_NODE_EXIT_SLOTS; slots += GZ_NODE_EXIT_SLOTS - 1) {
        gz_action_t a;
        int ok = 1;
        uint32_t n = slots * GZ_NODE_EXIT_HOST_WATCHES;
        new_host(slots);
        CHECK(n > GZ_NODE_EXIT_WATCHES || slots == 1);
        for (uint32_t i = 0; i <= n; i++) {
            int r;
            memset(&a, 0, sizeof a);
            a.kind = GZ_ACTION_WATCH_OUTPOINT;
            memset(a.u.watch_outpoint.outpoint.txid, 0x77, 32);
            a.u.watch_outpoint.outpoint.vout = i;
            a.u.watch_outpoint.depth = 6;
            r = gz_watch_note(node(), &a, ENG_EXIT);
            if (i < n) ok &= r == 1;
            else CHECK(r == -1);                                    /* one over: refused */
        }
        CHECK(ok);
    }
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    test_check_before_funding();
    test_close_beside_recovery();
    test_close_spend_host();
    test_no_engine();
    test_room();
    test_live_auto_start_restart();
    test_recover_command();
    test_unplanned();
    test_check_no_room();
    test_late_default_rate_ended();
    test_load_orphan();
    test_hold_at_live();
    test_sweep_dest_restarts();
    test_sweep_activity();
    test_unheld_never_sweeps();
    test_hold_tampered();
    test_owed_not_swept();
    test_load_hold_damage();
    test_sweep_retry_same_dest();
    test_refusal_stops_funding();
    test_h1_acked_by_participant();
    test_live_after_lobby_closed();
    test_refusal_drops_whatever_signed();
    test_refusal_ends_lobby();
    test_live_broadcast_lobby_closed();
    test_restart_before_live_lobby_closed();
    test_nine_in_one_run();
    test_two_live_restart();
    test_older_build_hold_at_live();
    test_host_watch_budget();
    h_free(&H);
    free(SIGN_MEM);
    free(EXIT_MEM);
    printf("node_exit_host: ");
    return check_done();
}

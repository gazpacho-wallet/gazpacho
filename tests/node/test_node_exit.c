/* The host's exit engines in the composite (spec/exit.md 6.8; Slice 1.5 P5
 * build step 4; core/node/exitslot.c). INTERIM.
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
#include "node_test.h"
#include "internal.h"
#include "gazpacho/round_msg.h"
#include "gazpacho/exit_engine.h"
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

static unsigned SWEEP_CALLS;
static int port_sweep(void *ctx, const uint8_t scope[32], const gz_xe_sweep_in_t *in, size_t n, uint32_t locktime,
                      uint32_t rate, uint8_t *tx, size_t cap, size_t *tx_len)
{
    (void)ctx; (void)scope; (void)in; (void)n; (void)locktime; (void)rate; (void)tx; (void)cap; (void)tx_len;
    SWEEP_CALLS++;
    return 0;   /* the program's port is step 5's: none here */
}
static gz_xe_port_t PORT = {port_sweep, NULL, NULL};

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

static void new_host(uint32_t exit_slots)
{
    if (!SIGN_MEM) SIGN_MEM = malloc(gz_node_sign_size());
    if (!EXIT_MEM) EXIT_MEM = malloc(gz_node_exit_size(GZ_NODE_EXIT_SLOTS));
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
    if (exit_slots) {
        H.cfg.exit_mem = EXIT_MEM;
        H.cfg.exit_mem_size = gz_node_exit_size(exit_slots);
        H.cfg.exit_slots = exit_slots;
        H.cfg.exit_port = &PORT;
        H.cfg.exit_owed = owed_hook;
    }
    h_new_node(&H);
    CHECK(h_start(&H) == GZ_OK);
    CHECK(node()->fund_on == 1 && node()->exit_on == (exit_slots != 0));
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
        r->def.items[k].tx_len = (uint16_t)TREE.node[k].tx_len;
        memcpy(r->def.items[k].tx, TREE.node[k].tx, TREE.node[k].tx_len);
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

/* A tip, synced, with every watch's answer (none spent). */
static void tip(uint32_t height)
{
    chain_ev(GZ_CHAIN_NEW_TIP, height);
    for (int i = 0; i < MAX_WATCHES; i++) {
        const watch_t *w = &node()->watches[i];
        gz_event_t ev;
        if (!w->used || !(w->mask & (1u << ENG_EXIT))) continue;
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
    CHECK(is(gz_xs_check(node(), SCOPE, r), "exit-plan-refused-signature"));
    CHECK(gz_xs_find(node(), SCOPE) == NULL);
    r->final_sig[0][5] ^= 1;
    /* a transaction that is not the tree the lobby's terms give */
    r->def.items[2].tx[10] ^= 1;
    CHECK(is(gz_xs_check(node(), SCOPE, r), "exit-plan-refused-tree"));
    r->def.items[2].tx[10] ^= 1;
    /* a transaction with no final signature */
    r->have_final[0] = 0;
    CHECK(is(gz_xs_check(node(), SCOPE, r), "exit-plan-refused-tree"));
    r->have_final[0] = 1;
    /* one transaction fewer */
    r->def.n_items--;
    CHECK(is(gz_xs_check(node(), SCOPE, r), "exit-plan-refused-tree"));
    r->def.n_items++;
    /* one transaction more than the tree (every one the tree has still the same) */
    memcpy(&r->def.items[r->def.n_items], &r->def.items[0], sizeof r->def.items[0]);
    r->have_final[r->def.n_items] = 1;
    r->def.n_items++;
    CHECK(is(gz_xs_check(node(), SCOPE, r), "exit-plan-refused-tree"));
    r->def.n_items--;
    memset(&r->def.items[r->def.n_items], 0, sizeof r->def.items[0]);
    r->have_final[r->def.n_items] = 0;
    CHECK(is(gz_xs_check(node(), SCOPE, NULL), "exit-plan-refused-no-round"));
    /* the lobby gone: no terms to rebuild from */
    node()->slots[0].state = SLOT_FREE;
    CHECK(is(gz_xs_check(node(), SCOPE, r), "exit-plan-refused-no-lobby"));
    node()->slots[0].state = SLOT_OPEN;
    /* the real tree: planned, its slot held, the engine holding no plan yet (nothing saved) */
    CHECK(gz_xs_check(node(), SCOPE, r) == NULL);
    CHECK(gz_xs_find(node(), SCOPE) != NULL && !gz_xs_find(node(), SCOPE)->have_plan);
    CHECK(h_records_of(&H, GZ_XE_REC_PLAN) == 0);
    /* the plan it made: this funding, this tree, the host's profile; then an owed bit from the hook */
    CHECK(memcmp(node()->xs->plan.funding.txid, FUNDING.txid, 32) == 0 && node()->xs->plan.funding.vout == 0);
    CHECK(node()->xs->plan.n_nodes == TREE.n_nodes && memcmp(node()->xs->plan.node[0].txid, TREE.node[0].txid, 32) == 0);
    CHECK(node()->xs->plan.profile == GZ_XE_PROFILE_INTERIM);
    CHECK(node()->xs->plan.owed[0] == 0);
    OWED_MEMBER = 1;
    CHECK(gz_xs_check(node(), SCOPE, r) == NULL);
    CHECK(node()->xs->plan.owed[0] == 0x02);                    /* member 1's bit, nobody else's */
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
    CHECK(is(gz_xs_check(node(), SCOPE, r), "exit-plan-refused-slots"));
    CHECK(gz_xs_find(node(), SCOPE) == NULL);
    node()->slots[2].state = SLOT_FREE;                            /* one ends: room */
    CHECK(gz_xs_check(node(), SCOPE, r) == NULL && gz_xs_find(node(), SCOPE) != NULL);
    CHECK_NO_NODE_ERROR(&H);
}

/* No exit engine: no plan, no recovery command, no room. */
static void test_no_engine(void)
{
    char err[64];
    new_host(0);
    make_factory(2);
    put_lobby(0);
    CHECK(is(gz_xs_check(node(), SCOPE, put_round(0)), "exit-plan-refused-no-engine"));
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
        xs_slot_t *x = &node()->xs->slot[0];
        memset(x, 0, sizeof *x);
        x->used = 1;
        memcpy(x->scope, s2, 32);
        x->x.have_plan = 1;
        CHECK(gz_xs_room(node(), NULL) == 0);
        x->x.ended = 1;
        CHECK(gz_xs_room(node(), NULL) == 1);
        x->x.ended = 0;
        x->x.have_plan = 0;                                   /* a plan waiting for its funding: by its lobby */
        CHECK(gz_xs_room(node(), NULL) == 1);
        memset(x, 0, sizeof *x);
    }
    CHECK_NO_NODE_ERROR(&H);
}

/* Live: the plan saved in the funding's live batch; the automatic start at E - 11, not before; the root
 * kickoff the round signed, broadcast; a restart loads it and sends it again. */
static void test_live_auto_start_restart(void)
{
    gz_sign_round_t *r;
    size_t mark;
    int b;
    uint8_t why = 0;
    uint32_t rate = 0, auto_at;
    char err[64];
    new_host(2);
    make_factory(4);
    put_lobby(0);
    r = put_round(0);
    CHECK(gz_xs_check(node(), SCOPE, r) == NULL);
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
    CHECK(gz_xs_check(node(), SCOPE, r) == NULL);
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

/* A plan refused at live (it should never be): counted, logged, the live record stands. */
static void test_unplanned(void)
{
    gz_sign_round_t *r;
    size_t mark;
    new_host(2);
    make_factory(6);
    put_lobby(0);
    r = put_round(0);
    CHECK(gz_xs_check(node(), SCOPE, r) == NULL);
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
    CHECK(gz_xs_check(node(), SCOPE, r) == NULL);
    put_funding(0, GZ_FUND_ST_ABANDONED);
    node()->fund->fac[0].conf = node()->fund->cfg.burial;
    node()->fund->fac[0].conf_height = TIP0 + 1;
    mark = h_mark(&H);
    tip(TIP0 + node()->fund->cfg.burial);
    CHECK(h_said(&H, mark, "exit-planned"));
    b = batch_of(GZ_XE_REC_PLAN);
    CHECK(b >= 0 && in_batch((size_t)b, GZ_FUND_REC_STATUS) == 1 && h_records_of(&H, GZ_XE_REC_PLAN) == 1);
    /* planned: a second check refuses, nothing more saved */
    CHECK(is(gz_xs_check(node(), SCOPE, r), "exit-plan-refused-planned"));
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
    r->acked = 0xffffffffu;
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
    r->acked = 0xffffffffu;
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
    CHECK(gz_xs_check(node(), SCOPE, r) == NULL);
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
    CHECK(gz_xs_check(node(), SCOPE, r) == NULL);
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
    CHECK_NO_NODE_ERROR(&H);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    test_check_before_funding();
    test_no_engine();
    test_room();
    test_live_auto_start_restart();
    test_recover_command();
    test_unplanned();
    test_check_no_room();
    test_late_default_rate_ended();
    test_load_orphan();
    test_refusal_stops_funding();
    test_live_after_lobby_closed();
    test_refusal_drops_whatever_signed();
    test_live_broadcast_lobby_closed();
    h_free(&H);
    free(SIGN_MEM);
    free(EXIT_MEM);
    printf("node_exit: ");
    return check_done();
}

/* The cooperative close in the composite (core/node/closeslot.c; spec/close.md;
 * Slice 1.5 S14, the node half): a host and two members, each a whole node with
 * its signing engine, real keys and real MuSig2, their messages carried between
 * them by the test. Each factory starts from its close_basis record, as the
 * journal holds it after Live.
 *
 * Every test asserts outcomes: the close's exact bytes and who it pays, the
 * records each party saved, and that nothing is signed or broadcast when a rule
 * says no. */
#include "node_test.h"
#include "internal.h"
#include "gazpacho/close.h"
#include "gazpacho/close_member.h"
#include "gazpacho/node_exit.h"
#include "gazpacho/round_msg.h"
#include "gazpacho/signing.h"
#include "gazpacho/tree.h"
#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_musig.h>

#define REC_BASIS 0x0007002au
#define NM 2u                        /* members */
#define NP (NM + 1u)                 /* participants */
#define HOST_IDX 100u                /* the host's lobby key pair: its factory key is HOST_IDX + 1 */
#define HOST_SECRET_IDX 200u
#define FUNDING 100000u
#define DEST_INDEX 7u

static secp256k1_context *SECP;
static h_t H[NP];                    /* 0 the host, 1.. the members */
static uint8_t SCOPE[32], FUND_TXID[32], FUND_SCRIPT[34], DEST_SCRIPT[34];
static gz_tree_participant_t PARTS[NP];
static void *SIGN_MEM[NP], *EXIT_MEM[NP], *CLOSE_MEM[NP];
static int DROP_TO[NP];              /* messages to this party are lost */
static int DEST_OK = 1;

/* ---- keys ---- */

static void sec_of(uint32_t index, uint8_t sec[32])
{
    memset(sec, 0, 32);
    sec[29] = 0x5a;
    sec[30] = (uint8_t)(index >> 8);
    sec[31] = (uint8_t)(index + 1);
}

static void pub_of(uint32_t index, uint8_t pub[33])
{
    uint8_t s[32];
    secp256k1_pubkey pk;
    size_t n = 33;
    sec_of(index, s);
    CHECK(secp256k1_ec_pubkey_create(SECP, &pk, s));
    CHECK(secp256k1_ec_pubkey_serialize(SECP, pub, &n, &pk, SECP256K1_EC_COMPRESSED));
}

static int k_secret(void *ctx, uint32_t epoch, uint32_t index, uint8_t sec[32])
{
    (void)ctx;
    if (epoch != 0) return 0;
    sec_of(index, sec);
    return 1;
}

static int k_pub(void *ctx, uint32_t epoch, uint32_t index, uint8_t pub[33])
{
    (void)ctx;
    if (epoch != 0) return 0;
    pub_of(index, pub);
    return 1;
}

static int k_host_secret(void *ctx, uint8_t sec[32])
{
    if (!((h_t *)ctx)->host) return 0;
    sec_of(HOST_SECRET_IDX, sec);
    return 1;
}

static int k_host_pub(void *ctx, uint8_t pub[33])
{
    if (!((h_t *)ctx)->host) return 0;
    pub_of(HOST_SECRET_IDX, pub);
    return 1;
}

static uint32_t member_idx(uint32_t j) { return 10u * j; }

/* The funding script: the taproot output of the factory keys' aggregate, host first (as the engine checks). */
static void agg_script(uint8_t spk[34])
{
    secp256k1_pubkey pks[NP], tw;
    const secp256k1_pubkey *ptr[NP];
    secp256k1_xonly_pubkey agg, x;
    secp256k1_musig_keyagg_cache kc;
    uint8_t ser[32], t[32];
    gz_sign_sha256_t h;
    for (uint32_t i = 0; i < NP; i++) {
        CHECK(secp256k1_ec_pubkey_parse(SECP, &pks[i], PARTS[i].factory_key, 33));
        ptr[i] = &pks[i];
    }
    CHECK(secp256k1_musig_pubkey_agg(SECP, NULL, &agg, &kc, ptr, NP));
    CHECK(secp256k1_xonly_pubkey_serialize(SECP, ser, &agg));
    gz_sign_tagged_init(&h, "TapTweak");
    gz_sign_sha256_write(&h, ser, 32);
    gz_sign_sha256_done(&h, t);
    CHECK(secp256k1_musig_pubkey_xonly_tweak_add(SECP, &tw, &kc, t));
    CHECK(secp256k1_xonly_pubkey_from_pubkey(SECP, &x, NULL, &tw));
    spk[0] = 0x51;
    spk[1] = 0x20;
    CHECK(secp256k1_xonly_pubkey_serialize(SECP, spk + 2, &x));
}

/* ---- the host's exit port: only what the close uses ---- */

static int p_hold(void *ctx, const gz_node_exit_key_t *k, const gz_tree_build_in_t *in, const gz_tree_t *t, uint32_t pin)
{
    (void)ctx; (void)k; (void)in; (void)t; (void)pin;
    return 1;
}
static unsigned TAKES;
static int p_take(void *ctx, const uint8_t scope[32], uint32_t *index)
{
    (void)ctx; (void)scope;
    TAKES++;
    *index = DEST_INDEX;
    return DEST_OK;
}
static int p_sweep(void *ctx, const gz_node_exit_key_t *k, uint32_t dest, const gz_xe_sweep_in_t *in, size_t n,
                   uint32_t locktime, uint32_t rate, uint8_t *tx, size_t cap, size_t *len)
{
    (void)ctx; (void)k; (void)dest; (void)in; (void)n; (void)locktime; (void)rate; (void)tx; (void)cap; (void)len;
    return 0;
}
static int p_dest_script(void *ctx, uint32_t index, uint8_t script[34])
{
    (void)ctx;
    if (index != DEST_INDEX) return 0;
    memcpy(script, DEST_SCRIPT, 34);
    return 1;
}
static gz_node_exit_port_t PORT;
static gz_tree_crypto_t CRYPTO;

/* ---- the wire: SENDs and BROADCASTs carried by the test ---- */

typedef struct {
    uint32_t from;
    gz_link_t link;
    uint16_t kind;
    uint8_t scope[32];
    size_t len;
    uint8_t rec[8192];
} wmsg_t;
static wmsg_t *Q;
static size_t NQ;
#define QMAX 256
typedef struct { uint32_t from; size_t len; uint8_t tx[1024]; } bcast_t;
static bcast_t BC[64];
static size_t NBC;

static uint32_t party_of(const h_t *h)
{
    for (uint32_t i = 0; i < NP; i++)
        if (h == &H[i]) return i;
    abort();
}

static void on_action(void *hp, const gz_action_t *a)
{
    uint32_t from = party_of(hp);
    if (a->kind == GZ_ACTION_SEND) {
        if (NQ == QMAX || a->u.send.records.len > sizeof Q[0].rec) abort();
        wmsg_t *m = &Q[NQ++];
        m->from = from;
        m->link = a->u.send.link;
        m->kind = a->u.send.kind;
        memcpy(m->scope, a->u.send.scope, 32);
        m->len = a->u.send.records.len;
        memcpy(m->rec, a->u.send.records.data, m->len);
    } else if (a->kind == GZ_ACTION_BROADCAST) {
        if (NBC == 64 || a->u.broadcast.tx.len > sizeof BC[0].tx) abort();
        BC[NBC].from = from;
        BC[NBC].len = a->u.broadcast.tx.len;
        memcpy(BC[NBC].tx, a->u.broadcast.tx.data, BC[NBC].len);
        NBC++;
    }
}

static int key_of_party(uint32_t i, uint8_t key[33])
{
    memcpy(key, PARTS[i].contribution_key, 33);
    return 1;
}

static void deliver(const wmsg_t *mp);

/* Carry every message to its party until none is left. Returns how many were carried. */
static size_t pump(void)
{
    size_t n = 0;
    while (NQ) {
        wmsg_t m = Q[0];
        memmove(Q, Q + 1, (--NQ) * sizeof Q[0]);
        deliver(&m);
        n++;
    }
    return n;
}

static void deliver(const wmsg_t *mp)
{
    {
        wmsg_t m = *mp;
        uint32_t to = NP;
        for (uint32_t i = 0; i < NP; i++) {
            uint8_t k[33];
            key_of_party(i, k);
            if (memcmp(k, m.link.remote.key, 33) == 0) to = i;
        }
        CHECK(to < NP);
        if (to >= NP || DROP_TO[to]) return;
        gz_link_t back = h_link(m.link.remote.key, m.link.local.key);
        CHECK(h_msg(&H[to], &back, m.kind, m.scope, m.rec, m.len) == GZ_OK);
        CHECK_NO_NODE_ERROR(&H[to]);
    }
}

/* ---- the factory ---- */

static size_t basis_rec(uint32_t me, uint8_t *o, size_t cap)
{
    size_t at = 0;
    uint8_t v[40], parts[130 * NP];
    uint8_t role = me == 0;
    CHECK(gz_rec_put(o, cap, &at, 0, SCOPE, 32) == GZ_OK);
    CHECK(gz_rec_put(o, cap, &at, 2, &role, 1) == GZ_OK);
    memcpy(v, FUND_TXID, 32);
    gz_put_u32(v + 32, 0);
    CHECK(gz_rec_put(o, cap, &at, 4, v, 36) == GZ_OK);
    gz_put_u64(v, FUNDING);
    CHECK(gz_rec_put(o, cap, &at, 6, v, 8) == GZ_OK);
    CHECK(gz_rec_put(o, cap, &at, 8, FUND_SCRIPT, 34) == GZ_OK);
    for (uint32_t i = 0; i < NP; i++) {
        memcpy(parts + 130 * i, PARTS[i].factory_key, 33);
        memcpy(parts + 130 * i + 33, PARTS[i].contribution_key, 33);
        memcpy(parts + 130 * i + 66, PARTS[i].bind_by_contribution, 64);
    }
    CHECK(gz_rec_put(o, cap, &at, 10, parts, sizeof parts) == GZ_OK);
    gz_put_u32(v, me);
    CHECK(gz_rec_put(o, cap, &at, 12, v, 4) == GZ_OK);
    gz_put_u32(v, 1000);                                  /* E */
    CHECK(gz_rec_put(o, cap, &at, 14, v, 4) == GZ_OK);
    gz_put_u32(v, 1);
    CHECK(gz_rec_put(o, cap, &at, 16, v, 4) == GZ_OK);
    memset(v, 0x7d, 32);
    CHECK(gz_rec_put(o, cap, &at, 18, v, 32) == GZ_OK);
    memset(v, 0xc4, 32);                                  /* the harness's chain */
    CHECK(gz_rec_put(o, cap, &at, 20, v, 32) == GZ_OK);
    gz_put_u64(v, 100);
    gz_put_u64(v + 8, 5000);
    CHECK(gz_rec_put(o, cap, &at, 22, v, 16) == GZ_OK);
    memcpy(v, PARTS[0].contribution_key, 33);
    gz_put_u32(v + 33, 0);
    CHECK(gz_rec_put(o, cap, &at, 24, v, 37) == GZ_OK);
    if (me) CHECK(gz_rec_put(o, cap, &at, 26, (const uint8_t *)"192.0.2.1:9735", 14) == GZ_OK);
    gz_put_u32(v, me ? member_idx(me) : HOST_IDX);
    CHECK(gz_rec_put(o, cap, &at, 28, v, 4) == GZ_OK);
    return at;
}

static void world(void)
{
    uint8_t t[32];
    memset(SCOPE, 0x5c, 32);
    memset(FUND_TXID, 0xf7, 32);
    pub_of(HOST_IDX + 1, PARTS[0].factory_key);
    pub_of(HOST_SECRET_IDX, PARTS[0].contribution_key);
    for (uint32_t j = 1; j <= NM; j++) {
        pub_of(member_idx(j) + 1, PARTS[j].factory_key);
        pub_of(member_idx(j), PARTS[j].contribution_key);
    }
    agg_script(FUND_SCRIPT);
    memset(t, 0xd5, 32);
    DEST_SCRIPT[0] = 0x51; DEST_SCRIPT[1] = 0x20; memcpy(DEST_SCRIPT + 2, t, 32);
    memset(&PORT, 0, sizeof PORT);
    PORT.hold = p_hold; PORT.take_dest = p_take; PORT.sweep = p_sweep; PORT.dest_script = p_dest_script;
    DEST_OK = 1;
    TAKES = 0;
}

/* Party i's node, from a journal holding its basis (and `extra` more batches the test put there). */
static void party(uint32_t i)
{
    h_t *h = &H[i];
    uint8_t rec[8192];
    size_t n;
    h_init(h, i == 0, 0);
    if (!SIGN_MEM[i]) SIGN_MEM[i] = calloc(1, gz_node_sign_size());
    if (!EXIT_MEM[i]) EXIT_MEM[i] = calloc(1, gz_node_exit_size());
    if (!CLOSE_MEM[i]) CLOSE_MEM[i] = calloc(1, gz_node_close_size());
    memset(SIGN_MEM[i], 0, gz_node_sign_size());
    memset(EXIT_MEM[i], 0, gz_node_exit_size());
    memset(CLOSE_MEM[i], 0, gz_node_close_size());
    h->cfg.secp = SECP;
    h->cfg.sign_mem = SIGN_MEM[i];
    h->cfg.sign_mem_size = gz_node_sign_size();
    h->cfg.exit_mem = EXIT_MEM[i];
    h->cfg.exit_mem_size = gz_node_exit_size();
    h->cfg.close_mem = CLOSE_MEM[i];
    h->cfg.close_mem_size = gz_node_close_size();
    h->cfg.keys.secret = k_secret;
    h->cfg.keys.pub = k_pub;
    h->cfg.keys.host_secret = k_host_secret;
    h->cfg.keys.host_pub = k_host_pub;
    h->cfg.member_signing = GZ_MEMBER_SIGNING_AUTO;
    h->cfg.tip = 500;
    if (i == 0) {
        h->cfg.exit_slots = 1;
        h->cfg.exit_port = &PORT;
        h->cfg.tree_crypto = &CRYPTO;
    }
    h->on_action = on_action;
    n = basis_rec(i, rec, sizeof rec);
    h_add_batch(h, 1, 1, REC_BASIS, rec, n);
    h_new_node(h);
}

static void start_all(void)
{
    NQ = 0;
    NBC = 0;
    memset(DROP_TO, 0, sizeof DROP_TO);
    for (uint32_t i = 0; i < NP; i++) {
        CHECK(h_start(&H[i]) == GZ_OK);
        CHECK_NO_NODE_ERROR(&H[i]);
    }
}

static void free_all(void)
{
    for (uint32_t i = 0; i < NP; i++) h_free(&H[i]);
    memset(H, 0, sizeof H);
}

static gz_status_t approve(uint32_t j, uint8_t value)
{
    h_arg_t a[2] = {{12, SCOPE, 32}, {14, &value, 1}};
    gz_status_t st = h_cmd(&H[j], GZ_CMD_CLOSE_APPROVE, a, 2);
    if (st != GZ_OK)
        printf("approve: status %d area %04x err %d\n", (int)st, gz_node_error_area(H[j].n), (int)gz_node_error_status(H[j].n));
    return st;
}

static gz_status_t close_cmd(void)
{
    h_arg_t a[1] = {{12, SCOPE, 32}};
    return h_cmd(&H[0], GZ_CMD_CLOSE, a, 1);
}

/* The newest command result's text of party i since `from`. */
static const char *result_of(uint32_t i, size_t from)
{
    const char *r = "";
    for (size_t k = from; k < H[i].n_log; k++)
        if (H[i].log[k].a.kind == GZ_ACTION_NOTIFY && strncmp(H[i].log[k].text, "result ", 7) == 0) r = H[i].log[k].text;
    return r;
}

/* close_status records of party i in `state` (GZ_CS_*), with the amount of the last one. */
static size_t statuses(uint32_t i, uint8_t state, uint64_t *amount, uint8_t txid[32])
{
    size_t n = 0;
    for (size_t b = 0; b < H[i].n_batches; b++)
        for (size_t k = 0; k < H[i].batches[b].n; k++) {
            const gz_record_t *r = &H[i].batches[b].recs[k];
            gz_bytes_t v;
            if (r->type != GZ_CLOSE_REC_STATUS) continue;
            if (gz_rec_find(r->bytes, GZ_CS_F_STATE, &v) != 1 || v.len != 1 || v.data[0] != state) continue;
            n++;
            if (amount && gz_rec_find(r->bytes, GZ_CS_F_AMOUNT, &v) == 1 && v.len == 8) *amount = gz_get_u64(v.data);
            if (txid && gz_rec_find(r->bytes, GZ_CS_F_TXID, &v) == 1 && v.len == 32) memcpy(txid, v.data, 32);
        }
    return n;
}

/* The close the rules give for these amounts (INTERIM: every member 0) at the owner's rate. */
static void expected_close(const uint64_t *amounts, gz_close_tx_t *t)
{
    gz_close_in_t in;
    memset(&in, 0, sizeof in);
    memcpy(in.funding_txid, FUND_TXID, 32);
    in.funding_vout = 0;
    in.funding_amount = FUNDING;
    in.n_members = NM;
    in.amounts = amounts;
    memcpy(in.host_script, DEST_SCRIPT, 34);
    in.feerate = 100;
    CHECK(gz_close_build(&in, t) == GZ_CLOSE_OK);
}

static void chain(uint32_t i, gz_chain_kind_t kind, const uint8_t txid[32], int funding_spend, uint32_t conf, uint32_t height)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = kind;
    if (txid) memcpy(ev.u.chain.txid, txid, 32);
    if (funding_spend) {
        memcpy(ev.u.chain.outpoint.txid, FUND_TXID, 32);
        ev.u.chain.outpoint.vout = 0;
    }
    ev.u.chain.confirmations = conf;
    ev.u.chain.height = height;
    gz_status_t st = h_event(&H[i], &ev);
    if (st != GZ_OK) printf("chain: status %d area %04x\n", (int)st, gz_node_error_area(H[i].n));
    CHECK(st == GZ_OK);
    CHECK_NO_NODE_ERROR(&H[i]);
}

static size_t saved_of(uint32_t i, uint32_t type) { return h_records_of(&H[i], type); }

/* ---- 1. all sign and close: the exact close, paying the host's destination; buried -------------- */

static void test_all_sign(void)
{
    gz_close_tx_t want;
    uint64_t zero[NM] = {0}, amt = 0;
    uint8_t txid[32];
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    gz_node_close_view_t v;
    gz_node_close_preview_t pv;
    /* the screen before anything: the person's word needed, no close */
    CHECK(gz_node_close_view(H[1].n, SCOPE, &v) == 1 && !v.host && v.state == NULL && v.approval &&
          strcmp(v.approval, "needed") == 0 && !v.payments_paused && v.n_members == NM);
    for (uint32_t j = 1; j <= NM; j++) {
        size_t m = h_mark(&H[j]);
        CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
        CHECK(strstr(result_of(j, m), "result 200") != NULL);
        CHECK(h_count(&H[j], m, GZ_ACTION_CONNECT) == 1);   /* the link to the host while the word stands */
        CHECK(saved_of(j, GZ_CLOSE_REC_APPROVAL) == 1);
        CHECK(gz_node_close_view(H[j].n, SCOPE, &v) == 1 && v.approval && strcmp(v.approval, "given") == 0);
    }
    expected_close(zero, &want);
    /* the host's preview: exactly the close it then proposes (who gets what, the fee, the size) */
    CHECK(gz_node_close_preview(H[0].n, SCOPE, 100, &pv) == NULL);
    CHECK(pv.n_members == NM && pv.member_sat[0] == 0 && pv.member_sat[1] == 0);
    CHECK(pv.host_sat == 99747u && pv.host_sat == want.host_sat && pv.anchor_sat == 240u && pv.fee_sat == 13u);
    CHECK(pv.host_sat + pv.anchor_sat + pv.fee_sat == FUNDING && pv.vsize == want.vsize && pv.rate == 100);
    CHECK(gz_node_close_preview(H[0].n, SCOPE, 99, &pv) != NULL);                     /* below the floor */
    CHECK(strcmp(gz_node_close_preview(H[1].n, SCOPE, 100, &pv), "member_factory") == 0);
    {
        uint8_t other[32];
        memset(other, 0x77, 32);
        CHECK(strcmp(gz_node_close_preview(H[0].n, other, 100, &pv), "not_live") == 0);
        CHECK(gz_node_close_view(H[0].n, other, &v) == 0);
    }
    size_t m0 = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    CHECK(strstr(result_of(0, m0), "result 202") != NULL);
    CHECK(NQ == NM);                                     /* a close_check to each member */
    CHECK(gz_node_close_view(H[0].n, SCOPE, &v) == 1 && v.host && v.state && strcmp(v.state, "asked") == 0);
    CHECK(v.has_check && v.amount_sat == 99747u && v.fee_sat == 13u && v.ready == 0 && v.feerate == 100);
    CHECK(strcmp(gz_node_close_preview(H[0].n, SCOPE, 100, &pv), "already_closing") == 0);
    pump();
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 1);
    for (uint32_t i = 0; i < NP; i++) {
        CHECK(gz_node_close_view(H[i].n, SCOPE, &v) == 1 && v.state && strcmp(v.state, "broadcast") == 0);
        CHECK(v.has_txid && memcmp(v.txid, want.txid, 32) == 0 && v.amount_sat == (i == 0 ? 99747u : 0u));
    }
    CHECK(gz_node_close_view(H[0].n, SCOPE, &v) == 1 && v.ready == 0x6u && v.answered == 0x6u);
    /* every party holds the same signed close, and broadcast it */
    CHECK(NBC == NP);
    for (uint32_t i = 0; i < NP; i++) {
        uint8_t id[32];
        CHECK(statuses(i, GZ_CS_HELD, &amt, id) == 1);
        CHECK(memcmp(id, want.txid, 32) == 0);
        CHECK(amt == (i == 0 ? want.host_sat : 0));      /* the host's output, nothing for a member (INTERIM) */
        CHECK(statuses(i, GZ_CS_SENT, NULL, NULL) == 1);
    }
    for (size_t k = 0; k < NBC; k++) {
        gz_sign_tx_t t;
        uint64_t a;
        const uint8_t *s;
        size_t sl, n = BC[k].len;
        uint8_t bare[1024];
        CHECK(BC[k].len == BC[0].len && memcmp(BC[k].tx, BC[0].tx, BC[0].len) == 0);
        /* the signed close is the rules' close with one 64-byte witness: version, marker and flag, the body,
         * the witness (1, 64, the signature), the lock time */
        CHECK(n > 76 && BC[k].tx[4] == 0 && BC[k].tx[5] == 1 && BC[k].tx[n - 70] == 1 && BC[k].tx[n - 69] == 64);
        memcpy(bare, BC[k].tx, 4);
        memcpy(bare + 4, BC[k].tx + 6, n - 76);
        memcpy(bare + n - 72, BC[k].tx + n - 4, 4);
        CHECK(n - 68 == want.len && memcmp(bare, want.tx, want.len) == 0);
        gz_tx_txid(bare, n - 68, txid);
        CHECK(memcmp(txid, want.txid, 32) == 0);
        CHECK(gz_sign_tx_parse(want.tx, want.len, &t));
        /* who ends with which sats: the host's destination all but the fee and the anchor's 240; no member */
        CHECK(gz_sign_tx_output(&t, 0, &a, &s, &sl) && sl == 34 && memcmp(s, DEST_SCRIPT, 34) == 0);
        CHECK(a == want.host_sat && a == 99747u);
        CHECK(gz_sign_tx_output(&t, 1, &a, &s, &sl) && sl == 4 && a == 240u);
        CHECK(!gz_sign_tx_output(&t, 2, &a, &s, &sl));
    }
    /* burial at depth B: close_status 5 everywhere, the rounds resolved Live */
    uint32_t B = gz_exit_signet().B;
    for (uint32_t i = 0; i < NP; i++) {
        size_t m = h_mark(&H[i]);
        chain(i, GZ_CHAIN_TX_CONFIRMED, want.txid, 0, B, 600);
        CHECK(statuses(i, GZ_CS_BURIED, &amt, NULL) == 1);
        CHECK(h_said(&H[i], m, "close-buried"));
        CHECK(gz_node_close_view(H[i].n, SCOPE, &v) == 1 && v.state && strcmp(v.state, "buried") == 0);
    }
    free_all();
}

/* ---- 2. a member declines: the check is cancelled, nothing proposed, signed or sent -------------- */

static void test_member_refuses(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    CHECK(approve(1, GZ_CA_APPROVED) == GZ_OK);
    CHECK(approve(2, GZ_CA_DECLINED) == GZ_OK);
    size_t m0 = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(h_said(&H[0], m0, "close-not-ready scope=5c5c5c5c member=2"));
    CHECK(h_said(&H[0], m0, "close-not-ready-reason scope=5c5c5c5c reason=3"));   /* not approved */
    CHECK(h_said(&H[0], m0, "close-cancel scope=5c5c5c5c reason=1"));
    {
        gz_node_close_view_t v;
        CHECK(gz_node_close_view(H[2].n, SCOPE, &v) == 1 && v.approval && strcmp(v.approval, "declined") == 0);
        CHECK(v.state == NULL && !v.payments_paused);                     /* the cancel ended m1's pause */
        CHECK(gz_node_close_view(H[1].n, SCOPE, &v) == 1 && v.state == NULL && !v.payments_paused);
        CHECK(gz_node_close_view(H[0].n, SCOPE, &v) == 1 && v.state == NULL && (v.answered & 4u) && !(v.ready & 4u));
    }
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 0);
    for (uint32_t i = 0; i < NP; i++) CHECK(saved_of(i, GZ_CLOSE_REC_STATUS) == 0);
    CHECK(NBC == 0);
    free_all();
}

/* ---- 3. a 1-sat amount for member 1: every member refuses, nothing is signed ---------------------- */

static void test_underpay_refused(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    H[0].cfg.test_close_member = 1;
    H[0].cfg.test_close_amount = 1;
    h_new_node(&H[0]);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 1);          /* proposed: the host's own check was switched off */
    for (uint32_t j = 1; j <= NM; j++) {
        CHECK(h_said(&H[j], 0, "close-refused"));
    }
    for (uint32_t i = 0; i < NP; i++) CHECK(saved_of(i, GZ_CLOSE_REC_STATUS) == 0);
    CHECK(NBC == 0);
    free_all();
}

/* ---- 4. the host's own check (H40 item 10) refuses the same plan before any member sees it -------- */

static void test_host_refuses_own(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    H[0].cfg.test_close_member = 0x80000000u | 1u;       /* the same 1 sat, the host's own check kept */
    H[0].cfg.test_close_amount = 1;
    h_new_node(&H[0]);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    size_t m[NP];
    for (uint32_t i = 0; i < NP; i++) m[i] = h_mark(&H[i]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    /* the plan was saved, the proposal never left: no member built or refused anything */
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 1);
    CHECK(h_said(&H[0], m[0], "close-cancel scope=5c5c5c5c reason=2"));
    for (uint32_t j = 1; j <= NM; j++) CHECK(!h_said(&H[j], m[j], "close-refused"));
    for (uint32_t i = 0; i < NP; i++) CHECK(saved_of(i, GZ_CLOSE_REC_STATUS) == 0);
    CHECK(NBC == 0);
    free_all();
}

/* ---- 5. no approval: the member answers not approved; no link was made ------------------------------- */

static void test_no_approval(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    CHECK(approve(1, GZ_CA_APPROVED) == GZ_OK);
    size_t m2 = h_mark(&H[2]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(h_count(&H[2], m2, GZ_ACTION_CONNECT) == 0);
    CHECK(h_said(&H[2], m2, "close-answer not-ready scope=5c5c5c5c reason=3"));
    CHECK(h_said(&H[0], 0, "close-cancel scope=5c5c5c5c reason=1"));
    CHECK(NBC == 0);
    free_all();
}

/* ---- 6. a unilateral step on chain first: the member answers chain (5), nothing is signed -------- */

static void test_after_foreign_spend(void)
{
    uint8_t other[32];
    memset(other, 0xab, 32);
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    chain(1, GZ_CHAIN_OUTPOINT_SPENT, other, 1, 1, 501);  /* the kickoff spends the funding output */
    size_t m1 = h_mark(&H[1]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(h_said(&H[1], m1, "close-answer not-ready scope=5c5c5c5c reason=5"));
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 0);
    CHECK(NBC == 0);
    free_all();
}

/* ---- 7. a restart after the close is held: the same bytes again, never another close --------------- */

static void test_restart_held(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(NBC == NP);
    bcast_t first = BC[1];
    NBC = 0;
    memset(CLOSE_MEM[1], 0, gz_node_close_size());
    memset(SIGN_MEM[1], 0, gz_node_sign_size());
    memset(EXIT_MEM[1], 0, gz_node_exit_size());
    CHECK(h_restart(&H[1]) == GZ_OK);
    CHECK_NO_NODE_ERROR(&H[1]);
    CHECK(NBC == 1 && BC[0].len == first.len && memcmp(BC[0].tx, first.tx, first.len) == 0);   /* MJ4: sent again */
    CHECK(h_count(&H[1], 0, GZ_ACTION_CONNECT) >= 2);    /* the approval stands: linked again at the start */
    free_all();
}

/* ---- 8. the host's guards: unknown factory, a second close, too late ------------------------------ */

static void test_host_guards(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    uint8_t other[32];
    memset(other, 0x11, 32);
    h_arg_t a[1] = {{12, other, 32}};
    size_t m = h_mark(&H[0]);
    CHECK(h_cmd(&H[0], GZ_CMD_CLOSE, a, 1) == GZ_OK);
    CHECK(strstr(result_of(0, m), "result 404 no_such_factory") != NULL);
    m = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    CHECK(close_cmd() == GZ_OK);
    CHECK(strstr(result_of(0, m), "result 409 close_in_progress") != NULL);
    free_all();
    /* H40 item 8: the tip too near E */
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    H[0].cfg.tip = 1000 - 5 - gz_exit_signet().A - gz_exit_signet().B - 2;
    h_new_node(&H[0]);
    start_all();
    m = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    CHECK(strstr(result_of(0, m), "result 409 too_late") != NULL);
    CHECK(NQ == 0);
    free_all();
    /* one block earlier it may */
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    H[0].cfg.tip = 1000 - 5 - gz_exit_signet().A - gz_exit_signet().B - 3;
    h_new_node(&H[0]);
    start_all();
    m = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    CHECK(strstr(result_of(0, m), "result 202") != NULL);
    free_all();
    /* a member's command on the host, and the host's on a member */
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    uint8_t one = 1;
    h_arg_t b[2] = {{12, SCOPE, 32}, {14, &one, 1}};
    m = h_mark(&H[0]);
    CHECK(h_cmd(&H[0], GZ_CMD_CLOSE_APPROVE, b, 2) == GZ_OK);
    CHECK(strstr(result_of(0, m), "result 404") != NULL);
    m = h_mark(&H[1]);
    CHECK(h_cmd(&H[1], GZ_CMD_CLOSE, a, 1) == GZ_OK);
    CHECK(strstr(result_of(1, m), "result 404") != NULL);
    free_all();
}

/* ---- 9. a forged check (not the host's signature) is never answered -------------------------------- */

static void test_forged_check(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    CHECK(approve(1, GZ_CA_APPROVED) == GZ_OK);
    CHECK(close_cmd() == GZ_OK);
    CHECK(NQ == NM);
    Q[0].rec[Q[0].len - 1] ^= 1;                         /* the signature broken */
    size_t m1 = h_mark(&H[1]);
    NQ = 1;
    pump();
    CHECK(h_said(&H[1], m1, "close-drop bad-check"));
    CHECK(h_count(&H[1], m1, GZ_ACTION_SEND) == 0);
    free_all();
}

/* ---- 10. a forged answer (not the member's signature) is dropped; the check waits ------------------- */

static void test_forged_answer(void)
{
    static wmsg_t held[8];
    size_t nh = 0;
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    CHECK(close_cmd() == GZ_OK);
    /* the checks carried to the members; their answers held */
    while (NQ) {
        wmsg_t m = Q[0];
        memmove(Q, Q + 1, (--NQ) * sizeof Q[0]);
        if (memcmp(m.link.remote.key, PARTS[0].contribution_key, 33) == 0) {
            CHECK(nh < 8);
            if (nh < 8) held[nh++] = m;
            continue;
        }
        deliver(&m);
    }
    CHECK(nh == NM);
    held[0].rec[held[0].len - 1] ^= 1;                   /* one answer's signature broken on the way */
    for (size_t k = 0; k < nh; k++) Q[NQ++] = held[k];
    size_t m0 = h_mark(&H[0]);
    pump();
    CHECK(h_said(&H[0], m0, "close-drop bad-answer"));
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 0);          /* one ready answer is not every member's */
    CHECK(NBC == 0);
    free_all();
}

/* ---- 11. AT_JOIN: no close gate yet, the member answers locked (reason 2) ------------------------- */

static void test_at_join_locked(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    H[1].cfg.member_signing = GZ_MEMBER_SIGNING_AT_JOIN;
    h_new_node(&H[1]);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    size_t m1 = h_mark(&H[1]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(h_said(&H[1], m1, "close-answer not-ready scope=5c5c5c5c reason=2"));
    CHECK(h_said(&H[0], 0, "close-cancel scope=5c5c5c5c reason=1"));
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 0);
    CHECK(NBC == 0);
    free_all();
}

/* ---- 12. no close memory: 503, and a member signs no close ---------------------------------------- */

static void test_no_memory(void)
{
    world();
    party(1);
    H[1].cfg.close_mem = NULL;
    h_new_node(&H[1]);
    CHECK(h_start(&H[1]) == GZ_OK);
    size_t m = h_mark(&H[1]);
    CHECK(approve(1, GZ_CA_APPROVED) == GZ_OK);
    CHECK(strstr(result_of(1, m), "result 503 close_unavailable") != NULL);
    h_free(&H[1]);
    memset(H, 0, sizeof H);
}

/* ---- the close's watches: on the exit engines' budget, and only with its memory ----------------- */

static void test_watch_budget(void)
{
    /* a member with close memory: the exit engines' GZ_NODE_EXIT_WATCHES and the close's own, one over refused */
    world();
    party(1);
    size_t n = GZ_NODE_EXIT_WATCHES + GZ_NODE_CLOSE_WATCHES, ok = 0;
    for (uint32_t i = 0; i <= n; i++) {
        gz_action_t a;
        memset(&a, 0, sizeof a);
        a.kind = GZ_ACTION_WATCH_OUTPOINT;
        memset(a.u.watch_outpoint.outpoint.txid, 0x66, 32);
        a.u.watch_outpoint.outpoint.vout = i;
        a.u.watch_outpoint.depth = 6;
        int r = gz_watch_note((gz_node_t *)H[1].n, &a, ENG_EXIT);
        if (i < n) ok += r == 1;
        else CHECK(r == -1);
    }
    CHECK(ok == n);
    h_free(&H[1]);
}

int main(void)
{
    SECP = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    Q = calloc(QMAX, sizeof *Q);
    test_all_sign();
    test_member_refuses();
    test_underpay_refused();
    test_host_refuses_own();
    test_no_approval();
    test_after_foreign_spend();
    test_restart_held();
    test_host_guards();
    test_forged_check();
    test_forged_answer();
    test_at_join_locked();
    test_no_memory();
    test_watch_budget();
    for (uint32_t i = 0; i < NP; i++) {
        free(SIGN_MEM[i]);
        free(EXIT_MEM[i]);
        free(CLOSE_MEM[i]);
    }
    free(Q);
    secp256k1_context_destroy(SECP);
    return check_done();
}

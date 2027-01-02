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
#include "../../signer/tests/node_keys.h"
#include "gazpacho/close.h"
#include "gazpacho/close_member.h"
#include "gazpacho/node_exit.h"
#include "gazpacho/round_msg.h"
#include "gazpacho/signing.h"
#include "gazpacho/tree.h"
#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_musig.h>
#include <secp256k1_schnorrsig.h>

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
static uint16_t LOSE_KIND[NP];       /* messages of this kind to this party are lost (a member silent mid-round) */
static size_t CHECKS_TO[NP];         /* close_checks the host sent this party, lost or not */
static uint64_t FORGE_BAL[NP];   /* nonzero: this member's close_answers carry this balance, signed by it */
static int DEST_OK = 1;

/* ---- keys ---- */

/* The keys and the signing: signer/tests/node_keys.h (test signing lives under signer/) */
static int is_host(void *ctx) { return ((h_t *)ctx)->host; }

static void pub_of(uint32_t index, uint8_t pub[33]) { CHECK(nk_pub_of(index, pub)); }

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
#define TMAX 16
static uint64_t TMR[NP][TMAX];
static int REDIAL[NP];               /* the host dropped this member's link: the member dials again (its word stands) */       /* each party's timers set and not yet fired or cancelled */
static size_t NTMR[NP];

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
    } else if (a->kind == GZ_ACTION_DISCONNECT && from == 0) {
        for (uint32_t j = 1; j < NP; j++)
            if (memcmp(a->u.disconnect.link.remote.key, PARTS[j].contribution_key, 33) == 0) REDIAL[j] = 1;
    } else if (a->kind == GZ_ACTION_SET_TIMER || a->kind == GZ_ACTION_CANCEL_TIMER) {
        uint64_t id = a->kind == GZ_ACTION_SET_TIMER ? a->u.set_timer.timer_id : a->u.cancel_timer.timer_id;
        size_t k;
        for (k = 0; k < NTMR[from] && TMR[from][k] != id; k++) {}
        if (a->kind == GZ_ACTION_CANCEL_TIMER) {
            if (k < NTMR[from]) TMR[from][k] = TMR[from][--NTMR[from]];
        } else if (k == NTMR[from]) {
            if (NTMR[from] == TMAX) abort();
            TMR[from][NTMR[from]++] = id;
        }
    }
}

static int key_of_party(uint32_t i, uint8_t key[33])
{
    memcpy(key, PARTS[i].contribution_key, 33);
    return 1;
}

static void deliver(const wmsg_t *mp);

/* m's close_answer rewritten to state FORGE_BAL[m->from], and signed by that member's own key: a
 * member whose answer to a check sent again states another balance than the first (H40 item 9). */
static void forge_answer(wmsg_t *m)
{
    gz_close_answer_t a;
    const uint8_t *sig = NULL;
    size_t sl = 0, n;
    uint8_t h[32], s64[64];
    CHECK(gz_close_answer_decode(m->rec, m->len, &a, &sig, &sl));
    if (!a.ready) return;
    a.balance_sat = FORGE_BAL[m->from];
    CHECK((n = gz_close_answer_encode(&a, m->rec, sizeof m->rec)) > 0);
    gz_rmsg_hash(GZ_KIND_CLOSE_ANSWER, m->scope, m->rec, n, h);
    CHECK(nk_sign_by(member_idx(m->from), h, s64));
    CHECK(gz_rec_put(m->rec, sizeof m->rec, &n, 240, s64, 64) == GZ_OK);
    m->len = n;
}

/* Carry every message to its party until none is left. Returns how many were carried. */
static size_t pump(void)
{
    size_t n = 0;
    for (;;) {
        for (uint32_t j = 1; j < NP; j++)
            if (REDIAL[j] && !DROP_TO[j]) {
                gz_link_t l = h_link(PARTS[0].contribution_key, PARTS[j].contribution_key);
                REDIAL[j] = 0;
                CHECK(h_peer(&H[0], &l, 1, 0) == GZ_OK);
                CHECK_NO_NODE_ERROR(&H[0]);
            }
        if (!NQ) break;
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
        if (to < NP && m.kind == GZ_KIND_CLOSE_CHECK) CHECKS_TO[to]++;
        if (to >= NP || DROP_TO[to] || (LOSE_KIND[to] && LOSE_KIND[to] == m.kind)) return;
        if (m.kind == GZ_KIND_CLOSE_ANSWER && m.from < NP && FORGE_BAL[m.from]) forge_answer(&m);
        gz_link_t back = h_link(m.link.remote.key, m.link.local.key);
        gz_status_t mst = h_msg(&H[to], &back, m.kind, m.scope, m.rec, m.len);
        if (mst != GZ_OK)
            printf("deliver kind %u to %u: status %d area %04x err %d\n", m.kind, to, (int)mst, gz_node_error_area(H[to].n),
                   (int)gz_node_error_status(H[to].n));
        CHECK(mst == GZ_OK);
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
    memset(CHECKS_TO, 0, sizeof CHECKS_TO);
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
    nk_install(&h->cfg, h);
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
    memset(LOSE_KIND, 0, sizeof LOSE_KIND);
    memset(FORGE_BAL, 0, sizeof FORGE_BAL);
    memset(NTMR, 0, sizeof NTMR);
    memset(REDIAL, 0, sizeof REDIAL);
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

/* One second on every party's clocks: each timer it set fires once, then every message is carried. */
static void tick(void)
{
    for (uint32_t i = 0; i < NP; i++) {
        uint64_t t[TMAX];
        size_t n = NTMR[i];
        memcpy(t, TMR[i], sizeof t);
        NTMR[i] = 0;
        H[i].clock += 1000;
        for (size_t k = 0; k < n; k++) {
            gz_status_t tst = h_timer(&H[i], t[k]);
            if (tst != GZ_OK)
                printf("timer %llx at %u: status %d area %04x err %d\n", (unsigned long long)t[k], i, (int)tst,
                       gz_node_error_area(H[i].n), (int)gz_node_error_status(H[i].n));
            CHECK(tst == GZ_OK);
            CHECK_NO_NODE_ERROR(&H[i]);
        }
    }
    pump();
}

/* Ticks until party i has said `what` since `from`, at most `max`. 1 if it did. */
static int tick_until(uint32_t i, size_t from, const char *what, int max)
{
    for (int k = 0; k < max; k++) {
        if (h_said(&H[i], from, what)) return 1;
        tick();
    }
    return h_said(&H[i], from, what);
}

/* Party i restarted from its journal: memory lost, the same records. */
static void restart(uint32_t i)
{
    memset(CLOSE_MEM[i], 0, gz_node_close_size());
    memset(SIGN_MEM[i], 0, gz_node_sign_size());
    memset(EXIT_MEM[i], 0, gz_node_exit_size());
    NTMR[i] = 0;
    CHECK(h_restart(&H[i]) == GZ_OK);
    CHECK_NO_NODE_ERROR(&H[i]);
}

/* Party i's close rounds (purpose 4) in `state`; *tx the close of the last one found. */
static size_t close_rounds(uint32_t i, uint8_t state, const uint8_t **tx, size_t *len)
{
    const gz_node_t *c = (const gz_node_t *)H[i].n;
    size_t n = 0;
    for (size_t k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
        const gz_sign_round_t *r = &c->sign->rounds[k];
        if (r->state != state || r->def.purpose != GZ_SIGN_PURPOSE_CLOSE) continue;
        n++;
        if (tx) *tx = gz_sign_item_tx(&r->def, 0);
        if (len) *len = r->def.items[0].tx_len;
    }
    return n;
}

/* The bytes of a broadcast close, its witness taken out (the rules' close, unsigned). */
static size_t bare_of(const bcast_t *b, uint8_t *bare)
{
    size_t n = b->len;
    CHECK(n > 76 && b->tx[4] == 0 && b->tx[5] == 1 && b->tx[n - 70] == 1 && b->tx[n - 69] == 64);
    memcpy(bare, b->tx, 4);
    memcpy(bare + 4, b->tx + 6, n - 76);
    memcpy(bare + n - 72, b->tx + n - 4, 4);
    return n - 68;
}

/* SENDs of `kind` by party i since `from`. */
static size_t sent_of(uint32_t i, size_t from, uint16_t kind)
{
    size_t n = 0;
    for (size_t k = from; k < H[i].n_log; k++) n += H[i].log[k].a.kind == GZ_ACTION_SEND && H[i].log[k].kind == kind;
    return n;
}

static void dump(uint32_t i, size_t from)
{
    if (!getenv("CL_DUMP")) return;
    for (size_t k = from; k < H[i].n_log; k++)
        if (H[i].log[k].text[0]) printf("  [%u] %s\n", i, H[i].log[k].text);
}

static int paused(uint32_t i)
{
    gz_node_close_view_t v;
    return gz_node_close_view(H[i].n, SCOPE, &v) == 1 && v.payments_paused;
}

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
    CHECK(v.has_check && v.amount_sat == 99747u && v.fee_sat == 13u && gz_pset_empty(&v.ready) && v.feerate == 100);
    CHECK(strcmp(gz_node_close_preview(H[0].n, SCOPE, 100, &pv), "already_closing") == 0);
    pump();
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 1);
    for (uint32_t i = 0; i < NP; i++) {
        CHECK(gz_node_close_view(H[i].n, SCOPE, &v) == 1 && v.state && strcmp(v.state, "broadcast") == 0);
        CHECK(v.has_txid && memcmp(v.txid, want.txid, 32) == 0 && v.amount_sat == (i == 0 ? 99747u : 0u));
    }
    CHECK(gz_node_close_view(H[0].n, SCOPE, &v) == 1 && gz_pset_low32(&v.ready) == 0x6u &&
          gz_pset_count(&v.ready) == 2 && gz_pset_eq(&v.ready, &v.answered));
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

/* SIGNING-64.md 7.1: the host's `answered` set. A check is sent again only to a member whose answer has not
 * come: member 2's checks are lost, so it alone is asked again at each resend; member 1, which answered
 * ready, is never asked twice, and the view shows member 1 answered and ready, member 2 neither. */
static void test_resend_to_unanswered_only(void)
{
    gz_node_close_view_t v;
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    LOSE_KIND[2] = GZ_KIND_CLOSE_CHECK;
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(CHECKS_TO[1] == 1 && CHECKS_TO[2] == 1);
    CHECK(gz_node_close_view(H[0].n, SCOPE, &v) == 1 && v.state && strcmp(v.state, "asked") == 0);
    CHECK(gz_pset_has(&v.answered, 1) && gz_pset_has(&v.ready, 1) && !gz_pset_has(&v.answered, 2) &&
          !gz_pset_has(&v.ready, 2) && gz_pset_count(&v.answered) == 1 && gz_pset_count(&v.ready) == 1);
    for (int k = 0; k < 7; k++) tick();                                /* past two resends (CL_RESEND_MS 3 s) */
    CHECK(CHECKS_TO[1] == 1 && CHECKS_TO[2] >= 3);
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 0);                        /* nothing planned without member 2 */
    /* member 2's checks get through again: it answers, every member is ready, the plan is saved */
    LOSE_KIND[2] = 0;
    for (int k = 0; k < 4 && saved_of(0, GZ_CLOSE_REC_PLAN) == 0; k++) tick();
    CHECK(CHECKS_TO[1] == 1);
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 1);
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
        CHECK(gz_node_close_view(H[0].n, SCOPE, &v) == 1 && v.state == NULL && gz_pset_has(&v.answered, 2) && !gz_pset_has(&v.ready, 2));
    }
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 0);
    for (uint32_t i = 0; i < NP; i++) CHECK(saved_of(i, GZ_CLOSE_REC_STATUS) == 0);
    CHECK(NBC == 0);
    free_all();
}

/* ---- 2b. CH-21, CCL-4 (docs/SLICE-3-PLAN.md 7.2): a member whose channel in the factory holds a saved
 * close request answers the close check "not ready" (its channel is not quiet), approved or not; without
 * the request the same member answers ready. Kills lv-glue-close-not-on-closing. ---------------------- */

static void test_member_closing_refuses(void)
{
    for (int closing = 0; closing < 2; closing++) {
        world();
        for (uint32_t i = 0; i < NP; i++) party(i);
        start_all();
        for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
        {
            /* member 2's channel part, with one member channel of this factory: its close request saved or not.
             * The channel is inactive with a readable snapshot at balance 0 and nothing in flight, so the close's
             * gate before balances (gz_chp_close_held, which counts an inactive channel without a snapshot as
             * held) reads nothing held, and the answer is the close request's alone */
            gz_node_t *n = H[2].n;
            chp_t *p = &((sg_mem_t *)SIGN_MEM[2])->chan;
            memset(p, 0, sizeof *p);
            p->ch[0].used = 1;
            p->ch[0].role = GZ_CH_SIDE_MEMBER;
            memcpy(p->ch[0].scope, SCOPE, 32);
            p->ch[0].have_snap = 1;
            p->ch[0].lv.q.saved = (uint8_t)closing;
            n->chp = p;
            n->chp_on = 1;
            CHECK(gz_chp_closing(n, SCOPE) == closing);
        }
        size_t m0 = h_mark(&H[0]);
        CHECK(close_cmd() == GZ_OK);
        pump();
        H[2].n->chp_on = 0;
        H[2].n->chp = NULL;
        CHECK(!h_said(&H[2], 0, "close-refused-channel-unreadable") && !h_said(&H[2], 0, "close-refused-balance-held"));
        if (closing) {
            CHECK(h_said(&H[0], m0, "close-not-ready scope=5c5c5c5c member=2"));
            CHECK(h_said(&H[0], m0, "close-not-ready-reason scope=5c5c5c5c reason=1"));   /* the channel not quiet */
            CHECK(h_said(&H[0], m0, "close-cancel scope=5c5c5c5c reason=1"));
            CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 0);
            CHECK(NBC == 0);
        } else {
            CHECK(!h_said(&H[0], m0, "close-not-ready scope=5c5c5c5c member=2"));
            CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 1);
        }
        free_all();
    }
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
    /* a refusal of what the close pays is not a silence: never tried again (close.md 6.5, H40 item 6) */
    CHECK(h_said(&H[0], 0, "close-cancel scope=5c5c5c5c reason=2"));
    CHECK(!h_said(&H[0], 0, "close-recheck") && !h_said(&H[0], 0, "attempt=2"));
    for (uint32_t i = 0; i < NP; i++) CHECK(saved_of(i, GZ_CLOSE_REC_STATUS) == 0);
    CHECK(NBC == 0);
    free_all();
}

/* ---- 3b. a faulty host's answers in the proposal (S14e(2)): only CCL-14 can refuse ------------------ */

static void test_answers_spoiled(uint32_t mode)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    H[0].cfg.test_close_answers = mode;
    H[0].cfg.test_close_answer_member = 2;
    h_new_node(&H[0]);
    if (mode == 3) {                                 /* m1's answer states 1 sat; the host does not check it */
        H[1].cfg.test_close_answer_balance = 1;
        h_new_node(&H[1]);
    }
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    size_t m[NP];
    for (uint32_t i = 0; i < NP; i++) m[i] = h_mark(&H[i]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    for (uint32_t i = 0; i < NP; i++) dump(i, m[i]);
    for (uint32_t j = 1; j <= NM; j++) CHECK(h_said(&H[j], m[j], "close-refused scope=5c5c5c5c rule=14"));
    CHECK(h_said(&H[0], m[0], "close-cancel scope=5c5c5c5c reason=2"));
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
    /* the plan was saved, the proposal never left: no member built or refused anything. The close itself
     * builds (the switch pays the member nothing, as INTERIM can): only the host's check stops it, and it
     * names the member whose signed answer (0) differs from the host's record (1) */
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 1);
    CHECK(h_said(&H[0], m[0], "close-own-refused scope=5c5c5c5c member=1"));
    CHECK(h_said(&H[0], m[0], "close-cancel scope=5c5c5c5c reason=2"));
    CHECK(sent_of(0, m[0], GZ_KIND_ROUND_PROPOSE) == 0 && sent_of(0, m[0], GZ_KIND_CLOSE_CANCEL) == NM);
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

/* ---- 6b. fix round 3 (D-chainwire-17): ONE chain source's spend of the funding output (verified, the other
 * sources not agreeing) is not a spend: the composite node gives it to the channel part only, so the close
 * slot never sees it, no member answers "chain", and the cooperative close goes through ----------------- */

static void test_one_source_spend_keeps_close(void)
{
    uint8_t other[32];
    memset(other, 0xab, 32);
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    for (uint32_t j = 0; j <= NM; j++) chain(j, GZ_CHAIN_SPEND_ONE_SOURCE, other, 1, 0, 0);
    size_t m1 = h_mark(&H[1]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(!h_said(&H[1], m1, "close-answer not-ready scope=5c5c5c5c reason=5"));
    CHECK(NBC == NP);   /* every party broadcast the cooperative close */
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

/* ---- 13. a member silent mid-round, then back: the check sent again, attempt 2 closes --------------
 * close.md 6.5 and H40 items 6 and 9; S14c(1). m2 sends its nonces and never takes the others' (silent
 * from there); m1 releases its partial signature on attempt 1. The attempt fails on m2's silence; the
 * host sends the same close_check to every member again, takes a fresh ready answer from each, and
 * proposes attempt 2 with the same member amounts: the same close, byte for byte, as attempt 1's. */

static void test_retry_after_silent(void)
{
    gz_close_tx_t want;
    uint64_t zero[NM] = {0};
    const uint8_t *tx1 = NULL;
    size_t len1 = 0;
    uint8_t bare[1024], first[1024];
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    expected_close(zero, &want);
    LOSE_KIND[2] = GZ_KIND_ROUND_ALL_NONCES;
    size_t m0 = h_mark(&H[0]), m2 = h_mark(&H[2]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(h_said(&H[0], m0, "close-propose scope=5c5c5c5c attempt=1"));
    /* m1's partial signature is out on attempt 1: the close of attempt 1 is the rules' close */
    CHECK(close_rounds(1, GZ_SIGN_ROUND_ACTIVE, &tx1, &len1) == 1 && sent_of(1, 0, GZ_KIND_ROUND_PARTIAL_SIGS) == 1);
    CHECK(tx1 && len1 == want.len && memcmp(tx1, want.tx, want.len) == 0);
    memcpy(first, tx1, len1);
    CHECK(sent_of(2, m2, GZ_KIND_ROUND_PARTIAL_SIGS) == 0 && paused(1) && NBC == 0);
    /* m2 restarts, its fault gone; nothing else changes */
    LOSE_KIND[2] = 0;
    restart(2);
    CHECK(tick_until(0, m0, "close-propose scope=5c5c5c5c attempt=2", 120));
    CHECK(h_said(&H[0], m0, "close-recheck scope=5c5c5c5c attempt=2"));
    CHECK(sent_of(0, m0, GZ_KIND_CLOSE_CHECK) >= 2 * NM);   /* the same check, to every member, twice */
    CHECK(!h_said(&H[0], m0, "close-cancel"));
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 1);              /* one plan: attempt 2 pays what attempt 1 paid */
    /* attempt 2 signed by all: each party holds and broadcasts the very close of attempt 1 */
    CHECK(NBC == NP);
    for (size_t k = 0; k < NBC; k++) {
        size_t n = bare_of(&BC[k], bare);
        CHECK(n == len1 && memcmp(bare, first, n) == 0);
    }
    for (uint32_t i = 0; i < NP; i++) {
        uint8_t id[32];
        uint64_t amt = 1;
        CHECK(statuses(i, GZ_CS_HELD, &amt, id) == 1 && memcmp(id, want.txid, 32) == 0);
        CHECK(amt == (i == 0 ? 99747u : 0u));
    }
    /* m1 holds attempt 1 Unfinished beside attempt 2's close: the same bytes */
    tx1 = NULL;
    CHECK(close_rounds(1, GZ_SIGN_ROUND_UNFINISHED, &tx1, &len1) == 1);
    CHECK(tx1 && len1 == want.len && memcmp(tx1, want.tx, want.len) == 0);
    /* burial: every party's close buried; m1's attempt 1, whose close it is, resolved Live with it */
    uint32_t B = gz_exit_signet().B;
    for (uint32_t i = 0; i < NP; i++) {
        size_t m = h_mark(&H[i]);
        chain(i, GZ_CHAIN_TX_CONFIRMED, want.txid, 0, B, 600);
        CHECK(statuses(i, GZ_CS_BURIED, NULL, NULL) == 1 && h_said(&H[i], m, "close-buried"));
    }
    CHECK(close_rounds(1, GZ_SIGN_ROUND_UNFINISHED, NULL, NULL) == 0);
    CHECK(close_rounds(1, GZ_SIGN_ROUND_LIVE, NULL, NULL) == 2);
    CHECK(!paused(1) && !paused(2));
    free_all();
}

/* ---- 14. a member silent in every attempt: at most CL_MAX_ATTEMPTS (3), then the cancel ------------- */

static void test_retry_limit(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    LOSE_KIND[2] = GZ_KIND_ROUND_ALL_NONCES;
    size_t m0 = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    CHECK(tick_until(0, m0, "close-cancel", 400));
    dump(0, m0);
    CHECK(h_said(&H[0], m0, "close-propose scope=5c5c5c5c attempt=3"));
    CHECK(!h_said(&H[0], m0, "attempt=4"));
    CHECK(h_said(&H[0], m0, "close-cancel scope=5c5c5c5c reason=1"));   /* a member silent (6.6) */
    CHECK(!h_said(&H[0], m0, "close-cancel scope=5c5c5c5c reason=2"));
    /* m1 signed each attempt (identical outputs, CCL-12) and holds them all Unfinished: still paused */
    CHECK(close_rounds(1, GZ_SIGN_ROUND_UNFINISHED, NULL, NULL) == 3 && paused(1));
    CHECK(NBC == 0);
    for (uint32_t i = 0; i < NP; i++) CHECK(saved_of(i, GZ_CLOSE_REC_STATUS) == 0);
    free_all();
}

/* ---- 15. the check sent again, a member's fresh answer states another balance: cancelled (H40 item 9) -- */

static void test_retry_answer_changed(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    LOSE_KIND[2] = GZ_KIND_ROUND_ALL_NONCES;
    size_t m0 = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(h_said(&H[0], m0, "close-propose scope=5c5c5c5c attempt=1"));
    FORGE_BAL[1] = 5000;                             /* m1's next answer: 5,000 sat, by its own key */
    CHECK(tick_until(0, m0, "close-recheck", 120));
    LOSE_KIND[2] = 0;
    CHECK(tick_until(0, m0, "close-cancel", 120));
    dump(0, m0);
    CHECK(h_said(&H[0], m0, "close-recheck scope=5c5c5c5c attempt=2"));
    CHECK(h_said(&H[0], m0, "close-answer-differs scope=5c5c5c5c member=1"));
    CHECK(h_said(&H[0], m0, "close-cancel scope=5c5c5c5c reason=2"));
    CHECK(!h_said(&H[0], m0, "attempt=2 ") && !h_said(&H[0], m0, "close-propose scope=5c5c5c5c attempt=2"));
    CHECK(NBC == 0);
    free_all();
}

/* ---- 15b. a member's first answer states a balance the host does not hold: the host plans from its own
 * records (H40 item 2, qr214 M1), so it cancels (reason 2) before any plan or proposal ------------------- */

static void test_answer_not_record(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    FORGE_BAL[2] = 1;                                /* m2 says it is owed 1 sat, signed by its own key */
    size_t m[NP];
    for (uint32_t i = 0; i < NP; i++) m[i] = h_mark(&H[i]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(h_said(&H[0], m[0], "close-answer-differs scope=5c5c5c5c member=2"));
    CHECK(h_said(&H[0], m[0], "close-cancel scope=5c5c5c5c reason=2"));
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 0);
    CHECK(sent_of(0, m[0], GZ_KIND_ROUND_PROPOSE) == 0 && sent_of(0, m[0], GZ_KIND_CLOSE_CANCEL) == NM);
    for (uint32_t j = 1; j <= NM; j++) CHECK(!paused(j));
    for (uint32_t i = 0; i < NP; i++) CHECK(saved_of(i, GZ_CLOSE_REC_STATUS) == 0);
    CHECK(NBC == 0);
    free_all();
}

/* ---- 16. the silent member never returns: the check sent again times out; the others stay paused while
 * their partial signature is out, until the funding is spent by the silent member's own exit ------------- */

static void test_retry_never_returns(void)
{
    uint8_t kickoff[32];
    memset(kickoff, 0xab, 32);
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    LOSE_KIND[2] = GZ_KIND_ROUND_ALL_NONCES;
    size_t m0 = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    DROP_TO[2] = 1;                                      /* m2 gone */
    CHECK(tick_until(0, m0, "close-cancel", 200));
    CHECK(h_said(&H[0], m0, "close-recheck scope=5c5c5c5c attempt=2"));
    CHECK(h_said(&H[0], m0, "close-cancel scope=5c5c5c5c reason=4"));   /* the answers' deadline */
    CHECK(!h_said(&H[0], m0, "close-propose scope=5c5c5c5c attempt=2"));
    CHECK(close_rounds(1, GZ_SIGN_ROUND_UNFINISHED, NULL, NULL) == 1 && paused(1));   /* C13: its partial is out */
    CHECK(NBC == 0);
    /* m2 leaves alone: its root kickoff spends the funding output, buried. m1's attempt is Dead, its pause ends */
    uint32_t B = gz_exit_signet().B;
    size_t m1 = h_mark(&H[1]);
    chain(1, GZ_CHAIN_OUTPOINT_SPENT, kickoff, 1, B - 1, 601);
    CHECK(close_rounds(1, GZ_SIGN_ROUND_UNFINISHED, NULL, NULL) == 1);   /* not buried yet: nothing resolved */
    chain(1, GZ_CHAIN_OUTPOINT_SPENT, kickoff, 1, B, 601);
    CHECK(h_said(&H[1], m1, "close-attempts-resolved scope=5c5c5c5c n=1"));
    CHECK(close_rounds(1, GZ_SIGN_ROUND_UNFINISHED, NULL, NULL) == 0 && close_rounds(1, GZ_SIGN_ROUND_DEAD, NULL, NULL) == 1);
    CHECK(!paused(1));
    CHECK(saved_of(1, GZ_CLOSE_REC_STATUS) == 0);        /* it never held a close */
    free_all();
}

/* ---- 17. before a next attempt, H40 item 8 again: the tip moved too near E meanwhile: cancelled -------- */

static void test_retry_too_late(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    LOSE_KIND[2] = GZ_KIND_ROUND_ALL_NONCES;
    size_t m0 = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(tick_until(0, m0, "close-recheck", 120));
    LOSE_KIND[2] = 0;
    /* blocks found meanwhile: the tip where the command itself answers too_late */
    chain(0, GZ_CHAIN_NEW_TIP, NULL, 0, 0, 1000 - 5 - gz_exit_signet().A - gz_exit_signet().B - 2);
    CHECK(tick_until(0, m0, "close-cancel", 60));
    CHECK(h_said(&H[0], m0, "close-ready scope=5c5c5c5c member=2"));   /* every member answered again */
    CHECK(h_said(&H[0], m0, "close-cancel scope=5c5c5c5c reason=4"));
    CHECK(!h_said(&H[0], m0, "close-propose scope=5c5c5c5c attempt=2"));
    CHECK(NBC == 0);
    free_all();
}

/* ---- 17b. the host's factory is locked down to its exit (journal.md 9.4; verstart.c): no close is begun for it, and one
 * begun before asks for no further attempt. A start that found more factories than it can compare locks those it could
 * not, which is how this one is locked here (vs.lost). --------------------------------------------------------------- */

static void test_host_locked_down(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    size_t m0 = h_mark(&H[0]);
    H[0].n->vs.lost = 1;
    CHECK(close_cmd() == GZ_OK);
    CHECK(strstr(result_of(0, m0), "result 503 close_unavailable") != NULL);           /* kills vs-host-closes */
    CHECK(h_count(&H[0], m0, GZ_ACTION_SEND) == 0 && h_count(&H[0], m0, GZ_ACTION_SAVE) == 0);
    H[0].n->vs.lost = 0;
    LOSE_KIND[2] = GZ_KIND_ROUND_ALL_NONCES;
    m0 = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(tick_until(0, m0, "close-recheck", 120));
    LOSE_KIND[2] = 0;
    H[0].n->vs.lost = 1;
    CHECK(tick_until(0, m0, "close-cancel", 60));
    CHECK(h_said(&H[0], m0, "close-cancel scope=5c5c5c5c reason=1"));                    /* kills vs-host-next-close */
    CHECK(!h_said(&H[0], m0, "close-propose scope=5c5c5c5c attempt=2"));
    CHECK(NBC == 0);
    free_all();
}

/* ---- 18. H1: more factories than the basis table holds; a factory with a close record keeps its basis ------
 * A member's journal: F's basis and the person's approval, then 32 later factories' bases (the table holds
 * CL_BASES = 32), then the person's decline of F. Before the fix the load gave F's basis up for the 33rd
 * and refused to start (GZ_ERR_CORRUPT) at the decline: a wallet that cannot start runs no exit at all. */

static void other_basis(uint32_t me, uint32_t k, uint8_t *o, size_t *n, size_t cap)
{
    uint8_t keep_s[32], keep_f[32];
    memcpy(keep_s, SCOPE, 32);
    memcpy(keep_f, FUND_TXID, 32);
    memset(SCOPE, 0, 32);
    memset(FUND_TXID, 0, 32);
    SCOPE[0] = 0xa0; SCOPE[1] = (uint8_t)k; SCOPE[2] = (uint8_t)(k >> 8);
    FUND_TXID[0] = 0xb0; FUND_TXID[1] = (uint8_t)k;
    *n = basis_rec(me, o, cap);
    memcpy(SCOPE, keep_s, 32);
    memcpy(FUND_TXID, keep_f, 32);
}

static size_t approval_rec(uint8_t value, uint8_t *o, size_t cap)
{
    size_t at = 0;
    uint8_t t[8];
    gz_put_u64(t, 1700000000000ull);
    CHECK(gz_rec_put(o, cap, &at, GZ_CA_F_SCOPE, SCOPE, 32) == GZ_OK);
    CHECK(gz_rec_put(o, cap, &at, GZ_CA_F_VALUE, &value, 1) == GZ_OK);
    CHECK(gz_rec_put(o, cap, &at, GZ_CA_F_TIME, t, 8) == GZ_OK);
    return at;
}

static void test_many_factories(void)
{
    uint8_t rec[8192];
    size_t n;
    gz_node_close_view_t v;
    for (uint32_t later = CL_BASES; later <= CL_BASES + 8; later += 8) {
        world();
        party(1);                                        /* F's basis, batch 1 */
        n = approval_rec(GZ_CA_APPROVED, rec, sizeof rec);
        h_add_batch(&H[1], 1, 2, GZ_CLOSE_REC_APPROVAL, rec, n);
        for (uint32_t k = 0; k < later; k++) {
            other_basis(1, k, rec, &n, sizeof rec);
            h_add_batch(&H[1], 1, 3 + k, REC_BASIS, rec, n);
        }
        n = approval_rec(GZ_CA_DECLINED, rec, sizeof rec);
        h_add_batch(&H[1], 1, 3 + later, GZ_CLOSE_REC_APPROVAL, rec, n);
        h_new_node(&H[1]);
        gz_status_t st = h_start(&H[1]);
        if (st != GZ_OK) printf("many factories (%u later): start %d\n", later, (int)st);
        CHECK(st == GZ_OK);
        CHECK_NO_NODE_ERROR(&H[1]);
        /* F's basis and the person's last word on F are held; nothing skipped */
        CHECK(gz_node_close_view(H[1].n, SCOPE, &v) == 1 && v.approval && strcmp(v.approval, "declined") == 0);
        CHECK(!h_said(&H[1], 0, "close-load-skipped"));
        /* and the run after it: F's word stands (a CONNECT to its host at the start, as for any standing word) */
        CHECK(h_count(&H[1], 0, GZ_ACTION_CONNECT) >= 1);
        h_free(&H[1]);
        memset(H, 0, sizeof H);
    }
    /* the host: F's basis, its plan, 40 later bases, a held close_status of F: starts, F held */
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(NBC == NP);
    {
        /* the host's journal as it stands, then 40 more factories' bases, then a restart */
        for (uint32_t k = 0; k < 40; k++) {
            other_basis(0, k, rec, &n, sizeof rec);
            h_add_batch(&H[0], H[0].incarnation, ++H[0].seq, REC_BASIS, rec, n);
        }
        restart(0);
        CHECK(!h_said(&H[0], 0, "close-load-skipped"));
        CHECK(gz_node_close_view(H[0].n, SCOPE, &v) == 1 && v.host && v.state && strcmp(v.state, "broadcast") == 0);
    }
    free_all();
    /* a close record whose basis no journal of this code can lack: skipped and told, the node starts */
    world();
    party(1);
    n = approval_rec(GZ_CA_APPROVED, rec, sizeof rec);
    rec[5] ^= 0xff;                                      /* another factory's scope (field 2's value starts at 2) */
    h_add_batch(&H[1], 1, 2, GZ_CLOSE_REC_APPROVAL, rec, n);
    h_new_node(&H[1]);
    CHECK(h_start(&H[1]) == GZ_OK);
    CHECK_NO_NODE_ERROR(&H[1]);
    CHECK(h_said(&H[1], 0, "close-load-skipped") && h_said(&H[1], 0, "records=1"));
    CHECK(gz_node_close_view(H[1].n, SCOPE, &v) == 1 && v.approval && strcmp(v.approval, "needed") == 0);
    h_free(&H[1]);
    memset(H, 0, sizeof H);
}

/* ---- 19. qr214 H2: the rules that had no test ------------------------------------------------------- */

/* CLOSE_EPOCH (C12, CCL-1): a member whose contribution key is of an epoch its node no longer holds (restored
 * from a backup since) answers not ready, reason 4, and is not paused: it never signs a close with a key
 * whose nonce history it cannot know (the designer's reuse warning). */
static void test_stale_epoch(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    gz_node_t *n1 = (gz_node_t *)H[1].n;
    n1->np.epoch = 1;                                    /* a restore moved the node to epoch 1 */
    n1->np.have_epoch = 1;
    size_t m1 = h_mark(&H[1]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(h_said(&H[1], m1, "close-answer not-ready scope=5c5c5c5c reason=4"));
    CHECK(!h_said(&H[1], m1, "close-answer ready") && !paused(1));
    CHECK(sent_of(1, m1, GZ_KIND_CLOSE_ANSWER) == 0 && sent_of(1, m1, GZ_KIND_ROUND_NONCES) == 0);
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 0 && NBC == 0);
    free_all();
}

/* Carry messages, holding those of `kind` to party `to` in *held (at most 4). */
static size_t pump_holding(uint16_t kind, uint32_t to, wmsg_t *held)
{
    size_t nh = 0;
    while (NQ) {
        wmsg_t m = Q[0];
        memmove(Q, Q + 1, (--NQ) * sizeof Q[0]);
        if (m.kind == kind && memcmp(m.link.remote.key, PARTS[to].contribution_key, 33) == 0 && nh < 4) {
            held[nh++] = m;
            continue;
        }
        deliver(&m);
    }
    return nh;
}

/* CLOSE_HOST_LINK: the host's own signed round_propose, arriving on a link that is not the member's link to its
 * host (here: from m2's key), is ignored: no round taken up, no nonce sent. */
static void test_proposal_not_from_host(void)
{
    static wmsg_t held[4];
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    CHECK(close_cmd() == GZ_OK);
    CHECK(pump_holding(GZ_KIND_ROUND_PROPOSE, 1, held) == 1);
    size_t m1 = h_mark(&H[1]);
    gz_link_t other = h_link(PARTS[1].contribution_key, PARTS[2].contribution_key);
    CHECK(h_msg(&H[1], &other, held[0].kind, held[0].scope, held[0].rec, held[0].len) == GZ_OK);
    CHECK_NO_NODE_ERROR(&H[1]);
    CHECK(sent_of(1, m1, GZ_KIND_ROUND_NONCES) == 0 && h_count(&H[1], m1, GZ_ACTION_SAVE) == 0);
    CHECK(close_rounds(1, GZ_SIGN_ROUND_ACTIVE, NULL, NULL) == 0);
    /* the same bytes on the host's link are taken up: the refusal was the link's */
    gz_link_t host = h_link(PARTS[1].contribution_key, PARTS[0].contribution_key);
    m1 = h_mark(&H[1]);
    CHECK(h_msg(&H[1], &host, held[0].kind, held[0].scope, held[0].rec, held[0].len) == GZ_OK);
    CHECK(sent_of(1, m1, GZ_KIND_ROUND_NONCES) == 1 && close_rounds(1, GZ_SIGN_ROUND_ACTIVE, NULL, NULL) == 1);
    free_all();
}

/* CLOSE_HOST_LINK, its other half: a proposal on another member's link does not count as the host's, so the
 * member's pause still ends at its time (record 8), as with no proposal at all. Only m1's clock runs. */
static void test_foreign_proposal_keeps_no_pause(void)
{
    static wmsg_t held[4];
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    CHECK(close_cmd() == GZ_OK);
    CHECK(pump_holding(GZ_KIND_ROUND_PROPOSE, 1, held) == 1);
    gz_link_t other = h_link(PARTS[1].contribution_key, PARTS[2].contribution_key);
    CHECK(h_msg(&H[1], &other, held[0].kind, held[0].scope, held[0].rec, held[0].len) == GZ_OK);
    CHECK(paused(1));
    int k;
    for (k = 0; k < 130 && paused(1); k++) {
        uint64_t t[TMAX];
        size_t n = NTMR[1];
        memcpy(t, TMR[1], sizeof t);
        NTMR[1] = 0;
        H[1].clock += 1000;
        for (size_t q = 0; q < n; q++) CHECK(h_timer(&H[1], t[q]) == GZ_OK);
    }
    CHECK(!paused(1) && k >= 115);                   /* at its 120 s, not before */
    CHECK(close_rounds(1, GZ_SIGN_ROUND_ACTIVE, NULL, NULL) == 0);
    free_all();
}

/* CLOSE_AT_SIGNING: the person withdraws the approval between round_propose and round_all_nonces; at
 * round_all_nonces the member runs C40 again and refuses: no exposure record, no partial signature, no close. */
static void test_withdrawn_before_signing(void)
{
    static wmsg_t held[4];
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    CHECK(close_cmd() == GZ_OK);
    CHECK(pump_holding(GZ_KIND_ROUND_ALL_NONCES, 1, held) == 1);
    CHECK(sent_of(1, 0, GZ_KIND_ROUND_NONCES) == 1);    /* m1 took the proposal up */
    CHECK(approve(1, GZ_CA_WITHDRAWN) == GZ_OK);
    size_t m1 = h_mark(&H[1]);
    deliver(&held[0]);
    pump();
    CHECK(sent_of(1, m1, GZ_KIND_ROUND_PARTIAL_SIGS) == 0);
    CHECK(saved_of(1, GZ_SIGN_REC_EXPOSURE) == 0);
    CHECK(close_rounds(1, GZ_SIGN_ROUND_UNFINISHED, NULL, NULL) == 0 && !paused(1));
    CHECK(h_said(&H[0], 0, "close-cancel scope=5c5c5c5c reason=2"));
    CHECK(NBC == 0);
    for (uint32_t i = 0; i < NP; i++) CHECK(saved_of(i, GZ_CLOSE_REC_STATUS) == 0);
    free_all();
}

/* ---- 19b. the fail-closed gate before balances (second-opinion audit of #382, M-3; exit audit F-cl-1) ---- */

/* The member's node records a balance for the factory (here through the test channel state the M5 gate reads;
 * in a product build through the channel part): its close view still carries the constants b = 0 and "quiet",
 * so it answers not ready with reason 9 and says why; the host cancels, proposes nothing, and nobody holds a
 * signature of a close. The other member, which records nothing, answered ready: the refusal is m1's own.
 * Kills close-balance-view-zero, close-balance-ignores-state and close-balance-smaller-source (reason 9), and
 * close-balance-reason-unsaid (the log line). */
static void test_balance_held_not_ready(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    gz_c_test_channel((gz_node_t *)H[1].n, SCOPE, 1, 5000);
    size_t m1 = h_mark(&H[1]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(h_said(&H[1], m1, "close-refused-balance-held scope=5c5c5c5c recorded_sat=5000"));
    CHECK(h_said(&H[1], m1, "close-answer not-ready scope=5c5c5c5c reason=9"));
    CHECK(h_said(&H[0], 0, "close-cancel scope=5c5c5c5c reason=1"));
    CHECK(sent_of(0, 0, GZ_KIND_ROUND_PROPOSE) == 0);
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 0 && saved_of(1, GZ_SIGN_REC_EXPOSURE) == 0 && !paused(1));
    CHECK(NBC == 0);
    CHECK(h_said(&H[2], 0, "close-answer ready scope=5c5c5c5c"));
    free_all();
}

/* The balance appears between the member's ready answer and the signature (round_propose taken up, the nonces
 * not yet in): at round_all_nonces the member runs C40 again, on the balance as recorded then, and refuses: no
 * partial signature leaves it, no exposure record, no close; the host cancels with reason 2. */
static void test_balance_held_before_signing(void)
{
    static wmsg_t held[4];
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    CHECK(close_cmd() == GZ_OK);
    CHECK(pump_holding(GZ_KIND_ROUND_ALL_NONCES, 1, held) == 1);
    CHECK(sent_of(1, 0, GZ_KIND_ROUND_NONCES) == 1);    /* m1 answered ready and took the proposal up */
    gz_c_test_channel((gz_node_t *)H[1].n, SCOPE, 1, 1);  /* one satoshi is a balance */
    size_t m1 = h_mark(&H[1]);
    deliver(&held[0]);
    pump();
    CHECK(sent_of(1, m1, GZ_KIND_ROUND_PARTIAL_SIGS) == 0);
    CHECK(saved_of(1, GZ_SIGN_REC_EXPOSURE) == 0);
    CHECK(close_rounds(1, GZ_SIGN_ROUND_UNFINISHED, NULL, NULL) == 0 && !paused(1));
    CHECK(h_said(&H[0], 0, "close-cancel scope=5c5c5c5c reason=2"));
    CHECK(NBC == 0);
    for (uint32_t i = 0; i < NP; i++) CHECK(saved_of(i, GZ_CLOSE_REC_STATUS) == 0);
    free_all();
}

/* The same refusal from the channel part's record (what a product build reads): a member channel of this
 * factory with a balance of 700 sat, planted in the channel part's table. With the channel part's record alone
 * (the test channel state says nothing) the member answers not ready, reason 9; a channel of another factory,
 * the host's side of a channel, or an unused entry is not its balance in this factory and does not refuse.
 * Kills close-held-active-reads-snapshot and close-held-balance-dropped (form 0),
 * close-held-other-factory-counted (form 1), close-held-host-side-counted and node-owed-any-role (form 2) and
 * close-held-unused-counted (form 3). The gate goes by the larger of two sums (gz_chp_close_held, gz_chp_owed), so
 * one that is too low is hidden by the other: gz_chp_close_held is therefore also read by itself, and that read
 * alone kills close-held-balance-dropped: it is no repetition of the close's answer. */
static void test_balance_held_channel_part(void)
{
    for (int form = 0; form < 4; form++) {
        world();
        for (uint32_t i = 0; i < NP; i++) party(i);
        start_all();
        for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
        /* this harness runs no channel part: one is planted, holding the one entry and nothing else */
        static chp_t part;
        gz_node_t *n = (gz_node_t *)H[1].n;
        CHECK(!n->chp_on && !n->chp);
        memset(&part, 0, sizeof part);
        n->chp = &part;
        n->chp_on = 1;
        chp_chan_t *k = &part.ch[0];
        k->used = form != 3;
        k->active = 1;
        k->role = form == 2 ? GZ_CH_SIDE_HOST : GZ_CH_SIDE_MEMBER;
        memcpy(k->scope, SCOPE, 32);
        if (form == 1) k->scope[31] ^= 1;
        k->e.p.own_state.member_balance = 700;
        uint64_t held = 1;
        CHECK(gz_chp_close_held(n, SCOPE, &held) == GZ_CHP_CLOSE_BALANCE && held == (form == 0 ? 700 : 0));
        size_t m1 = h_mark(&H[1]);
        CHECK(close_cmd() == GZ_OK);
        pump();
        if (form == 0) {
            CHECK(h_said(&H[1], m1, "close-refused-balance-held scope=5c5c5c5c recorded_sat=700"));
            CHECK(h_said(&H[1], m1, "close-answer not-ready scope=5c5c5c5c reason=9"));
            CHECK(sent_of(0, 0, GZ_KIND_ROUND_PROPOSE) == 0 && saved_of(1, GZ_SIGN_REC_EXPOSURE) == 0 && NBC == 0);
        } else {
            CHECK(!h_said(&H[1], m1, "close-refused-balance-held"));
            CHECK(h_said(&H[1], m1, "close-answer ready scope=5c5c5c5c"));
        }
        n->chp_on = 0;                               /* the planted part holds nothing to free */
        n->chp = NULL;
        free_all();
    }
}

/* Fix round 1 (review b of #422, M-1, M-2, L-3; review a, M-3, L-4): the gate reads every state a member channel
 * of the factory can be saved in, and "not quiet" refuses like a balance. One planted entry per form:
 *   0  saved and inactive (the signer refused its index or its bind at the start), its snapshot holds 700 sat:
 *      refused, the amount said;
 *   1  saved and inactive with no snapshot: the record cannot be read, refused (fail closed);
 *   2  active, balance 0, a payment of 300 sat the host offered on the member's latest state: refused, in flight;
 *   3  active, balance 0, the payment only on the other side's state: refused, in flight;
 *   4  active, balance 0, no payment on either state, one update outstanding: refused, in flight;
 *   5  inactive, snapshot at balance 0 with a host-offered payment of 300 sat: refused, in flight;
 *   6  active, a balance of 700 sat and a payment in flight: refused, and the line names the payment;
 *   7  inactive, snapshot at balance 0 and quiet: the close is signed (the control);
 *   8  active, balance 0 and quiet: the close is signed (the control);
 *   9  two channels: one unreadable, then one with a payment in flight: refused, and the line says unreadable;
 *  10  two payments on the member's state, 300 sat from the host and 200 sat from the member: 500 sat in flight;
 *  11  two channels with balances of 2^64 - 1 and 2 sat: the amount does not wrap;
 *  12  two channels with balances of 700 and 5 sat: 705 sat.
 * Kills, by form: 0 close-held-inactive-skipped, close-held-inactive-reads-engine; 1 close-held-reads-old-source,
 * close-held-unreadable-passes, close-held-unreadable-zero, close-held-unreadable-unnamed,
 * close-held-unreadable-unsaid; 2 close-held-why-unsaid, close-held-flight-unsaid, close-held-flight-dropped,
 * close-held-flight-other-only, close-held-own-htlc-quiet, close-held-flight-unnamed,
 * close-held-member-offered-only; 3 close-held-flight-own-only, close-held-other-htlc-quiet;
 * 4 close-balance-ignores-chanpart, close-held-update-quiet, close-held-update-zero; 9 close-held-flight-hides-unreadable;
 * 10 close-held-first-payment-only; 11 close-held-sum-wraps; 12 close-held-last-channel-only.
 * The close goes by the larger of two sums (recorded_balance, closeslot.c), so one that is too low is hidden by the
 * other: each form also reads each sum by itself (WANT, and what the channel part owes, OWED). Those reads are no
 * repetition of the close's answer: by them alone die close-held-unreadable-zero (1), close-held-flight-dropped and
 * close-held-flight-other-only (2), close-held-flight-own-only (3) and close-held-last-channel-only (12). Only in form 4
 * do the two sums differ (1 against 0: gz_chp_owed counts no update), so only there does the answer need the first. */
static void test_close_held_states(void)
{
    static const struct { int why; uint64_t sat; } WANT[13] = {
        {GZ_CHP_CLOSE_BALANCE, 700},      {GZ_CHP_CLOSE_UNREADABLE, UINT64_MAX}, {GZ_CHP_CLOSE_IN_FLIGHT, 300},
        {GZ_CHP_CLOSE_IN_FLIGHT, 300},    {GZ_CHP_CLOSE_IN_FLIGHT, 1},           {GZ_CHP_CLOSE_IN_FLIGHT, 300},
        {GZ_CHP_CLOSE_IN_FLIGHT, 1000},   {GZ_CHP_CLOSE_BALANCE, 0},             {GZ_CHP_CLOSE_BALANCE, 0},
        {GZ_CHP_CLOSE_UNREADABLE, UINT64_MAX}, {GZ_CHP_CLOSE_IN_FLIGHT, 500},    {GZ_CHP_CLOSE_BALANCE, UINT64_MAX},
        {GZ_CHP_CLOSE_BALANCE, 705}};
    static const uint64_t OWED[13] = {700, UINT64_MAX, 300, 300, 0, 300, 1000, 0, 0, UINT64_MAX, 500, UINT64_MAX, 705};
    for (int form = 0; form < 13; form++) {
        world();
        for (uint32_t i = 0; i < NP; i++) party(i);
        start_all();
        for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
        static chp_t part;
        gz_node_t *n = (gz_node_t *)H[1].n;
        CHECK(!n->chp_on && !n->chp);
        memset(&part, 0, sizeof part);
        n->chp = &part;
        n->chp_on = 1;
        chp_chan_t *k = &part.ch[0], *k2 = &part.ch[1];
        k->used = 1;
        k->active = !(form == 0 || form == 1 || form == 5 || form == 7 || form == 9);
        k->have_snap = form == 0 || form == 5 || form == 7;
        k->role = GZ_CH_SIDE_MEMBER;
        memcpy(k->scope, SCOPE, 32);
        gz_che_persist_t *s = k->active ? &k->e.p : &k->snap;
        if (form == 0 || form == 6 || form == 12) s->own_state.member_balance = 700;
        if (form == 11) s->own_state.member_balance = UINT64_MAX;
        if (form == 2 || form == 5 || form == 6 || form == 10) {
            s->own_state.n_htlcs = 1;
            s->own_state.htlcs[0].offered_by_host = 1;
            s->own_state.htlcs[0].amount = 300;
        }
        if (form == 10) {
            s->own_state.n_htlcs = 2;
            s->own_state.htlcs[1].amount = 200;
        }
        if (form == 3) {
            s->other_state.n_htlcs = 1;
            s->other_state.htlcs[0].offered_by_host = 1;
            s->other_state.htlcs[0].amount = 300;
        }
        if (form == 4) s->n_upd = 1;
        if (form == 9 || form == 11 || form == 12) {
            k2->used = 1;
            k2->active = 1;
            k2->role = GZ_CH_SIDE_MEMBER;
            memcpy(k2->scope, SCOPE, 32);
            if (form == 9) {
                k2->e.p.own_state.n_htlcs = 1;
                k2->e.p.own_state.htlcs[0].offered_by_host = 1;
                k2->e.p.own_state.htlcs[0].amount = 300;
            }
            if (form == 11) k2->e.p.own_state.member_balance = 2;
            if (form == 12) k2->e.p.own_state.member_balance = 5;
        }
        uint64_t held = 2, owed = 2;
        CHECK(gz_chp_close_held(n, SCOPE, &held) == WANT[form].why && held == WANT[form].sat);
        CHECK(gz_chp_owed(n, SCOPE, NULL, &owed) == (k2->used ? 2 : 1) && owed == OWED[form]);
        size_t m1 = h_mark(&H[1]);
        CHECK(close_cmd() == GZ_OK);
        pump();
        if (form != 7 && form != 8) {
            CHECK(h_said(&H[1], m1, "close-answer not-ready scope=5c5c5c5c reason=9"));
            CHECK(sent_of(0, 0, GZ_KIND_ROUND_PROPOSE) == 0 && saved_of(1, GZ_SIGN_REC_EXPOSURE) == 0 && NBC == 0);
            CHECK(!paused(1));
        } else {
            CHECK(h_said(&H[1], m1, "close-answer ready scope=5c5c5c5c"));
            CHECK(!h_said(&H[1], m1, "close-refused"));
            CHECK(NBC == NP);
        }
        if (form == 0) CHECK(h_said(&H[1], m1, "close-refused-balance-held scope=5c5c5c5c recorded_sat=700"));
        if (form == 1 || form == 9) CHECK(h_said(&H[1], m1, "close-refused-channel-unreadable scope=5c5c5c5c"));
        if (form == 2 || form == 3 || form == 5)
            CHECK(h_said(&H[1], m1, "close-refused-payment-in-flight scope=5c5c5c5c recorded_sat=300"));
        if (form == 4) CHECK(h_said(&H[1], m1, "close-refused-payment-in-flight scope=5c5c5c5c recorded_sat=1"));
        if (form == 6) CHECK(h_said(&H[1], m1, "close-refused-payment-in-flight scope=5c5c5c5c recorded_sat=1000"));
        if (form == 10) CHECK(h_said(&H[1], m1, "close-refused-payment-in-flight scope=5c5c5c5c recorded_sat=500"));
        if (form == 11)
            CHECK(h_said(&H[1], m1, "close-refused-balance-held scope=5c5c5c5c recorded_sat=18446744073709551615"));
        if (form == 12) CHECK(h_said(&H[1], m1, "close-refused-balance-held scope=5c5c5c5c recorded_sat=705"));
        n->chp_on = 0;
        n->chp = NULL;
        free_all();
    }
}

/* The gate at the signature, from the channel part's record (what a product build reads; review b of #422, L-3):
 * the member answered ready and took the proposal up; then its channel of this factory records a balance (form 0),
 * an incoming payment at balance 0 (form 1) or is left saved and inactive with no readable record (form 2). At
 * round_all_nonces C40 runs again on the record as it stands then: no partial signature, no exposure record, no
 * close. Form 3, the control: the channel is recorded at balance 0 and quiet, and the close is signed. */
static void test_close_held_before_signing_channel_part(void)
{
    for (int form = 0; form < 4; form++) {
        static wmsg_t held[4];
        static chp_t part;
        world();
        for (uint32_t i = 0; i < NP; i++) party(i);
        start_all();
        for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
        CHECK(close_cmd() == GZ_OK);
        CHECK(pump_holding(GZ_KIND_ROUND_ALL_NONCES, 1, held) == 1);
        CHECK(sent_of(1, 0, GZ_KIND_ROUND_NONCES) == 1);
        gz_node_t *n = (gz_node_t *)H[1].n;
        CHECK(!n->chp_on && !n->chp);
        memset(&part, 0, sizeof part);
        n->chp = &part;
        n->chp_on = 1;
        chp_chan_t *k = &part.ch[0];
        k->used = 1;
        k->active = form != 2;
        k->role = GZ_CH_SIDE_MEMBER;
        memcpy(k->scope, SCOPE, 32);
        if (form == 0) k->e.p.own_state.member_balance = 1;
        if (form == 1) {
            k->e.p.own_state.n_htlcs = 1;
            k->e.p.own_state.htlcs[0].offered_by_host = 1;
            k->e.p.own_state.htlcs[0].amount = 300;
        }
        size_t m1 = h_mark(&H[1]);
        deliver(&held[0]);
        pump();
        if (form < 3) {
            CHECK(sent_of(1, m1, GZ_KIND_ROUND_PARTIAL_SIGS) == 0);
            CHECK(saved_of(1, GZ_SIGN_REC_EXPOSURE) == 0);
            CHECK(close_rounds(1, GZ_SIGN_ROUND_UNFINISHED, NULL, NULL) == 0 && !paused(1));
            CHECK(h_said(&H[0], 0, "close-cancel scope=5c5c5c5c reason=2"));
            CHECK(NBC == 0);
        } else {
            CHECK(sent_of(1, m1, GZ_KIND_ROUND_PARTIAL_SIGS) == 1);
            CHECK(NBC == NP);
        }
        n->chp_on = 0;
        n->chp = NULL;
        free_all();
    }
}

/* The control of the two tests above: the same world with a channel recorded at balance 0 signs the close. */
static void test_balance_zero_signs(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    gz_c_test_channel((gz_node_t *)H[1].n, SCOPE, 1, 0);
    /* the gate is the member's: a state recorded at the host (which pays from host_record, not from it) refuses nothing */
    gz_c_test_channel((gz_node_t *)H[0].n, SCOPE, 1, 5000);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(h_said(&H[1], 0, "close-answer ready scope=5c5c5c5c"));
    CHECK(!h_said(&H[1], 0, "close-refused-balance-held"));
    CHECK(NBC == NP);                                   /* every party holds the signed close and sent it */
    free_all();
}

/* ---- 20. revcl2b M1: the close table (GZ_NODE_CLOSES) is not a cap on the node's factories ----------- */

/* Another factory's scope (as other_basis makes it). */
static void other_scope(uint32_t k, uint8_t s[32])
{
    memset(s, 0, 32);
    s[0] = 0xa0; s[1] = (uint8_t)k; s[2] = (uint8_t)(k >> 8);
}

static gz_status_t approve_scope(uint32_t j, const uint8_t scope[32], uint8_t value)
{
    h_arg_t a[2] = {{12, scope, 32}, {14, &value, 1}};
    return h_cmd(&H[j], GZ_CMD_CLOSE_APPROVE, a, 2);
}

static gz_status_t close_scope(const uint8_t scope[32])
{
    h_arg_t a[1] = {{12, scope, 32}};
    return h_cmd(&H[0], GZ_CMD_CLOSE, a, 1);
}

/* m1's journal: F's basis, then `n_other` other factories' bases, each with the person's approval standing. */
static void member_with_approvals(uint32_t n_other)
{
    uint8_t rec[8192], keep[32];
    size_t n;
    party(1);
    for (uint32_t k = 0; k < n_other; k++) {
        other_basis(1, k, rec, &n, sizeof rec);
        h_add_batch(&H[1], 1, 2 + 2 * k, REC_BASIS, rec, n);
        memcpy(keep, SCOPE, 32);
        other_scope(k, SCOPE);
        n = approval_rec(GZ_CA_APPROVED, rec, sizeof rec);
        memcpy(SCOPE, keep, 32);
        h_add_batch(&H[1], 1, 3 + 2 * k, GZ_CLOSE_REC_APPROVAL, rec, n);
    }
    h_new_node(&H[1]);
}

/* A member whose person stands by its word on GZ_NODE_CLOSES - 1 other factories approves F and answers F's
 * check ready, and F closes; with every entry held by a standing word, F's approval is refused (503) and
 * nothing is saved, until one of those words is withdrawn. */
static void test_member_many_approvals(void)
{
    gz_close_tx_t want;
    uint64_t zero[NM] = {0};
    uint8_t s[32];
    world();
    party(0);
    party(2);
    member_with_approvals(GZ_NODE_CLOSES - 1);
    start_all();
    CHECK(!h_said(&H[1], 0, "close-load-skipped"));
    CHECK(h_count(&H[1], 0, GZ_ACTION_CONNECT) >= GZ_NODE_CLOSES - 1);   /* each standing word links its host */
    size_t m1 = h_mark(&H[1]);
    CHECK(approve(1, GZ_CA_APPROVED) == GZ_OK);
    CHECK(strstr(result_of(1, m1), "result 200") != NULL);
    CHECK(saved_of(1, GZ_CLOSE_REC_APPROVAL) == GZ_NODE_CLOSES);
    CHECK(approve(2, GZ_CA_APPROVED) == GZ_OK);
    expected_close(zero, &want);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(h_said(&H[1], m1, "close-answer ready scope=5c5c5c5c"));
    CHECK(NBC == NP);
    for (uint32_t i = 0; i < NP; i++) {
        uint8_t id[32];
        CHECK(statuses(i, GZ_CS_HELD, NULL, id) == 1 && memcmp(id, want.txid, 32) == 0);
    }
    free_all();
    /* every entry held by a standing word: F's approval refused, nothing saved; a word withdrawn frees one */
    world();
    party(0);
    party(2);
    member_with_approvals(GZ_NODE_CLOSES);
    start_all();
    m1 = h_mark(&H[1]);
    CHECK(approve(1, GZ_CA_APPROVED) == GZ_OK);
    CHECK(strstr(result_of(1, m1), "result 503") != NULL);
    CHECK(saved_of(1, GZ_CLOSE_REC_APPROVAL) == GZ_NODE_CLOSES);
    other_scope(3, s);
    CHECK(approve_scope(1, s, GZ_CA_WITHDRAWN) == GZ_OK);
    m1 = h_mark(&H[1]);
    CHECK(approve(1, GZ_CA_APPROVED) == GZ_OK);
    CHECK(strstr(result_of(1, m1), "result 200") != NULL);
    CHECK(saved_of(1, GZ_CLOSE_REC_APPROVAL) == GZ_NODE_CLOSES + 2);
    CHECK(approve(2, GZ_CA_APPROVED) == GZ_OK);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(NBC == NP && statuses(1, GZ_CS_HELD, NULL, NULL) == 1);
    free_all();
}

/* A host whose checks on GZ_NODE_CLOSES + 1 other factories were each cancelled (no member answered: reason 4)
 * still closes F, under F's own check and plan. */
static void test_host_many_cancels(void)
{
    gz_close_tx_t want;
    uint64_t zero[NM] = {0};
    uint8_t rec[8192], s[32];
    size_t n;
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    for (uint32_t k = 0; k <= GZ_NODE_CLOSES; k++) {
        other_basis(0, k, rec, &n, sizeof rec);
        h_add_batch(&H[0], 1, 2 + k, REC_BASIS, rec, n);
    }
    h_new_node(&H[0]);
    start_all();
    size_t m0 = h_mark(&H[0]);
    /* a wave filling the table, all cancelled at the answers' deadline; then one more on a fresh entry */
    for (uint32_t k = 0; k < GZ_NODE_CLOSES; k++) {
        size_t m = h_mark(&H[0]);
        other_scope(k, s);
        CHECK(close_scope(s) == GZ_OK);
        CHECK(strstr(result_of(0, m), "result 202") != NULL);
    }
    for (int t = 0; t < 25; t++) tick();
    size_t m = h_mark(&H[0]);
    other_scope(GZ_NODE_CLOSES, s);
    CHECK(close_scope(s) == GZ_OK);
    CHECK(strstr(result_of(0, m), "result 202") != NULL);
    for (int t = 0; t < 25; t++) tick();
    {
        size_t cancels = 0;
        for (size_t k = m0; k < H[0].n_log; k++) cancels += strstr(H[0].log[k].text, "close-cancel scope=a0") != NULL;
        CHECK(cancels == GZ_NODE_CLOSES + 1);
    }
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 0);
    /* F: approved, closed, held everywhere */
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    expected_close(zero, &want);
    m = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    CHECK(strstr(result_of(0, m), "result 202") != NULL);
    pump();
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 1 && NBC == NP);
    for (uint32_t i = 0; i < NP; i++) {
        uint8_t id[32];
        CHECK(statuses(i, GZ_CS_HELD, NULL, id) == 1 && memcmp(id, want.txid, 32) == 0);
    }
    free_all();
}

/* ---- 21. revcl2b M2: the host killed in the signing step, a member's partial signature out (close.md 7.3,
 * HJ1 and "some partial signatures collected"). The restarted host's engine aborts the lost attempt; the host
 * sends the same close_check again and proposes the next attempt under it with the plan's amounts. Every
 * party then holds the very close of attempt 1, and one close_plan names the one check. */

static void test_host_restart_signing(void)
{
    gz_close_tx_t want;
    uint64_t zero[NM] = {0};
    uint8_t check[32], bare[1024];
    gz_node_close_view_t v;
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    expected_close(zero, &want);
    LOSE_KIND[2] = GZ_KIND_ROUND_ALL_NONCES;             /* m2 never signs attempt 1 */
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(gz_node_close_view(H[0].n, SCOPE, &v) == 1 && v.has_check);
    memcpy(check, v.check_id, 32);
    CHECK(sent_of(1, 0, GZ_KIND_ROUND_PARTIAL_SIGS) == 1 && paused(1));   /* m1's partial signature is out */
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 1);
    /* the host is killed and restarts; m2's fault is gone */
    LOSE_KIND[2] = 0;
    size_t m0 = h_mark(&H[0]);
    restart(0);
    CHECK(tick_until(0, m0, "close-held", 120));
    dump(0, m0);
    CHECK(h_said(&H[0], m0, "close-resume scope=5c5c5c5c attempt=1"));
    CHECK(h_said(&H[0], m0, "close-recheck scope=5c5c5c5c attempt=2"));
    CHECK(h_said(&H[0], m0, "close-propose scope=5c5c5c5c attempt=2"));
    CHECK(!h_said(&H[0], m0, "close-cancel"));
    CHECK(gz_node_close_view(H[0].n, SCOPE, &v) == 1 && v.has_check && memcmp(v.check_id, check, 32) == 0);
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 1);          /* the same check: no second plan */
    CHECK(NBC == NP);
    for (size_t k = 0; k < NBC; k++) {
        size_t n = bare_of(&BC[k], bare);
        CHECK(n == want.len && memcmp(bare, want.tx, n) == 0);
    }
    for (uint32_t i = 0; i < NP; i++) {
        uint8_t id[32];
        uint64_t amt = 1;
        CHECK(statuses(i, GZ_CS_HELD, &amt, id) == 1 && memcmp(id, want.txid, 32) == 0);
        CHECK(amt == (i == 0 ? want.host_sat : 0u));
    }
    /* burial: m1's attempt 1 (the same bytes) resolved Live with it; nobody stays paused */
    uint32_t B = gz_exit_signet().B;
    for (uint32_t i = 0; i < NP; i++) chain(i, GZ_CHAIN_TX_CONFIRMED, want.txid, 0, B, 600);
    for (uint32_t i = 0; i < NP; i++) CHECK(statuses(i, GZ_CS_BURIED, NULL, NULL) == 1);
    CHECK(close_rounds(1, GZ_SIGN_ROUND_UNFINISHED, NULL, NULL) == 0 && !paused(1) && !paused(2));
    free_all();
}

/* A check cancelled after its plan (a member refused the proposal), then a new check: the new check saves its
 * own close_plan before its proposal, which is attempt 1 of the new check (revcl2b M2, planned and attempt). */
static void test_new_check_new_plan(void)
{
    gz_node_close_view_t v;
    uint8_t first[32];
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    ((gz_node_t *)H[2].n)->cfg.test_close_refuse = 1;
    size_t m0 = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    CHECK(gz_node_close_view(H[0].n, SCOPE, &v) == 1 && v.has_check);
    memcpy(first, v.check_id, 32);
    pump();
    CHECK(h_said(&H[0], m0, "close-cancel scope=5c5c5c5c reason=2") && saved_of(0, GZ_CLOSE_REC_PLAN) == 1);
    ((gz_node_t *)H[2].n)->cfg.test_close_refuse = 0;
    for (int t = 0; t < 3; t++) tick();
    m0 = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    CHECK(gz_node_close_view(H[0].n, SCOPE, &v) == 1 && v.has_check && memcmp(v.check_id, first, 32) != 0);
    pump();
    dump(0, m0);
    CHECK(saved_of(0, GZ_CLOSE_REC_PLAN) == 2);          /* one plan per check */
    CHECK(h_said(&H[0], m0, "close-propose scope=5c5c5c5c attempt=1"));
    CHECK(!h_said(&H[0], m0, "attempt=2"));
    CHECK(NBC == NP);
    free_all();
}

/* ---- 22. revcl2b's Lows ---------------------------------------------------------------------------- */

/* m1's close round holding its partial signature (Active or Unfinished). */
static gz_sign_round_t *out_round(uint32_t i)
{
    gz_node_t *c = (gz_node_t *)H[i].n;
    for (size_t k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
        gz_sign_round_t *r = &c->sign->rounds[k];
        if (r->def.purpose == GZ_SIGN_PURPOSE_CLOSE && r->ever_partial &&
            (r->state == GZ_SIGN_ROUND_ACTIVE || r->state == GZ_SIGN_ROUND_UNFINISHED))
            return r;
    }
    return NULL;
}

/* L1, CCL-12 (6.5): an unresolved attempt holding m1's partial signature paid m1 another amount than the next
 * attempt does (here: the earlier proposal, as m1 holds it, says 7 sat for m1). m1 refuses the next attempt
 * (CCL-12, busy) and signs nothing more; the host cancels (a refusal), nothing is held or broadcast. */
static void test_ccl12_prior_differs(void)
{
    gz_sign_msg_t sm;
    gz_rmsg_propose_t pr;
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    LOSE_KIND[2] = GZ_KIND_ROUND_ALL_NONCES;
    size_t m0 = h_mark(&H[0]), m1 = h_mark(&H[1]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    gz_sign_round_t *r = out_round(1);
    CHECK(r != NULL);
    if (!r) return;
    CHECK(gz_sign_decode(r->proposal, r->proposal_len, &sm));
    CHECK(gz_rmsg_propose_decode(sm.records, sm.records_len, &pr) == GZ_RMSG_OK && pr.n_close_amounts == NM);
    CHECK(pr.close_amounts >= r->proposal && pr.close_amounts + 8 * NM <= r->proposal + r->proposal_len);
    gz_put_u64((uint8_t *)(uintptr_t)pr.close_amounts, 7);   /* m1's share in attempt 1, as m1 holds it */
    LOSE_KIND[2] = 0;
    restart(2);
    CHECK(tick_until(0, m0, "close-cancel", 120));
    dump(1, m1);
    CHECK(h_said(&H[0], m0, "close-propose scope=5c5c5c5c attempt=2"));
    CHECK(h_said(&H[1], m1, "close-refused scope=5c5c5c5c rule=12"));
    CHECK(h_said(&H[0], m0, "close-cancel scope=5c5c5c5c reason=2"));
    CHECK(sent_of(1, m1, GZ_KIND_ROUND_PARTIAL_SIGS) == 1);   /* attempt 1's only */
    CHECK(NBC == 0);
    for (uint32_t i = 0; i < NP; i++) CHECK(saved_of(i, GZ_CLOSE_REC_STATUS) == 0);
    free_all();
}

/* L2: the basis table full, F's own close in progress in memory only (a check, no record yet), and F the one
 * the rule would give up: the new basis is refused and nothing saved, so a restart's load makes the run's choice
 * and F's later records (its plan, its held close) are all loaded. */
static void test_basis_busy_kept(void)
{
    uint8_t rec[8192];
    size_t n;
    cl_basis_t nb;
    gz_action_t slots[8];
    uint8_t bytes[4096];
    gz_action_list_t out;
    gz_node_close_view_t v;
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    for (uint32_t k = 0; k + 1 < CL_BASES; k++) {
        other_basis(0, k, rec, &n, sizeof rec);
        h_add_batch(&H[0], 1, 2 + k, REC_BASIS, rec, n);
    }
    h_new_node(&H[0]);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    CHECK(close_cmd() == GZ_OK);                         /* F: checking, nothing saved yet */
    /* a factory goes Live meanwhile: its basis */
    memset(&nb, 0, sizeof nb);
    nb.host = 1;
    other_scope(900, nb.scope);
    memset(nb.funding.txid, 0xe1, 32);
    nb.amount = FUNDING;
    memcpy(nb.script, FUND_SCRIPT, 34);
    nb.n_parts = NP;
    memcpy(nb.parts, PARTS, sizeof PARTS);
    nb.end_height = 1000;
    nb.terms_version = 1;
    nb.rate_floor = 100;
    nb.rate_ceiling = 5000;
    memcpy(nb.host_key.key, PARTS[0].contribution_key, 33);
    nb.key_index = HOST_IDX;
    gz_action_list_init(&out, slots, 8, bytes, sizeof bytes);
    size_t m0 = h_mark(&H[0]);
    gz_node_t *c0 = (gz_node_t *)H[0].n;
    c0->base = 0;
    CHECK(gz_cl_basis_save(c0, &nb, &out) == GZ_OK);
    /* what it saved, the journal holds (the program's executor) */
    for (size_t k = 0; k < out.count; k++)
        if (out.slots[k].kind == GZ_ACTION_SAVE)
            for (size_t q = 0; q < out.slots[k].u.save.n_records; q++)
                h_add_batch(&H[0], H[0].incarnation, ++H[0].seq, out.slots[k].u.save.records[q].type,
                            out.slots[k].u.save.records[q].bytes.data, out.slots[k].u.save.records[q].bytes.len);
    CHECK(out.count >= 1);                               /* told (close-basis-full) */
    for (size_t k = 0; k < out.count; k++) CHECK(out.slots[k].kind != GZ_ACTION_SAVE);   /* nothing saved */
    pump();                                              /* F closes: its plan, its held close */
    CHECK(NBC == NP && saved_of(0, GZ_CLOSE_REC_PLAN) == 1);
    restart(0);
    CHECK(!h_said(&H[0], m0, "close-load-skipped"));
    CHECK(gz_node_close_view(H[0].n, SCOPE, &v) == 1 && v.state && strcmp(v.state, "broadcast") == 0);
    free_all();
}

/* L3, C13: m1's partial signature out on an Unfinished attempt whose round left the signing engine's slots (its
 * exposure kept): m1 stays paused past the check's pause_ms, and answers a new check busy. */
static void test_pause_kept_out_of_memory(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    LOSE_KIND[2] = GZ_KIND_ROUND_ALL_NONCES;
    size_t m0 = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    DROP_TO[2] = 1;
    CHECK(tick_until(0, m0, "close-cancel", 200));
    CHECK(paused(1));
    /* the round leaves the slots, its exposure kept with the state it left in (gz_sign_exposed_t) */
    gz_node_t *c1 = (gz_node_t *)H[1].n;
    gz_sign_round_t *r = out_round(1);
    CHECK(r != NULL);
    if (!r) return;
    size_t k;
    for (k = 0; k < c1->sign->n_exposures; k++)
        if (memcmp(c1->sign->exposed[k].round_id, r->id, 32) == 0) break;
    CHECK(k < c1->sign->n_exposures);
    if (k == c1->sign->n_exposures) return;
    c1->sign->exposed[k].state = r->state;
    r->state = GZ_SIGN_ROUND_FREE;
    for (int t = 0; t < 130; t++) tick();
    CHECK(paused(1));                                    /* C13: never unpaused with its partial out */
    DROP_TO[2] = 0;
    size_t m1 = h_mark(&H[1]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(h_said(&H[1], m1, "close-answer not-ready scope=5c5c5c5c reason=7"));
    free_all();
}

/* L4 (close.md 6.1): a check asking more than the bounds (answer_due_ms over the step timeout, pause_ms over
 * ten of it), signed by the host, is dropped: no answer, no pause. At the bounds it is answered. */
static void test_check_bounds(void)
{
    static const uint32_t due[3] = {30001, 30000, 30000}, pause[3] = {120000, 300001, 300000};
    for (int c = 0; c < 3; c++) {
        gz_close_check_t chk;
        const uint8_t *sig = NULL;
        size_t sl = 0, n;
        uint8_t h[32], s64[64];
        world();
        for (uint32_t i = 0; i < NP; i++) party(i);
        start_all();
        CHECK(approve(1, GZ_CA_APPROVED) == GZ_OK);
        CHECK(close_cmd() == GZ_OK);
        CHECK(NQ == NM);
        wmsg_t m = Q[0];
        NQ = 0;
        CHECK(gz_close_check_decode(m.rec, m.len, &chk, &sig, &sl));
        chk.answer_due_ms = due[c];
        chk.pause_ms = pause[c];
        CHECK((n = gz_close_check_encode(&chk, m.rec, sizeof m.rec)) > 0);
        gz_rmsg_hash(GZ_KIND_CLOSE_CHECK, m.scope, m.rec, n, h);
        CHECK(nk_sign_by(HOST_SECRET_IDX, h, s64));
        CHECK(gz_rec_put(m.rec, sizeof m.rec, &n, 240, s64, 64) == GZ_OK);
        m.len = n;
        size_t m1 = h_mark(&H[1]);
        deliver(&m);
        if (c < 2) {
            CHECK(h_said(&H[1], m1, "close-drop check-bounds"));
            CHECK(h_count(&H[1], m1, GZ_ACTION_SEND) == 0 && !paused(1));
        } else {
            CHECK(h_said(&H[1], m1, "close-answer ready scope=5c5c5c5c"));
            CHECK(sent_of(1, m1, GZ_KIND_CLOSE_ANSWER) == 1 && paused(1));
        }
        free_all();
    }
}

/* L5, T-CL-6 (close.md 7): m1's partial signature is out, the result never reaches it (its attempt stays open);
 * the others complete the close and it is buried. The funding's spend by that close is the close's, not the
 * exit engine's to judge; at depth B m1 resolves the attempt Live and ends the factory's exit all_signed_close. */
static void test_unfinished_completed_by_others(void)
{
    gz_close_tx_t want;
    uint64_t zero[NM] = {0};
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    expected_close(zero, &want);
    CHECK(close_cmd() == GZ_OK);
    while (NQ && sent_of(1, 0, GZ_KIND_ROUND_PARTIAL_SIGS) == 0) {
        wmsg_t m = Q[0];
        memmove(Q, Q + 1, (--NQ) * sizeof Q[0]);
        deliver(&m);
    }
    DROP_TO[1] = 1;                                      /* from here m1 hears nothing */
    pump();
    CHECK(statuses(0, GZ_CS_HELD, NULL, NULL) == 1 && statuses(2, GZ_CS_HELD, NULL, NULL) == 1);
    CHECK(statuses(1, GZ_CS_HELD, NULL, NULL) == 0 && out_round(1) != NULL);
    for (int t = 0; t < 600 && close_rounds(1, GZ_SIGN_ROUND_UNFINISHED, NULL, NULL) == 0; t++) tick();   /* m1's step timeout */
    CHECK(close_rounds(1, GZ_SIGN_ROUND_UNFINISHED, NULL, NULL) == 1 && paused(1));
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
    memcpy(ev.u.chain.txid, want.txid, 32);
    memcpy(ev.u.chain.outpoint.txid, FUND_TXID, 32);
    ev.u.chain.confirmations = 1;
    CHECK(gz_cl_spend_is_close((gz_node_t *)H[1].n, &ev) == 1);   /* the close's, not an unexplained spend */
    size_t m1 = h_mark(&H[1]);
    uint32_t B = gz_exit_signet().B;
    chain(1, GZ_CHAIN_OUTPOINT_SPENT, want.txid, 1, B, 601);
    dump(1, m1);
    CHECK(h_said(&H[1], m1, "close-attempts-resolved scope=5c5c5c5c n=1"));
    CHECK(close_rounds(1, GZ_SIGN_ROUND_LIVE, NULL, NULL) == 1 && !paused(1));
    /* the factory's exit ended by the close (this harness's member has no exit engine: it says so) */
    CHECK(h_said(&H[1], m1, "close-no-exit-engine scope=5c5c5c5c") || h_said(&H[1], m1, "close-exit-ended scope=5c5c5c5c"));
    /* a spend by another transaction is not the close's */
    memset(ev.u.chain.txid, 0xab, 32);
    CHECK(gz_cl_spend_is_close((gz_node_t *)H[1].n, &ev) == 0);
    free_all();
}

/* ---- 23. revcl2a ------------------------------------------------------------------------------------- */

/* A close_plan record of factory `scope` (journal.md 9.1), for check `check`. */
static size_t plan_rec(const uint8_t scope[32], const uint8_t check[32], uint8_t *o, size_t cap)
{
    size_t at = 0;
    uint8_t v[8 * NM];
    memset(v, 0, sizeof v);
    CHECK(gz_rec_put(o, cap, &at, 2, scope, 32) == GZ_OK);
    CHECK(gz_rec_put(o, cap, &at, 4, check, 32) == GZ_OK);
    CHECK(gz_rec_put(o, cap, &at, 6, v, 8 * NM) == GZ_OK);
    gz_put_u32(v, DEST_INDEX);
    CHECK(gz_rec_put(o, cap, &at, 8, v, 4) == GZ_OK);
    CHECK(gz_rec_put(o, cap, &at, 10, DEST_SCRIPT, 34) == GZ_OK);
    gz_put_u64(v, 100);
    CHECK(gz_rec_put(o, cap, &at, 12, v, 8) == GZ_OK);
    gz_put_u32(v, 500);
    CHECK(gz_rec_put(o, cap, &at, 14, v, 4) == GZ_OK);
    return at;
}

/* M1: the host's journal holds GZ_NODE_CLOSES + 1 other factories, each with a close_plan and nothing held
 * (closes that were cancelled after their plan). It starts with nothing skipped, and F closes; after another
 * restart too. */
static void test_host_plans_at_load(void)
{
    uint8_t rec[8192], s[32], chk[32];
    size_t n;
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    for (uint32_t k = 0; k <= GZ_NODE_CLOSES; k++) {
        other_basis(0, k, rec, &n, sizeof rec);
        h_add_batch(&H[0], 1, 2 + 2 * k, REC_BASIS, rec, n);
        other_scope(k, s);
        memset(chk, 0x30 + (int)k, 32);
        n = plan_rec(s, chk, rec, sizeof rec);
        h_add_batch(&H[0], 1, 3 + 2 * k, GZ_CLOSE_REC_PLAN, rec, n);
    }
    h_new_node(&H[0]);
    start_all();
    CHECK(!h_said(&H[0], 0, "close-load-skipped"));
    restart(0);
    CHECK(!h_said(&H[0], 0, "close-load-skipped"));
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    size_t m0 = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    CHECK(strstr(result_of(0, m0), "result 202") != NULL);
    pump();
    CHECK(h_said(&H[0], m0, "close-propose scope=5c5c5c5c attempt=1"));
    CHECK(NBC == NP && saved_of(0, GZ_CLOSE_REC_PLAN) == GZ_NODE_CLOSES + 2);
    free_all();
}

/* M1: the funding spent by another transaction (a root kickoff), buried: the factory has ended for the close
 * whatever spent it. The host's close (after an earlier check, cancelled: m2 had given no word) and m1's change
 * of its word are refused (409 factory_ended); nothing is sent or saved, and m1's entry is free again. */
static void test_spent_buried_ends(void)
{
    uint8_t kickoff[32];
    memset(kickoff, 0xab, 32);
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    CHECK(approve(1, GZ_CA_APPROVED) == GZ_OK);
    size_t m0 = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    CHECK(h_said(&H[0], m0, "close-cancel scope=5c5c5c5c reason=1"));
    uint32_t B = gz_exit_signet().B;
    for (uint32_t i = 0; i < 2; i++) chain(i, GZ_CHAIN_OUTPOINT_SPENT, kickoff, 1, B - 1, 601);
    m0 = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);                         /* not buried yet: the check goes (members answer 5) */
    CHECK(strstr(result_of(0, m0), "result 202") != NULL);
    pump();
    for (uint32_t i = 0; i < 2; i++) chain(i, GZ_CHAIN_OUTPOINT_SPENT, kickoff, 1, B, 601);
    size_t m1 = h_mark(&H[1]), a1 = saved_of(1, GZ_CLOSE_REC_APPROVAL);
    m0 = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    CHECK(strstr(result_of(0, m0), "result 409 factory_ended") != NULL);
    CHECK(sent_of(0, m0, GZ_KIND_CLOSE_CHECK) == 0);
    CHECK(approve(1, GZ_CA_DECLINED) == GZ_OK);
    CHECK(strstr(result_of(1, m1), "result 409 factory_ended") != NULL);
    CHECK(saved_of(1, GZ_CLOSE_REC_APPROVAL) == a1);
    free_all();
}

/* M2: the second check's close_plan names the second check (field 4). */
static void test_plan_names_its_check(void)
{
    gz_node_close_view_t v;
    uint8_t second[32];
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    ((gz_node_t *)H[2].n)->cfg.test_close_refuse = 1;
    CHECK(close_cmd() == GZ_OK);
    pump();
    ((gz_node_t *)H[2].n)->cfg.test_close_refuse = 0;
    for (int t = 0; t < 3; t++) tick();
    CHECK(close_cmd() == GZ_OK);
    CHECK(gz_node_close_view(H[0].n, SCOPE, &v) == 1 && v.has_check);
    memcpy(second, v.check_id, 32);
    pump();
    size_t plans = 0, named = 0;
    for (size_t b = 0; b < H[0].n_batches; b++)
        for (size_t k = 0; k < H[0].batches[b].n; k++) {
            const gz_record_t *r = &H[0].batches[b].recs[k];
            gz_bytes_t f;
            if (r->type != GZ_CLOSE_REC_PLAN) continue;
            plans++;
            named += gz_rec_find(r->bytes, 4, &f) == 1 && f.len == 32 && memcmp(f.data, second, 32) == 0;
        }
    CHECK(plans == 2 && named == 1);
    CHECK(NBC == NP);
    free_all();
}

/* M3: a member whose partial signature is out on an unresolved attempt answers a new check busy (reason 7), and
 * the same after it restarts (close.md 7.3, "paused across a restart"): its answer does not depend on a restart. */
static void test_busy_across_restart(void)
{
    world();
    for (uint32_t i = 0; i < NP; i++) party(i);
    start_all();
    for (uint32_t j = 1; j <= NM; j++) CHECK(approve(j, GZ_CA_APPROVED) == GZ_OK);
    LOSE_KIND[2] = GZ_KIND_ROUND_ALL_NONCES;
    size_t m0 = h_mark(&H[0]);
    CHECK(close_cmd() == GZ_OK);
    pump();
    DROP_TO[2] = 1;
    CHECK(tick_until(0, m0, "close-cancel", 200));
    DROP_TO[2] = 0;
    LOSE_KIND[2] = 0;
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1) restart(1);
        CHECK(paused(1));
        size_t m1 = h_mark(&H[1]);
        m0 = h_mark(&H[0]);
        CHECK(close_cmd() == GZ_OK);
        pump();
        CHECK(h_said(&H[1], m1, "close-answer not-ready scope=5c5c5c5c reason=7"));
        CHECK(h_said(&H[0], m0, "close-cancel") && !h_said(&H[0], m0, "close-propose"));
        CHECK(paused(1) && NBC == 0);
    }
    free_all();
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
    NK.secp = SECP;
    NK.host_index = HOST_SECRET_IDX;
    NK.is_host = is_host;
    Q = calloc(QMAX, sizeof *Q);
    test_all_sign();
    test_member_refuses();
    test_member_closing_refuses();
    test_resend_to_unanswered_only();
    test_underpay_refused();
    test_host_refuses_own();
    test_no_approval();
    test_after_foreign_spend();
    test_one_source_spend_keeps_close();
    test_restart_held();
    test_host_guards();
    test_forged_check();
    test_forged_answer();
    test_at_join_locked();
    test_no_memory();
    test_retry_after_silent();
    test_retry_limit();
    test_retry_answer_changed();
    test_answer_not_record();
    test_answers_spoiled(1);
    test_answers_spoiled(2);
    test_answers_spoiled(3);
    test_retry_never_returns();
    test_retry_too_late();
    test_host_locked_down();
    test_many_factories();
    test_stale_epoch();
    test_proposal_not_from_host();
    test_foreign_proposal_keeps_no_pause();
    test_withdrawn_before_signing();
    test_balance_held_not_ready();
    test_balance_held_before_signing();
    test_balance_held_channel_part();
    test_close_held_states();
    test_close_held_before_signing_channel_part();
    test_balance_zero_signs();
    test_member_many_approvals();
    test_host_many_cancels();
    test_host_restart_signing();
    test_new_check_new_plan();
    test_ccl12_prior_differs();
    test_basis_busy_kept();
    test_pause_kept_out_of_memory();
    test_check_bounds();
    test_unfinished_completed_by_others();
    test_host_plans_at_load();
    test_spent_buried_ends();
    test_plan_names_its_check();
    test_busy_across_restart();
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

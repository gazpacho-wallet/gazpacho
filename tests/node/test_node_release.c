/* The release node (gazpacho_node, no GZ_TEST_KINDS): no test engine, so a
 * test-engine count is refused, kind 32767 is just a kind no engine takes,
 * and test commands are unknown. The node part works as in the test build.
 * A lobby is refused without the signing engine and taken with it (P4.3). */
#include "node_test.h"
#include "../lobby/lobby_test.h"   /* T1 and T2 (terms.md 11) */
#include "gazpacho/node_rec.h"
#include "gazpacho/exit_force.h"
#include "internal.h"                /* the slots and the discovery query, read back */
#include "../../signer/tests/node_keys.h"   /* a member slot's signing hook: test signing lives under signer/ */
#include <secp256k1.h>

/* A key port of real test keys (terms.md 11) and a point check, so that the open of the terms without term 40
 * gets past the terms check (switch S-A below). No signing hook: the switch is checked before anything is signed. */
static int r_pub(void *ctx, uint32_t epoch, uint32_t index, uint8_t pub[33])
{
    lt_key_t k;
    char l[48];
    (void)ctx;
    snprintf(l, sizeof l, "release epoch %u index %u", (unsigned)epoch, (unsigned)index);
    lt_key(&k, l);
    memcpy(pub, k.pub, 33);
    return 1;
}
static int r_host_pub(void *ctx, uint8_t pub[33])
{
    lt_key_t k;
    (void)ctx;
    lt_key(&k, "release host key");
    memcpy(pub, k.pub, 33);
    return 1;
}
static int r_verify(void *ctx, const uint8_t pub[33], const uint8_t msg[32], const uint8_t sig[64])
{
    (void)ctx;
    return lt_verify(NULL, pub, msg, sig);
}
static int r_point(void *ctx, const uint8_t pub[33]) { return lt_point_ok(ctx, pub); }

/* T1 and T2 for the release host key, a deadline `plus` seconds later (another lobby for each), with term 40 = 2
 * when `d2`; the terms_offer's records (the envelope's 38-byte head cut off), signed by the host key. */
typedef struct { uint8_t outer[512], current[128], scope[32], offer[1400]; size_t on, cn, offer_len; } r_terms_t;
static void r_terms(r_terms_t *t, int d2, uint32_t plus)
{
    uint8_t t1[512], t2[128], d1[32], cd[32], os[64], cs[64], buf[1500];
    size_t n1 = lt_unhex(LT_T1, t1, sizeof t1), n2 = lt_unhex(LT_T2, t2, sizeof t2), n;
    gz_terms_outer_t o;
    gz_terms_current_t c;
    lt_signer_t hs;
    gz_lobby_enc_t e;
    CHECK(lt_outer(t1, n1, &o));
    gz_terms_outer_digest(t1, n1, d1);
    CHECK(lt_current(t2, n2, &o, d1, &c));
    r_host_pub(NULL, o.host_key);
    o.tree_design = d2 ? 2 : 0;
    o.claim_delay = d2 ? 144 : 0;
    o.deadline += plus;
    t->on = gz_terms_encode_outer(&o, t->outer, sizeof t->outer);
    CHECK(t->on > 0);
    gz_terms_outer_digest(t->outer, t->on, t->scope);
    memcpy(c.outer_digest, t->scope, 32);
    t->cn = gz_terms_encode_current(&c, t->current, sizeof t->current);
    CHECK(t->cn > 0);
    memset(&hs, 0, sizeof hs);
    lt_key(&hs.key[1], "release host key");
    gz_terms_current_digest(t->current, t->cn, cd);
    CHECK(lt_sign(&hs, 1, t->scope, os) && lt_sign(&hs, 1, cd, cs));
    gz_lobby_enc_start(&e, buf, sizeof buf, GZ_KIND_TERMS_OFFER, t->scope);
    gz_lobby_enc_record(&e, 2, t->outer, t->on);
    gz_lobby_enc_record(&e, 4, os, 64);
    gz_lobby_enc_record(&e, 6, t->current, t->cn);
    gz_lobby_enc_record(&e, 8, cs, 64);
    n = gz_lobby_enc_done(&e);
    CHECK(n > 38 && n - 38 <= sizeof t->offer);
    t->offer_len = n > 38 ? n - 38 : 0;
    memcpy(t->offer, buf + 38, t->offer_len);
}

static int r_not_host(void *ctx) { (void)ctx; return 0; }

static int R_PAYOUT_CALLS;
static int r_payout_take(void *ctx, uint32_t floor, uint32_t *index, uint8_t script[34])
{
    (void)ctx; (void)floor; (void)index; (void)script;
    R_PAYOUT_CALLS++;
    return 0;
}

/* A channel part switched on by a port that is never asked: a release program gives one too. */
static int R_CHAN_CALLS;
static int r_chan_keys(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c, uint8_t factory[33],
                       gz_ch_basepoints_t *bp, uint8_t member_K[33], uint8_t payout[34])
{
    (void)ctx; (void)scope; (void)epoch; (void)index; (void)c; (void)factory; (void)bp; (void)member_K; (void)payout;
    R_CHAN_CALLS++;
    return 1;
}
static int r_chan_bind(void *ctx, const gz_chan_bind_t *b, gz_che_signer_t *signer, uint8_t txid[32], uint64_t *amount)
{
    (void)ctx; (void)b; (void)signer; (void)txid; (void)amount;
    R_CHAN_CALLS++;
    return 1;
}
static void r_chan_unbind(void *ctx, gz_che_signer_t *signer) { (void)ctx; (void)signer; }
static int r_chan_index(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c)
{
    (void)ctx; (void)scope; (void)epoch; (void)index; (void)c;
    R_CHAN_CALLS++;
    return 1;
}
static const gz_chan_port_t R_CHAN = {.keys = r_chan_keys, .bind = r_chan_bind, .unbind = r_chan_unbind, .index = r_chan_index};

/* Switch S-A at a release member (d2-open.md 10; revb9a L-2/L-3, revb9b L-3): a term-40 lobby joined is ended
 * as bad terms when its terms come, before any ready and with the payout allocator never asked; a term-40 offer
 * in a discovery answer is not listed. The same terms without term 40 are joined and listed. */
static void test_release_member(secp256k1_context *ctx, void *mem)
{
    h_t h;
    r_terms_t t2, ti, q2, qi;
    lt_key_t hk;
    static const char addr[] = "192.0.2.1:9735";
    lt_key(&hk, "release host key");
    r_terms(&t2, 1, 10);
    r_terms(&ti, 0, 11);
    r_terms(&q2, 1, 12);
    r_terms(&qi, 0, 13);
    h_init(&h, 0, 0);
    h.cfg.secp = ctx;
    h.cfg.sign_mem = mem;
    h.cfg.sign_mem_size = gz_node_sign_size();
    /* A node makes no lobby slot without a signing hook (gz_ls_init): signer/tests/node_keys.h's. The member is
     * locked (below), so it signs no ready; the keys it shows are the ones above. */
    NK.secp = ctx;
    NK.is_host = r_not_host;
    nk_install(&h.cfg, &h);
    h.cfg.keys.pub = r_pub;
    h.cfg.keys.host_pub = r_host_pub;
    h.cfg.crypto.verify = r_verify;
    h.cfg.crypto.point_ok = r_point;
    h.cfg.member_signing = GZ_MEMBER_SIGNING_WHEN_UNLOCKED;   /* locked: no ready is signed here */
    h.cfg.payout_take = r_payout_take;
    h.cfg.chan = &R_CHAN;
    h_new_node(&h);
    CHECK(h_start(&h) == GZ_OK);
    for (int d2 = 1; d2 >= 0; d2--) {
        const r_terms_t *t = d2 ? &t2 : &ti;
        h_arg_t j[3] = {{12, t->scope, 32}, {14, hk.pub, 33}, {16, addr, sizeof addr - 1}};
        size_t ended = h_records_of(&h, GZ_REC_LOBBY_ENDED), joined = h_records_of(&h, GZ_REC_JOINED);
        int i;
        gz_link_t l;
        h_cmd(&h, GZ_CMD_LOBBY_JOIN, j, 3);
        i = gz_route_slot_by_scope(h.n, t->scope);
        CHECK(i >= 0);
        if (i < 0) continue;
        memcpy(l.local.key, h.n->slots[i].lobby.m.ckey, 33);
        memcpy(l.remote.key, hk.pub, 33);
        h_peer(&h, &l, 1, 1);
        h_msg(&h, &l, GZ_KIND_TERMS_OFFER, t->scope, t->offer, t->offer_len);
        if (d2) {
            CHECK(h_records_of(&h, GZ_REC_LOBBY_ENDED) == ended + 1 && h_records_of(&h, GZ_REC_JOINED) == joined);
        } else {
            CHECK(h_records_of(&h, GZ_REC_LOBBY_ENDED) == ended && h_records_of(&h, GZ_REC_JOINED) == joined + 1);
        }
        h_peer(&h, &l, 0, 1);
    }
    {   /* rev460a L-7: the factory joined has no channel here, and the one command that opens one outside a round is no
         * command of a release build: the channel state the exit reads stays "none" */
        const uint16_t open_cmd = 0x7e91;
        h_arg_t a[1] = {{12, ti.scope, 32}};
        size_t from = h_mark(&h);
        uint64_t bal = 7;
        int has = 1;
        CHECK(h.n->chp_on && gz_route_slot_by_scope(h.n, ti.scope) >= 0);
        h_cmd(&h, open_cmd, a, 1);
        CHECK(h_said(&h, from, "result 404 unknown_command") && h_count(&h, from, GZ_ACTION_SAVE) == 0);
        gz_c_channel_state(h.n, ti.scope, &has, &bal);
        CHECK(has == 0 && bal == 0 && R_CHAN_CALLS == 0);
    }
    CHECK(R_PAYOUT_CALLS == 0 && h_records_of(&h, GZ_REC_PAYOUT_INDEX) == 0 &&
          h_records_of(&h, GZ_REC_READY_SENT) == 0);
    {
        h_arg_t q[2] = {{12, hk.pub, 33}, {14, addr, sizeof addr - 1}};
        gz_link_t l;
        h_cmd(&h, GZ_CMD_LOBBY_QUERY, q, 2);
        CHECK(h.n->dq.state == DQ_ASKING);
        l = h.n->dq.link;
        h_peer(&h, &l, 1, 1);
        h_msg(&h, &l, GZ_KIND_TERMS_OFFER, q2.scope, q2.offer, q2.offer_len);
        h_msg(&h, &l, GZ_KIND_TERMS_OFFER, qi.scope, qi.offer, qi.offer_len);
        CHECK(h.n->dq.n == 1 && !memcmp(h.n->dq.offers[0].scope, qi.scope, 32));
    }
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* The zero-balance gate is a member's question: a release host's node answers it from no round, whatever its engine
 * holds (safety-rule.md 3a). The host's own answer (gz_c_zb_credit_host) is in test builds alone. `h` is a started host
 * with a signing engine; the round put into it is a bare one of the first design, so that a gate that did look at it
 * says so by its reason. */
static void test_no_host_gate(h_t *h)
{
    static const gz_tree_crypto_t none;
    gz_node_t *c = h->n;
    gz_sign_round_t *r = &c->sign->rounds[0];
    const void *was = c->cfg.tree_crypto;
    gz_outpoint_t op;
    uint8_t scope[32];
    gz_tree_profile_t p;
    gz_zb_reason_t why;
    CHECK(c->cfg.host && c->sign_on && r->state == GZ_SIGN_ROUND_FREE);
    memset(scope, 0x51, sizeof scope);
    memset(&op, 0, sizeof op);
    memset(op.txid, 0x52, 32);
    memcpy(r->def.outer_digest, scope, 32);
    memcpy(r->def.funding_txid, op.txid, 32);
    r->def.n_participants = 2;
    r->state = GZ_SIGN_ROUND_COMPLETE;
    c->cfg.tree_crypto = &none;
    CHECK(gz_c_zb_credit_why(c, scope, &op, 1, 1, &p, &why) == GZ_ZB_GATE_FAILED);
    CHECK(p == GZ_PROFILE_UNKNOWN && why.why == GZ_ZBW_NOT_HELD);                          /* kills payon-release-host */
    c->cfg.host = 0;                                               /* the check would see it: a member's node looks */
    (void)gz_c_zb_credit_why(c, scope, &op, 1, 1, &p, &why);
    CHECK(why.why == GZ_ZBW_NOT_DESIGN2);
    c->cfg.host = 1;
    c->cfg.tree_crypto = was;
    memset(r, 0, sizeof *r);
}

/* The host's recovery is not in a release: no memory for it, no start over one's records (each of the five numbers),
 * and its notice is a kind like any unknown one. */
static void test_no_recovery(void)
{
    static const uint32_t types[5] = {GZ_REC_INPUTS, GZ_REC_STATE, GZ_REC_TIP, GZ_REC_LOSS_VOID, GZ_REC_LOSS};
    static uint8_t some[4096];
    h_t h;
    gz_ports_t ports;
    size_t m;
    CHECK(gz_node_rec_size() == 0);
    for (size_t i = 0; i < 5; i++) {
        h_init(&h, 1, 0);
        CHECK(h_start(&h) == GZ_OK);
        h_add_batch(&h, h.incarnation, 1000, types[i], some, 64);
        CHECK(h_restart(&h) == GZ_ERR_VERSION);                /* kills rec-old-program */
        h_free(&h);
    }
    h_init(&h, 0, 0);
    memset(&ports, 0, sizeof ports);
    ports.random.fill = h_fill;
    ports.clock.now_ms = h_now;
    ports.random.ctx = ports.clock.ctx = &h;
    ports.clock.mono_ms = h_mono;
    CHECK(gz_node_init(h.n, &ports, &h.cfg, 1) == GZ_OK);
    h.cfg.rec_mem = some;
    h.cfg.rec_mem_size = sizeof some;
    CHECK(gz_node_init(h.n, &ports, &h.cfg, 1) == GZ_ERR_ARGUMENT);   /* kills rec-not-released */
    h.cfg.rec_mem = NULL;
    h.cfg.rec_mem_size = 0;
    h_new_node(&h);
    CHECK(h_start(&h) == GZ_OK);
    gz_link_t l = h_host_link(1);
    h_peer(&h, &l, 1, 0);
    m = h_mark(&h);
    h_msg(&h, &l, GZ_XF_NOTICE_KIND, some, some, 13);
    CHECK(h_said(&h, m, "drop why=kind kind=257") && !h_said(&h, m, "rec-notice"));   /* kills rec-notice-released */
    h_free(&h);
}

/* payment.md PM-4 (D-payonce-3): this build pays only an invoice string whose signature the port checks; the
 * decoded form the tests' commands take is no field here. */
static int R_READS;
static int r_read_invoice(void *ctx, const char *s, gz_pay_invoice_t *inv)
{
    (void)ctx;
    memset(inv, 0, sizeof *inv);
    R_READS++;
    return s[0] == 'y' ? 0 : s[0] == 'n' ? -2 : -1;
}
static int r_keys(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c, uint8_t factory[33],
                  gz_ch_basepoints_t *bp, uint8_t member_K[33], uint8_t payout[34])
{
    (void)ctx, (void)scope, (void)epoch, (void)index, (void)c, (void)factory, (void)bp, (void)member_K, (void)payout;
    return 0;
}
static int r_bind(void *ctx, const gz_chan_bind_t *b, gz_che_signer_t *signer, uint8_t funding_txid[32],
                  uint64_t *amount)
{
    (void)ctx, (void)b, (void)signer, (void)funding_txid, (void)amount;
    return 0;
}
static void r_unbind(void *ctx, gz_che_signer_t *signer) { (void)ctx, (void)signer; }
static int r_index(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c)
{
    (void)ctx, (void)scope, (void)epoch, (void)index, (void)c;
    return 0;
}
static void test_release_pays_signed(secp256k1_context *ctx, void *mem)
{
    static const gz_chan_port_t port = {.keys = r_keys, .bind = r_bind, .unbind = r_unbind, .index = r_index,
                                         .read_invoice = r_read_invoice};
    static const uint8_t decoded[GZ_PAY_CMD_INVOICE_LEN] = {1};
    static const struct { const char *s, *want; } T[] = {
        {"yes", "reason=no_channel"}, {"x", "reason=not_an_invoice"}, {"net", "reason=wrong_network"}};
    static const uint16_t CODE[] = {GZ_CMD_PAY_SEND, GZ_CMD_PAY_CHECK};
    uint8_t n8[8] = {0, 0, 0, 0, 0, 0, 0, 9};
    h_t h;
    size_t m;
    h_init(&h, 0, 0);
    h.cfg.secp = ctx;
    h.cfg.sign_mem = mem;
    h.cfg.sign_mem_size = gz_node_sign_size();
    h.cfg.chan = &port;
    h_new_node(&h);
    CHECK(h_start(&h) == GZ_OK);
    for (size_t k = 0; k < 2; k++) {
        h_arg_t a[4] = {{12, decoded, sizeof decoded}, {14, n8, 8}, {16, n8, 8}, {18, n8, 8}};
        m = h_mark(&h);
        h_cmd(&h, CODE[k], a, 4);
        CHECK(h_said(&h, m, "result 400 bad_value") && R_READS == (int)(3u * k));   /* Kills payonce-decoded-release */
        for (size_t i = 0; i < 3; i++) {
            h_arg_t b[4] = {{14, n8, 8}, {16, n8, 8}, {18, n8, 8}, {20, T[i].s, strlen(T[i].s)}};
            m = h_mark(&h);
            h_cmd(&h, CODE[k], b, 4);
            CHECK(h_said(&h, m, T[i].want));   /* Kills payonce-read-answer */
        }
    }
    h_free(&h);
}

int main(void)
{
    h_t h;
    gz_node_config_t cfg;
    gz_ports_t ports;
    memset(&cfg, 0, sizeof cfg);
    memset(&ports, 0, sizeof ports);
    test_no_recovery();
    h_init(&h, 1, 0);
    ports.random.fill = h_fill;
    ports.clock.now_ms = h_now;
    cfg.test_engines = 1;
    CHECK(gz_node_init(h.n, &ports, &cfg, 1) == GZ_ERR_ARGUMENT);
    h_new_node(&h);
    CHECK(h_start(&h) == GZ_OK);
    CHECK(h_records_of(&h, GZ_RECORD_KEY_EPOCH) == 0); /* the start saves nothing */
    gz_link_t l = h_host_link(1);
    h_peer(&h, &l, 1, 0);
    size_t m = h_mark(&h);
    h_test_msg(&h, &l, "GZPI", (const uint8_t *)"x", 1, 0x7e57);
    CHECK(h_said(&h, m, "drop why=kind kind=32767") && h_count(&h, m, GZ_ACTION_SAVE) == 0);
    m = h_mark(&h);
    h_cmd(&h, GZ_TE_CMD_SLOT_OPEN, NULL, 0);
    h_cmd(&h, GZ_TE_CMD_TIMER, NULL, 0);
    CHECK(h_count(&h, m, GZ_ACTION_NOTIFY) == 2 && h_said(&h, m, "result 404 unknown_command"));
    uint8_t s[32];
    memset(s, 4, sizeof s);
    m = h_mark(&h);
    h_msg(&h, &l, GZ_MSG_KIND_HELLO, s, NULL, 0);
    CHECK(h_count(&h, m, GZ_ACTION_SEND) == 1); /* lobby state 0 for an unknown scope */
    h.restored = 1;
    m = h_mark(&h);
    CHECK(h_restart(&h) == GZ_OK && h.log[m].n_records == 3);
    /* Without a secp256k1 context there is no signing engine: a lobby is
     * refused for want of one (RULE-NODE:NO_ENGINE_NO_LOBBY). */
    m = h_mark(&h);
    h_cmd(&h, GZ_CMD_LOBBY_OPEN, NULL, 0);
    h_cmd(&h, GZ_CMD_LOBBY_JOIN, NULL, 0);
    CHECK(h_said(&h, m, "result 503 signing_unavailable"));
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);

    /* P4.3: with a context the engine is behind the hand-off, and the release
     * node takes the commands (here refused only for their missing fields). */
    secp256k1_context *ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    void *mem = malloc(gz_node_sign_size());
    h_init(&h, 1, 0);
    h.cfg.secp = ctx;
    h.cfg.sign_mem = mem;
    h.cfg.sign_mem_size = gz_node_sign_size();
    h.cfg.keys.pub = r_pub;
    h.cfg.keys.host_pub = r_host_pub;
    h.cfg.crypto.verify = r_verify;
    h.cfg.crypto.point_ok = r_point;
    h_new_node(&h);
    CHECK(h_start(&h) == GZ_OK);
    m = h_mark(&h);
    h_cmd(&h, GZ_CMD_LOBBY_OPEN, NULL, 0);
    h_cmd(&h, GZ_CMD_LOBBY_JOIN, NULL, 0);
    CHECK(!h_said(&h, m, "signing_unavailable") && h_said(&h, m, "result 400"));
    test_no_host_gate(&h);
    /* Switch S-A (docs/notes/d2-open.md 10; B9-1): the release host opens no design-2 lobby (term 40) until
     * B9b. The same terms without term 40 are not refused as bad terms (RULE-NODE:S_A_HOST). */
    for (int d2 = 0; d2 <= 1; d2++) {
        uint8_t t1[512], t2[128], d1[32], outer[512], current[128], listed = 0;
        size_t n1 = lt_unhex(LT_T1, t1, sizeof t1), n2 = lt_unhex(LT_T2, t2, sizeof t2), on, cn;
        gz_terms_outer_t o;
        gz_terms_current_t c;
        CHECK(lt_outer(t1, n1, &o));
        gz_terms_outer_digest(t1, n1, d1);
        CHECK(lt_current(t2, n2, &o, d1, &c));
        r_host_pub(NULL, o.host_key);
        o.tree_design = d2 ? 2 : 0;
        o.claim_delay = d2 ? 144 : 0;
        on = gz_terms_encode_outer(&o, outer, sizeof outer);
        CHECK(on > 0);
        gz_terms_outer_digest(outer, on, c.outer_digest);
        cn = gz_terms_encode_current(&c, current, sizeof current);
        CHECK(cn > 0);
        h_arg_t a[3] = {{12, outer, on}, {14, current, cn}, {16, &listed, 1}};
        m = h_mark(&h);
        h_cmd(&h, GZ_CMD_LOBBY_OPEN, a, 3);
        CHECK(d2 ? h_said(&h, m, "result 400 bad_terms") : !h_said(&h, m, "bad_terms"));
        if (d2) CHECK(h_records_of(&h, GZ_REC_LOBBY_OPENED) <= 1);   /* nothing saved for the refused one */
    }
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
    test_release_member(ctx, mem);
    test_release_pays_signed(ctx, mem);
    secp256k1_context_destroy(ctx);
    free(mem);
    return check_done();
}

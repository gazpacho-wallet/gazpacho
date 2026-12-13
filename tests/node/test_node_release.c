/* The release node (gazpacho_node, no GZ_TEST_KINDS): no test engine, so a
 * test-engine count is refused, kind 32767 is just a kind no engine takes,
 * and test commands are unknown. The node part works as in the test build.
 * A lobby is refused without the signing engine and taken with it (P4.3). */
#include "node_test.h"
#include "../lobby/lobby_test.h"   /* T1 and T2 (terms.md 11) */
#include <secp256k1.h>
#include <secp256k1_schnorrsig.h>

/* A key and crypto port of real test keys (terms.md 11), so that a lobby can be opened (switch S-A below). */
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
static int r_sign(void *ctx, int host, uint32_t epoch, uint32_t index, const uint8_t msg[32], uint8_t sig[64])
{
    static const uint8_t aux[32];
    lt_key_t k;
    char l[48];
    (void)ctx;
    snprintf(l, sizeof l, "release epoch %u index %u", (unsigned)epoch, (unsigned)index);
    lt_key(&k, host ? "release host key" : l);
    return secp256k1_schnorrsig_sign32(lt_ctx(), sig, msg, &k.kp, aux);
}
static int r_verify(void *ctx, const uint8_t pub[33], const uint8_t msg[32], const uint8_t sig[64])
{
    (void)ctx;
    return lt_verify(NULL, pub, msg, sig);
}
static int r_point(void *ctx, const uint8_t pub[33]) { return lt_point_ok(ctx, pub); }

int main(void)
{
    h_t h;
    gz_node_config_t cfg;
    gz_ports_t ports;
    memset(&cfg, 0, sizeof cfg);
    memset(&ports, 0, sizeof ports);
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
    h.cfg.crypto.sign = r_sign;
    h.cfg.crypto.verify = r_verify;
    h.cfg.crypto.point_ok = r_point;
    h_new_node(&h);
    CHECK(h_start(&h) == GZ_OK);
    m = h_mark(&h);
    h_cmd(&h, GZ_CMD_LOBBY_OPEN, NULL, 0);
    h_cmd(&h, GZ_CMD_LOBBY_JOIN, NULL, 0);
    CHECK(!h_said(&h, m, "signing_unavailable") && h_said(&h, m, "result 400"));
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
        on = gz_terms_encode_outer(&o, outer, sizeof outer);
        CHECK(on > 0);
        gz_terms_outer_digest(outer, on, c.outer_digest);
        cn = gz_terms_encode_current(&c, current, sizeof current);
        CHECK(cn > 0);
        h_arg_t a[3] = {{12, outer, on}, {14, current, cn}, {16, &listed, 1}};
        m = h_mark(&h);
        h_cmd(&h, GZ_CMD_LOBBY_OPEN, a, 3);
        CHECK(d2 ? h_said(&h, m, "result 400 bad_terms") : !h_said(&h, m, "bad_terms") && !h_said(&h, m, "no_key"));
        if (d2) CHECK(h_records_of(&h, GZ_REC_LOBBY_OPENED) <= 1);   /* nothing saved for the refused one */
    }
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
    secp256k1_context_destroy(ctx);
    free(mem);
    return check_done();
}

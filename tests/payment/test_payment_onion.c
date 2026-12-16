/* SL2-C4b: payments through the BOLT 4 onion (core/onion, bound to the
 * payment engine by pay_onion.c) in the three-node simulator, in place of
 * the stand-in: each node peels with its own key through the ECDH port
 * (the host's long-term key, the payee's node_key(ch)). A payment is paid
 * to the satoshi; a layer the host alters is refused by the payee and the
 * payer is refunded; every node killed at each of its actions still pays
 * once. Built on tentative owner decisions (2026-12-07). */
#include "gazpacho/payment.h"
#include "gazpacho/payment_onion.h"
#include "../check.h"
#include "sim_pay.h"

#include <secp256k1.h>
#include <secp256k1_ecdh.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sp_t S;

#define AMT 50000u
#define FEE 51u

/* ---- each node's key, and its ECDH port (the signer's, in a wallet) ---- */

typedef struct {
    uint8_t key[32];
    int calls;
    int tamper;                      /* the host alters the payee's layer it forwards */
    gz_pay_bolt4_t g;
    gz_pay_onion_t inner;            /* the bound port, wrapped below */
} node_onion_t;

static node_onion_t NO[3];           /* payer, host, payee */

static int ecdh(void *c, uint32_t ch, const uint8_t point[33], uint8_t ss[32])
{
    node_onion_t *n = c;
    secp256k1_pubkey pk;
    (void)ch;   /* one key per node here: the host's for both slots, a member's one channel */
    n->calls++;
    if (!secp256k1_ec_pubkey_parse(ctx, &pk, point, 33)) return 1;
    return secp256k1_ecdh(ctx, ss, &pk, n->key, NULL, NULL) ? 0 : 1;
}

static int w_build(void *c, const uint8_t host_id[33], const gz_pay_hop_t *h1, const uint8_t payee_id[33],
                   const gz_pay_hop_t *h2, const uint8_t hash[32], uint8_t onion[GZ_PAY_ONION_LEN])
{
    node_onion_t *n = c;
    return n->inner.build(n->inner.ctx, host_id, h1, payee_id, h2, hash, onion);
}

static uint16_t w_peel(void *c, uint32_t ch, const uint8_t onion[GZ_PAY_ONION_LEN], const uint8_t hash[32],
                       gz_pay_hop_t *hop, uint8_t next[GZ_PAY_ONION_LEN])
{
    node_onion_t *n = c;
    uint16_t r = n->inner.peel(n->inner.ctx, ch, onion, hash, hop, next);
    if (r == 0 && n->tamper && !hop->final) next[34 + 4] ^= 0x01;   /* the payee's amount, flipped */
    return r;
}

static void pub(const uint8_t key[32], uint8_t out[33])
{
    secp256k1_pubkey pk;
    size_t l = 33;
    CHECK(secp256k1_ec_pubkey_create(ctx, &pk, key));
    secp256k1_ec_pubkey_serialize(ctx, out, &l, &pk, SECP256K1_EC_COMPRESSED);
}

/* Bind every node's onion port to core/onion and give every channel the
 * real node ids. Before the invoice: it carries them. */
static void use_bolt4(void)
{
    sp_node_t *nodes[3] = {&S.payer, &S.host, &S.payee};
    uint8_t host_pub[33], payer_pub[33], payee_pub[33];
    int n;
    uint32_t k;
    memset(NO, 0, sizeof NO);
    for (n = 0; n < 3; n++) memset(NO[n].key, 0x51 + n, 32);
    pub(NO[0].key, payer_pub);
    pub(NO[1].key, host_pub);
    pub(NO[2].key, payee_pub);
    for (n = 0; n < 3; n++) {
        sp_node_t *nd = nodes[n];
        NO[n].g.secp = ctx;
        NO[n].g.ecdh.ctx = &NO[n];
        NO[n].g.ecdh.ecdh = ecdh;
        NO[n].g.random = nd->cfg.random;
        gz_pay_bolt4_port(&NO[n].g, &NO[n].inner);
        nd->cfg.onion.ctx = &NO[n];
        nd->cfg.onion.build = w_build;
        nd->cfg.onion.peel = w_peel;
        for (k = 0; k < nd->n_ch; k++) {
            memcpy(nd->cfg.ch[k].host_id, host_pub, 33);
            if (nd == &S.payer || (nd == &S.host && k == SP_A)) memcpy(nd->cfg.ch[k].node_id, payer_pub, 33);
            else memcpy(nd->cfg.ch[k].node_id, payee_pub, 33);
        }
        nd->pay->cfg.onion = nd->cfg.onion;
        for (k = 0; k < nd->n_ch; k++) {
            memcpy(nd->pay->cfg.ch[k].host_id, nd->cfg.ch[k].host_id, 33);
            memcpy(nd->pay->cfg.ch[k].node_id, nd->cfg.ch[k].node_id, 33);
        }
    }
    /* the host's key changed: its guard copy is written again under the
     * new identity (H22 binds the guard to the host's key) */
    CHECK(gz_pay_guard(S.host.pay, &S.hguard));
    S.hguard_set = 1;
}

static void balances(uint64_t payer, uint64_t payee, int64_t host_gain)
{
    uint64_t a = sp_bal(&S.payer, 0), b = sp_bal(&S.payee, 0);
    CHECK(a == payer);
    CHECK(b == payee);
    CHECK((int64_t)(SP_FUND - a) - (int64_t)b == host_gain);
}

static void start_with_invoice(gz_pay_invoice_t *inv)
{
    uint8_t why = 0;
    CHECK(sp_init(&S, ctx));
    use_bolt4();
    CHECK(sp_invoice(&S, AMT * 1000u, inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
}

/* ---- paid through the real onion ---- */

static void paid(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    gz_onion_ecdh_t host_port;
    gz_onion_peeled_t pk;
    gz_onion_payload_t pl;
    start_with_invoice(&inv);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    o = sp_payment(&S, 1);
    CHECK(o != NULL);
    /* what the payer sent is a BOLT 4 packet: the host's layer, read with
     * the host's key, names alias(ch_out) and the payee's amount */
    host_port.ctx = &NO[1];
    host_port.ecdh = ecdh;
    CHECK(o && gz_onion_peel(ctx, &host_port, SP_A, o->onion, o->hash, 32, &pk) == GZ_ONION_OK && !pk.final);
    CHECK(gz_onion_payload_read(pk.payload, pk.len, 0, &pl) == GZ_ONION_OK);
    CHECK(pl.scid == S.host.cfg.ch[SP_B].alias && pl.amt_msat == AMT * 1000u && pl.cltv == o->h_out);
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_DONE);
    balances(SP_FUND - AMT - FEE, AMT, FEE);
    CHECK(NO[1].calls >= 1 && NO[2].calls >= 1);   /* both peeled through their own port */
    CHECK(sp_distinct(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 1);
    sp_free(&S);
}

/* ---- the host alters the payee's layer: refused there, refunded ---- */

static void tampered(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    start_with_invoice(&inv);
    NO[1].tamper = 1;
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_FAILED);
    CHECK(sp_fails_with(&S.payee, 0, GZ_PAY_F_INVALID_ONION_HMAC) == 1);
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0);
    balances(SP_FUND, 0, 0);
    sp_free(&S);
}

/* ---- an onion built for another payment hash: refused by the host ---- */

static void other_hash(void)
{
    gz_pay_invoice_t inv, inv2;
    uint8_t why = 0;
    gz_pay_hop_t h1, h2;
    uint8_t onion[GZ_PAY_ONION_LEN];
    gz_pay_hop_t hop;
    uint8_t next[GZ_PAY_ONION_LEN];
    start_with_invoice(&inv);
    CHECK(sp_invoice(&S, AMT * 1000u, &inv2, &why) == GZ_PAY_OK);
    memset(&h1, 0, sizeof h1);
    memset(&h2, 0, sizeof h2);
    h1.amt_msat = AMT * 1000u;
    h1.cltv = 500;
    h1.scid = S.host.cfg.ch[SP_B].alias;
    h2.amt_msat = AMT * 1000u;
    h2.cltv = 500;
    h2.has_secret = 1;
    memcpy(h2.secret, inv.secret, 32);
    h2.total_msat = AMT * 1000u;
    CHECK(S.payer.cfg.onion.build(S.payer.cfg.onion.ctx, inv.host_id, &h1, inv.payee_id, &h2, inv.hash, onion) == 0);
    CHECK(S.host.cfg.onion.peel(S.host.cfg.onion.ctx, SP_A, onion, inv.hash, &hop, next) == 0);
    CHECK(hop.scid == h1.scid && !hop.final);
    CHECK(S.host.cfg.onion.peel(S.host.cfg.onion.ctx, SP_A, onion, inv2.hash, &hop, next) ==
          GZ_PAY_F_INVALID_ONION_HMAC);
    sp_free(&S);
}

/* ---- Slice 5 piece 3: the port's one-hop packet (the host's offer of a
 * held payment, PW-14 step 3) ---- */

static void one_hop(void)
{
    gz_pay_invoice_t inv;
    gz_pay_hop_t h, hop;
    uint8_t onion[GZ_PAY_ONION_LEN], next[GZ_PAY_ONION_LEN], other[32];
    start_with_invoice(&inv);
    memset(&h, 0, sizeof h);
    h.amt_msat = 49950000u;   /* amt_ext - fee_in, whole sat */
    h.cltv = 421;
    h.final = 1;
    h.has_secret = 1;
    memcpy(h.secret, inv.secret, 32);
    h.total_msat = h.amt_msat;
    /* the host builds for the payer's key (node_key(ch) of ch_in) */
    CHECK(NO[1].inner.build1(NO[1].inner.ctx, S.host.cfg.ch[SP_A].node_id, &h, inv.hash, onion) == 0);
    memset(&hop, 0xee, sizeof hop);
    CHECK(S.payer.cfg.onion.peel(S.payer.cfg.onion.ctx, 0, onion, inv.hash, &hop, next) == 0);
    CHECK(hop.final && hop.amt_msat == 49950000u && hop.cltv == 421 && hop.has_secret &&
          memcmp(hop.secret, inv.secret, 32) == 0 && hop.total_msat == 49950000u && !hop.has_quote);
    /* bound to the hash: another hash fails the HMAC */
    memcpy(other, inv.hash, 32);
    other[0] ^= 1;
    CHECK(S.payer.cfg.onion.peel(S.payer.cfg.onion.ctx, 0, onion, other, &hop, next) == GZ_PAY_F_INVALID_ONION_HMAC);
    /* only the payer's key opens it: the payee cannot */
    CHECK(S.payee.cfg.onion.peel(S.payee.cfg.onion.ctx, 0, onion, inv.hash, &hop, next) == GZ_PAY_F_INVALID_ONION_HMAC);
    /* the quote TLV (PW-OP-3) is not in the codec: a quote hop is refused,
     * as is a hop that is not final */
    h.has_quote = 1;
    CHECK(NO[1].inner.build1(NO[1].inner.ctx, S.host.cfg.ch[SP_A].node_id, &h, inv.hash, onion) != 0);
    h.has_quote = 0;
    h.final = 0;
    CHECK(NO[1].inner.build1(NO[1].inner.ctx, S.host.cfg.ch[SP_A].node_id, &h, inv.hash, onion) != 0);
    sp_free(&S);
}

/* ---- every node killed at each of its actions, with the real onion ---- */

static void kills(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    int which;
    for (which = 0; which < 3; which++) {
        long k, n_acts;
        sp_node_t *nd;
        start_with_invoice(&inv);
        nd = which == 0 ? &S.payer : which == 1 ? &S.host : &S.payee;
        {
            long before = nd->acts;
            CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
            CHECK(sp_sync(&S) == 0);
            n_acts = nd->acts - before;
        }
        sp_free(&S);
        for (k = 0; k < n_acts; k++) {
            int failed_before = check_failures;
            const gz_pay_outp_t *o;
            start_with_invoice(&inv);
            nd = which == 0 ? &S.payer : which == 1 ? &S.host : &S.payee;
            nd->crash_at = nd->acts + k;
            CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
            if (!nd->crashed) CHECK(sp_sync(&S) == 0);
            CHECK(nd->crashed);
            CHECK(sp_restart(&S, nd));
            CHECK(sp_sync(&S) == 0);
            CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);   /* the person repeats the request */
            CHECK(sp_sync(&S) == 0);
            o = sp_payment(&S, 1);
            CHECK(o && o->state == GZ_PAY_OUT_DONE);
            balances(SP_FUND - AMT - FEE, AMT, FEE);
            CHECK(sp_distinct(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 1);
            CHECK(S.v_p2 == 0 && S.v_p3 == 0 && S.v_early == 0 && S.v_p4 == 0 && S.v_p5 == 0 && S.v_up == 0);
            if (check_failures != failed_before) {
                printf("  (%s killed at action %ld of %ld)\n", nd->name, k, n_acts);
                sp_free(&S);
                break;
            }
            sp_free(&S);
        }
    }
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    paid();
    tampered();
    other_hash();
    one_hop();
    kills();
    secp256k1_context_destroy(ctx);
    return check_done();
}

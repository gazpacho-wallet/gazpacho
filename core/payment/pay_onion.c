/* The onion port over the BOLT 4 onion (gazpacho/payment_onion.h). Built
 * on tentative owner decisions (2026-12-07). */
#include "gazpacho/payment_onion.h"

#include <string.h>

static void wipe(void *p, size_t n)
{
    volatile uint8_t *v = (volatile uint8_t *)p;
    while (n--) *v++ = 0;
}

/* The packet for `n` hops under a fresh session key: the one place the
 * port draws and checks a secret key (the signer boundary lists it once). */
static int session_build(gz_pay_bolt4_t *g, const gz_onion_hop_t *hops, size_t n, const uint8_t hash[32],
                         uint8_t onion[GZ_PAY_ONION_LEN])
{
    uint8_t sk[32];
    int tries, r = 1;
    for (tries = 0; tries < 4 && r; tries++) {
        if (g->random.fill(g->random.ctx, sk, sizeof sk) != 0) break;
        if (!secp256k1_ec_seckey_verify(g->secp, sk)) continue;
        r = gz_onion_build(g->secp, sk, hops, n, hash, 32, onion) == GZ_ONION_OK ? 0 : 1;
        break;
    }
    wipe(sk, sizeof sk);
    return r;
}

static int build(void *c, const uint8_t host_id[33], const gz_pay_hop_t *h1, const uint8_t payee_id[33],
                 const gz_pay_hop_t *h2, const uint8_t hash[32], uint8_t onion[GZ_PAY_ONION_LEN])
{
    gz_pay_bolt4_t *g = c;
    gz_onion_payload_t p1, p2;
    uint8_t b1[GZ_ONION_PAYLOAD_MAX], b2[GZ_ONION_PAYLOAD_MAX];
    gz_onion_hop_t hops[2];
    int r;
    memset(&p1, 0, sizeof p1);
    memset(&p2, 0, sizeof p2);
    /* hop 1, the host: amt_to_forward, outgoing_cltv_value, short_channel_id */
    p1.amt_msat = h1->amt_msat;
    p1.cltv = h1->cltv;
    p1.has_scid = 1;
    p1.scid = h1->scid;
    /* hop 2, the payee: payment_data */
    p2.amt_msat = h2->amt_msat;
    p2.cltv = h2->cltv;
    p2.has_payment_data = h2->has_secret;
    memcpy(p2.secret, h2->secret, 32);
    p2.total_msat = h2->total_msat;
    memcpy(hops[0].pubkey, host_id, 33);
    memcpy(hops[1].pubkey, payee_id, 33);
    if (gz_onion_payload_write(&p1, b1, &hops[0].len) != GZ_ONION_OK ||
        gz_onion_payload_write(&p2, b2, &hops[1].len) != GZ_ONION_OK)
        return 1;
    hops[0].payload = b1;
    hops[1].payload = b2;
    r = session_build(g, hops, 2, hash, onion);
    wipe(b2, sizeof b2);
    wipe(&p2, sizeof p2);
    return r;
}

static uint16_t peel(void *c, uint32_t ch, const uint8_t onion[GZ_PAY_ONION_LEN], const uint8_t hash[32],
                     gz_pay_hop_t *hop, uint8_t next[GZ_PAY_ONION_LEN])
{
    gz_pay_bolt4_t *g = c;
    gz_onion_peeled_t pk;
    gz_onion_payload_t p;
    gz_onion_err_t e = gz_onion_peel(g->secp, &g->ecdh, ch, onion, hash, 32, &pk);
    uint16_t rc = 0;
    memset(hop, 0, sizeof *hop);
    memset(next, 0, GZ_PAY_ONION_LEN);
    memset(&p, 0, sizeof p);
    switch (e) {
    case GZ_ONION_OK: break;
    case GZ_ONION_E_VERSION: rc = GZ_PAY_F_INVALID_ONION_VERSION; break;
    case GZ_ONION_E_KEY: rc = GZ_PAY_F_INVALID_ONION_KEY; break;
    case GZ_ONION_E_HMAC: rc = GZ_PAY_F_INVALID_ONION_HMAC; break;
    case GZ_ONION_E_ECDH: rc = GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE; break;   /* the signer's, not the sender's */
    default: rc = GZ_PAY_F_INVALID_ONION_PAYLOAD; break;
    }
    if (!rc && gz_onion_payload_read(pk.payload, pk.len, pk.final, &p) != GZ_ONION_OK) rc = GZ_PAY_F_INVALID_ONION_PAYLOAD;
    if (!rc) {
        hop->amt_msat = p.amt_msat;
        hop->cltv = p.cltv;
        hop->scid = p.scid;
        hop->final = pk.final;
        hop->has_secret = p.has_payment_data;
        memcpy(hop->secret, p.secret, 32);
        hop->total_msat = p.total_msat;
        if (!pk.final) memcpy(next, pk.next, GZ_PAY_ONION_LEN);
    }
    /* the payee's payment_secret and the next packet, on every path
     * (rev2nd202 L-1) */
    wipe(&p, sizeof p);
    wipe(&pk, sizeof pk);
    return rc;
}

/* Part 2 (Slice 5 piece 3): one hop, final, with payment_data: the host's
 * offer of a held payment to node_key(ch) (PW-14 step 3). The quote TLV
 * 65537 of PW-6 is not in core/onion's codec yet (PW-OP-3): a hop that
 * carries one is refused, so no payment out is sent over this port. */
static int build1(void *c, const uint8_t id[33], const gz_pay_hop_t *h, const uint8_t hash[32],
                  uint8_t onion[GZ_PAY_ONION_LEN])
{
    gz_pay_bolt4_t *g = c;
    gz_onion_payload_t p1;
    uint8_t b1[GZ_ONION_PAYLOAD_MAX];
    gz_onion_hop_t hop;
    int r;
    if (h->has_quote || !h->final) return 1;
    memset(&p1, 0, sizeof p1);
    p1.amt_msat = h->amt_msat;
    p1.cltv = h->cltv;
    p1.has_payment_data = h->has_secret;
    memcpy(p1.secret, h->secret, 32);
    p1.total_msat = h->total_msat;
    memcpy(hop.pubkey, id, 33);
    if (gz_onion_payload_write(&p1, b1, &hop.len) != GZ_ONION_OK) return 1;
    hop.payload = b1;
    r = session_build(g, &hop, 1, hash, onion);
    wipe(b1, sizeof b1);
    wipe(&p1, sizeof p1);
    return r;
}

void gz_pay_bolt4_port(gz_pay_bolt4_t *g, gz_pay_onion_t *port)
{
    port->ctx = g;
    port->build = build;
    port->peel = peel;
    port->build1 = build1;
}

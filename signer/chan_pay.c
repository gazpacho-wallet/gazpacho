/* The node key (SL2-E2a; docs/notes/keys.md 12.1, spec/payment.md PM-2 and
 * PM-6): the member's node key per channel signs that channel's invoices
 * and decrypts its onions; the host's long-term key decrypts the onion's
 * first hop. Built on tentative owner decisions (2026-12-07); to be
 * compared with the owner's final answers.
 *
 * Every secret is derived per call and wiped before the call returns. */
#include "internal.h"
#include "gazpacho/channel_rules.h"
#include "gazpacho/signer_channel.h"

#include <secp256k1_ecdh.h>
#include <string.h>

#ifndef GZ_SG_DECLASSIFY
#define GZ_SG_DECLASSIFY(p, n) ((void)(p), (void)(n))
#endif

#define SG_CH_NODE_KEY 4u               /* member: 4'/epoch'/c'/4' */
#define SG_CH_INDEX_LIMIT 0x80000000u

static gz_sg_err_t gate(const gz_signer_t *sg, const uint8_t *scope, uint32_t c)
{
    if (!sg_live(sg) || !scope) return GZ_SG_E_ARG;
    if (c == 0 || c >= SG_CH_INDEX_LIMIT) return GZ_SG_E_ARG;
    if (sg->cfg.frozen) return GZ_SG_E_EPOCH;
    if (sg->cfg.epoch >= SG_CH_INDEX_LIMIT) return GZ_SG_E_INTERNAL;
    /* B9-4 (d2-open.md 4.1): the member's node key is per c, derived only for
     * a c recorded for the caller's scope; the host's is its long-term key,
     * c only names the channel */
    if (sg->cfg.role == GZ_SG_ROLE_MEMBER && !sg_ch_recorded(sg, scope, c)) return GZ_SG_E_INDEX;
    return GZ_SG_OK;
}

/* The node key's secret: the member's per channel, the host's long-term. */
static gz_sg_err_t node_secret(const gz_signer_t *sg, uint32_t c, uint8_t key[32])
{
    gz_sg_err_t e;
    if (sg->cfg.role == GZ_SG_ROLE_MEMBER) return sg_ch_secret(sg, c, SG_CH_NODE_KEY, key);
    {
        secp256k1_keypair kp;
        uint8_t pub[33];
        e = sg_host_longterm(sg, &kp, pub);
        if (e == GZ_SG_OK && !secp256k1_keypair_sec(sg->cfg.secp, key, &kp)) e = GZ_SG_E_INTERNAL;
        gzw_wipe(&kp, sizeof kp);
    }
    return e;
}

gz_sg_err_t gz_sg_ch_node_id(gz_signer_t *sg, const uint8_t scope[32], uint32_t c, uint8_t id[33])
{
    uint8_t key[32];
    gz_sg_err_t e;
    if (id) memset(id, 0, 33);
    if (!id) return GZ_SG_E_ARG;
    if ((e = gate(sg, scope, c)) != GZ_SG_OK) return e;
    e = node_secret(sg, c, key);
    if (e == GZ_SG_OK) e = sg_ch_point_of(sg, key, id);
    gzw_wipe(key, sizeof key);
    if (e != GZ_SG_OK) memset(id, 0, 33);
    return e;
}

gz_sg_err_t gz_sg_ch_onion_ecdh(gz_signer_t *sg, const uint8_t scope[32], uint32_t c, const uint8_t point[33],
                                uint8_t ss[32])
{
    uint8_t key[32];
    secp256k1_pubkey pk;
    gz_sg_err_t e;
    int ok;
    if (ss) memset(ss, 0, 32);
    if (!point || !ss) return GZ_SG_E_ARG;
    if ((e = gate(sg, scope, c)) != GZ_SG_OK) return e;
    if (!secp256k1_ec_pubkey_parse(sg->cfg.secp, &pk, point, 33)) return GZ_SG_E_ARG;
    e = node_secret(sg, c, key);
    if (e == GZ_SG_OK) {
        ok = secp256k1_ecdh(sg->cfg.secp, ss, &pk, key, NULL, NULL);
        GZ_SG_DECLASSIFY(&ok, sizeof ok);
        if (!ok) e = GZ_SG_E_INTERNAL;
    }
    gzw_wipe(key, sizeof key);
    if (e != GZ_SG_OK) memset(ss, 0, 32);
    return e;
}

/* The wallet's own BOLT 11 network code (payment.md PM-2, PM-D6). */
static const char *own_net(gzw_network n)
{
    switch (n) {
    case GZW_NET_SIGNET: return "tbs";
    case GZW_NET_TESTNET:
    case GZW_NET_TESTNET4: return "tb";
    case GZW_NET_REGTEST: return "bcrt";
    default: return NULL;
    }
}

static int all_zero(const uint8_t *b, size_t n)
{
    uint8_t acc = 0;
    while (n--) acc |= *b++;
    return acc == 0;
}

gz_sg_err_t gz_sg_ch_invoice(gz_signer_t *sg, const uint8_t scope[32], uint32_t c, const bolt11_invoice_t *inv, char *out,
                             size_t cap)
{
    uint8_t key[32], id[33];
    const char *net;
    gz_sg_err_t e;
    if (out && cap) memset(out, 0, cap);
    if (!inv || !out || cap < 512) return GZ_SG_E_ARG;
    if ((e = gate(sg, scope, c)) != GZ_SG_OK) return e;
    if (sg->cfg.role != GZ_SG_ROLE_MEMBER) return GZ_SG_E_KIND;
    if ((e = gz_sg_ch_node_id(sg, scope, c, id)) != GZ_SG_OK) return e;
    net = own_net(sg->cfg.network);
    if (GZ_CH_RULE(GZ_CH_RULE_INVOICE)) {
        /* rule 27: its own invoices only (keys.md 12.1's row) */
        if (!net || strncmp(inv->network, net, sizeof inv->network) != 0) return GZ_SG_E_KIND;
        if (!inv->has_payment_secret || !inv->has_amount || inv->amount_msat == 0) return GZ_SG_E_KIND;
        if (!all_zero(inv->payee_pubkey, 33) && memcmp(inv->payee_pubkey, id, 33) != 0) return GZ_SG_E_KIND;
    }
    e = node_secret(sg, c, key);
    if (e == GZ_SG_OK && !bolt11_encode(inv, key, (secp256k1_context *)sg->cfg.secp, out, cap)) e = GZ_SG_E_INTERNAL;
    gzw_wipe(key, sizeof key);
    if (e != GZ_SG_OK) memset(out, 0, cap);
    return e;
}
